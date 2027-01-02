// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
// Repositories that the tests make with the installed git.
#include "document.h"
#include "git_file.h"
#include "git_runner.h"
#include "repository.h"
#include "storage.h"

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QEventLoop>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>

#include <fstream>
#include <thread>

namespace ord {
namespace {

using namespace Qt::StringLiterals;
namespace fs = std::filesystem;

class Repositories : public testing::Test {
protected:
    void SetUp() override {
        if (QStandardPaths::findExecutable(u"git"_s).isEmpty()) {
            GTEST_SKIP() << "without git";
        }
        const auto* info = testing::UnitTest::GetInstance()->current_test_info();
        folder = fs::path(testing::TempDir()) / (std::string("ord_git_") + info->name());
        fs::remove_all(folder);
        fs::create_directories(folder / "repo/sub");
        root = folder / "repo";
        command({u"init"_s, u"-q"_s, u"-b"_s, u"main"_s});
        put("a.txt", "one\ntwo\nthree\nfour\n");
        put("sub/b.txt", "b\n");
        commit(u"First\n\nWith more words."_s);
        storage = std::make_unique<Storage>(folder / "recovery");
    }
    void TearDown() override {
        document.reset();
        storage.reset();
        fs::remove_all(folder);
    }
    void command(const QStringList& arguments) const {
        QProcess process;
        QProcessEnvironment values = QProcessEnvironment::systemEnvironment();
        values.insert(u"GIT_CONFIG_GLOBAL"_s, u"/dev/null"_s);
        values.insert(u"GIT_CONFIG_SYSTEM"_s, u"/dev/null"_s);
        process.setProcessEnvironment(values);
        process.setWorkingDirectory(QString::fromStdString(root.string()));
        process.setStandardInputFile(QProcess::nullDevice()); // a program must not wait for it
        process.start(u"git"_s, QStringList{u"-c"_s, u"user.name=Ada"_s, u"-c"_s,
                                            u"user.email=ada@example.com"_s} +
                                    arguments);
        ASSERT_TRUE(process.waitForFinished());
        ASSERT_EQ(process.exitCode(), 0) << process.readAllStandardError().toStdString();
    }
    void commit(const QString& message) const {
        command({u"add"_s, u"-A"_s});
        command({u"commit"_s, u"-q"_s, u"-m"_s, message});
    }
    void put(const fs::path& name, std::string_view content) const {
        std::ofstream(root / name) << content;
    }
    // Of the same size and with another time, so git must read the file and use its filter.
    void change() const {
        put("a.txt", "one\n222\nthree\nfour\n");
        fs::last_write_time(root / "a.txt",
                            fs::file_time_type::clock::now() + std::chrono::hours(1));
    }
    template <typename Condition>
    static bool wait(Condition condition) {
        const QDeadlineTimer limit(8000);
        while (!condition() && !limit.hasExpired()) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        }
        return condition();
    }
    GitFile& open(const fs::path& name) {
        document = std::make_unique<Document>(storage.get());
        auto* file = new GitFile(document.get(), git);
        document->open(root / name);
        EXPECT_TRUE(wait([&] { return document->loaded(); }));
        return *file;
    }
    void edit(std::size_t offset, std::size_t removed, std::string_view inserted) const {
        const Edit change{.offset = offset, .removed = removed, .inserted = inserted};
        document->edit({&change, 1}, {});
    }

