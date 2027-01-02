// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "telemetry.h"

#include "help.h"
#include "settings.h"
#include "vaka_sender.h"
#include "vaka_server.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QFile>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTimer>

#include <gtest/gtest.h>

#include <chrono>
#include <csignal>
#include <fstream>
#include <map>
#include <thread>

using namespace ord;
using namespace Qt::StringLiterals;
using namespace std::chrono_literals;

namespace {

namespace fs = std::filesystem;

void wait(std::chrono::milliseconds time) {
    QEventLoop loop;
    QTimer::singleShot(time, &loop, &QEventLoop::quit);
    loop.exec();
}

bool wait_until(const std::function<bool()>& done) {
    for (int i = 0; i < 500 && !done(); ++i) {
        wait(10ms);
    }
    return done();
}

class TelemetryTest : public testing::Test {
protected:
    Telemetry::Setup setup() {
        return {.folder = folder,
                .release = "0.6.0",
                .environment = "debug",
                .package = "arch",
                .sender =
                    [this] {
                        return [this](const std::string& body, std::function<void(int)> then) {
                            sent.push_back(body);
                            if (silent) {
                                return;
                            }
                            QMetaObject::invokeMethod(
                                qApp, [then = std::move(then), status = status] { then(status); },
                                Qt::QueuedConnection);
                        };
                    },
                .first = 10ms,
                .read = 60ms,
                .pause = 40ms};
    }
    int count(std::string_view what) const {
        int found = 0;
        for (const std::string& body : sent) {
            for (std::size_t at = 0; (at = body.find(what, at)) != std::string::npos; ++at) {
                ++found;
            }
        }
        return found;
    }
    void write(const std::string& name, const std::string& text) const {
        fs::create_directories(folder);
        std::ofstream(folder / name) << text;
    }
    std::string read(const std::string& name) const {
        std::ifstream in(folder / name);
        return {std::istreambuf_iterator(in), {}};
    }
    // Another thread deletes the files.
    bool wait_until_gone(const std::string& name) const {
        return wait_until([&] { return !fs::exists(folder / name); });
    }
    // The process has ended.
    static std::string crash(const std::string& session) {
        return "ord-crash 1\nsignal 11\ntime 100\nstarted 40\nprocess 7\nsession " + session +
               "\nrelease 0.5.0\nimage 1000 500 abcd ord\nframe 1010\n";
    }

    QTemporaryDir files;
    fs::path folder = fs::path(files.path().toStdString()) / "vaka";
    Settings settings{files.filePath(u"ord.conf"_s)};
    std::vector<std::string> sent;
    int status = 200;
    bool silent = false;
    const std::string session = "0123abcd-0000-4000-8000-00000000000a";
};

} // namespace

TEST_F(TelemetryTest, SendsNothingBeforeTheNotice) {
    Telemetry::Setup slow = setup();
    slow.read = 500ms; // A busy computer can make a wait of 30 ms much longer.
    Telemetry telemetry(settings, slow);
    EXPECT_TRUE(telemetry.noticeWanted());
    telemetry.begin();
    count_use("folder_open");
    wait(200ms);
    EXPECT_TRUE(sent.empty());
    telemetry.noticeShown();
    wait(30ms); // The user still reads it.
    EXPECT_TRUE(sent.empty());
    ASSERT_TRUE(wait_until([&] { return !sent.empty(); }));
    EXPECT_EQ(count("\"folder_open\""), 1);
    EXPECT_EQ(count("\"launch\""), 1);
    EXPECT_EQ(count("\"package\":\"arch\""), 1);
    EXPECT_TRUE(telemetry.noticeWanted()); // until the user closes it
    telemetry.noticeRead();
    EXPECT_FALSE(telemetry.noticeWanted());
    EXPECT_FALSE(Telemetry(settings, setup()).noticeWanted());
}

TEST_F(TelemetryTest, TheEndSendsNothingBeforeTheNoticeAndKeepsIt) {
    {
        Telemetry telemetry(settings, setup());
        telemetry.begin();
        wait(50ms);
        telemetry.noticeShown();
        EXPECT_TRUE(telemetry.finish());
    }
    EXPECT_TRUE(sent.empty());
    EXPECT_TRUE(read("queue").contains("\"exited\""));
    // The next launch sends it, with the same number.
    const std::string id = read("id");
    EXPECT_EQ(id.size(), 36U);
    settings.setPrivacyNoticeRead();
    Telemetry telemetry(settings, setup());
    telemetry.begin();
    ASSERT_TRUE(wait_until([&] { return count("\"launch\"") == 2; }));
    EXPECT_EQ(count("\"exited\""), 1);
    EXPECT_GE(count("\"anon_id\":\"" + id + "\""), 4);
    EXPECT_TRUE(wait_until([&] { return !fs::exists(folder / "queue"); }));
}

