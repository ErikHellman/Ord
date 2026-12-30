// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "git_runner.h"

#include "core/git.h"

#include <QElapsedTimer>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>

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

std::optional<std::string> run(const GitRun& run, const std::vector<std::string>& options,
                               const std::stop_token& stop) {
    constexpr int slice_ms = 50;
    if (git_program().isEmpty()) {
        return std::nullopt;
    }
    QStringList arguments{u"-c"_s, u"core.fsmonitor=false"_s,
                          u"-c"_s, u"core.hooksPath=/dev/null"_s,
                          u"-c"_s, u"protocol.allow=never"_s};
    for (const auto* list : {&options, &run.arguments}) {
        for (const std::string& argument : *list) {
            arguments.append(QString::fromStdString(argument));
        }
    }
    QProcess process;
    process.setProcessEnvironment(environment());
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
    std::string output;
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
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        return std::nullopt;
    }
    return output;
}

} // namespace

std::optional<std::string> run_git(const GitRun& wanted, const std::stop_token& stop) {
    // Git compares files through filters, which are programs. The repository must not choose them.
    const auto filters =
        run({.folder = wanted.folder,
             .arguments = {"config", "-z", "--show-scope", "--get-regexp", "^filter\\."}},
            {}, stop);
    return run(wanted, filter_overrides(filters.value_or("")), stop);
}

} // namespace ord
