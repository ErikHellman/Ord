// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
// Tabs, the sidebar and the panel with files of a host: a private sshd on this computer.
#include "file_chooser.h"
#include "large_file.h"
#include "settings.h"
#include "ssh_server.h"
#include "storage.h"
#include "workspace.h"

#include <gtest/gtest.h>
#include <unistd.h>

#include <QCoreApplication>
#include <QDeadlineTimer>

#include <chrono>
#include <fstream>
#include <thread>

namespace ord {
namespace {

namespace fs = std::filesystem;
using test::SshServer;

class NoChooser : public FileChooser {
public:
    void open(QWindow*, const QString&, Then then) override { then(Answer::Cancelled, {}); }
    void openFolder(QWindow*, const QString&, Then then) override { then(Answer::Cancelled, {}); }
    void save(QWindow*, const QString&, const QString&, Then then) override {
        then(Answer::Cancelled, {});
    }
};

class RemoteTabs : public testing::Test {
protected:
    void SetUp() override {
        if (!server.works()) {
            GTEST_SKIP() << "no sshd on this computer";
        }
        Remotes::setTools(server.tools(ORD_ASKPASS));
        Remotes::setSecrets({});
        make();
    }
    void TearDown() override {
        end();
        Remotes::setTools({});
    }
    void make() {
        storage = std::make_unique<Storage>(server.folder / "recovery");
        settings = std::make_unique<Settings>(
            QString::fromStdString((server.folder / "ord.conf").string()));
        workspace = std::make_unique<Workspace>(
            Services{.storage = *storage, .settings = *settings, .chooser = chooser, .git = git});
        storage->whenRemote([this](Remotes& remotes) {
            QObject::connect(&remotes, &Remotes::asked, workspace.get(),
                             [this](const auto& question) { workspace->askRemote(question); });
        });
        QObject::connect(workspace.get(), &Workspace::folderWanted,
                         [this](const fs::path& path) { wanted = path; });
        QObject::connect(workspace.get(), &Workspace::fileRenamed, workspace.get(),
                         &Workspace::followRename);
    }
    void end() {
        workspace.reset();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        storage.reset();
        settings.reset();
    }
    template <typename Condition>
    static bool wait(Condition condition, int milliseconds = 10000) {
        const QDeadlineTimer limit(milliseconds);
        while (!condition() && !limit.hasExpired()) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        }
        return condition();
    }
    static void pause(int ms) {
        const QDeadlineTimer limit(ms);
        while (!limit.hasExpired()) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        }
    }
    static void type(Document* document, std::string_view what) {
        const Edit edit{.offset = 0, .removed = 0, .inserted = what};
        document->edit({&edit, 1}, {});
    }
    void put(const fs::path& name, const std::string& text) const {
        fs::create_directories((server.home() / name).parent_path());
        SshServer::write(server.home() / name, text);
    }
    std::string content(const fs::path& name) const {
        return SshServer::read(server.home() / name);
    }
    static fs::path on_host(const fs::path& path) {
        return RemotePlace{.host = "box", .path = path.string()}.file();
    }
    fs::path at(const char* name) const { return on_host(server.home() / name); }
    Document* open(const char* name) const {
        Document* document = workspace->openFile(at(name));
        EXPECT_TRUE(wait([&] { return document->loaded(); }))
            << document->remoteProblem().toStdString();
        return document;
    }
    bool asks() const { return !workspace->question().isEmpty(); }
    QString title() const {
        return workspace->question().value(QStringLiteral("title")).toString();
    }
    QStringList rows() const {
        QStringList all;
        for (int i = 0; i < workspace->folder()->count(); ++i) {
            all.append(QString::fromStdString(
                workspace->folder()->relative(workspace->folder()->fileAt(i))));
        }
        return all;
    }

    SshServer server;
    NoChooser chooser;
    Git git;
    std::unique_ptr<Storage> storage;
    std::unique_ptr<Settings> settings;
    std::unique_ptr<Workspace> workspace;
    fs::path wanted;
};

