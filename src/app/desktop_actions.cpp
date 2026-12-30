// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "desktop_actions.h"

#include <QClipboard>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDesktopServices>
#include <QGuiApplication>

namespace ord {

using namespace Qt::StringLiterals;

void show_in_file_manager(const std::filesystem::path& path) {
    const QString file = QString::fromStdString(path.string());
    QDBusMessage call = QDBusMessage::createMethodCall(
        u"org.freedesktop.FileManager1"_s, u"/org/freedesktop/FileManager1"_s,
        u"org.freedesktop.FileManager1"_s, u"ShowItems"_s);
    call << QStringList{QUrl::fromLocalFile(file).toString(QUrl::FullyEncoded)}
         << QString::fromLocal8Bit(qgetenv("XDG_ACTIVATION_TOKEN"));
    auto* watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call),
                                                QCoreApplication::instance());
    const QString folder = QString::fromStdString(path.parent_path().string());
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, watcher, [watcher, folder] {
        watcher->deleteLater();
        if (QDBusPendingReply<>(*watcher).isError()) { // a desktop without this service
            QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
        }
    });
}

void open_elsewhere(const QUrl& url) {
    QDesktopServices::openUrl(url);
}

void copy_text(const QString& text) {
    QGuiApplication::clipboard()->setText(text);
}

} // namespace ord
