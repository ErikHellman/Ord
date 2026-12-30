// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "telemetry.h"

#include "commands.h"
#include "help.h"
#include "settings.h"

#include "core/file.h"
#include "core/recovery.h"

#ifdef ORD_VAKA_KEY
#include "startup_trace.h"
#include "vaka_sender.h"
#endif

#include <QAbstractEventDispatcher>
#include <QCoreApplication>
#include <QEventLoop>
#include <QGuiApplication>
#include <QJSEngine>
#include <QPointer>
#include <QSysInfo>
#include <QUuid>

#include <algorithm>
#include <csignal>
#include <fcntl.h>
#include <fstream>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <utility>

namespace ord {

using namespace Qt::StringLiterals;
namespace fs = std::filesystem;

namespace {

using Kind = VakaItem::Kind;

Telemetry* the_telemetry = nullptr;

VakaTime now() {
    return std::chrono::time_point_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now());
}

std::string new_id() {
    return QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
}

std::string bytes_of(const fs::path& file) {
    const auto content = load_bytes(file);
    return content ? content->str() : std::string();
}

// A crash leaves the old file or the new one. Only for this user.
void write(const fs::path& file, std::string_view bytes) {
    const fs::path next = file.string() + ".new";
    std::error_code error;
    {
        std::ofstream out(next, std::ios::binary | std::ios::trunc);
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        if (!out.flush()) {
            fs::remove(next, error);
            return;
        }
    }
    fs::rename(next, file, error);
}

void make_private(const fs::path& folder) {
    std::error_code error;
    fs::create_directories(folder, error);
    fs::permissions(folder, fs::perms::owner_all, error);
}

bool is_report(const fs::path& file) {
    const std::string name = file.filename().string();
    return name.starts_with("crash-") || name.starts_with("freeze-");
}

std::vector<fs::path> reports_in(const fs::path& folder) {
    std::vector<fs::path> files;
    std::error_code error;
    for (auto entry = fs::directory_iterator(folder, error);
         !error && entry != fs::directory_iterator(); entry.increment(error)) {
        if (is_report(entry->path())) {
            files.push_back(entry->path());
        }
    }
    // A session that froze and then crashed has crashed, so that comes last.
    std::ranges::sort(files, std::greater());
    return files;
}

// Another Ord still writes this file, or can still go on after a freeze.
bool is_in_use(const CrashReport& report) {
    constexpr std::int64_t day = 86'400;
    const std::int64_t age =
        std::chrono::duration_cast<std::chrono::seconds>(now().time_since_epoch()).count() -
        report.time;
    return report.process > 0 && report.process != ::getpid() && age >= 0 && age < day &&
           ::kill(static_cast<pid_t>(report.process), 0) == 0;
}

// XDG_CURRENT_DESKTOP is a list such as "ubuntu:GNOME".
std::string desktop() {
    for (QStringView name : qEnvironmentVariable("XDG_CURRENT_DESKTOP").toLower().tokenize(u':')) {
        name = name.startsWith("x-"_L1) ? name.sliced(2) : name;
        for (const char* const known :
             {"gnome", "kde", "hyprland", "sway", "niri", "cosmic", "xfce", "cinnamon", "mate",
              "lxqt", "budgie", "pantheon", "unity", "river", "i3"}) {
            if (name == QLatin1StringView(known)) {
                return known;
            }
        }
    }
    return "other";
}

std::string_view session_type() {
    const QString platform = QGuiApplication::platformName();
    return platform.startsWith("wayland"_L1) ? "wayland" : platform == "xcb"_L1 ? "x11" : "other";
}

} // namespace

#ifdef ORD_VAKA_KEY

namespace {

// Tests of the whole program send to a server on this computer, and other measurements to nobody.
std::optional<QUrl> endpoint() {
#ifdef ORD_BENCH_HOOKS
    if (const QUrl test(qEnvironmentVariable("ORD_VAKA_TEST")); !test.isEmpty()) {
        return test.host() == "127.0.0.1"_L1 ? std::optional(test) : std::nullopt;
    }
    if (qEnvironmentVariableIsSet("ORD_BENCH") || qEnvironmentVariableIsSet("ORD_SCRIPT") ||
        trace::enabled()) {
        return std::nullopt;
    }
#endif
    return QUrl(QStringLiteral(ORD_VAKA_ENDPOINT));
}

} // namespace

