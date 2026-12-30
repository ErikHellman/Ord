// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/file.h"
#include "core/folder.h"
#include "core/sftp.h"
#include "core/ssh_question.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <sys/types.h>
#include <vector>

namespace ord {

struct RemoteError {
    enum class Kind : std::uint8_t {
        Cancelled,      // by the user
        SignIn,         // The host does not accept the user.
        HostKeyChanged, // It can be another host.
        Unreachable,
        NoSftp,
        Lost, // the connection, in the middle of something
        NoSudo,
        NoPermission,
        NotFound,
        ChangedOnHost,
        Unencodable,
        Failed
    };
    Kind kind = Kind::Failed;
    std::string detail;     // what ssh or the host wrote
    std::size_t offset = 0; // for Unencodable
};
template <typename Value>
using RemoteResult = std::expected<Value, RemoteError>;

struct RemoteFile {
    enum class Kind : std::uint8_t { Text, Binary, Large, Folder, Missing };
    Kind kind = Kind::Missing;
    std::string path; // with the home folder in place of "~"
    FileContent content;
    std::uint64_t size = 0;
};

// The programs and folders that a connection needs
struct SshTools {
    std::vector<std::string> ssh = {"ssh"}; // and arguments, for tests
    std::filesystem::path askpass;
    std::filesystem::path runtime; // short, and only for this user
};

// A program with its input and output on a socket. What it writes as errors is kept.
class SshProcess {
public:
    SshProcess(std::vector<std::string> words, const std::vector<std::string>& environment);
    ~SshProcess();
    SshProcess(const SshProcess&) = delete;
    SshProcess& operator=(const SshProcess&) = delete;

    bool send(std::string_view bytes) const;
    bool receive(std::span<char> bytes) const; // all of them
    std::string receive_all() const;
    // What is there now, at most after this time. Nothing at the end.
    std::optional<std::string> receive_some(std::chrono::milliseconds wait) const;
    void end_input() const;
    bool alive() const; // The other end still listens.
    void stop() const;  // from any thread: all functions above return
    std::string errors() const;

private:
    pid_t child_ = -1;
    int socket_ = -1;
    int errors_ = -1;
};

// The files of a host that `ssh` can reach. Connects at the first use, and again after the
// connection was lost. All functions wait, so they are for a background thread; they run one after
// another.
class RemoteHost {
public:
    struct Reply {
        std::string text; // "yes" for a question without a field
        bool keep = false;
    };
    // How a connection talks with the user. All run on other threads.
    struct User {
        std::function<std::optional<Reply>(const SshQuestion& question,
                                           const std::function<bool()>& gone)>
            ask;
        // The passwords of the desktop. Can be empty.
        std::function<std::optional<std::string>(const SshQuestion&)> find;
        std::function<void(const SshQuestion&, const std::string& secret)> keep;
    };

    RemoteHost(std::string name, SshTools tools, User user);
    ~RemoteHost();
    RemoteHost(const RemoteHost&) = delete;
    RemoteHost& operator=(const RemoteHost&) = delete;

    const std::string& name() const { return name_; }
    RemoteResult<void> connect(bool sudo = false);
    // For any thread. Does not wait.
    bool connected() const { return connected_.load(); }
    // Ends what runs now, from any thread. Also a connection that is not complete.
    void cancel();
    // The same, and nothing starts any more.
    void close();
    // No tab needs the rights of the administrator any more.
    void end_sudo();

    RemoteResult<std::string> real_path(const std::string& path);
    RemoteResult<RemoteFile> load(const std::string& path, bool sudo = false);
    RemoteResult<FileStamp> stamp(const std::string& path, bool sudo = false);
    // Writes a new file beside the old one, which it then replaces. If that would change the
    // owner or break a link, the host copies the new content into the old file.
    RemoteResult<FileStamp> save(const std::string& path, const Text& text, TextFormat format,
                                 const std::optional<FileStamp>& expected, bool sudo = false);
    RemoteResult<std::vector<FolderEntry>> list(const std::string& folder);
    RemoteResult<FolderIndex> index(const std::string& folder, std::size_t limit,
                                    const std::stop_token& stop = {});
    RemoteResult<void> create(const std::string& file);
    RemoteResult<void> rename(const std::string& from, const std::string& to);

