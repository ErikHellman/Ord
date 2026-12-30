// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "core/remote_host.h"

#include "ssh_server.h"

#include <atomic>
#include <fcntl.h>
#include <gtest/gtest.h>
#include <mutex>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace ord {
namespace {

using namespace std::chrono_literals;
using Kind = RemoteError::Kind;
using test::SshServer;

class RemoteHostTest : public testing::Test {
protected:
    void SetUp() override {
        if (!server.works()) {
            GTEST_SKIP() << "no sshd on this computer";
        }
        user.ask = [this](const SshQuestion& question, const std::function<bool()>&) {
            const std::scoped_lock lock(mutex_);
            questions_.push_back(question);
            if (answers_.empty()) {
                return std::optional<RemoteHost::Reply>();
            }
            RemoteHost::Reply reply = answers_.front();
            answers_.erase(answers_.begin());
            return std::optional(reply);
        };
        user.find = [this](const SshQuestion& question) {
            const std::scoped_lock lock(mutex_);
            const auto found = kept_.find(question.subject);
            return found != kept_.end() ? std::optional(found->second) : std::nullopt;
        };
        user.keep = [this](const SshQuestion& question, const std::string& secret) {
            keep(question.subject, secret);
        };
        make();
    }
    void make() { host = std::make_unique<RemoteHost>("box", server.tools(ORD_ASKPASS), user); }
    std::string at(const char* name) const { return (server.home() / name).string(); }
    // A program in place of ssh, which asks what the test wants and then is the server for files.
    void replace_ssh(const std::string& script) {
        SshServer::write(server.folder / "ssh",
                         "#!/bin/sh\nfor each; do [ \"$each\" = -G ] && "
                         "{ echo numberofpasswordprompts 3; exit; }; done\n" +
                             script);
        std::filesystem::permissions(server.folder / "ssh", std::filesystem::perms::owner_all);
        SshTools tools = server.tools(ORD_ASKPASS);
        tools.ssh = {(server.folder / "ssh").string()};
        host = std::make_unique<RemoteHost>("box", tools, user);
    }
    static std::string text_of(const RemoteResult<RemoteFile>& file) {
        return file ? file->content.text.str() : "error: " + file.error().detail;
    }

