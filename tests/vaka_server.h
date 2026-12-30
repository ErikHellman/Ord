// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QByteArray>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>

#include <vector>

// Takes requests on this computer in the place of Vaka.
class VakaServer {
public:
    VakaServer() {
        QObject::connect(&server_, &QTcpServer::newConnection, &server_, [this] {
            while (QTcpSocket* const socket = server_.nextPendingConnection()) {
                QObject::connect(socket, &QTcpSocket::readyRead, socket,
                                 [this, socket, all = QByteArray()] mutable {
                                     all += socket->readAll();
                                     answer(*socket, all);
                                 });
                QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
        server_.listen(QHostAddress::LocalHost);
    }
    QUrl url() const { return {QStringLiteral("http://127.0.0.1:%1").arg(server_.serverPort())}; }

    int status = 200;
    std::vector<QByteArray> requests; // the head and the body

private:
    void answer(QTcpSocket& socket, QByteArray& all) {
        const qsizetype head = all.indexOf("\r\n\r\n");
        const qsizetype at = all.toLower().indexOf("content-length:");
        if (head < 0 || at < 0) {
            return;
        }
        const qsizetype size =
            all.mid(at + 15, all.indexOf("\r\n", at) - at - 15).trimmed().toInt();
        if (all.size() < head + 4 + size) {
            return;
        }
        requests.push_back(std::exchange(all, {}));
        socket.write("HTTP/1.1 " + QByteArray::number(status) +
                     " Answer\r\nContent-Length: 2\r\n\r\n{}");
    }

    QTcpServer server_;
};
