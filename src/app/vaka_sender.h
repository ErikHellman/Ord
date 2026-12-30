// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QByteArray>
#include <QProcess>
#include <QUrl>

#include <filesystem>
#include <functional>

namespace ord {

// Sends to Vaka through the program ord-send, because encryption takes some megabytes that a
// program does not get back. Only builds with a key have this class (ORD_VAKA_KEY).
class VakaSender : public QObject {
    Q_OBJECT

public:
    static void setProgram(const std::filesystem::path& program); // ord-send

    VakaSender(QUrl endpoint, QByteArray key, QByteArray version);
    ~VakaSender() override; // What is on its way stops.

    // Calls `then` with the status of the answer, or with 0 if there was none. One at a time.
    void send(const QByteArray& body, std::function<void(int status)> then);

private:
    void ended();

    QUrl endpoint_;
    QByteArray key_;
    QByteArray version_;
    std::function<void(int)> then_; // only while something is on its way
    QProcess process_;
};

} // namespace ord
