// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QByteArray>
#include <QObject>
#include <QThread>
#include <QUrl>

#include <functional>

class QNetworkAccessManager;

namespace ord {

// Sends to Vaka, on a thread of its own, because the first request loads the code for encryption.
// Only builds with a key have this class (ORD_VAKA_KEY).
class VakaSender : public QObject {
    Q_OBJECT

public:
    VakaSender(QUrl endpoint, QByteArray key, QByteArray version);
    ~VakaSender() override; // What is on its way ends.

    // Calls `then` on this thread, with 0 if there was no answer.
    void send(const QByteArray& body, std::function<void(int status)> then);

private:
    QUrl endpoint_;
    QByteArray key_;
    QByteArray version_;
    QThread thread_;
    QObject* there_; // lives on the thread, with the network as its child
    QNetworkAccessManager* network_ = nullptr;
};

} // namespace ord