    SshServer server;
    RemoteHost::User user;
    // ssh asks on another thread.
    std::vector<SshQuestion> questions() {
        const std::scoped_lock lock(mutex_);
        return questions_;
    }
    void forget_questions() {
        const std::scoped_lock lock(mutex_);
        questions_.clear();
    }
    void will_answer(std::vector<RemoteHost::Reply> answers) {
        const std::scoped_lock lock(mutex_);
        answers_ = std::move(answers);
    }
    std::map<std::string, std::string> kept() {
        const std::scoped_lock lock(mutex_);
        return kept_;
    }
    void keep(const std::string& subject, const std::string& secret) {
        const std::scoped_lock lock(mutex_);
        kept_[subject] = secret;
    }

private:
    std::mutex mutex_;
    std::vector<SshQuestion> questions_;
    std::vector<RemoteHost::Reply> answers_;
    std::map<std::string, std::string> kept_;

protected:
    std::unique_ptr<RemoteHost> host;
};

constexpr const char* serve = "for s in /usr/lib/ssh/sftp-server /usr/libexec/openssh/sftp-server "
                              "/usr/lib/openssh/sftp-server; do [ -x $s ] && exec $s; done\n";

TEST_F(RemoteHostTest, LoadsAndSaves) {
    SshServer::write(at("a.txt"), "one\ntwo\n");
    std::filesystem::permissions(at("a.txt"), std::filesystem::perms(0640));
    const auto file = host->load(at("a.txt"));
    ASSERT_TRUE(file) << file.error().detail;
    EXPECT_EQ(file->kind, RemoteFile::Kind::Text);
    EXPECT_EQ(text_of(file), "one\ntwo\n");

    const auto stamp =
        host->save(at("a.txt"), Text("three"), file->content.format, file->content.stamp);
    ASSERT_TRUE(stamp) << stamp.error().detail;
    EXPECT_EQ(SshServer::read(at("a.txt")), "three");
    EXPECT_EQ(std::filesystem::status(at("a.txt")).permissions(), std::filesystem::perms(0640));
    EXPECT_EQ(host->stamp(at("a.txt")), *stamp);
    // Nothing else stays in the folder.
    EXPECT_EQ(std::distance(std::filesystem::directory_iterator(server.home()), {}), 1);
    EXPECT_TRUE(questions().empty());
}

TEST_F(RemoteHostTest, StartsInTheHomeFolder) {
    SshServer::write(at("a.txt"), "here");
    const auto file = host->load("~/a.txt");
    EXPECT_EQ(text_of(file), "here");
    EXPECT_EQ(file->path, at("a.txt"));
    EXPECT_EQ(host->real_path("~"), server.home().string());
}

TEST_F(RemoteHostTest, SavesANewFileOnlyIfThereIsNone) {
    const auto missing = host->load(at("new.txt"));
    ASSERT_TRUE(missing);
    EXPECT_EQ(missing->kind, RemoteFile::Kind::Missing);
    ASSERT_TRUE(host->save(at("new.txt"), Text("mine"), {}, FileStamp{}));
    EXPECT_EQ(SshServer::read(at("new.txt")), "mine");
    const auto again = host->save(at("new.txt"), Text("other"), {}, FileStamp{});
    ASSERT_FALSE(again);
    EXPECT_EQ(again.error().kind, Kind::ChangedOnHost);
    EXPECT_EQ(SshServer::read(at("new.txt")), "mine");
    EXPECT_EQ(host->load(at("none/new.txt")).error().kind, Kind::NotFound);
}

TEST_F(RemoteHostTest, SeesAChangeOnTheHost) {
    SshServer::write(at("a.txt"), "one");
    const auto file = host->load(at("a.txt"));
    SshServer::write(at("a.txt"), "somebody else");
    const auto saved = host->save(at("a.txt"), Text("two"), {}, file->content.stamp);
    ASSERT_FALSE(saved);
    EXPECT_EQ(saved.error().kind, Kind::ChangedOnHost);
    EXPECT_EQ(SshServer::read(at("a.txt")), "somebody else");
    EXPECT_TRUE(host->save(at("a.txt"), Text("two"), {}, std::nullopt));
    EXPECT_EQ(SshServer::read(at("a.txt")), "two");
}

TEST_F(RemoteHostTest, KeepsLinks) {
    SshServer::write(at("real.txt"), "one");
    std::filesystem::create_symlink("real.txt", at("soft.txt"));
    std::filesystem::create_hard_link(at("real.txt"), at("hard.txt"));
    ASSERT_TRUE(host->save(at("soft.txt"), Text("longer text"), {}, std::nullopt));
    EXPECT_TRUE(std::filesystem::is_symlink(at("soft.txt")));
    EXPECT_EQ(SshServer::read(at("hard.txt")), "longer text");
    ASSERT_TRUE(host->save(at("hard.txt"), Text("s"), {}, std::nullopt));
    EXPECT_EQ(SshServer::read(at("real.txt")), "s");
    EXPECT_EQ(std::filesystem::hard_link_count(at("real.txt")), 2U);
    EXPECT_EQ(std::distance(std::filesystem::directory_iterator(server.home()), {}), 3);
}

TEST_F(RemoteHostTest, KeepsLinksOnAnOlderHost) {
    const SshServer older(" -P copy-data,posix-rename");
    ASSERT_TRUE(older.works());
    SshServer::write(older.home() / "it's $a.txt", "one, and more");
    std::filesystem::create_hard_link(older.home() / "it's $a.txt", older.home() / "b.txt");
    RemoteHost other("box", older.tools(ORD_ASKPASS), user);
    const auto saved = other.save((older.home() / "it's $a.txt").string(), Text("two"), {}, {});
    EXPECT_TRUE(saved) << saved.error().detail;
    EXPECT_EQ(SshServer::read(older.home() / "b.txt"), "two");
    EXPECT_EQ(std::distance(std::filesystem::directory_iterator(older.home()), {}), 2);
}

TEST_F(RemoteHostTest, SavesInAFolderThatIsClosed) {
    std::filesystem::create_directory(at("closed"));
    SshServer::write(at("closed/a.txt"), "one");
    std::filesystem::permissions(at("closed"), std::filesystem::perms(0500));
    const auto saved = host->save(at("closed/a.txt"), Text("two"), {}, std::nullopt);
    std::filesystem::permissions(at("closed"), std::filesystem::perms(0700));
    EXPECT_TRUE(saved) << saved.error().detail;
    EXPECT_EQ(SshServer::read(at("closed/a.txt")), "two");
}

TEST_F(RemoteHostTest, SaysWhatIsNotAllowed) {
    if (::geteuid() == 0) {
        GTEST_SKIP() << "nothing is forbidden for root";
    }
    SshServer::write(at("a.txt"), "one");
    std::filesystem::permissions(at("a.txt"), std::filesystem::perms(0400));
    const auto saved = host->save(at("a.txt"), Text("two"), {}, std::nullopt);
    ASSERT_FALSE(saved);
    EXPECT_EQ(saved.error().kind, Kind::NoPermission);
    std::filesystem::permissions(at("a.txt"), std::filesystem::perms(0));
    EXPECT_EQ(host->load(at("a.txt")).error().kind, Kind::NoPermission);
}

TEST_F(RemoteHostTest, TellsWhatAFileIs) {
    std::filesystem::create_directory(at("folder"));
    EXPECT_EQ(host->load(at("folder"))->kind, RemoteFile::Kind::Folder);
    SshServer::write(at("binary"), std::string("\x7F"
                                               "ELF\0\0\0\1\0\0\0",
                                               11));
    EXPECT_EQ(host->load(at("binary"))->kind, RemoteFile::Kind::Binary);
    ::mkfifo(at("pipe").c_str(), 0600);
    EXPECT_EQ(host->load(at("pipe")).error().kind, Kind::Failed);
}

TEST_F(RemoteHostTest, ManyBytesArriveInTheirOrder) {
    std::string big;
    while (big.size() < 9'000'000) {
        big += std::to_string(big.size()) + "\n";
    }
    SshServer::write(at("big.txt"), big);
    EXPECT_TRUE(text_of(host->load(at("big.txt"))) == big);
    big += "end";
    ASSERT_TRUE(host->save(at("big.txt"), Text(big), {}, std::nullopt));
    EXPECT_TRUE(SshServer::read(at("big.txt")) == big);
}

TEST_F(RemoteHostTest, ListsFolders) {
    std::filesystem::create_directories(at("b/deep"));
    std::filesystem::create_directories(at("node_modules/x"));
    std::filesystem::create_directories(at(".git"));
    std::filesystem::create_directory_symlink("b", at("link"));
    SshServer::write(at("a10"), "");
    SshServer::write(at("a9"), "");
    SshServer::write(at("b/deep/file"), "");
    const auto list = host->list(server.home().string());
    ASSERT_TRUE(list);
    EXPECT_EQ(*list, (std::vector<FolderEntry>{{"b", true, false},
                                               {"link", true, true},
                                               {"node_modules", true, false},
                                               {"a9", false, false},
                                               {"a10", false, false}}));
    const auto index = host->index(server.home().string(), 100);
    ASSERT_TRUE(index);
    EXPECT_EQ(index->entries, (std::vector<FolderIndex::Entry>{{"b", true},
                                                               {"b/deep", true},
                                                               {"b/deep/file", false},
                                                               {"node_modules", true},
                                                               {"a9", false},
                                                               {"a10", false},
                                                               {"link", false}}));
    EXPECT_FALSE(index->more);
    EXPECT_TRUE(host->index(server.home().string(), 2)->more);
    EXPECT_EQ(host->list(at("none")).error().kind, Kind::NotFound);
}

TEST_F(RemoteHostTest, MakesAndRenamesFiles) {
    EXPECT_TRUE(host->create(at("a")));
    EXPECT_FALSE(host->create(at("a")));
    EXPECT_TRUE(host->create(at("b")));
    EXPECT_FALSE(host->rename(at("a"), at("b")));
    EXPECT_TRUE(host->rename(at("a"), at("c")));
    EXPECT_TRUE(std::filesystem::exists(at("c")));
}

// ---------------------------------------------------------------- sign-in

TEST_F(RemoteHostTest, AsksAboutANewHost) {
    server.configure("StrictHostKeyChecking ask");
    make();
    const auto refused = host->connect();
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error().kind, Kind::Cancelled);
    ASSERT_EQ(questions().size(), 1U);
    EXPECT_EQ(questions()[0].kind, SshQuestion::Kind::NewHost);
    EXPECT_TRUE(questions()[0].fingerprint.starts_with("SHA256:"));
    EXPECT_FALSE(std::filesystem::exists(server.folder / "known"));

