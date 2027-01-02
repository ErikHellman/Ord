// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "git_runner.h"

#include "core/git.h"

#include <QElapsedTimer>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>

#include <algorithm>
#include <utility>

namespace ord {

using namespace Qt::StringLiterals;

namespace {

const QString& git_program() {
    static const QString program = QStandardPaths::findExecutable(u"git"_s);
    return program;
}

QProcessEnvironment environment() {
    QProcessEnvironment values = QProcessEnvironment::systemEnvironment();
    // Ord can be the editor of git, which sets these for its own repository.
    for (const auto name : {"GIT_DIR"_L1, "GIT_WORK_TREE"_L1, "GIT_INDEX_FILE"_L1, "GIT_PREFIX"_L1,
                            "GIT_OBJECT_DIRECTORY"_L1, "GIT_COMMON_DIR"_L1, "GIT_NAMESPACE"_L1}) {
        values.remove(name);
    }
    values.insert(u"GIT_OPTIONAL_LOCKS"_s, u"0"_s);
    values.insert(u"GIT_TERMINAL_PROMPT"_s, u"0"_s);
    values.insert(u"GIT_NO_LAZY_FETCH"_s, u"1"_s);
    values.insert(u"GIT_PAGER"_s, u"cat"_s);
    return values;
}

// Nothing if the program would get other bytes, which can name another filter
std::optional<QString> exact_text(const std::string& bytes) {
    QString text = QString::fromLocal8Bit(bytes);
    if (text.toLocal8Bit().toStdString() != bytes) {
        return std::nullopt;
    }
    return text;
}

struct Answer {
    int code = 0;
    std::string output;
};
using Values = std::vector<std::pair<std::string, std::string>>;

// Nothing if git did not come to its end
std::optional<Answer> run(const GitRun& run, const Values& settings, const std::stop_token& stop) {
    constexpr int slice_ms = 50;
    if (git_program().isEmpty() || stop.stop_requested()) {
        return std::nullopt;
    }
    // The last one: a clone can have a repository without ".git" in one of its folders.
    QStringList arguments{
        u"-c"_s, u"core.fsmonitor=false"_s, u"-c"_s, u"core.hooksPath=/dev/null"_s,
        u"-c"_s, u"protocol.allow=never"_s, u"-c"_s, u"safe.bareRepository=explicit"_s};
    for (const std::string& argument : run.arguments) {
        arguments.append(QString::fromStdString(argument));
    }
    // Not with -c, which ends the key at the first '=', and a key can have one.
    QProcessEnvironment values = environment();
    int count = std::max(0, values.value(u"GIT_CONFIG_COUNT"_s).toInt());
    for (const auto& [key, value] : settings) {
        const auto key_text = exact_text(key);
        const auto value_text = exact_text(value);
        if (!key_text || !value_text) {
            return std::nullopt; // the filter would run
        }
        values.insert(u"GIT_CONFIG_KEY_%1"_s.arg(count), *key_text);
        values.insert(u"GIT_CONFIG_VALUE_%1"_s.arg(count), *value_text);
        ++count;
    }
    if (!settings.empty()) {
        values.insert(u"GIT_CONFIG_COUNT"_s, QString::number(count));
    }
    QProcess process;
    process.setProcessEnvironment(values);
    process.setWorkingDirectory(QString::fromStdString(run.folder.string()));
    process.setStandardErrorFile(QProcess::nullDevice());
    process.start(git_program(), arguments);
    if (!process.waitForStarted()) {
        return std::nullopt;
    }
    if (!run.input.empty()) {
        process.write(run.input.data(), static_cast<qint64>(run.input.size()));
    }
    process.closeWriteChannel();
    Answer answer;
    std::string& output = answer.output;
    QElapsedTimer time;
    time.start();
    for (bool runs = true; runs;) {
        process.waitForReadyRead(slice_ms);
        runs = process.state() != QProcess::NotRunning;
        const QByteArray part = process.readAllStandardOutput();
        output.append(part.data(), static_cast<std::size_t>(part.size()));
        if (stop.stop_requested() || output.size() > run.most ||
            time.elapsed() > qint64{run.seconds} * 1000) {
            process.kill();
            process.waitForFinished();
            return std::nullopt;
        }
    }
    if (process.exitStatus() != QProcess::NormalExit) {
        return std::nullopt;
    }
    answer.code = process.exitCode();
    return answer;
}

} // namespace

std::optional<std::string> run_git(const GitRun& wanted, const std::stop_token& stop) {
    // Git compares files through filters, which are programs. The repository must not choose them.
    const auto filters =
        run({.folder = wanted.folder,
             .arguments = {"config", "-z", "--show-scope", "--get-regexp", "^filter\\."}},
            {}, stop);
    constexpr int found_none = 1;
    if (!filters || (filters->code != 0 && filters->code != found_none)) {
        return std::nullopt; // without the list, a filter could run
    }
    auto answer = run(wanted, filter_overrides(filters->output), stop);
    if (!answer || answer->code != 0) {
        return std::nullopt;
    }
    return std::move(answer->output);
}

} // namespace ord