Telemetry::Setup Telemetry::setup() {
    const std::optional<QUrl> to = endpoint();
    if (!to) {
        return {};
    }
    Setup setup{.folder = RecoveryStore::default_folder().parent_path() / "vaka",
                .release = ORD_VERSION,
                .environment = ORD_VAKA_ENVIRONMENT,
                .package = ORD_PACKAGE,
                .sender = [to = *to] {
                    const auto sender = std::make_shared<VakaSender>(to, ORD_VAKA_KEY, ORD_VERSION);
                    return Send([sender](const std::string& body, std::function<void(int)> then) {
                        sender->send(QByteArray::fromStdString(body), std::move(then));
                    });
                }};
#ifdef ORD_BENCH_HOOKS
    if (qEnvironmentVariableIsSet("ORD_VAKA_TEST")) { // No test waits a minute.
        setup.first = setup.read = setup.pause = std::chrono::milliseconds(50);
    }
#endif
    return setup;
}

#else

Telemetry::Setup Telemetry::setup() {
    return {};
}

#endif

Telemetry::Telemetry(Settings& settings, Setup setup)
    : settings_(settings), setup_(std::move(setup)), started_(now()) {
    the_telemetry = this;
    if (!available()) {
        return;
    }
    source_.release = setup_.release;
    source_.environment = setup_.environment;
    source_.session = new_id();
    timer_.setSingleShot(true);
    connect(&timer_, &QTimer::timeout, this, &Telemetry::sendBatch);
    connect(&settings_, &Settings::changed, this, &Telemetry::applySwitches);
    applySwitches();
}

Telemetry::~Telemetry() {
    if (the_telemetry == this) {
        the_telemetry = nullptr;
    }
    if (available()) {
        set_usage_sink({});
        CrashGuard::remove();
    }
}

Telemetry* Telemetry::create(QQmlEngine* /*engine*/, QJSEngine* /*script*/) {
    QJSEngine::setObjectOwnership(the_telemetry, QJSEngine::CppOwnership);
    return the_telemetry;
}

// ---------------------------------------------------------------- notice

bool Telemetry::noticeWanted() const {
    return available() && !settings_.privacyNoticeRead();
}

void Telemetry::noticeShown() {
    if (noticeWanted() && notice_ == Clock::time_point::max()) {
        notice_ = Clock::now() + setup_.read;
        plan();
    }
}

void Telemetry::noticeRead() {
    if (noticeWanted()) {
        settings_.setPrivacyNoticeRead();
        Q_EMIT noticeChanged();
        plan();
    }
}

// ---------------------------------------------------------------- switches

void Telemetry::applySwitches() {
    if (settings_.crashReports() != crashes_) {
        crashes_ = !crashes_;
        switchCrashes();
    }
    if (settings_.usageCounts() != usage_) {
        usage_ = !usage_;
        switchUsage();
    }
    if (ready_ && source_.install.empty() && (crashes_ || usage_)) {
        newInstall();
    }
}

void Telemetry::switchCrashes() {
    if (crashes_) {
        make_private(setup_.folder);
        CrashGuard::install(setup_.folder, source_.session, setup_.release);
        watchFreezes();
        return;
    }
    CrashGuard::remove();
    QCoreApplication::instance()->removeEventFilter(this);
    freezes_.reset();
    std::erase_if(early_, [](const Counted& each) { return each.kind == Kind::Crash; });
    queue_.drop(Kind::Crash);
    worker_.run([folder = setup_.folder] {
        std::error_code error;
        for (const fs::path& file : reports_in(folder)) {
            fs::remove(file, error);
        }
    });
    save();
}

