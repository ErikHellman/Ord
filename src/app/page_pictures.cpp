// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "page_pictures.h"

#include "core/file_kind.h"
#include "core/remote_path.h"
#include "drawing_preview.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QFile>
#include <QImageReader>
#include <QNetworkAccessManager>
#include <QNetworkReply>

#include <algorithm>
#include <utility>

namespace ord {

using namespace Qt::StringLiterals;

namespace {

constexpr qint64 largest_file = 50'000'000;
constexpr qint64 largest_download = 20'000'000;
constexpr int longest_side = 4096;
constexpr int timeout_ms = 20'000;
constexpr int most_pixels = 200'000'000;

struct Decoded {
    QImage image;
    QSizeF size;
};

// For any thread
Decoded decode(const QByteArray& bytes) {
    const std::string_view first(
        bytes.constData(),
        std::min<std::size_t>(static_cast<std::size_t>(bytes.size()), file_kind_bytes));
    const std::string_view format = picture_format(first);
    if (format.empty()) {
        if (!first.contains("<svg")) {
            return {};
        }
        const Drawing::Result drawing = Drawing::draw(bytes);
        return {.image = drawing.image, .size = drawing.size};
    }
    QBuffer buffer;
    buffer.setData(bytes);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer, QByteArray(format.data(), static_cast<qsizetype>(format.size())));
    reader.setAutoTransform(true);
    const QSize size = reader.size();
    if (size.isValid()) {
        if (qint64{size.width()} * size.height() > most_pixels) {
            return {};
        }
        if (std::max(size.width(), size.height()) > longest_side) {
            reader.setScaledSize(size.scaled(longest_side, longest_side, Qt::KeepAspectRatio));
        }
    }
    const QImage image = reader.read();
    const bool turned = reader.transformation().testFlag(QImageIOHandler::TransformationRotate90);
    return {.image = image,
            .size = !size.isValid() ? image.size()
                    : turned        ? size.transposed()
                                    : size};
}

} // namespace

PagePictures::PagePictures(QObject* parent) : QObject(parent) {}
PagePictures::~PagePictures() = default;

void PagePictures::setFolder(const std::filesystem::path& folder) {
    if (folder != folder_) {
        folder_ = folder;
        entries_.clear();
    }
}

void PagePictures::setEmbedded(std::map<QString, QByteArray> embedded) {
    if (embedded != embedded_) {
        embedded_ = std::move(embedded);
        entries_.clear();
    }
}

void PagePictures::allow(bool all) {
    if (all == allowed_) {
        return;
    }
    allowed_ = all;
    if (all) {
        std::erase_if(entries_,
                      [](const auto& entry) { return entry.second.state == State::Blocked; });
        Q_EMIT changed({});
    }
}

QUrl PagePictures::resolve(const QString& source, const std::filesystem::path& folder) {
    QUrl url(source);
    const QString scheme = url.scheme().toLower();
    if (scheme == "http"_L1 || scheme == "https"_L1 || scheme == "file"_L1) {
        return url;
    }
    if (source.startsWith("//"_L1)) { // as the page that it is from
        return {u"https:"_s + source};
    }
    // A letter with a colon is no scheme here.
    if (!scheme.isEmpty() || source.isEmpty() || source.startsWith(u'#') || folder.empty() ||
        is_remote(folder)) {
        return {};
    }
    QString path = source;
    for (const QChar end : {u'#', u'?'}) {
        path = path.section(end, 0, 0);
    }
    const std::filesystem::path name = QByteArray::fromPercentEncoding(path.toUtf8()).toStdString();
    return QUrl::fromLocalFile(QString::fromStdString((folder / name).lexically_normal().string()));
}

const PagePictures::Entry& PagePictures::get(const QString& source) {
    const auto [found, added] = entries_.try_emplace(source);
    if (added) {
        load(source, found->second);
    }
    return found->second;
}