    will_answer({{.text = "yes"}});
    const auto accepted = host->connect();
    EXPECT_TRUE(accepted) << accepted.error().detail;
    make();
    forget_questions();
    EXPECT_TRUE(host->connect());
    EXPECT_TRUE(questions().empty());
}

TEST_F(RemoteHostTest, NeverConnectsIfTheKeyOfAHostChanged) {
    server.configure("StrictHostKeyChecking ask");
    make();
    will_answer({{.text = "yes"}});
    ASSERT_TRUE(host->connect());
    const std::string known = SshServer::read(server.folder / "known");
    const std::string other = SshServer::read(server.folder / "key.pub");
    SshServer::write(server.folder / "known", known.substr(0, known.find(" ") + 1) + other);
    make();
    forget_questions();
    will_answer({{.text = "yes"}});
    const auto refused = host->connect();
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error().kind, Kind::HostKeyChanged);
    EXPECT_TRUE(questions().empty());
}

TEST_F(RemoteHostTest, AsksForAPassphraseAndKeepsOnlyARightOne) {
    server.configure("StrictHostKeyChecking no", "locked_key");
    make();
    will_answer({{.text = "wrong", .keep = true}, {.text = "sesame", .keep = true}});
    const auto open = host->connect();
    ASSERT_TRUE(open) << open.error().detail;
    ASSERT_EQ(questions().size(), 2U);
    EXPECT_EQ(questions()[1].kind, SshQuestion::Kind::Passphrase);
    const std::string key = (server.folder / "locked_key").string();
    EXPECT_EQ(kept(), (std::map<std::string, std::string>{{key, "sesame"}}));
    // The next time, nobody has to answer.
    make();
    forget_questions();
    EXPECT_TRUE(host->connect());
    EXPECT_TRUE(questions().empty());
    // One that is wrong by now leads to the question.
    keep(key, "old");
    make();
    will_answer({{.text = "sesame"}});
    EXPECT_TRUE(host->connect());
    EXPECT_EQ(questions().size(), 1U);
    EXPECT_EQ(kept()[key], "old");
}

