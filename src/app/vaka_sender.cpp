// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "vaka_sender.h"

#include <QFileInfo>

#include <utility>

namespace ord {

namespace {

QString& send_program() {
    static QString program;
    return program;
}

} // namespace

void VakaSender::setProgram(const std::filesystem::path& program) {
    send_program() = QString::fromStdString(program.string());
}

VakaSender::VakaSender(QUrl endpoint, QByteArray key, QByteArray version)
    : endpoint_(std::move(endpoint)), key_(std::move(key)), version_(std::move(version)) {
    process_.setProcessChannelMode(QProcess::SeparateChannels);
    process_.setStandardErrorFile(QProcess::nullDevice());
    connect(&process_, &QProcess::finished, this, &VakaSender::ended);
    connect(&process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) { // It has no end.
            ended();
        }
    });
}

VakaSender::~VakaSender() {
    process_.disconnect(this);
    if (process_.state() != QProcess::NotRunning) {
        process_.kill();
        process_.waitForFinished(1000);
    }
}

void VakaSender::send(const QByteArray& body, std::function<void(int)> then) {
    if (then_ || !QFileInfo(send_program()).isExecutable()) {
        then(0);
        return;
    }
    then_ = std::move(then);
    process_.start(send_program(), QStringList());
    // Not as arguments, which other programs can read
    process_.write(endpoint_.toEncoded() + '\n' + key_ + '\n' + version_ + '\n' + body);
    process_.closeWriteChannel();
}

void VakaSender::ended() {
    if (const auto then = std::exchange(then_, {})) {
        then(process_.isOpen() ? process_.readAllStandardOutput().trimmed().toInt() : 0);
    }
}

} // namespace ord
