// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/command_line.h"

#include <QObject>
#include <QSocketNotifier>

#include <functional>
#include <memory>
#include <unistd.h>
#include <utility>

namespace ord {

// A file descriptor that closes itself.
class Descriptor {
public:
    Descriptor() = default;
    explicit Descriptor(int descriptor) : value_(descriptor) {}
    ~Descriptor() { reset(); }
    Descriptor(Descriptor&& other) noexcept : value_(std::exchange(other.value_, -1)) {}
    Descriptor& operator=(Descriptor&& other) noexcept {
        std::swap(value_, other.value_);
        return *this;
    }
    Descriptor(const Descriptor&) = delete;
    Descriptor& operator=(const Descriptor&) = delete;

    explicit operator bool() const { return value_ >= 0; }
    int get() const { return value_; }
    void reset() {
        if (value_ >= 0) {
            ::close(std::exchange(value_, -1));
        }
    }

private:
    int value_ = -1;
};

// The command that asked for some files. The last owner of a shared pointer to it tells the
// command that the tabs are closed. If the program crashes, the command sees an error.
class Caller {
public:
    explicit Caller(Descriptor connection) : connection_(std::move(connection)) {}
    ~Caller();
    Caller(const Caller&) = delete;
    Caller& operator=(const Caller&) = delete;
    // The files are open.
    void opened() const;
    // The system ends the program. The user did not close the files, so the commands that wait
    // must not go on as if they did.
    static void stopAnswers() { stopped_ = true; }

private:
    static inline bool stopped_ = false;
    Descriptor connection_;
};

// Waits for the answers to a request. Returns the exit code of the command, or nothing if the
// program ended before it opened the files.
std::optional<int> wait_for_answer(int connection, bool until_closed);

// The Ord that runs for a display. Others give it their files through a socket in the private
// folder of the user. Everything but listen() works without Qt.
class Instance {
public:
    // The usual place, or empty if there is no private folder.
    static std::filesystem::path default_socket();

    // Gives the request to the Ord that runs, and waits as long as it says. Returns the exit
    // code, or nothing if no Ord runs.
    static std::optional<int> forward(const std::filesystem::path& socket,
                                      const OpenRequest& request);
    // Makes this process the one that runs. Null if another one was faster.
    static std::unique_ptr<Instance> claim(const std::filesystem::path& socket);

    ~Instance();
    Instance(const Instance&) = delete;
    Instance& operator=(const Instance&) = delete;

    using Open = std::function<void(const OpenRequest&, std::shared_ptr<Caller>)>;
    void listen(Open open);
    // For the other process after a fork: this one is no longer the owner.
    void leave() { owner_ = false; }

private:
    Instance(std::filesystem::path socket, Descriptor lock, Descriptor listener)
        : socket_(std::move(socket)), lock_(std::move(lock)), listener_(std::move(listener)) {}
    void accept();

    std::filesystem::path socket_;
    Descriptor lock_;
    Descriptor listener_;
    bool owner_ = true;
    Open open_;
    std::unique_ptr<QSocketNotifier> notifier_;
    QObject connections_; // the parent of the notifiers of connections
};

} // namespace ord
