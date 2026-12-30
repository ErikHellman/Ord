// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
// A private sshd on this computer, as the normal user, with keys that only live as long as a test.
#pragma once

#include "core/remote_host.h"

#include <arpa/inet.h>
#include <array>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <netinet/in.h>
#include <optional>
#include <spawn.h>
#include <string>
#include <sys/socket.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace ord::test {

class SshServer {
public:
    // `options` are those of the server for files.
    explicit SshServer(const std::string& options = {}) {
        for (const char* place : {"/usr/bin/sshd", "/usr/sbin/sshd"}) {
            if (std::filesystem::exists(place)) {
                program_ = place;
            }
        }
        for (const char* place : {"/usr/lib/ssh/sftp-server", "/usr/libexec/openssh/sftp-server",
                                  "/usr/lib/openssh/sftp-server"}) {
            if (std::filesystem::exists(place)) {
                files_ = place;
            }
        }
        std::string name = "/tmp/ord-sshd-XXXXXX"; // short, because sockets are in it
        if (program_.empty() || files_.empty() || mkdtemp(name.data()) == nullptr) {
            return;
        }
        folder = name;
        std::filesystem::create_directories(home());
        std::filesystem::create_directories(folder / "bin");
        std::filesystem::create_directories(folder / "run");
        run({"ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-f", (folder / "host_key").string()});
        run({"ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-f", (folder / "key").string()});
        run({"ssh-keygen", "-q", "-t", "ed25519", "-N", "sesame", "-f",
             (folder / "locked_key").string()});
        write(folder / "authorized", read(folder / "key.pub") + read(folder / "locked_key.pub"));
        port_ = free_port();
        // In place of sudo: a user namespace gives the rights over files that chmod has closed.
        write(folder / "bin/sudo",
              "#!/bin/sh\n"
              "[ -e " +
                  (folder / "no-sudo").string() +
                  " ] && "
                  "{ echo 'tester is not in the sudoers file.' >&2; exit 1; }\n"
                  "shift; shift; prompt=$1; shift\n"
                  "for i in 1 2 3; do printf %s \"$prompt\" >&2; read -r word\n"
                  "[ \"$word\" = admin ] && exec unshare -r \"$@\"\n"
                  "echo 'Sorry, try again.' >&2; done; exit 1\n");
        std::filesystem::permissions(folder / "bin/sudo", std::filesystem::perms::owner_all);
        write(folder / "sshd_config",
              "ListenAddress 127.0.0.1\nPort " + std::to_string(port_) + "\nHostKey " +
                  (folder / "host_key").string() + "\nAuthorizedKeysFile " +
                  (folder / "authorized").string() +
                  "\nPidFile none\nStrictModes no\nUsePAM no\nPasswordAuthentication no\n"
                  "KbdInteractiveAuthentication no\nSubsystem sftp " +
                  files_ + options + " -d " + home().string() +
                  "\nSetEnv PATH=" + (folder / "bin").string() + ":/usr/bin:/bin\n");
        configure("StrictHostKeyChecking no");
        start();
    }
    ~SshServer() {
        stop();
        if (!folder.empty()) {
            std::error_code ignored;
            std::filesystem::remove_all(folder, ignored);
        }
    }
    SshServer(const SshServer&) = delete;
    SshServer& operator=(const SshServer&) = delete;

    bool works() const { return server_ > 0; }

    void start() {
        server_ = spawn({"setpriv", "--pdeathsig", "TERM", program_, "-D", "-e", "-f",
                         (folder / "sshd_config").string()});
        for (int i = 0; i < 100 && !answers(); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    }
    void stop() {
        if (server_ > 0) {
            kill(server_, SIGTERM);
            waitpid(server_, nullptr, 0);
            server_ = -1;
        }
    }
    // The configuration of the user: the host "box" is this server.
    void configure(const std::string& more, const std::string& key = "key") const {
        write(folder / "config", "Host box\n  HostName 127.0.0.1\n  Port " + std::to_string(port_) +
                                     "\n  IdentityFile " + (folder / key).string() +
                                     "\n  IdentitiesOnly yes\n  IdentityAgent none\n"
                                     "  GlobalKnownHostsFile /dev/null\n  UserKnownHostsFile " +
                                     (folder / "known").string() + "\n  LogLevel INFO\n  " + more +
                                     "\n");
    }
    SshTools tools(const char* askpass) const {
        return {.ssh = {"ssh", "-F", (folder / "config").string()},
                .askpass = askpass,
                .runtime = folder / "run"};
    }

    std::filesystem::path home() const { return folder / "home"; }
    static void write(const std::filesystem::path& file, const std::string& text) {
        std::ofstream(file, std::ios::binary) << text;
    }
    static std::string read(const std::filesystem::path& file) {
        std::ifstream in(file, std::ios::binary);
        return {std::istreambuf_iterator<char>(in), {}};
    }

    std::filesystem::path folder;

private:
    static pid_t spawn(std::vector<std::string> words) {
        std::vector<char*> arguments;
        for (std::string& word : words) {
            arguments.push_back(word.data());
        }
        arguments.push_back(nullptr);
        posix_spawn_file_actions_t actions;
        posix_spawn_file_actions_init(&actions);
        posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
        posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
        pid_t child = -1;
        posix_spawnp(&child, arguments[0], &actions, nullptr, arguments.data(), environ);
        posix_spawn_file_actions_destroy(&actions);
        return child;
    }
    static void run(const std::vector<std::string>& words) { waitpid(spawn(words), nullptr, 0); }

    sockaddr_in address() const {
        sockaddr_in result{};
        result.sin_family = AF_INET;
        result.sin_port = htons(static_cast<std::uint16_t>(port_));
        result.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        return result;
    }
    static int free_port() {
        const int probe = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in any{};
        any.sin_family = AF_INET;
        any.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        socklen_t size = sizeof(any);
        bind(probe, reinterpret_cast<sockaddr*>(&any), size);
        getsockname(probe, reinterpret_cast<sockaddr*>(&any), &size);
        close(probe);
        return ntohs(any.sin_port);
    }
    bool answers() const {
        const int probe = socket(AF_INET, SOCK_STREAM, 0);
        const sockaddr_in where = address();
        const bool right =
            connect(probe, reinterpret_cast<const sockaddr*>(&where), sizeof(where)) == 0;
        close(probe);
        return right;
    }

    std::string program_;
    std::string files_;
    int port_ = 0;
    pid_t server_ = -1;
};

} // namespace ord::test