TEST_F(TelemetryTest, WithoutASenderItLeavesNoTrace) {
    Telemetry telemetry(settings, {});
    EXPECT_FALSE(telemetry.available());
    EXPECT_FALSE(telemetry.noticeWanted());
    telemetry.begin();
    count_use("folder_open");
    telemetry.renew();
    EXPECT_FALSE(CrashGuard::installed());
    EXPECT_TRUE(telemetry.finish());
    EXPECT_FALSE(fs::exists(folder));
}

TEST_F(TelemetryTest, SwitchesThatWereOffBeforeLeaveNoTrace) {
    settings.setCrashReports(false);
    settings.setUsageCounts(false);
    settings.setPrivacyNoticeRead();
    Telemetry telemetry(settings, setup());
    telemetry.begin();
    count_use("folder_open");
    wait(100ms);
    EXPECT_FALSE(CrashGuard::installed());
    telemetry.finish();
    EXPECT_TRUE(sent.empty());
    EXPECT_TRUE(!fs::exists(folder) || fs::is_empty(folder));
}

TEST_F(TelemetryTest, OffDeletesWhatWaitsOfThatKindOnly) {
    write("crash-" + session, crash(session));
    Telemetry telemetry(settings, setup());
    telemetry.begin();
    count_use("folder_open");
    EXPECT_TRUE(CrashGuard::installed());
    ASSERT_TRUE(wait_until([&] { return read("queue").contains("SIGSEGV"); }));
    EXPECT_TRUE(wait_until_gone("crash-" + session)); // after the queue is safe
    write("crash-another", crash(session));

    settings.setCrashReports(false);
    EXPECT_FALSE(CrashGuard::installed());
    ASSERT_TRUE(wait_until([&] { return !read("queue").contains("SIGSEGV"); }));
    EXPECT_TRUE(wait_until_gone("crash-another"));
    EXPECT_TRUE(read("queue").contains("folder_open"));

    settings.setCrashReports(true);
    EXPECT_TRUE(CrashGuard::installed());
    settings.setUsageCounts(false);
    ASSERT_TRUE(wait_until([&] { return !fs::exists(folder / "queue"); }));
    count_use("folder_open");
    telemetry.noticeRead();
    wait(200ms);
    telemetry.finish();
    EXPECT_TRUE(sent.empty());
}

TEST_F(TelemetryTest, ReportsTheCrashOfTheLastRunAndEndsItsSession) {
    settings.setPrivacyNoticeRead();
    write("crash-" + session, crash(session));
    write("crash-damaged", "ord-crash 1\nsig");
    // This one belongs to a program that runs: our parent.
    const std::string now = std::to_string(std::chrono::duration_cast<std::chrono::seconds>(
                                               std::chrono::system_clock::now().time_since_epoch())
                                               .count());
    write("freeze-other", "ord-crash 1\nfreeze 2000\ntime " + now + "\nstarted 40\nprocess " +
                              std::to_string(::getppid()) + "\nsession " + session +
                              "\nrelease 0.6.0\nimage 1000 500 abcd ord\nframe 1010\n");
    Telemetry telemetry(settings, setup());
    telemetry.begin();
    ASSERT_TRUE(wait_until([&] { return !sent.empty(); }));
    EXPECT_EQ(count("\"SIGSEGV\""), 1);
    EXPECT_EQ(count("\"code_id\":\"abcd\""), 1);
    EXPECT_EQ(count("\"crashed\""), 1);
    EXPECT_EQ(count("\"session_id\":\"" + session + "\""), 2);
    EXPECT_EQ(count("AppHang"), 0);
    EXPECT_TRUE(wait_until_gone("crash-" + session));
    EXPECT_TRUE(wait_until_gone("crash-damaged"));
    EXPECT_TRUE(fs::exists(folder / "freeze-other"));
}

TEST_F(TelemetryTest, ReportsAFreeze) {
    settings.setPrivacyNoticeRead();
    Telemetry::Setup fast = setup();
    fast.freeze = 1s; // A busy computer can stop a test for 200 ms.
    Telemetry telemetry(settings, fast);
    telemetry.begin();
    wait(100ms);
    std::this_thread::sleep_for(100ms);
    wait(50ms);
    EXPECT_EQ(count("AppHang"), 0);
    std::this_thread::sleep_for(1500ms);
    EXPECT_TRUE(wait_until([&] { return count("AppHang") == 1; }));
    EXPECT_EQ(count("\"mechanism\":\"hang\""), 1);
    wait(50ms);
    for (const auto& file : fs::directory_iterator(folder)) {
        EXPECT_FALSE(file.path().filename().string().starts_with("freeze-"));
    }
}