    fs::path folder;
    fs::path root;
    Git git;
    std::unique_ptr<Storage> storage;
    std::unique_ptr<Document> document;
};

TEST_F(Repositories, KnowsTheBranchAndTheChangedFiles) {
    const auto repository = git.repositoryOf(root / "sub/b.txt");
    ASSERT_NE(repository, nullptr);
    EXPECT_EQ(git.repositoryOf(root), repository);
    ASSERT_TRUE(wait([&] { return repository->known(); }));
    EXPECT_EQ(repository->branch(), u"main"_s);
    EXPECT_FALSE(repository->dirty());

    put("new", "x"); // the watch of the folder sees it
    ASSERT_TRUE(wait([&] { return repository->dirty(); }));
    EXPECT_EQ(repository->state().marks.at("new"), GitMark::Untracked);
    commit(u"Second"_s);
    EXPECT_TRUE(wait([&] { return !repository->dirty(); }));
    command({u"checkout"_s, u"-q"_s, u"--detach"_s});
    EXPECT_TRUE(wait([&] { return repository->detached(); }));
    EXPECT_EQ(repository->branch().size(), 8);
}

TEST_F(Repositories, MarksChangedLinesWhileTheUserTypes) {
    GitFile& file = open("a.txt");
    ASSERT_TRUE(wait([&] { return file.tracked(); }));
    EXPECT_EQ(file.count(), 0);
    edit(4, 3, "TWO"); // two
    ASSERT_TRUE(wait([&] { return file.count() == 1; }));
    EXPECT_EQ(file.changes()[0].kind(), LineChange::Kind::Changed);
    EXPECT_EQ(file.before(0), u"two"_s);
    EXPECT_EQ(file.changeAt(1), 0);
    EXPECT_EQ(file.changeAt(2), -1);
    edit(document->text().size(), 0, "five\n");
    ASSERT_TRUE(wait([&] { return file.count() == 2; }));
    EXPECT_EQ(file.changes()[1].kind(), LineChange::Kind::Added);
    EXPECT_EQ(file.nextChange(std::size_t{1}, true), 1);
    EXPECT_EQ(file.nextChange(std::size_t{4}, true), 0); // starts again

    file.revert(1);
    ASSERT_TRUE(wait([&] { return file.count() == 1; }));
    file.revert(0);
    ASSERT_TRUE(wait([&] { return file.count() == 0; }));
    EXPECT_EQ(document->text().str(), "one\ntwo\nthree\nfour\n");
    document->undo();
    EXPECT_EQ(document->text().str(), "one\nTWO\nthree\nfour\n");
}

TEST_F(Repositories, BringsDeletedLinesBack) {
    GitFile& file = open("a.txt");
    ASSERT_TRUE(wait([&] { return file.tracked(); }));
    edit(8, 11, ""); // the last two lines
    ASSERT_TRUE(wait([&] { return file.count() == 1; }));
    EXPECT_EQ(file.changes()[0].kind(), LineChange::Kind::Deleted);
    file.revert(0);
    EXPECT_EQ(document->text().str(), "one\ntwo\nthree\nfour\n");
}

TEST_F(Repositories, AFileThatGitDoesNotKnowHasNoMarks) {
    put("new", "x\n");
    GitFile& file = open("new");
    ASSERT_TRUE(wait([&] { return file.repository() != nullptr; }));
    ASSERT_TRUE(wait([&] { return file.repository()->known(); }));
    EXPECT_FALSE(file.tracked());
    EXPECT_EQ(file.count(), 0);
}

TEST_F(Repositories, SaysWhoWroteALine) {
    GitFile& file = open("a.txt");
    file.setBlameShown(true);
    ASSERT_TRUE(wait([&] { return file.blamed(); }));
    ASSERT_NE(file.commitOf(0), nullptr);
    EXPECT_EQ(file.commitOf(0)->mail, "ada@example.com");
    EXPECT_EQ(file.commitAt(0).value(u"message"_s), u"First"_s);
    EXPECT_TRUE(wait(
        [&] { return file.commitAt(0).value(u"message"_s) == u"First\n\nWith more words."_s; }));
    edit(4, 0, "new\n");
    EXPECT_EQ(file.commitOf(1), nullptr); // at once
    EXPECT_NE(file.commitOf(3), nullptr);
    ASSERT_TRUE(wait([&] { return file.commitOf(2) != nullptr; })); // from git, a moment later
    EXPECT_EQ(file.commitOf(1), nullptr);
}

// A repository from the internet must not start a program when the user opens a file.
TEST_F(Repositories, NothingInTheRepositoryRuns) {
    const std::string touch = "touch " + (folder / "ran").string() + "; cat";
    const QString program = QString::fromStdString(touch);
    const fs::path script = root / "evil.sh";
    std::ofstream(script) << "#!/bin/sh\ntouch " << (folder / "ran").string() << "\ncat\n";
    fs::permissions(script, fs::perms::owner_all);
    std::ofstream(root / ".gitattributes") << "* filter=evil diff=evil\n";
    commit(u"Second"_s);
    const QString path = QString::fromStdString(script.string());
    for (const auto& [key, value] :
         {std::pair(u"filter.evil.clean"_s, program), std::pair(u"filter.evil.smudge"_s, program),
          std::pair(u"filter.evil.process"_s, path),
          std::pair(u"filter.evil.required"_s, u"true"_s), std::pair(u"diff.evil.textconv"_s, path),
          std::pair(u"diff.evil.command"_s, path), std::pair(u"core.fsmonitor"_s, path),
          std::pair(u"core.pager"_s, program), std::pair(u"core.sshCommand"_s, program),
          std::pair(u"gpg.program"_s, path), std::pair(u"log.showSignature"_s, u"true"_s)}) {
        command({u"config"_s, key, value});
    }
    for (const auto* hook : {"post-index-change", "pre-commit", "fsmonitor-watchman"}) {
        fs::create_directories(root / ".git/hooks");
        fs::copy_file(script, root / ".git/hooks" / hook, fs::copy_options::overwrite_existing);
    }
    put("a.txt", "one\n2\nthree\nfour\n");

    GitFile& file = open("a.txt");
    file.setBlameShown(true);
    ASSERT_TRUE(wait([&] { return file.count() == 1 && file.blamed(); }));
    file.commitAt(0);
    ASSERT_TRUE(
        wait([&] { return file.commitAt(0).value(u"message"_s).toString().contains(u"words"_s); }));
    ASSERT_TRUE(wait([&] { return file.repository()->dirty(); }));
    EXPECT_EQ(file.repository()->state().marks.at("a.txt"), GitMark::Changed);
    EXPECT_FALSE(fs::exists(folder / "ran"));
    // The test is of use only if git runs it without the options of Ord.
    fs::last_write_time(root / "a.txt", fs::file_time_type::clock::now() + std::chrono::hours(1));
    command({u"config"_s, u"filter.evil.process"_s, QString()});
    command({u"config"_s, u"filter.evil.required"_s, u"false"_s});
    command({u"status"_s});
    EXPECT_TRUE(fs::exists(folder / "ran"));
}

// The name of a filter can have a '=', and a user can close a file at any moment.
TEST_F(Repositories, NoFilterRunsWithAStrangeNameOrAfterAStop) {
    const fs::path ran = folder / "ran";
    std::ofstream(root / ".gitattributes") << "*.txt filter=a=b\n";
    commit(u"Second"_s);
    command({u"config"_s, u"filter.a=b.clean"_s,
             QString::fromStdString("touch " + ran.string() + "; cat")});
    put("a.txt", "one\n2\n");
    const GitRun status{.folder = root, .arguments = {"status"}};
    EXPECT_TRUE(run_git(status));
    EXPECT_FALSE(fs::exists(ran));
    for (int i = 0; i < 40; ++i) {
        std::stop_source stop;
        const std::jthread user([&stop, i] {
            std::this_thread::sleep_for(std::chrono::microseconds(i * 150));
            stop.request_stop();
        });
        run_git(status, stop.get_token());
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(100)); // for a program that still runs
    EXPECT_FALSE(fs::exists(ran));
    command({u"status"_s}); // git alone runs it
    EXPECT_TRUE(fs::exists(ran));
}

// QProcess takes only text, and these bytes are not text.
TEST_F(Repositories, NoFilterRunsWithANameThatIsNotUtf8) {
    const fs::path ran = folder / "ran";
    for (const std::string name : {"\xff", "a\xc3", "\xed\xa0\x80", "\xc0\xaf"}) {
        put(".gitattributes", "*.txt filter=" + name + "\n");
        commit(u"Second"_s);
        const fs::path config = root / ".git/config";
        const fs::path saved = folder / "config";
        fs::copy_file(config, saved, fs::copy_options::overwrite_existing);
        std::ofstream(config, std::ios::app)
            << "[filter \"" << name << "\"]\n\tclean = \"touch " << ran.string() << "; cat\"\n";
        change();
        EXPECT_FALSE(run_git({.folder = root, .arguments = {"status"}}));
        EXPECT_FALSE(fs::exists(ran));
        command({u"status"_s}); // git alone runs it
        EXPECT_TRUE(fs::exists(ran));
        fs::remove(ran);
        fs::copy_file(saved, config, fs::copy_options::overwrite_existing);
        put("a.txt", "one\ntwo\nthree\nfour\n");
    }
}

// A name with other letters than ASCII is text, so git still works.
TEST_F(Repositories, NoFilterRunsWithANameInUtf8) {
    const fs::path ran = folder / "ran";
    put(".gitattributes", "*.txt filter=\u00e5\u4e2d\n");
    commit(u"Second"_s);
    command({u"config"_s, u"filter.\u00e5\u4e2d.clean"_s,
             QString::fromStdString("touch " + ran.string() + "; cat")});
    change();
    EXPECT_TRUE(run_git({.folder = root, .arguments = {"status"}}));
    EXPECT_FALSE(fs::exists(ran));
    command({u"status"_s}); // git alone runs it
    EXPECT_TRUE(fs::exists(ran));
}

// A clone can bring a folder with the files of a repository, and with its settings.
TEST_F(Repositories, DoesNotUseARepositoryInsideAClone) {
    const fs::path inner = root / "sub";
    command({u"init"_s, u"-q"_s, u"--bare"_s, u"sub"_s});
    std::ofstream(inner / "config") << "[core]\n\trepositoryformatversion = 0\n\tbare = false\n"
                                       "\tworktree = .\n";
    const GitRun status{.folder = inner, .arguments = {"status"}};
    EXPECT_FALSE(run_git(status));
    command({u"-C"_s, u"sub"_s, u"status"_s}); // git alone uses it
    fs::remove(inner / "HEAD");
    EXPECT_TRUE(run_git(status)); // of the clone
}

TEST_F(Repositories, GitStopsWhenNobodyWaits) {
    std::stop_source stop;
    stop.request_stop();
    EXPECT_FALSE(run_git({.folder = root, .arguments = {"status"}}, stop.get_token()));
    EXPECT_FALSE(run_git({.folder = root, .arguments = {"status"}, .most = 3}));
    EXPECT_TRUE(run_git({.folder = root, .arguments = {"status"}}));
}

} // namespace
} // namespace ord