void Telemetry::switchUsage() {
    if (usage_) {
        set_usage_sink(
            [this](std::string_view event, const UsageValues& values) { count(event, values); });
        startSession();
        return;
    }
    set_usage_sink({});
    std::erase_if(early_, [](const Counted& each) { return each.kind == Kind::Usage; });
    queue_.drop(Kind::Usage);
    save();
}

void Telemetry::startSession() {
    add(Kind::Usage, [started = started_, at = now()](const VakaSource& source) {
        return session_item(source, "ok", started, at);
    });
}

void Telemetry::newInstall() {
    source_.install = new_id();
    worker_.run([file = setup_.folder / "id", id = source_.install] {
        make_private(file.parent_path());
        write(file, id);
    });
}

void Telemetry::renew() {
    if (!ready_) {
        return;
    }
    newInstall();
    // The same session with both numbers would connect them.
    source_.session = new_id();
    started_ = now();
    if (crashes_) {
        CrashGuard::remove();
        CrashGuard::install(setup_.folder, source_.session, setup_.release);
    }
    if (usage_) {
        startSession();
    }
}

// ---------------------------------------------------------------- what is counted

void Telemetry::count(std::string_view event, const UsageValues& values) {
    if (names_.commands.empty()) {
        for (const Command& command : commands()) {
            names_.commands.emplace_back(command.name);
        }
    }
    if (names_.articles.empty() && event.starts_with("help")) { // They take a moment to read.
        for (const HelpArticle& article : HelpBook::instance().articles()) {
            names_.articles.push_back(article.id.toStdString());
        }
    }
    if (auto json = usage_values(event, values, names_)) {
        add(Kind::Usage,
            [name = std::string(event), json = std::move(*json), time = now()](
                const VakaSource& source) { return event_item(source, name, json, time); });
    }
}

void Telemetry::add(Kind kind, std::function<std::string(const VakaSource&)> json) {
    constexpr std::size_t most_early = 1000;
    if (ready_) {
        queue_.add(kind, json(source_));
        plan();
    } else if (early_.size() < most_early) {
        early_.push_back({.kind = kind, .json = std::move(json)});
    }
}

void Telemetry::countLaunch() {
    using Look = Settings::Appearance;
    using Wanted = Settings::Motion;
    const Look look = settings_.appearance();
    const Wanted motion = settings_.motion();
    count_use("launch", {{"color_theme", settings_.theme().toStdString()},
                         {"appearance", std::string(look == Look::Light  ? "light"
                                                    : look == Look::Dark ? "dark"
                                                                         : "system")},
                         {"motion", std::string(motion == Wanted::Full      ? "full"
                                                : motion == Wanted::Reduced ? "reduced"
                                                : motion == Wanted::Off     ? "off"
                                                                            : "system")},
                         {"wrap_lines", settings_.wrap()},
                         {"typing_animations", settings_.typingAnimations()},
                         {"custom_font", settings_.fontFamily() != "monospace"_L1},
                         {"text_scale", settings_.zoom()},
                         {"desktop", desktop()},
                         {"session", std::string(session_type())},
                         {"package", setup_.package.empty() ? "other" : setup_.package}});
}

// ---------------------------------------------------------------- freezes

fs::path Telemetry::freezeFile() {
    return setup_.folder / ("freeze-" + new_id());
}

bool Telemetry::eventFilter(QObject* /*object*/, QEvent* /*event*/) {
    if (freezes_ != nullptr) {
        freezes_->busy();
    }
    return false;
}

void Telemetry::watchFreezes() {
    if (!begun_ || !crashes_) {
        return;
    }
    QCoreApplication::instance()->installEventFilter(this);
    const auto file = std::make_shared<fs::path>(); // only the thread of the watcher uses it
    freezes_ = std::make_unique<FreezeWatch>(
        setup_.freeze,
        FreezeWatch::Then{.began =
                              [this, file](const std::string& report) {
                                  *file = freezeFile(); // for the case that it never ends
                                  write(*file, report);
                              },
                          .ended =
                              [this, file](const std::string& bytes) {
                                  QMetaObject::invokeMethod(this, [this, bytes, done = *file] {
                                      const auto report = read_crash_report(bytes);
                                      if (report && crashes_) {
                                          add(Kind::Crash, [report = *report,
                                                            id = new_id()](const auto& source) {
                                              return crash_item(source, report, id);
                                          });
                                      }
                                      save({done});
                                  });
                              }});
}

