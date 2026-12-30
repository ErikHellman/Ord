// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
//
// Runs the whole Ord, and looks at all that it sends and writes for Vaka.
#include "vaka_server.h"

#include "core/usage.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>

#include <gtest/gtest.h>

#include <csignal>
#include <sys/resource.h>

using namespace Qt::StringLiterals;

namespace {

class VakaProgram : public testing::Test {
protected:
    void SetUp() override {
        ASSERT_TRUE(files.isValid());
        QDir(files.path()).mkpath(u"home/.config/ord"_s);
        write(u"home/.config/ord/ord.conf"_s, "[General]\nprivacy-notice-read=true\n");
        // No real ssh runs.
        write(u"bin/ssh"_s, "#!/bin/sh\nexit 255\n");
        QFile::setPermissions(path(u"bin/ssh"_s), QFile::ReadOwner | QFile::ExeOwner);
    }
    QString path(const QString& name) const { return files.filePath(name); }
    void write(const QString& name, const QByteArray& content) const {
        QDir().mkpath(QFileInfo(path(name)).path());
        QFile file(path(name));
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        file.write(content);
    }
    QProcessEnvironment environment() const {
        QProcessEnvironment all = QProcessEnvironment::systemEnvironment();
        for (const char* const name :
             {"DISPLAY", "WAYLAND_DISPLAY", "ORD_BENCH", "SSH_AUTH_SOCK"}) {
            all.remove(QString::fromLatin1(name));
        }
        all.insert(u"HOME"_s, path(u"home"_s));
        all.insert(u"XDG_CONFIG_HOME"_s, path(u"home/.config"_s));
        all.insert(u"XDG_STATE_HOME"_s, path(u"home/state"_s));
        all.insert(u"XDG_CACHE_HOME"_s, path(u"home/cache"_s));
        all.insert(u"XDG_RUNTIME_DIR"_s, files.path());
        all.insert(u"XDG_CURRENT_DESKTOP"_s, u"geheimdesktop"_s);
        all.insert(u"DBUS_SESSION_BUS_ADDRESS"_s, u"unix:path=/nowhere"_s);
        all.insert(u"PULSE_SERVER"_s, u"unix:/nowhere"_s);
        all.insert(u"PIPEWIRE_REMOTE"_s, u"nowhere"_s);
        all.insert(u"PATH"_s, path(u"bin"_s) + u':' + all.value(u"PATH"_s));
        all.insert(u"QT_QPA_PLATFORM"_s, u"offscreen"_s);
        all.insert(u"QT_QUICK_BACKEND"_s, u"software"_s);
        all.insert(u"QT_FORCE_STDERR_LOGGING"_s, u"1"_s);
        all.insert(u"ORD_VAKA_TEST"_s, server.url().toString());
        return all;
    }
    // Runs these steps, and gives how the program ended.
    int run(const QByteArray& steps, const QStringList& arguments) {
        write(u"steps.txt"_s, steps);
        QProcess ord;
        QProcessEnvironment all = environment();
        all.insert(u"ORD_SCRIPT"_s, path(u"steps.txt"_s));
        // The sanitizers have handlers of their own, which would hide the signal.
        for (const QString& name : {u"ASAN_OPTIONS"_s, u"TSAN_OPTIONS"_s}) {
            all.insert(name, all.value(name) + u" handle_segv=0"_s);
        }
        ord.setProcessEnvironment(all);
        ord.setWorkingDirectory(files.path());
        ord.setProcessChannelMode(QProcess::MergedChannels);
        ord.setChildProcessModifier([] { // no file of the memory for a crash on purpose
            const rlimit none{.rlim_cur = 0, .rlim_max = 0};
            ::setrlimit(RLIMIT_CORE, &none);
        });
        QEventLoop loop;
        QObject::connect(&ord, &QProcess::finished, &loop, &QEventLoop::quit);
        QTimer::singleShot(40'000, &loop, &QEventLoop::quit);
        ord.start(QStringLiteral(ORD_PROGRAM), arguments);
        loop.exec();
        if (ord.state() != QProcess::NotRunning) {
            ord.kill();
            ord.waitForFinished();
            ADD_FAILURE() << "Ord did not end";
        }
        output = ord.readAll();
        EXPECT_FALSE(output.contains("qrc:/")) << output.constData();
        return ord.exitStatus() == QProcess::CrashExit ? -ord.exitCode() : ord.exitCode();
    }
    QByteArray sent() const {
        QByteArray all;
        for (const QByteArray& request : server.requests) {
            all += request + '\n';
        }
        return all;
    }
    // What is on the disk for Vaka
    QByteArray kept() const {
        QByteArray all;
        const QDir folder(path(u"home/state/ord/vaka"_s));
        for (const QString& name : folder.entryList(QDir::Files)) {
            QFile file(folder.filePath(name));
            if (file.open(QIODevice::ReadOnly)) {
                all += name.toUtf8() + '\n' + file.readAll() + '\n';
            }
        }
        return all;
    }

    QTemporaryDir files{QDir::tempPath() + u"/ord-geheimordner-XXXXXX"_s};
    VakaServer server;
    QByteArray output;
};

} // namespace

// Everything here that is secret has "geheim" in it: folders, names, texts, hosts, and what the
// user types. Nothing of that may leave the program.
TEST_F(VakaProgram, NeverSendsNamesOrTexts) {
    write(u"projekt/geheimtext.md"_s,
          "# Geheimtitel\n\ngeheimwort\n\n```mermaid\ngraph TD\n geheim1 --> geheim2\n```\n");
    write(u"projekt/geheimliste.csv"_s, "geheimspalte,b\ngeheimwert,2\n");
    write(
        u"projekt/geheimbild.svg"_s,
        R"(<svg xmlns="http://www.w3.org/2000/svg" width="9" height="9"><text>geheim</text></svg>)");
    write(u"projekt/geheimtermin.ics"_s,
          "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nBEGIN:VEVENT\r\nSUMMARY:geheimtreffen\r\n"
          "DTSTART:20260101T100000Z\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n");
    write(u"projekt/geheimpost.eml"_s,
          "From: geheim@geheimhost.example\r\nSubject: geheimsache\r\n\r\ngeheimbrief\r\n");
    write(u"projekt/geheimbrief.rtf"_s, R"({\rtf1\ansi geheimbrief})");
    write(u"projekt/geheimsprache.geheim"_s, "geheim\n");
    ASSERT_TRUE(QFile::copy(QStringLiteral(ORD_SAMPLES "/pdf/sample.pdf"),
                            path(u"projekt/geheimakte.pdf"_s)));
    const auto git = [this](const QStringList& arguments) {
        QProcess process;
        QProcessEnvironment all = environment();
        all.insert(u"GIT_CONFIG_GLOBAL"_s, u"/dev/null"_s);
        all.insert(u"GIT_CONFIG_SYSTEM"_s, u"/dev/null"_s);
        process.setProcessEnvironment(all);
        process.setWorkingDirectory(path(u"projekt"_s));
        process.start(u"git"_s, QStringList{u"-c"_s, u"user.name=geheimname"_s, u"-c"_s,
                                            u"user.email=geheim@geheimhost.example"_s} +
                                    arguments);
        return process.waitForFinished() && process.exitCode() == 0;
    };
    ASSERT_TRUE(git({u"init"_s, u"-q"_s, u"-b"_s, u"geheimzweig"_s}));
    ASSERT_TRUE(git({u"add"_s, u"geheimtext.md"_s}));
    ASSERT_TRUE(git({u"commit"_s, u"-q"_s, u"-m"_s, u"geheimnachricht"_s}));

    const auto file = [this](const char* name) {
        return path(u"projekt/"_s + QString::fromLatin1(name));
    };
    const QByteArray steps = R"(wait 800
run preview
wait 400
run preview
wait 100
text geheimeingabe
wait 400
run revert-change
run git-blame
wait 300
run git-blame
run find
wait 100
text geheimsuche
key Escape
run replace
wait 100
key Escape
run palette
wait 100
text geheimbefehl
wait 100
key Escape
run palette
wait 100
text ?geheim@geheimhost.example
wait 100
key Escape
run palette
wait 100
text ?side by side
wait 100
key Escape
run go-to-line
wait 100
key Escape
run pick-language
wait 100
text geheimsprache
key Escape
run shortcuts
wait 100
key Escape
run focus-sidebar
wait 100
key ctrl+f
wait 100
text geheimdatei
key Escape
run focus-sidebar
wait 100
run next-tab
wait 400
run preview
wait 300
run next-tab
wait 400
run preview
wait 300
run next-tab
wait 400
run preview
wait 300
run next-tab
wait 400
run preview
wait 300
run next-tab
wait 400
run next-tab
wait 400
run next-tab
wait 800
run split-editor
wait 200
run open-remote
wait 100
text geheimhost:/geheimpfad/geheimdatei.txt
wait 100
key Return
wait 600
run help
wait 600
window Help
text geheimordner/geheimdatei.txt
wait 200
key Escape
text several cursors
wait 200
key Escape
wait 200
exit
)";
    EXPECT_EQ(
        run(steps, {path(u"projekt"_s), file("geheimtext.md"), file("geheimliste.csv"),
                    file("geheimbild.svg"), file("geheimtermin.ics"), file("geheimpost.eml"),
                    file("geheimbrief.rtf"), file("geheimsprache.geheim"), file("geheimakte.pdf")}),
        0)
        << output.constData();

    const QByteArray all = sent() + kept();
    for (const char* const each :
         {"launch", "folder_open", "file_open", "viewer_open", "markdown_preview",
          "markdown_mermaid", "table_preview", "svg_preview", "calendar_preview", "mail_preview",
          "rtf_preview", "find_open", "palette_open", "git_blame", "git_change_revert",
          "split_open", "help_search", "screen_view", "sidebar_find_open"}) {
        EXPECT_TRUE(all.contains("\"name\":\"" + QByteArray(each) + '"')) << each;
    }
    EXPECT_TRUE(all.contains("\"side by side\""));
    EXPECT_TRUE(all.contains("\"several cursors\""));
    // The secrets, the folders of this computer, and its user
    QByteArrayList secrets{"geheim", "home/", "/tmp", "/usr", qgetenv("USER"), qgetenv("LOGNAME")};
    secrets.append(QSysInfo::machineHostName().toUtf8());
    for (const QByteArray& secret : secrets) {
        const qsizetype at = secret.isEmpty() ? -1 : all.toLower().indexOf(secret.toLower());
        EXPECT_EQ(at, -1) << secret.constData() << ": "
                          << all.mid(std::max<qsizetype>(0, at - 100), 200).constData();
    }
}

TEST_F(VakaProgram, ACrashIsReportedByTheNextLaunch) {
    write(u"geheimtext.txt"_s, "geheimwort\n");
    const QStringList file{path(u"geheimtext.txt"_s)};
    EXPECT_EQ(run("wait 500\ntext geheim\nwait 300\ncrash\nwait 200\nexit\n", file), -SIGSEGV);
    EXPECT_TRUE(kept().contains("crash-"));
    EXPECT_FALSE(sent().contains("SIGSEGV"));
    EXPECT_EQ(run("wait 800\nexit\n", file), 0) << output.constData();
    const QByteArray all = sent();
    EXPECT_EQ(all.count("\"SIGSEGV\""), 1);
    EXPECT_EQ(all.count("\"status\":\"crashed\""), 1);
    EXPECT_TRUE(all.contains("\"package\":\"ord\""));
    EXPECT_TRUE(all.contains("\"display\":\"other\""));
    EXPECT_FALSE((all + kept()).toLower().contains("geheim"));
    EXPECT_FALSE(kept().contains("crash-"));
}

TEST_F(VakaProgram, AFreezeIsReportedWhenItEnds) {
    EXPECT_EQ(run("wait 500\nfreeze 3000\nwait 600\nexit\n", {}), 0) << output.constData();
    EXPECT_EQ(sent().count("\"AppHang\""), 1);
}

TEST_F(VakaProgram, OffIsOff) {
    write(u"home/.config/ord/ord.conf"_s, "[General]\ncrash-reports=false\nusage-counts=false\n");
    EXPECT_EQ(run("wait 500\nrun find\ncrash\nexit\n", {}), -SIGSEGV);
    EXPECT_EQ(run("wait 800\nexit\n", {}), 0) << output.constData();
    EXPECT_TRUE(server.requests.empty());
    EXPECT_FALSE(QFile::exists(path(u"home/state/ord/vaka"_s)));
}

TEST_F(VakaProgram, NothingGoesOutBeforeTheNotice) {
    write(u"home/.config/ord/ord.conf"_s, "");
    // No window shows it for long enough.
    EXPECT_EQ(run("exit\n", {}), 0) << output.constData();
    EXPECT_TRUE(server.requests.empty());
    EXPECT_TRUE(kept().contains("\"launch\""));
}

TEST_F(VakaProgram, EscapeClosesTheNotice) {
    write(u"home/.config/ord/ord.conf"_s, "");
    const auto is_read = [this] {
        QFile file(path(u"home/.config/ord/ord.conf"_s));
        return file.open(QIODevice::ReadOnly) &&
               file.readAll().contains("privacy-notice-read=true");
    };
    // The first one belongs to the bar for finding.
    EXPECT_EQ(run("wait 600\nrun find\nwait 300\nkey Escape\nwait 300\nexit\n", {}), 0);
    EXPECT_FALSE(is_read());
    write(u"some.txt"_s, "text\n");
    write(u"some.bin"_s, QByteArray(64, '\0'));
    write(u"some.md"_s, "# text\n");
    for (const QString& file : {path(u"some.txt"_s), path(u"some.bin"_s), path(u"some.md"_s),
                                QStringLiteral(ORD_SAMPLES "/pdf/sample.pdf")}) {
        write(u"home/.config/ord/ord.conf"_s, "");
        const QByteArray preview = file.endsWith(".md"_L1) ? "run preview\nwait 400\n" : "";
        EXPECT_EQ(run("wait 700\n" + preview + "key Escape\nwait 300\nexit\n", {file}), 0)
            << output.constData();
        EXPECT_TRUE(is_read()) << file.toStdString();
    }
}

int main(int argc, char** argv) {
    testing::InitGoogleTest(&argc, argv);
    const QCoreApplication application(argc, argv);
    return RUN_ALL_TESTS();
}