TEST_F(TelemetryTest, DoesWhatTheServerAnswers) {
    settings.setPrivacyNoticeRead();
    Telemetry::Setup slow = setup();
    slow.pause = 250ms; // so that no batch goes unseen on a busy computer
    Telemetry telemetry(settings, slow);
    status = 503;
    telemetry.begin();
    ASSERT_TRUE(wait_until([&] { return sent.size() == 1; }));
    wait(20ms);
    EXPECT_EQ(sent.size(), 1U);
    ASSERT_TRUE(wait_until([&] { return sent.size() == 2; })); // the same again
    EXPECT_EQ(count("\"launch\""), 2);
    EXPECT_TRUE(wait_until([&] { return read("queue").contains("\"launch\""); }));

    status = 413; // half of it, until it fits
    for (int i = 0; i < 6; ++i) {
        count_use("folder_open");
    }
    ASSERT_TRUE(wait_until([&] { return sent.size() == 4; }));
    EXPECT_LT(sent[3].size(), sent[2].size());

    status = 400; // never again
    ASSERT_TRUE(wait_until([&] { return !fs::exists(folder / "queue"); }));
    const std::size_t before = sent.size();
    wait(600ms);
    EXPECT_EQ(sent.size(), before);

    status = 401; // The key is wrong.
    count_use("folder_open");
    ASSERT_TRUE(wait_until([&] { return sent.size() == before + 1; }));
    count_use("folder_open");
    wait(600ms);
    EXPECT_EQ(sent.size(), before + 1);
}

TEST_F(TelemetryTest, TheEndWaitsOnlyAMoment) {
    settings.setPrivacyNoticeRead();
    silent = true;
    Telemetry telemetry(settings, setup());
    telemetry.begin();
    ASSERT_TRUE(wait_until([&] { return sent.size() == 1; }));
    const auto start = std::chrono::steady_clock::now();
    EXPECT_FALSE(telemetry.finish(100ms));
    const auto took = std::chrono::steady_clock::now() - start;
    EXPECT_GE(took, 90ms);
    EXPECT_LT(took, 1s);
    EXPECT_TRUE(wait_until([&] { return read("queue").contains("\"exited\""); }));
}

TEST_F(TelemetryTest, OnlyOneBatchAMinuteAlsoAfterALaunch) {
    settings.setPrivacyNoticeRead();
    Telemetry::Setup slow = setup();
    slow.pause = 1h;
    {
        Telemetry telemetry(settings, slow);
        telemetry.begin();
        ASSERT_TRUE(wait_until([&] { return sent.size() == 1; }));
        telemetry.finish();
    }
    Telemetry telemetry(settings, slow);
    telemetry.begin();
    wait(200ms);
    telemetry.finish();
    EXPECT_EQ(sent.size(), 1U);
}

TEST_F(TelemetryTest, TwoProgramsDoNotSendTheSame) {
    settings.setPrivacyNoticeRead();
    write("crash-" + session, crash(session));
    Telemetry first(settings, setup());
    first.begin();
    ASSERT_TRUE(wait_until([&] { return !sent.empty(); }));
    ASSERT_TRUE(wait_until_gone("crash-" + session));
    write("crash-" + session, crash(session));
    Telemetry second(settings, setup());
    second.begin();
    wait(200ms);
    EXPECT_EQ(count("\"SIGSEGV\""), 1);
    EXPECT_TRUE(fs::exists(folder / ("crash-" + session)));
}

TEST_F(TelemetryTest, ANewNumberHasNothingInCommonWithTheOldOne) {
    settings.setPrivacyNoticeRead();
    Telemetry telemetry(settings, setup());
    telemetry.begin();
    ASSERT_TRUE(wait_until([&] { return !sent.empty(); }));
    ASSERT_TRUE(wait_until([&] { return !read("id").empty(); })); // Another thread writes it.
    const std::string before = read("id");
    sent.clear();
    telemetry.renew();
    count_use("folder_open");
    ASSERT_TRUE(wait_until([&] { return count("folder_open") == 1; }));
    EXPECT_TRUE(wait_until([&] { return !read("id").empty() && read("id") != before; }));
    EXPECT_EQ(count(before), 0);
}

// ---------------------------------------------------------------- the request