TEST_F(RemoteHostTest, KeepsNothingAfterTheLastTry) {
    const std::string ask = "answer=$(\"$SSH_ASKPASS\" \"me@box's password: \") || exit 255\n";
    replace_ssh(ask + ask + ask + serve);
    will_answer(
        {{.text = "a", .keep = true}, {.text = "b", .keep = true}, {.text = "c", .keep = true}});
    EXPECT_TRUE(host->connect());
    EXPECT_TRUE(kept().empty());
}

TEST_F(RemoteHostTest, RemembersAPasswordUntilOrdQuits) {
    replace_ssh("answer=$(\"$SSH_ASKPASS\" \"me@box's password: \") || exit 255\n"
                "code=$(\"$SSH_ASKPASS\" \"(me@box) Verification code: \") || exit 255\n"
                "[ $answer$code = secret123 ] || exit 255\n" +
                std::string(serve));
    will_answer({{.text = "secret"}, {.text = "123", .keep = true}});
    ASSERT_TRUE(host->connect());
    EXPECT_TRUE(kept().empty());
    host->cancel(); // The connection ends.
    forget_questions();
    will_answer({{.text = "123"}});
    EXPECT_TRUE(host->connect());
    ASSERT_EQ(questions().size(), 1U); // a new code, but no password
    EXPECT_EQ(questions()[0].kind, SshQuestion::Kind::Code);
}

TEST_F(RemoteHostTest, CancelEndsAConnectionThatHangs) {
    replace_ssh("sleep 60\n");
    std::jthread later([this] {
        std::this_thread::sleep_for(200ms);
        host->cancel();
    });
    const auto begin = std::chrono::steady_clock::now();
    EXPECT_EQ(host->connect().error().kind, Kind::Cancelled);
    EXPECT_LT(std::chrono::steady_clock::now() - begin, 5s);
}

TEST_F(RemoteHostTest, SaysWhyItCannotConnect) {
    server.configure("StrictHostKeyChecking no", "host_key");
    make();
    EXPECT_EQ(host->connect().error().kind, Kind::SignIn);
    server.stop();
    make();
    const auto error = host->connect();
    EXPECT_EQ(error.error().kind, Kind::Unreachable);
    EXPECT_NE(error.error().detail.find("refused"), std::string::npos) << error.error().detail;
}

TEST_F(RemoteHostTest, ConnectsAgainAfterTheConnectionWasLost) {
    SshServer::write(at("a.txt"), "one");
    ASSERT_TRUE(host->load(at("a.txt")));
    EXPECT_TRUE(host->connected());
    host->cancel();
    EXPECT_EQ(text_of(host->load(at("a.txt"))), "one");
}

// ---------------------------------------------------------------- sudo