TEST_F(RemoteTabs, OpenAndSaveAFile) {
    put("hosts", "one\ntwo\n");
    Document* document = open("hosts");
    EXPECT_EQ(document->text().str(), "one\ntwo\n");
    EXPECT_EQ(document->remoteState(), Document::Here);
    EXPECT_EQ(document->host(), QStringLiteral("box"));
    EXPECT_EQ(document->shownPath().toStdString(), "box:" + (server.home() / "hosts").string());
    EXPECT_EQ(workspace->data(workspace->index(workspace->current()), Workspace::FolderRole),
              QStringLiteral("box"));
    type(document, "zero\n");
    workspace->save();
    EXPECT_TRUE(wait([&] { return !document->modified() && !document->saving(); }));
    EXPECT_EQ(content("hosts"), "zero\none\ntwo\n");
}

TEST_F(RemoteTabs, KnowTheHomeFolder) {
    Remotes& remotes = storage->remotes();
    remotes.learnHome("box", "~/a/b", "/home/me/a/b");
    EXPECT_EQ(remotes.resolve("ssh:/box/~/c"), "ssh:/box/home/me/c");
    EXPECT_EQ(remotes.resolve("ssh:/other/~/c"), "ssh:/other/~/c");
    EXPECT_EQ(remotes.resolve("ssh:/box/etc"), "ssh:/box/etc");
}

TEST_F(RemoteTabs, HaveOneTabForAFile) {
    put("a", "1");
    Document* first = open("a");
    EXPECT_EQ(workspace->openFile(at("a")), first);
    EXPECT_EQ(workspace->count(), 1);
}

TEST_F(RemoteTabs, MakeAFileThatDoesNotExist) {
    Document* document = open("new.txt");
    EXPECT_TRUE(document->text().empty());
    type(document, "text");
    workspace->save();
    EXPECT_TRUE(wait([&] { return !document->modified() && !document->saving(); }));
    EXPECT_EQ(content("new.txt"), "text");
}

TEST_F(RemoteTabs, ShowOnlyText) {
    put("picture", std::string("\x89PNG\0\0", 6));
    Document* document = workspace->openFile(at("picture"));
    EXPECT_TRUE(wait([&] { return document->remoteState() == Document::NotLoaded; }));
    EXPECT_FALSE(document->loaded());
    EXPECT_FALSE(document->maySudo());
    EXPECT_FALSE(document->remoteProblem().isEmpty());
}

TEST_F(RemoteTabs, OpenAFolderInAWindow) {
    fs::create_directories(server.home() / "site");
    workspace->openFile(at("site"));
    EXPECT_TRUE(wait([&] { return !wanted.empty(); }));
    EXPECT_EQ(wanted, at("site"));
    EXPECT_EQ(workspace->count(), 1);
    EXPECT_TRUE(workspace->document()->unused());
    EXPECT_TRUE(settings->recentFiles().isEmpty());
}

TEST_F(RemoteTabs, WaitForTheUserAfterARestart) {
    put("a", "1");
    Session::Window window;
    window.tabs.push_back({.file = at("a")});
    workspace->restore(window, nullptr);
    Document* document = workspace->document();
    EXPECT_EQ(document->remoteState(), Document::NotConnected);
    pause(200);
    EXPECT_FALSE(storage->hasRemotes() && storage->remotes().connected("box"));
    document->connectNow();
    EXPECT_TRUE(wait([&] { return document->loaded(); }));
    EXPECT_EQ(document->text().str(), "1");
}

TEST_F(RemoteTabs, AskBeforeTheyOverwrite) {
    put("a", "1");
    Document* document = open("a");
    type(document, "mine");
    put("a", "longer than before");
    workspace->save();
    ASSERT_TRUE(wait([&] { return asks(); }));
    EXPECT_EQ(content("a"), "longer than before");
    workspace->answer(0);
    EXPECT_TRUE(wait([&] { return !document->modified() && !document->saving(); }));
    EXPECT_EQ(content("a"), "mine1");
}

TEST_F(RemoteTabs, LoadAChangedFileAgain) {
    put("a", "1");
    Document* document = open("a");
    put("a", "changed there");
    workspace->checkDisk();
    EXPECT_TRUE(wait([&] { return document->text().str() == "changed there"; }));
    EXPECT_FALSE(document->modified());
}