    // For RemoteTail: runs `use` with a connection. The number changes with each new connection.
    RemoteResult<void> with(bool sudo,
                            const std::function<SftpResult<void>(Sftp&, std::uint64_t)>& use);

private:
    struct Channel {
        std::shared_ptr<SshProcess> process;
        std::unique_ptr<Sftp> sftp;
        std::uint64_t number = 0;
    };
    struct Given {
        SshQuestion question;
        std::string text;
        int attempt = 0;
        bool keep = false;
    };
    void read_settings();
    std::shared_ptr<SshProcess> start(const std::vector<std::string>& options,
                                      const std::vector<std::string>& command);
    std::optional<std::string> answer(const SshQuestion& question,
                                      const std::function<bool()>& gone);
    RemoteResult<Channel*> channel(bool sudo);
    RemoteError why(const SshProcess& process) const;
    RemoteError map(const SftpError& error, const Channel& channel) const;
    void drop(Channel& channel);
    void track(const std::shared_ptr<SshProcess>& process);
    bool run_script(const std::string& script);
    SftpResult<FileStamp> write(Sftp& sftp, const std::string& path, std::string_view bytes,
                                const std::optional<FileStamp>& expected, bool& changed);
    SftpResult<void> copy_into(Sftp& sftp, const std::string& from, const std::string& to,
                               std::string_view bytes, bool& keep_copy);

    std::string name_;
    SshTools tools_;
    User user_;
    std::filesystem::path folder_; // for the sockets
    std::unique_ptr<SshAskServer> server_;

    std::mutex mutex_; // for all below, while something runs
    std::vector<std::string> options_;
    bool settings_read_ = false;
    int most_attempts_ = 3;
    Channel files_;
    Channel sudo_;
    std::uint64_t connections_ = 0;

    std::mutex answers_mutex_;
    std::map<std::string, Given> given_;       // in this connection
    std::map<std::string, std::string> known_; // that were right

    std::mutex running_mutex_;
    std::vector<std::weak_ptr<SshProcess>> running_;
    std::atomic<bool> cancelled_ = false;
    std::atomic<bool> connected_ = false;
    std::atomic<bool> closed_ = false;
};

// The end of a file on a host, or all of it, in a file on this computer. Follows what the host
// adds, also after another file has taken the name, as logs do.
class RemoteTail {
public:
    static constexpr std::uint64_t shown = 10'000'000;

    // `copy` is the descriptor of an empty file, which this object closes.
    RemoteTail(std::string path, bool sudo, bool whole, int copy)
        : path_(std::move(path)), sudo_(sudo), whole_(whole), copy_(copy) {}
    ~RemoteTail();
    RemoteTail(const RemoteTail&) = delete;
    RemoteTail& operator=(const RemoteTail&) = delete;

    struct State {
        std::uint64_t size = 0;    // of the file on the host
        std::uint64_t missing = 0; // of it, here
        bool cut = false;          // The start is not here.
        std::uint64_t begin = 0;   // The first byte of the copy has this place in the file.
    };
    // Copies what is new, for at most this time.
    RemoteResult<State> step(RemoteHost& host, std::chrono::milliseconds time);

private:
    SftpResult<void> find_place(Sftp& sftp);
    SftpResult<void> pull(Sftp& sftp, std::chrono::steady_clock::time_point end);

    std::string path_;
    bool sudo_;
    bool whole_;
    int copy_;
    std::uint64_t copied_ = 0; // bytes in the copy
    std::uint64_t connection_ = 0;
    Sftp::Handle handle_;
    std::uint64_t offset_ = 0;
    std::uint64_t size_ = 0;
    std::string last_; // the last bytes, to know the file again
    bool started_ = false;
    bool in_first_line_ = false; // of which the start is not here
    bool cut_ = false;
    std::uint64_t begin_ = 0;
    int write_error_ = 0;
};

} // namespace ord
