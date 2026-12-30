// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <atomic>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

namespace ord {

// What ssh asks the user, from its own words.
struct SshQuestion {
    enum class Kind : std::uint8_t {
        NewHost,    // Is this fingerprint right? Yes or no.
        Password,   // of the user on the host
        Passphrase, // of a key
        Code,       // something that is right only once
        Confirm,    // yes or no
        Notice,     // Nothing to answer, for example "touch your key"
        Sudo        // the password for sudo on the host
    };
    Kind kind = Kind::Code;
    std::string text;        // what ssh wrote, without its last ": "
    std::string subject;     // the key file, or "user@host"
    std::string fingerprint; // SHA256:… of a new host
    std::string key_type;    // ED25519
    bool operator==(const SshQuestion&) const = default;

    // Only these can be kept.
    bool can_keep() const { return kind == Kind::Password || kind == Kind::Passphrase; }
};
// `hint` is what ssh puts in SSH_ASKPASS_PROMPT.
SshQuestion read_ssh_question(std::string_view prompt, std::string_view hint);

// Waits for the small programs that ssh starts to ask something. It is on a socket in a folder that
// only this user can enter.
class SshAskServer {
public:
    // Gives the answer, or nothing if the user cancels. `gone` tells that ssh does not wait any
    // more. A notice waits until then.
    using Answer = std::function<std::optional<std::string>(const SshQuestion& question,
                                                            const std::function<bool()>& gone)>;

    SshAskServer(const std::filesystem::path& socket, Answer answer);
    ~SshAskServer();
    SshAskServer(const SshAskServer&) = delete;
    SshAskServer& operator=(const SshAskServer&) = delete;

    bool works() const { return listener_ >= 0; }

private:
    void serve(const std::stop_token& stop) const;

    Answer answer_;
    int listener_ = -1;
    std::jthread thread_;
};

// The other end: the whole work of the program ord-askpass. Gives its exit code.
int ask_through_socket(const char* socket, std::string_view prompt, std::string_view hint);

} // namespace ord