void PagePictures::load(const QString& source, Entry& entry) {
    if (source.startsWith("data:"_L1, Qt::CaseInsensitive)) {
        const qsizetype comma = source.indexOf(u',');
        const QStringView head = QStringView(source).left(comma);
        const QByteArray body =
            QByteArray::fromPercentEncoding(QStringView(source).mid(comma + 1).toUtf8());
        read(source, head.endsWith(";base64"_L1, Qt::CaseInsensitive) ? QByteArray::fromBase64(body)
                                                                      : body);
        return;
    }
    if (source.startsWith("cid:"_L1, Qt::CaseInsensitive)) {
        const auto found = embedded_.find(source.mid(4));
        if (found != embedded_.end()) {
            read(source, found->second);
        } else {
            entry.state = State::Broken;
        }
        return;
    }
    const QUrl url = resolve(source, folder_);
    if (url.isEmpty()) {
        entry.state = State::Broken;
    } else if (url.isLocalFile()) {
        read(source, url.toLocalFile().toStdString(), allowed_);
    } else if (allowed_ && url.scheme() != "file"_L1) {
        download(source, url);
    } else {
        entry.state = State::Blocked;
        // Later, because the notice changes the size of the view, which asks for this right now.
        QMetaObject::invokeMethod(this, &PagePictures::blocked, Qt::QueuedConnection);
    }
}

void PagePictures::put(const QString& source, const QImage& image, State state) {
    const auto found = entries_.find(source);
    if (found == entries_.end() || found->second.state != State::Loading) {
        return;
    }
    found->second.state = state;
    found->second.image = image;
    if (state == State::Blocked) {
        Q_EMIT blocked();
    }
    Q_EMIT changed(source);
}

void PagePictures::read(const QString& source, const std::filesystem::path& file, bool anywhere) {
    worker_.run([self = QPointer(this), source, file, anywhere, folder = folder_] {
        namespace fs = std::filesystem;
        // Links to other folders count, too.
        std::error_code error;
        const fs::path real = fs::canonical(file, error);
        const fs::path root = fs::canonical(folder, error);
        const bool inside = !root.empty() && std::ranges::mismatch(root, real).in1 == root.end();
        State state = State::Broken;
        Decoded decoded;
        if (!inside && !anywhere) {
            // Not even whether there is such a file
            state = State::Blocked;
        } else if (fs::is_regular_file(real, error)) {
            QFile in(QString::fromStdString(real.string()));
            if (in.size() <= largest_file && in.open(QIODevice::ReadOnly)) {
                decoded = decode(in.readAll());
                state = decoded.image.isNull() ? State::Broken : State::Ready;
            }
        }
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, source, decoded, state] {
            if (self != nullptr) {
                self->entries_[source].size = decoded.size;
                self->put(source, decoded.image, state);
            }
        });
    });
}

void PagePictures::read(const QString& source, const QByteArray& bytes) {
    worker_.run([self = QPointer(this), source, bytes] {
        const Decoded decoded = decode(bytes);
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, source, decoded] {
            if (self != nullptr) {
                self->entries_[source].size = decoded.size;
                self->put(source, decoded.image,
                          decoded.image.isNull() ? State::Broken : State::Ready);
            }
        });
    });
}

void PagePictures::download(const QString& source, const QUrl& url) {
    if (network_ == nullptr) {
        network_ = new QNetworkAccessManager(this);
        network_->setTransferTimeout(timeout_ms);
    }
    QNetworkRequest request(url);
    // As little as possible about the user
    request.setHeader(QNetworkRequest::UserAgentHeader, u"Mozilla/5.0"_s);
    request.setRawHeader("Accept-Language", "en");
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    QNetworkReply* reply = network_->get(request);
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 now, qint64 all) {
        if (std::max(now, all) > largest_download) {
            reply->abort();
        }
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, source] {
        reply->deleteLater();
        if (reply->error() == QNetworkReply::NoError) {
            read(source, reply->readAll());
        } else {
            put(source, {}, State::Broken);
        }
    });
}

} // namespace ord
