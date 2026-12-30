// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "worker.h"

#include <QByteArray>
#include <QImage>
#include <QObject>
#include <QPointer>
#include <QSizeF>
#include <QUrl>

#include <filesystem>
#include <map>
#include <memory>
#include <set>

class QNetworkAccessManager;

namespace ord {

// The pictures on a page. Those in the folder of the file load at once. Others, from a server or
// another folder, wait until the user accepts them, because a server sees who reads the page.
class PagePictures : public QObject {
    Q_OBJECT

public:
    enum class State : std::uint8_t { Loading, Ready, Blocked, Broken };
    struct Entry {
        State state = State::Loading;
        QImage image;
        QSizeF size;
    };

    explicit PagePictures(QObject* parent = nullptr);
    ~PagePictures() override;

    // Relative names begin there.
    void setFolder(const std::filesystem::path& folder);
    // Pictures in the document itself, by their name
    void setEmbedded(std::map<QString, QByteArray> embedded);
    void allow(bool all);
    bool allowed() const { return allowed_; }
    // Starts to load it, if it is new.
    const Entry& get(const QString& source);

    // What a source means: a file or a server. Empty if it is nothing to load.
    static QUrl resolve(const QString& source, const std::filesystem::path& folder);

Q_SIGNALS:
    void changed(const QString& source);
    void blocked();

private:
    void load(const QString& source, Entry& entry);
    void read(const QString& source, const std::filesystem::path& file, bool anywhere);
    void read(const QString& source, const QByteArray& bytes);
    void download(const QString& source, const QUrl& url);
    void put(const QString& source, const QImage& image, State state);

    std::filesystem::path folder_;
    std::map<QString, QByteArray> embedded_;
    bool allowed_ = false;
    std::map<QString, Entry> entries_;
    QNetworkAccessManager* network_ = nullptr;
    Worker worker_;
};

} // namespace ord
