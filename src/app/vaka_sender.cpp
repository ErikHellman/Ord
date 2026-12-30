// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "vaka_sender.h"

#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QNetworkReply>

#include <utility>

namespace ord {

using namespace Qt::StringLiterals;

namespace {

constexpr int timeout_ms = 20'000;

// Without encryption only to this computer, for tests
bool is_allowed(const QUrl& url) {
    return url.scheme() == "https"_L1 ||
           (url.scheme() == "http"_L1 && QHostAddress(url.host()).isLoopback());
}

} // namespace

VakaSender::VakaSender(QUrl endpoint, QByteArray key, QByteArray version)
    : endpoint_(std::move(endpoint)), key_(std::move(key)), version_(std::move(version)),
      there_(new QObject) {
    thread_.setObjectName("vaka"_L1);
    there_->moveToThread(&thread_);
    connect(&thread_, &QThread::finished, there_, &QObject::deleteLater);
    thread_.start(QThread::LowPriority);
}

VakaSender::~VakaSender() {
    thread_.quit();
    thread_.wait();
}

void VakaSender::send(const QByteArray& body, std::function<void(int)> then) {
    if (!is_allowed(endpoint_)) {
        then(0);
        return;
    }
    QMetaObject::invokeMethod(there_, [this, body, then = std::move(then)] {
        if (network_ == nullptr) {
            network_ = new QNetworkAccessManager(there_);
            network_->setTransferTimeout(timeout_ms);
        }
        QUrl url = endpoint_;
        url.setPath("/ingest/v1/batch"_L1);
        QNetworkRequest request(url);
        request.setHeader(QNetworkRequest::ContentTypeHeader, u"application/json"_s);
        // As little as possible about the user
        request.setHeader(QNetworkRequest::UserAgentHeader, "Ord/" + version_);
        request.setRawHeader("Accept-Language", "en");
        request.setRawHeader("X-Vaka-Key", key_);
        request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
        request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                             QNetworkRequest::ManualRedirectPolicy);
        QNetworkReply* const reply = network_->post(request, body);
        connect(reply, &QNetworkReply::finished, there_, [this, reply, then] {
            reply->deleteLater();
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            QMetaObject::invokeMethod(this, [then, status] { then(status); });
        });
    });
}

} // namespace ord