TEST_F(RemoteHostTest, SudoOpensAndSavesWhatIsClosed) {
    SshServer::write(at("a.txt"), "secret");
    std::filesystem::permissions(at("a.txt"), std::filesystem::perms(0));
    will_answer({{.text = "wrong"}, {.text = "admin", .keep = true}});
    const auto file = host->load(at("a.txt"), true);
    if (!file && file.error().detail.contains("unshare")) {
        GTEST_SKIP() << "no user namespaces";
    }
    ASSERT_TRUE(file) << file.error().detail;
    EXPECT_EQ(text_of(file), "secret");
    ASSERT_EQ(questions().size(), 2U);
    EXPECT_EQ(questions()[0].kind, SshQuestion::Kind::Sudo);
    EXPECT_EQ(questions()[0].text, "");
    EXPECT_EQ(questions()[1].text, "again");
    EXPECT_TRUE(kept().empty());
    EXPECT_TRUE(host->save(at("a.txt"), Text("new"), {}, file->content.stamp, true));
    EXPECT_EQ(std::filesystem::status(at("a.txt")).permissions(), std::filesystem::perms(0));
    std::filesystem::permissions(at("a.txt"), std::filesystem::perms(0600));
    EXPECT_EQ(SshServer::read(at("a.txt")), "new");
    EXPECT_EQ(questions().size(), 2U); // once for all files
}

TEST_F(RemoteHostTest, SaysThatSudoIsNotAllowed) {
    SshServer::write(server.folder / "no-sudo", "");
    const auto file = host->load(at("a.txt"), true);
    ASSERT_FALSE(file);
    EXPECT_EQ(file.error().kind, Kind::NoSudo);
    EXPECT_NE(file.error().detail.find("sudoers"), std::string::npos);
    EXPECT_TRUE(host->connected());
}

// ---------------------------------------------------------------- tail

std::string content_of(int descriptor) {
    std::string text(static_cast<std::size_t>(::lseek(descriptor, 0, SEEK_END)), '\0');
    EXPECT_EQ(::pread(descriptor, text.data(), text.size(), 0), static_cast<ssize_t>(text.size()));
    return text;
}

TEST_F(RemoteHostTest, FollowsALog) {
    const int copy = ::memfd_create("copy", MFD_CLOEXEC);
    RemoteTail tail(at("log"), false, false, ::dup(copy));
    const auto step = [&] {
        const auto state = tail.step(*host, 5s);
        EXPECT_TRUE(state) << state.error().detail;
        return state.value_or(RemoteTail::State{});
    };
    const auto append = [&](const char* text) { std::ofstream(at("log"), std::ios::app) << text; };
    append("one\n");
    EXPECT_EQ(step().size, 4U);
    append("two\n");
    EXPECT_EQ(step().missing, 0U);
    EXPECT_EQ(content_of(copy), "one\ntwo\n");
    // Another file takes the name.
    append("three\n");
    std::filesystem::rename(at("log"), at("log.1"));
    append("four\n");
    step();
    step();
    EXPECT_EQ(content_of(copy), "one\ntwo\nthree\nfour\n");
    // The connection goes away for a while.
    host->cancel();
    append("five\n");
    step();
    EXPECT_EQ(content_of(copy), "one\ntwo\nthree\nfour\nfive\n");
    // The program empties the file.
    SshServer::write(at("log"), "six\n");
    step();
    step();
    EXPECT_EQ(content_of(copy), "one\ntwo\nthree\nfour\nfive\nsix\n");
    ::close(copy);
}

TEST_F(RemoteHostTest, ShowsTheEndOfALargeFile) {
    std::string big;
    while (big.size() < 12'000'000) {
        big += "line " + std::to_string(big.size()) + "\n";
    }
    SshServer::write(at("big.log"), big);
    const int copy = ::memfd_create("copy", MFD_CLOEXEC);
    RemoteTail end(at("big.log"), false, false, ::dup(copy));
    RemoteTail::State state{.size = 0, .missing = 1, .cut = false};
    for (int i = 0; i < 1000 && state.missing > 0; ++i) {
        state = end.step(*host, 20ms).value();
    }
    EXPECT_TRUE(state.cut);
    const std::string text = content_of(copy);
    EXPECT_TRUE(text.starts_with("line ")) << text.substr(0, 20);
    EXPECT_TRUE(big.ends_with(text));
    EXPECT_GT(text.size(), 9'999'000U);
    ::close(copy);
}

} // namespace
} // namespace ord
