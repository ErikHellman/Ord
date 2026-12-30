// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "file_chooser.h"

#include <gtest/gtest.h>

#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDeadlineTimer>
#include <QGuiApplication>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

#include <optional>

using namespace Qt::StringLiterals;

// Behaves like the portal of the desktop, without a dialog.
class Portal : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.portal.FileChooser")

public:
    uint code = 0;
    QStringList uris;
    bool fails = false;
    bool old = false; // ignores the token of the caller
    QString method;
    QVariantMap options;

    Q_SLOT QDBusObjectPath OpenFile(const QString& /*window*/, const QString& /*title*/,
                                    const QVariantMap& given) {
        return answer(u"open"_s, given);
    }
    Q_SLOT QDBusObjectPath SaveFile(const QString& /*window*/, const QString& /*title*/,
                                    const QVariantMap& given) {
        return answer(u"save"_s, given);
    }

private:
    QDBusObjectPath answer(const QString& name, const QVariantMap& given) {
        method = name;
        options = given;
        if (fails) {
            sendErrorReply(QDBusError::Failed, u"no backend"_s);
            return {};
        }
        const QString sender = message().service().sliced(1).replace(u'.', u'_');
        const QString token = old ? u"own"_s : given.value(u"handle_token"_s).toString();
        const QString path = u"/org/freedesktop/portal/desktop/request/%1/%2"_s.arg(sender, token);
        QTimer::singleShot(50, this, [this, path, bus = connection()] {
            QDBusMessage signal = QDBusMessage::createSignal(
                path, u"org.freedesktop.portal.Request"_s, u"Response"_s);
            signal << code << QVariantMap{{u"uris"_s, uris}};
            std::ignore = bus.send(signal);
        });
        return QDBusObjectPath(path);
    }
};

namespace {

using Answer = ord::FileChooser::Answer;

class FileDialog : public testing::Test {
protected:
    void SetUp() override {
        ASSERT_TRUE(bus.registerObject(u"/org/freedesktop/portal/desktop"_s, &portal,
                                       QDBusConnection::ExportAllSlots));
        ASSERT_TRUE(bus.registerService(u"org.freedesktop.portal.Desktop"_s));
    }
    void TearDown() override {
        bus.unregisterService(u"org.freedesktop.portal.Desktop"_s);
        bus.unregisterObject(u"/org/freedesktop/portal/desktop"_s);
    }
    ord::FileChooser::Then then() {
        return [this](Answer given, const QStringList& chosen) {
            answer = given;
            paths = chosen;
        };
    }
    std::optional<Answer> wait() {
        const QDeadlineTimer limit(5000);
        while (!answer && !limit.hasExpired()) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        }
        return answer;
    }

    // Another connection, as from another program.
    QDBusConnection bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"portal"_s);
    Portal portal;
    ord::PortalFileChooser chooser;
    std::optional<Answer> answer;
    QStringList paths;
};

TEST_F(FileDialog, OpensFiles) {
    portal.uris = {u"file:///tmp/a%20b.txt"_s, u"file:///tmp/%C3%A5.md"_s};
    chooser.open(nullptr, u"/home/ö"_s, then());
    EXPECT_EQ(wait(), Answer::Chosen);
    EXPECT_EQ(paths, (QStringList{u"/tmp/a b.txt"_s, u"/tmp/å.md"_s}));
    EXPECT_EQ(portal.method, u"open"_s);
    EXPECT_TRUE(portal.options.value(u"multiple"_s).toBool());
    EXPECT_EQ(portal.options.value(u"current_folder"_s).toByteArray(),
              QByteArray("/home/\xC3\xB6\0", 9));
}

TEST_F(FileDialog, OffersANameToSave) {
    portal.uris = {u"file:///tmp/new.txt"_s};
    chooser.save(nullptr, u"/tmp"_s, u"Untitled.txt"_s, then());
    EXPECT_EQ(wait(), Answer::Chosen);
    EXPECT_EQ(paths, QStringList{u"/tmp/new.txt"_s});
    EXPECT_EQ(portal.options.value(u"current_name"_s).toString(), u"Untitled.txt"_s);
}

TEST_F(FileDialog, SaysThatTheUserCancelled) {
    portal.code = 1;
    chooser.open(nullptr, {}, then());
    EXPECT_EQ(wait(), Answer::Cancelled);
}

TEST_F(FileDialog, WorksWithAnOldPortal) {
    portal.old = true;
    portal.uris = {u"file:///tmp/a"_s};
    chooser.open(nullptr, {}, then());
    EXPECT_EQ(wait(), Answer::Chosen);
}

TEST_F(FileDialog, SaysThatThereIsNoDialog) {
    portal.fails = true;
    chooser.open(nullptr, {}, then());
    EXPECT_EQ(wait(), Answer::NoDialog);
    answer.reset();
    portal.fails = false;
    portal.code = 2;
    chooser.open(nullptr, {}, then());
    EXPECT_EQ(wait(), Answer::NoDialog);
    answer.reset();
    bus.unregisterService(u"org.freedesktop.portal.Desktop"_s);
    chooser.open(nullptr, {}, then());
    EXPECT_EQ(wait(), Answer::NoDialog);
}

} // namespace

int main(int argc, char** argv) {
    testing::InitGoogleTest(&argc, argv);
    const QGuiApplication application(argc, argv);
    return RUN_ALL_TESTS();
}

#include "portal_test.moc"