class SenderTest : public testing::Test {
protected:
    void SetUp() override {
        if (!QFile::exists(QStringLiteral(ORD_SEND))) {
            GTEST_SKIP() << "This build has no key, so it has no program for sending";
        }
        ord::VakaSender::setProgram(ORD_SEND);
    }
};

TEST_F(SenderTest, FollowsTheContract) {
    VakaServer server;
    server.status = 202;
    int answer = -1;
    {
        ord::VakaSender sender(server.url(), "vk_test", "0.6.0");
        sender.send(R"({"items":[]})", [&](int status) { answer = status; });
        wait_until([&] { return answer >= 0; });
    }
    EXPECT_EQ(answer, 202);
    ASSERT_EQ(server.requests.size(), 1U);
    const QByteArray& request = server.requests.front();
    EXPECT_TRUE(request.startsWith("POST /ingest/v1/batch HTTP/1.1\r\n"));
    const QByteArray head = request.left(request.indexOf("\r\n\r\n")).toLower();
    EXPECT_TRUE(head.contains("x-vaka-key: vk_test"));
    EXPECT_TRUE(head.contains("content-type: application/json"));
    EXPECT_TRUE(head.contains("user-agent: ord/0.6.0"));
    EXPECT_FALSE(head.contains("cookie"));
    EXPECT_TRUE(request.endsWith(R"({"items":[]})"));
}

TEST_F(SenderTest, SaysThatThereIsNoServer) {
    int answer = -1;
    // Without encryption it goes to nobody else.
    ord::VakaSender open(QUrl(u"http://192.0.2.1"_s), "vk_test", "0.6.0");
    open.send("{}", [&](int status) { answer = status; });
    wait_until([&] { return answer >= 0; });
    EXPECT_EQ(answer, 0);
    answer = -1;
    QUrl closed;
    {
        const VakaServer server;
        closed = server.url();
    }
    ord::VakaSender sender(closed, "vk_test", "0.6.0");
    sender.send("{}", [&](int status) { answer = status; });
    wait_until([&] { return answer >= 0; });
    EXPECT_EQ(answer, 0);
}

TEST_F(SenderTest, StopsAtOnceWithoutAnAnswer) {
    QTcpServer silent;
    ASSERT_TRUE(silent.listen(QHostAddress::LocalHost));
    const QUrl url(u"http://127.0.0.1:%1"_s.arg(silent.serverPort()));
    bool answered = false;
    const auto begin = std::chrono::steady_clock::now();
    {
        ord::VakaSender sender(url, "vk_test", "0.6.0");
        sender.send("{}", [&](int /*status*/) { answered = true; });
        EXPECT_TRUE(wait_until([&] { return silent.hasPendingConnections(); }));
    }
    EXPECT_FALSE(answered);
    EXPECT_LT(std::chrono::steady_clock::now() - begin, 3s);
}

TEST_F(SenderTest, SaysThatItsProgramIsMissing) {
    ord::VakaSender::setProgram("/nowhere/ord-send");
    int answer = -1;
    ord::VakaSender sender(QUrl(u"http://127.0.0.1:9"_s), "vk_test", "0.6.0");
    sender.send("{}", [&](int status) { answer = status; });
    wait_until([&] { return answer >= 0; });
    EXPECT_EQ(answer, 0);
}

// ---------------------------------------------------------------- the page

// docs/privacy.md says the truth: each event and each property, and no more.
TEST(Privacy, ThePageHasTheListOfTheProgram) {
    const HelpArticle* const page = HelpBook::instance().find(u"privacy"_s);
    ASSERT_NE(page, nullptr);
    std::map<QString, QStringList> rows;
    static const QRegularExpression name(u"`([a-z_]+)`"_s);
    for (const QString& line : page->text.split(u'\n')) {
        const QStringList cells = line.split(u'|');
        if (cells.size() == 5 && cells[1].contains(u'`')) {
            QStringList& values = rows[cells[1].trimmed().remove(u'`')];
            for (const auto& match : name.globalMatch(cells[3])) {
                values.append(match.captured(1));
            }
            values.sort();
        }
    }
    EXPECT_EQ(rows.size(), usage_events().size());
    for (const UsageEvent& event : usage_events()) {
        QStringList values;
        for (const UsageProperty& property : event.properties) {
            values.append(QString::fromUtf8(property.name));
        }
        values.sort();
        const QString key = QString::fromUtf8(event.name);
        EXPECT_TRUE(rows.contains(key)) << event.name;
        EXPECT_EQ(rows[key], values) << event.name;
    }
}