TEST_F(RemoteTabs, OpenWithSudo) {
    if (::geteuid() == 0) {
        GTEST_SKIP() << "nothing is forbidden for root";
    }
    put("secret", "root only");
    fs::permissions(server.home() / "secret", fs::perms::none);
    Document* document = workspace->openFile(at("secret"));
    ASSERT_TRUE(wait([&] { return document->remoteState() == Document::NotLoaded; }));
    EXPECT_TRUE(document->maySudo());
    document->connectWithSudo();
    ASSERT_TRUE(wait([&] { return asks(); }));
    EXPECT_TRUE(workspace->question().value(QStringLiteral("secret")).toBool());
    EXPECT_FALSE(workspace->question().value(QStringLiteral("remember")).toBool());
    workspace->answer(0, QStringLiteral("admin"));
    EXPECT_TRUE(wait([&] { return document->loaded(); }));
    EXPECT_EQ(document->text().str(), "root only");
    EXPECT_TRUE(document->sudo());
    EXPECT_EQ(workspace->data(workspace->index(0), Workspace::FolderRole),
              QStringLiteral("box · sudo"));
    // No copy of the text on this computer
    type(document, "new ");
    bool kept = true;
    document->keepForNextLaunch([&](bool done) { kept = done; });
    EXPECT_FALSE(kept);
    EXPECT_TRUE(document->recoveryId().empty());
}

TEST_F(RemoteTabs, SaveWithSudo) {
    if (::geteuid() == 0) {
        GTEST_SKIP() << "nothing is forbidden for root";
    }
    put("a", "1");
    fs::permissions(server.home() / "a", fs::perms::owner_read);
    Document* document = open("a");
    type(document, "new ");
    workspace->save();
    ASSERT_TRUE(wait([&] { return asks(); }));
    EXPECT_FALSE(document->sudo());
    workspace->answer(0);
    ASSERT_TRUE(wait([&] { return asks(); })); // the password
    workspace->answer(0, QStringLiteral("admin"));
    EXPECT_TRUE(wait([&] { return !document->modified() && !document->saving(); }));
    EXPECT_TRUE(document->sudo());
    EXPECT_EQ(content("a"), "new 1");
}

TEST_F(RemoteTabs, KeepTheTextWhenSudoIsCancelled) {
    if (::geteuid() == 0) {
        GTEST_SKIP() << "nothing is forbidden for root";
    }
    put("a", "1");
    fs::permissions(server.home() / "a", fs::perms::owner_read);
    Document* document = open("a");
    type(document, "new ");
    workspace->save();
    ASSERT_TRUE(wait([&] { return asks(); }));
    workspace->answer(0);
    ASSERT_TRUE(wait([&] { return asks(); }));
    workspace->answer(1);
    EXPECT_TRUE(wait([&] { return !document->saving(); }));
    EXPECT_TRUE(document->modified());
    EXPECT_FALSE(document->sudo());
    EXPECT_EQ(document->text().str(), "new 1");
    EXPECT_EQ(content("a"), "1");
}

TEST_F(RemoteTabs, ShowTheFingerprintOfANewHost) {
    put("a", "1");
    server.configure("StrictHostKeyChecking ask");
    Document* document = workspace->openFile(at("a"));
    ASSERT_TRUE(wait([&] { return asks(); }));
    const QVariantMap question = workspace->question();
    EXPECT_TRUE(question.value(QStringLiteral("careful")).toBool());
    EXPECT_TRUE(
        question.value(QStringLiteral("box")).toString().startsWith(QStringLiteral("SHA256:")));
    EXPECT_FALSE(question.value(QStringLiteral("input")).toBool());
    workspace->answer(1); // Cancel
    EXPECT_TRUE(wait([&] { return document->remoteState() == Document::NotConnected; }));
    document->connectNow();
    ASSERT_TRUE(wait([&] { return asks(); }));
    workspace->answer(0);
    EXPECT_TRUE(wait([&] { return document->loaded(); }));
}

TEST_F(RemoteTabs, KeepAPassphraseOnlyIfTheUserWants) {
    put("a", "1");
    server.configure("StrictHostKeyChecking no", "locked_key");
    std::mutex mutex;
    std::map<std::string, std::string> kept;
    Remotes::setSecrets(
        {.find = [&](const std::string&, const std::string& subject) -> std::optional<std::string> {
             const std::scoped_lock lock(mutex);
             const auto found = kept.find(subject);
             return found != kept.end() ? std::optional(found->second) : std::nullopt;
         },
         .keep =
             [&](const std::string&, const std::string& subject, const std::string& secret) {
                 const std::scoped_lock lock(mutex);
                 kept[subject] = secret;
             }});
    for (const bool remember : {false, true}) {
        Document* document = workspace->openFile(at("a"));
        ASSERT_TRUE(wait([&] { return asks(); }));
        EXPECT_TRUE(workspace->question().value(QStringLiteral("remember")).toBool());
        workspace->answer(0, QStringLiteral("sesame"), remember);
        EXPECT_TRUE(wait([&] { return document->loaded(); }));
        end();
        EXPECT_EQ(kept.size(), remember ? 1 : 0);
        make();
    }
    Document* document = open("a"); // without a question
    EXPECT_EQ(document->text().str(), "1");
    end();
    Remotes::setSecrets({});
}

