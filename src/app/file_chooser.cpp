// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "file_chooser.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFile>
#include <QGuiApplication>
#include <QRandomGenerator>
#include <QUrl>
#include <QVariantMap>
#include <QWindow>
#include <private/qdesktopunixservices_p.h>
#include <private/qguiapplication_p.h>
#include <qpa/qplatformintegration.h>

namespace ord {
namespace {

using namespace Qt::StringLiterals;

constexpr auto service = "org.freedesktop.portal.Desktop"_L1;

// One call of the portal. The answer comes as a signal of an object that the portal makes for
// this call. Deletes itself after the answer.
class Request : public QObject {
    Q_OBJECT

public:
    explicit Request(FileChooser::Then then) : then_(std::move(then)) {}

    void start(QWindow* parent, const QString& method, const QString& title, QVariantMap options) {
        QDBusConnection bus = QDBusConnection::sessionBus();
        // The name of the object is known before the call, so the answer cannot come too early.
        const QString token = u"ord%1"_s.arg(QRandomGenerator::global()->generate());
        const QString sender = bus.baseService().sliced(1).replace(u'.', u'_');
        listen("/org/freedesktop/portal/desktop/request/"_L1 + sender + u'/' + token);
        options.insert(u"handle_token"_s, token);

        QString window;
        auto* services = dynamic_cast<QDesktopUnixServices*>(
            QGuiApplicationPrivate::platformIntegration()->services());
        if (services != nullptr && parent != nullptr) {
            window = services->portalWindowIdentifier(parent);
        }
        QDBusMessage call =
            QDBusMessage::createMethodCall(service, u"/org/freedesktop/portal/desktop"_s,
                                           u"org.freedesktop.portal.FileChooser"_s, method);
        call << window << title << options;
        auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(call), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
            const QDBusPendingReply<QDBusObjectPath> reply = *watcher;
            if (reply.isError()) {
                finish(FileChooser::Answer::NoDialog, {});
            } else if (reply.value().path() != path_) { // an old portal
                listen(reply.value().path());
            }
        });
    }

private:
    Q_SLOT void answered(uint code, const QVariantMap& results) {
        QStringList paths;
        for (const QString& uri : results.value(u"uris"_s).toStringList()) {
            paths.append(QUrl(uri).toLocalFile());
        }
        if (code == 0 && !paths.isEmpty()) {
            finish(FileChooser::Answer::Chosen, paths);
        } else { // 1: the user cancelled. 2: the portal could not show a dialog
            finish(code == 2 ? FileChooser::Answer::NoDialog : FileChooser::Answer::Cancelled, {});
        }
    }

    void listen(const QString& path) {
        path_ = path;
        QDBusConnection::sessionBus().connect(service, path, u"org.freedesktop.portal.Request"_s,
                                              u"Response"_s, this,
                                              SLOT(answered(uint, QVariantMap)));
    }

    void finish(FileChooser::Answer answer, const QStringList& paths) {
        if (then_) {
            std::exchange(then_, nullptr)(answer, paths);
        }
        deleteLater();
    }

    FileChooser::Then then_;
    QString path_;
};

// Paths are bytes with a zero at the end.
QByteArray path_bytes(const QString& path) {
    return QFile::encodeName(path) + '\0';
}

} // namespace

void PortalFileChooser::open(QWindow* parent, const QString& folder, Then then) {
    QVariantMap options{{u"multiple"_s, true}};
    if (!folder.isEmpty()) {
        options.insert(u"current_folder"_s, path_bytes(folder));
    }
    (new Request(std::move(then)))
        ->start(parent, u"OpenFile"_s, QObject::tr("Open"), std::move(options));
}

void PortalFileChooser::openFolder(QWindow* parent, const QString& folder, Then then) {
    QVariantMap options{{u"directory"_s, true}};
    if (!folder.isEmpty()) {
        options.insert(u"current_folder"_s, path_bytes(folder));
    }
    (new Request(std::move(then)))
        ->start(parent, u"OpenFile"_s, QObject::tr("Open Folder"), std::move(options));
}

void PortalFileChooser::save(QWindow* parent, const QString& folder, const QString& name,
                             Then then) {
    QVariantMap options{{u"current_name"_s, name}};
    if (!folder.isEmpty()) {
        options.insert(u"current_folder"_s, path_bytes(folder));
    }
    (new Request(std::move(then)))
        ->start(parent, u"SaveFile"_s, QObject::tr("Save As"), std::move(options));
}

} // namespace ord

#include "file_chooser.moc"