// ---------------------------------------------------------------- the folder

void Telemetry::begin() {
    if (!available() || std::exchange(begun_, true)) {
        return;
    }
    start_ = Clock::now() + setup_.first;
    source_.tags = {// Vaka hides the value of a tag with the name "session".
                    {"qt", qVersion()},
                    {"desktop", desktop()},
                    {"display", std::string(session_type())}};
    if (QAbstractEventDispatcher* const events = QAbstractEventDispatcher::instance()) {
        connect(
            events, &QAbstractEventDispatcher::awake, this,
            [this] {
                if (freezes_ != nullptr) {
                    freezes_->busy();
                }
            },
            Qt::DirectConnection);
        connect(
            events, &QAbstractEventDispatcher::aboutToBlock, this,
            [this] {
                if (freezes_ != nullptr) {
                    freezes_->idle();
                }
            },
            Qt::DirectConnection);
    }
    watchFreezes();
    countLaunch();
    if (!crashes_ && !usage_) {
        ready_ = true;
        return;
    }
    worker_.run([this, folder = setup_.folder] {
        QMetaObject::invokeMethod(this, [this, waiting = read(folder)] { take(waiting); });
    });
}

Telemetry::Waiting Telemetry::read(const fs::path& folder) {
    make_private(folder);
    Waiting waiting;
    waiting.system = QSysInfo::prettyProductName().toStdString();
    // "Fedora Linux 45 (Workstation Edition)" becomes the name and the number.
    waiting.system_version = QSysInfo::productVersion().toStdString();
    if (waiting.system_version == "unknown") {
        waiting.system_version.clear();
    } else if (const auto at = waiting.system.find(" " + waiting.system_version);
               at != std::string::npos) {
        waiting.system.resize(at);
    }
    waiting.install = bytes_of(folder / "id");
    if (QUuid::fromString(QString::fromStdString(waiting.install)).isNull()) {
        waiting.install.clear();
    }
    const int lock =
        ::open((folder / "lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600); // NOLINT(*-vararg)
    auto held = std::make_shared<Descriptor>(lock);
    if (lock < 0 || ::flock(lock, LOCK_EX | LOCK_NB) != 0) {
        return waiting; // Another Ord cares for the rest.
    }
    waiting.lock = std::move(held);
    waiting.queue = bytes_of(folder / "queue");
    std::error_code error;
    const auto last = fs::last_write_time(folder / "sent", error);
    waiting.since = error ? std::chrono::hours(1)
                          : std::chrono::duration_cast<std::chrono::milliseconds>(
                                fs::file_time_type::clock::now() - last);
    for (const fs::path& file : reports_in(folder)) {
        std::string bytes = bytes_of(file);
        if (const auto report = read_crash_report(bytes); report && is_in_use(*report)) {
            continue;
        }
        waiting.files.push_back(file);
        waiting.reports.push_back(std::move(bytes));
    }
    return waiting;
}

void Telemetry::take(const Waiting& waiting) {
    lock_ = waiting.lock;
    source_.system = waiting.system;
    source_.system_version = waiting.system_version;
    source_.install = waiting.install;
    ready_ = true;
    if (source_.install.empty() && (crashes_ || usage_)) {
        newInstall();
    }
    queue_.decode(waiting.queue);
    for (const std::string& bytes : waiting.reports) {
        const auto report = read_crash_report(bytes);
        if (!report || !crashes_) {
            continue;
        }
        queue_.add(Kind::Crash, crash_item(source_, *report, new_id()));
        if (usage_ && !report->session.empty()) {
            queue_.add(Kind::Usage, ended_session_item(source_, *report));
        }
    }
    for (const Counted& each : std::exchange(early_, {})) {
        queue_.add(each.kind, each.json(source_));
    }
    if (!crashes_) { // The user can have changed it with an editor.
        queue_.drop(Kind::Crash);
    }
    if (!usage_) {
        queue_.drop(Kind::Usage);
    }
    save(waiting.files);
    if (waiting.since >= std::chrono::milliseconds(0) && waiting.since < setup_.pause) {
        next_ = std::max(next_, Clock::now() + setup_.pause - waiting.since);
    }
    plan();
}

void Telemetry::save(std::vector<fs::path> done) {
    if (!ready_ || lock_ == nullptr) {
        if (!done.empty()) {
            worker_.run([done = std::move(done)] {
                std::error_code error;
                for (const fs::path& file : done) {
                    fs::remove(file, error);
                }
            });
        }
        return;
    }
    worker_.run([file = setup_.folder / "queue", bytes = queue_.empty() ? "" : queue_.encode(),
                 done = std::move(done)] {
        std::error_code error;
        if (bytes.empty()) {
            fs::remove(file, error);
        } else {
            write(file, bytes);
        }
        for (const fs::path& each : done) {
            fs::remove(each, error);
        }
    });
}

// ---------------------------------------------------------------- sending

bool Telemetry::maySend() const {
    return ready_ && !stopped_ && !sending_ && !queue_.empty() &&
           (settings_.privacyNoticeRead() || notice_ <= Clock::now());
}

// The timer runs only while something waits.
void Telemetry::plan() {
    if (!ready_ || stopped_ || sending_ || queue_.empty() || timer_.isActive()) {
        return;
    }
    Clock::time_point at = std::max({start_, next_, Clock::now()});
    if (!settings_.privacyNoticeRead()) {
        if (notice_ == Clock::time_point::max()) {
            return; // noticeShown() goes on
        }
        at = std::max(at, notice_);
    }
    timer_.start(std::chrono::ceil<std::chrono::milliseconds>(at - Clock::now()));
}

void Telemetry::sendBatch() {
    if (!maySend()) {
        plan();
        return;
    }
    if (!send_) {
        send_ = setup_.sender();
    }
    sending_ = true;
    const std::vector<VakaItem> items = queue_.batch(most_);
    worker_.run([file = setup_.folder / "sent"] { write(file, {}); });
    send_(vaka_batch(items), [self = QPointer(this), items](int status) {
        if (self != nullptr) {
            self->sent(items, status);
        }
    });
}

void Telemetry::sent(const std::vector<VakaItem>& items, int status) {
    sending_ = false;
    std::chrono::milliseconds pause = setup_.pause;
    switch (vaka_answer(status)) {
    case VakaAnswer::Taken:
        failures_ = 0;
        most_ = VakaQueue::most_in_batch;
        queue_.remove(items);
        break;
    case VakaAnswer::Refused:
        queue_.remove(items);
        break;
    case VakaAnswer::Split:
        if (items.size() == 1) {
            queue_.remove(items);
        }
        most_ = std::max<std::size_t>(1, items.size() / 2);
        break;
    case VakaAnswer::Stop:
        stopped_ = true;
        break;
    case VakaAnswer::Later:
        pause *= vaka_pause(++failures_) / vaka_pause(1);
        break;
    }
    next_ = Clock::now() + pause;
    save();
    plan();
    Q_EMIT batchDone();
}

bool Telemetry::finish(std::chrono::milliseconds most) {
    if (!available()) {
        return true;
    }
    timer_.stop();
    if (usage_) {
        add(Kind::Usage, [started = started_, at = now()](const VakaSource& source) {
            return session_item(source, "exited", started, at);
        });
        set_usage_sink({});
    }
    timer_.stop();
    freezes_.reset();
    save();
    if (maySend() && next_ <= Clock::now()) {
        sendBatch();
    }
    if (sending_) {
        QEventLoop loop;
        connect(this, &Telemetry::batchDone, &loop, &QEventLoop::quit);
        QTimer::singleShot(most, &loop, &QEventLoop::quit);
        loop.exec();
    }
    stopped_ = true;
    timer_.stop();
    send_ = {}; // What has no answer stops, and the next launch sends it.
    return !sending_;
}

} // namespace ord