TEST_F(RemoteTabs, CloseWhileAQuestionShows) {
    server.configure("StrictHostKeyChecking ask");
    workspace->openFile(at("a"));
    ASSERT_TRUE(wait([&] { return asks(); }));
    end(); // must not wait for the user
}

TEST_F(RemoteTabs, FollowALog) {
    std::string lines;
    while (lines.size() < std::size_t{52'000'000}) {
        lines += "line " + std::to_string(lines.size()) + " of a long log file\n";
    }
    put("log", lines);
    Document* document = workspace->openFile(at("log"));
    ASSERT_TRUE(wait([&] { return document->follows(); }));
    auto* file = qobject_cast<LargeFile*>(document->viewer());
    ASSERT_NE(file->log(), nullptr);
    EXPECT_LE(file->text()->size(), RemoteTail::shown);
    EXPECT_FALSE(file->canEdit());
    EXPECT_TRUE(file->stay_at_end);
    EXPECT_FALSE(file->log()->isLost());
    std::ofstream(server.home() / "log", std::ios::app) << "the last line\n";
    EXPECT_TRUE(wait([&] {
        const std::uint64_t size = file->text()->size();
        return file->text()->read(size - 14, 14) == "the last line\n";
    }));
    file->log()->act(); // Load Whole File
    EXPECT_TRUE(wait([&] {
        file = qobject_cast<LargeFile*>(document->viewer());
        return file != nullptr && file->text()->size() == lines.size() + 14;
    }));
    EXPECT_TRUE(file->log()->action().isEmpty());
    // The connection ends, and the text stays.
    server.stop();
    storage->remotes().cancel("box");
    EXPECT_TRUE(wait([&] { return file->log()->isLost(); }));
    EXPECT_EQ(file->text()->size(), lines.size() + 14);
    server.start();
    file->log()->act(); // Try Again
    EXPECT_TRUE(wait([&] { return !file->log()->isLost(); }));
}

TEST_F(RemoteTabs, FollowASmallFileAndEditItAgain) {
    put("a", "1\n");
    Document* document = open("a");
    workspace->run(CommandId::FollowFile);
    ASSERT_TRUE(wait([&] { return document->follows(); }));
    std::ofstream(server.home() / "a", std::ios::app) << "2\n";
    auto* file = qobject_cast<LargeFile*>(document->viewer());
    EXPECT_TRUE(wait([&] { return file->text()->size() == 4; }));
    workspace->run(CommandId::FollowFile);
    EXPECT_TRUE(wait([&] { return document->viewer() == nullptr && document->loaded(); }));
    EXPECT_EQ(document->text().str(), "1\n2\n");
}

TEST_F(RemoteTabs, ShowAFolder) {
    if (::geteuid() == 0) {
        GTEST_SKIP() << "nothing is forbidden for root";
    }
    put("site/index.html", "<p>");
    put("site/css/a.css", "a{}");
    put("site/closed/x", "");
    fs::permissions(server.home() / "site/closed", fs::perms::none);
    workspace->setFolder(at("site"));
    FolderModel* folder = workspace->folder();
    ASSERT_TRUE(wait([&] { return folder->count() == 3; }));
    EXPECT_EQ(rows(), (QStringList{QStringLiteral("closed"), QStringLiteral("css"),
                                   QStringLiteral("index.html")}));
    EXPECT_EQ(folder->host(), QStringLiteral("box"));
    folder->setOpen(1, true);
    EXPECT_TRUE(wait([&] { return folder->count() == 4; }));
    // One that the host refuses stays closed, and says why.
    folder->setOpen(0, true);
    ASSERT_TRUE(wait([&] { return asks(); }));
    EXPECT_FALSE(folder->isOpen(0));
    workspace->answer(0);
    // New files and names
    workspace->newFile(-1, QStringLiteral("new.txt"));
    ASSERT_TRUE(wait([&] { return fs::exists(server.home() / "site/new.txt"); }));
    ASSERT_TRUE(wait([&] { return folder->count() == 5; }));
    workspace->renameRow(4, QStringLiteral("other.txt"));
    EXPECT_TRUE(wait([&] { return rows().last() == QStringLiteral("other.txt"); }));
    EXPECT_TRUE(wait([&] { return workspace->find(at("site/other.txt")) >= 0; }));
    // The search for names
    folder->search(QStringLiteral("a.css"), 0);
    EXPECT_TRUE(wait([&] { return folder->matches() == 1; }));
    fs::permissions(server.home() / "site/closed", fs::perms::owner_all);
}

