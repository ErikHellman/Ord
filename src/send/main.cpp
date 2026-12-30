// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
//
// Sends one batch to Vaka. The input has the server, the key and the version of Ord in one line
// each, and then the batch. The output is the status of the answer, or 0 without one.
#include <QCoreApplication>
#include <QFile>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QNetworkReply>

#include <cstdio>

using namespace Qt::StringLiterals;

namespace {

constexpr int timeout_ms = 20'000;

// Without encryption only to this computer, for tests
bool is_allowed(const QUrl& url) {
    return url.scheme() == "https"_L1 ||
           (url.scheme() == "http"_L1 && QHostAddress(url.host()).isLoopback());
}

QNetworkRequest request_for(QUrl url, const QByteArray& key, const QByteArray& version) {
    url.setPath("/ingest/v1/batch"_L1);
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, u"application/json"_s);
    // As little as possible about the user
    request.setHeader(QNetworkRequest::UserAgentHeader, "Ord/" + version);
    request.setRawHeader("Accept-Language", "en");
    request.setRawHeader("X-Vaka-Key", key);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::ManualRedirectPolicy);
    return request;
}

} // namespace

int main(int argc, char** argv) {
    const QCoreApplication application(argc, argv);
    QFile in;
    if (!in.open(stdin, QIODevice::ReadOnly)) {
        return 1;
    }
    const QUrl url(QString::fromUtf8(in.readLine().trimmed()));
    const QByteArray key = in.readLine().trimmed();
    const QByteArray version = in.readLine().trimmed();
    int status = 0;
    if (is_allowed(url)) {
        QNetworkAccessManager network;
        network.setTransferTimeout(timeout_ms);
        const QNetworkReply* const reply =
            network.post(request_for(url, key, version), in.readAll());
        QObject::connect(reply, &QNetworkReply::finished, &application, &QCoreApplication::quit,
                         Qt::QueuedConnection);
        QCoreApplication::exec();
        status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    }
    QFile out;
    const bool said =
        out.open(stdout, QIODevice::WriteOnly) && out.write(QByteArray::number(status) + '\n') > 0;
    return said ? 0 : 1;
}
