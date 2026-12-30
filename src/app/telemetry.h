// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/crash_guard.h"
#include "core/vaka.h"
#include "count_use.h"
#include "instance.h"
#include "worker.h"

#include <QObject>
#include <QTimer>
#include <QtQmlIntegration/qqmlintegration.h>

#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>

class QJSEngine;
class QQmlEngine;

namespace ord {

class Settings;

// Crash reports and usage counts for Vaka. Each has a switch in the settings. Nothing is sent
// before the user has seen the notice about it. docs/privacy.md says what is in them.
//
// A build without a key has no `sender`: it writes nothing, counts nothing and catches no crash.
class Telemetry : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool available READ available CONSTANT FINAL)
    // The notice is on the screen until the user has read it.
    Q_PROPERTY(bool noticeWanted READ noticeWanted NOTIFY noticeChanged FINAL)

public:
    using Send = std::function<void(const std::string& body, std::function<void(int status)> then)>;
    struct Setup {
        std::filesystem::path folder; // for what waits
        std::string release;
        std::string environment;
        std::string package;
        std::function<Send()> sender; // Makes it at the first batch. Empty: not available.
        std::chrono::milliseconds first = std::chrono::seconds(8); // after the launch
        std::chrono::milliseconds read = std::chrono::seconds(30); // the first notice
        std::chrono::milliseconds pause = std::chrono::minutes(1); // between batches, at least
        std::chrono::milliseconds freeze = std::chrono::seconds(2);
    };
    // That of this build
    static Setup setup();

    // Catches crashes from now on, and counts from now on.
    Telemetry(Settings& settings, Setup setup);
    ~Telemetry() override;
    static Telemetry* create(QQmlEngine* engine, QJSEngine* script);

    bool available() const { return static_cast<bool>(setup_.sender); }
    bool noticeWanted() const;
    // It is on the screen now.
    Q_INVOKABLE void noticeShown();
    Q_INVOKABLE void noticeRead();
    // Another random number for this installation
    Q_INVOKABLE void renew();

    // After the first frame: reads what waits, and sends it a bit later.
    void begin();
    // The program ends. Waits at most this time for the last batch. False if that is still on its
    // way, and the end of its thread can take long.
    bool finish(std::chrono::milliseconds most = std::chrono::milliseconds(300));

    // Each event is work for the thread. With GLib, the event loop tells that it is awake only
    // after the work is done.
    bool eventFilter(QObject* object, QEvent* event) override;

Q_SIGNALS:
    void noticeChanged();
    void batchDone(); // sent or not

private:
    using Clock = std::chrono::steady_clock;
    struct Waiting { // on the disk
        std::shared_ptr<Descriptor> lock;
        std::string install;
        std::string queue;
        std::vector<std::filesystem::path> files; // of the reports
        std::vector<std::string> reports;
        std::chrono::milliseconds since{}; // the last batch
        std::string system;
        std::string system_version;
    };
    struct Counted {
        VakaItem::Kind kind;
        std::function<std::string(const VakaSource& source)> json;
    };
    static Waiting read(const std::filesystem::path& folder);
    void take(const Waiting& waiting);
    void count(std::string_view event, const UsageValues& values);
    void add(VakaItem::Kind kind, std::function<std::string(const VakaSource& source)> json);
    void applySwitches();
    void switchCrashes();
    void switchUsage();
    void startSession();
    void countLaunch();
    void watchFreezes();
    std::filesystem::path freezeFile();
    void newInstall();
    // Then removes these files, whose reports are in the queue.
    void save(std::vector<std::filesystem::path> done = {});
    bool maySend() const;
    void plan();
    void sendBatch();
    void sent(const std::vector<VakaItem>& items, int status);

    Settings& settings_;
    Setup setup_;
    VakaSource source_;
    VakaTime started_;
    bool crashes_ = false; // the switches
    bool usage_ = false;
    bool begun_ = false;
    bool ready_ = false;         // The folder is read.
    std::vector<Counted> early_; // before that
    VakaQueue queue_;
    std::shared_ptr<Descriptor> lock_; // Only one program at a time keeps the queue.
    bool stopped_ = false;
    bool sending_ = false;
    int failures_ = 0;
    std::size_t most_ = VakaQueue::most_in_batch;
    Clock::time_point start_;                             // Not before that, except at the end
    Clock::time_point next_;                              // one batch a minute
    Clock::time_point notice_ = Clock::time_point::max(); // The user had time to read it.
    QTimer timer_;
    Send send_;
    std::unique_ptr<FreezeWatch> freezes_;
    UsageNames names_;
    Worker worker_; // the last member, because its tasks use the others
};

} // namespace ord