TEST_F(RemoteTabs, ConnectAFolderOnlyWhenTheUserWants) {
    put("site/a", "");
    workspace->setFolder(at("site"), false);
    pause(200);
    EXPECT_TRUE(workspace->folder()->waits());
    EXPECT_FALSE(storage->remotes().connected("box"));
    workspace->folder()->connectNow();
    EXPECT_TRUE(wait([&] { return workspace->folder()->count() == 1; }));
    EXPECT_FALSE(workspace->folder()->waits());
}

TEST_F(RemoteTabs, FindAFileInThePanel) {
    put("site/index.html", "<p>");
    workspace->newTab();
    workspace->run(CommandId::OpenRemote);
    Picker* picker = workspace->picker();
    ASSERT_NE(picker, nullptr);
    const auto title_of = [&](int row) {
        return picker->data(picker->index(row), picker->roleNames().key("name")).toString();
    };
    ASSERT_EQ(picker->count(), 1);
    EXPECT_EQ(title_of(0), QStringLiteral("box"));
    picker->choose(0);
    ASSERT_TRUE(wait([&] { return !picker->waits() && picker->count() > 1; }));
    ASSERT_EQ(workspace->picker(), picker); // It stays open.
    EXPECT_EQ(title_of(2), QStringLiteral("site/"));
    picker->choose(2);
    ASSERT_TRUE(
        wait([&] { return !picker->waits() && title_of(2) == QStringLiteral("index.html"); }));
    picker->choose(2);
    EXPECT_TRUE(
        wait([&] { return workspace->document()->loaded() && workspace->document()->isRemote(); }));
    EXPECT_EQ(workspace->picker(), nullptr);
    // A path that the user types
    workspace->run(CommandId::OpenRemote);
    workspace->picker()->setText(QStringLiteral("box:~/site"));
    workspace->picker()->choose(0);
    EXPECT_TRUE(wait([&] { return wanted == at("site"); }));
}

// What still comes for a closed panel finds none, or a new one.
TEST_F(RemoteTabs, CloseThePanelWhileItConnects) {
    workspace->newTab();
    for (const bool again : {false, true}) {
        workspace->run(CommandId::OpenRemote);
        workspace->picker()->choose(0);
        std::this_thread::sleep_for(std::chrono::milliseconds(700)); // all that waits is due now
        workspace->picker()->cancel();
        if (again) {
            workspace->run(CommandId::OpenRemote);
        }
        EXPECT_FALSE(wait([&] { return again && workspace->picker()->count() != 1; }, 1000));
        EXPECT_EQ(workspace->picker() != nullptr, again);
    }
    EXPECT_FALSE(workspace->picker()->waits());
    EXPECT_TRUE(workspace->picker()->message().isEmpty());
}

TEST_F(RemoteTabs, SayWhyThePanelCannotConnect) {
    server.stop();
    workspace->newTab();
    workspace->run(CommandId::OpenRemote);
    workspace->picker()->choose(0);
    EXPECT_TRUE(wait([&] { return workspace->picker()->failed(); }));
    EXPECT_FALSE(workspace->picker()->message().isEmpty());
    workspace->picker()->setText(QStringLiteral("b"));
    EXPECT_TRUE(workspace->picker()->message().isEmpty());
    EXPECT_EQ(workspace->picker()->count(), 1); // the host again
}

TEST_F(RemoteTabs, FollowLinksOnTheHost) {
    put("notes/a.md", "[b](../b.md)");
    put("b.md", "here");
    open("notes/a.md");
    workspace->followLink(QStringLiteral("../b.md#part"));
    EXPECT_TRUE(wait([&] {
        return workspace->document()->file() == at("b.md") && workspace->document()->loaded();
    }));
}

} // namespace
} // namespace ord
