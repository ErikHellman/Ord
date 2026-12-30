// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "midi_viewer.h"

#include "facts.h"

#include "core/library.h"

#include <QCoreApplication>
#include <QLocale>
#include <QStandardPaths>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iterator>
#include <utility>

namespace ord {

namespace {

constexpr std::uintmax_t largest = 64'000'000;

// The parts of the interface of FluidSynth 2 that Ord uses, which has no headers here on purpose:
// Ord builds without it.
struct FluidSynth {
    Library library{"libfluidsynth.so.3"};
    void* (*new_settings)() = nullptr;
    void (*delete_settings)(void*) = nullptr;
    int (*set_text)(void*, const char* name, const char* value) = nullptr;
    int (*set_number)(void*, const char* name, double value) = nullptr;
    void* (*new_synth)(void* settings) = nullptr;
    void (*delete_synth)(void*) = nullptr;
    int (*load_font)(void* synth, const char* file, int reset) = nullptr;
    void* (*new_player)(void* synth) = nullptr;
    void (*delete_player)(void*) = nullptr;
    int (*add)(void* player, const void* bytes, std::size_t size) = nullptr;
    int (*play)(void* player) = nullptr;
    int (*stop)(void* player) = nullptr;
    int (*join)(void* player) = nullptr;
    int (*seek)(void* player, int tick) = nullptr;
    int (*status)(void* player) = nullptr;
    int (*tick)(void* player) = nullptr;
    void* (*new_driver)(void* settings, void* synth) = nullptr;
    void (*delete_driver)(void*) = nullptr;
    int (*all_sounds_off)(void* synth, int channel) = nullptr;
    void (*set_log)(int level, void* function, void* data) = nullptr;

    FluidSynth() {
        library.find(new_settings, "new_fluid_settings");
        library.find(delete_settings, "delete_fluid_settings");
        library.find(set_text, "fluid_settings_setstr");
        library.find(set_number, "fluid_settings_setnum");
        library.find(new_synth, "new_fluid_synth");
        library.find(delete_synth, "delete_fluid_synth");
        library.find(load_font, "fluid_synth_sfload");
        library.find(new_player, "new_fluid_player");
        library.find(delete_player, "delete_fluid_player");
        library.find(add, "fluid_player_add_mem");
        library.find(play, "fluid_player_play");
        library.find(stop, "fluid_player_stop");
        library.find(join, "fluid_player_join");
        library.find(seek, "fluid_player_seek");
        library.find(status, "fluid_player_get_status");
        library.find(tick, "fluid_player_get_current_tick");
        library.find(new_driver, "new_fluid_audio_driver");
        library.find(delete_driver, "delete_fluid_audio_driver");
        library.find(all_sounds_off, "fluid_synth_all_sounds_off");
        library.find(set_log, "fluid_set_log_function");
        if (library) {
            for (int level = 0; level < 5; ++level) {
                set_log(level, nullptr, nullptr);
            }
        }
    }
};
const FluidSynth& fluid_synth() {
    static const FluidSynth all;
    return all;
}

// The one that the user or the distribution chose, or else the largest one
std::string sound_font() {
    const QByteArray chosen = qgetenv("SOUNDFONT");
    if (!chosen.isEmpty()) {
        return chosen.toStdString();
    }
    std::string best;
    std::uintmax_t most = 0;
    QStringList folders{QStringLiteral("/usr/share/soundfonts"),
                        QStringLiteral("/usr/share/sounds/sf2"),
                        QStringLiteral("/usr/share/sounds/sf3")};
    folders +=
        QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, QStringLiteral("soundfonts"),
                                  QStandardPaths::LocateDirectory);
    for (const QString& folder : std::as_const(folders)) {
        std::error_code error;
        for (const auto& each : std::filesystem::directory_iterator(folder.toStdString(), error)) {
            const std::string ending = each.path().extension().string();
            if (ending != ".sf2" && ending != ".sf3") {
                continue;
            }
            if (each.path().stem() == "default") {
                return each.path().string();
            }
            std::error_code unknown;
            const auto size = each.file_size(unknown);
            if (!unknown && size > most) {
                most = size;
                best = each.path().string();
            }
        }
    }
    return best;
}

} // namespace

class MidiViewer::Player {
public:
    Player(const std::string& bytes, const std::string& font) : with_(fluid_synth()) {
        settings_ = with_.new_settings();
        with_.set_number(settings_, "synth.gain", 0.6);
        with_.set_text(settings_, "player.timing-source", "sample");
        if (const QByteArray driver = qgetenv("ORD_MIDI_DRIVER"); !driver.isEmpty()) { // of tests
            with_.set_text(settings_, "audio.driver", driver.constData());
            with_.set_text(settings_, "audio.file.name", "/dev/null");
        }
        synth_ = with_.new_synth(settings_);
        good_ = synth_ != nullptr && with_.load_font(synth_, font.c_str(), 1) >= 0;
        player_ = good_ ? with_.new_player(synth_) : nullptr;
        good_ = player_ != nullptr && with_.add(player_, bytes.data(), bytes.size()) == 0;
        driver_ = good_ ? with_.new_driver(settings_, synth_) : nullptr;
    }
    ~Player() {
        if (player_ != nullptr) {
            with_.stop(player_);
        }
        if (driver_ != nullptr) {
            with_.delete_driver(driver_);
        }
        if (player_ != nullptr) {
            with_.delete_player(player_);
        }
        if (synth_ != nullptr) {
            with_.delete_synth(synth_);
        }
        with_.delete_settings(settings_);
    }
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;

    bool isGood() const { return driver_ != nullptr; }
    void play(std::uint64_t from) {
        with_.play(player_);
        with_.seek(player_, static_cast<int>(std::min<std::uint64_t>(from, 0x7FFF'FFFF)));
    }
    void seek(std::uint64_t tick) {
        with_.all_sounds_off(synth_, -1);
        with_.seek(player_, static_cast<int>(std::min<std::uint64_t>(tick, 0x7FFF'FFFF)));
    }
    void pause() {
        with_.stop(player_);
        with_.all_sounds_off(synth_, -1);
    }
    std::uint64_t tick() const {
        return static_cast<std::uint64_t>(std::max(0, with_.tick(player_)));
    }
    bool isDone() const {
        constexpr int done = 3;
        return with_.status(player_) == done;
    }

private:
    const FluidSynth& with_;
    void* settings_ = nullptr;
    void* synth_ = nullptr;
    void* player_ = nullptr;
    void* driver_ = nullptr;
    bool good_ = false;
};

MidiViewer::MidiViewer(std::filesystem::path file, QObject* parent)
    : Viewer(parent), file_(std::move(file)) {
    clock_.setInterval(50);
    connect(&clock_, &QTimer::timeout, this, [this] {
        if (player_ == nullptr || !midi_) {
            return;
        }
        position_ = std::min(midi_->seconds_at(player_->tick()) * 1000, duration());
        if (player_->isDone()) {
            stop();
            position_ = 0;
        }
        Q_EMIT positionChanged();
    });
    open();
}

MidiViewer::~MidiViewer() = default;

QString MidiViewer::title() const {
    return midi_ && !midi_->title.empty() ? QString::fromStdString(midi_->title)
                                          : QString::fromStdString(file_.stem().string());
}

void MidiViewer::open() {
    stamp_ = stamp_of(file_);
    background_.run(
        this,
        [file = file_](const std::stop_token& /*stop*/) {
            std::error_code error;
            std::string bytes;
            if (std::filesystem::file_size(file, error) <= largest && !error) {
                std::ifstream in(file, std::ios::binary);
                bytes.assign(std::istreambuf_iterator<char>(in), {});
            }
            auto midi = read_midi(bytes);
            return std::pair(std::move(bytes), std::move(midi));
        },
        [this](std::pair<std::string, std::optional<Midi>> read) {
            if (!read.second) {
                Q_EMIT failed({});
                return;
            }
            stop();
            player_.reset();
            position_ = 0;
            bytes_ = std::move(read.first);
            midi_ = std::move(read.second);
            const QLocale locale;
            Facts facts;
            const auto seconds = std::llround(midi_->seconds);
            facts.add(tr("Length"), QStringLiteral("%1:%2")
                                        .arg(seconds / 60)
                                        .arg(seconds % 60, 2, 10, QLatin1Char('0')));
            const QString tempo = locale.toString(std::lround(midi_->beats_per_minute));
            facts.add(tr("Tempo"),
                      midi_->tempo_changes
                          ? tr("%1 beats per minute at the start, then it changes").arg(tempo)
                          : tr("%1 beats per minute").arg(tempo));
            facts.section(tr("Tracks"));
            int number = 0;
            for (const Midi::Track& track : midi_->tracks) {
                ++number;
                const QString notes =
                    track.notes == 1 ? tr("1 note")
                                     : tr("%1 notes").arg(locale.toString(qulonglong{track.notes}));
                facts.add(track.name.empty() ? tr("Track %1").arg(number)
                                             : QString::fromStdString(track.name),
                          track.instrument.empty()
                              ? notes
                              : QString::fromStdString(track.instrument) + u" · " + notes);
            }
            facts_ = facts.take();
            Q_EMIT changed();
            Q_EMIT positionChanged();
        });
}

void MidiViewer::checkDisk() {
    const FileStamp now = stamp_of(file_);
    if (now != FileStamp{} && now != stamp_) {
        open();
    }
}

void MidiViewer::toggle() {
    if (playing_) {
        stop();
        return;
    }
    if (!midi_) {
        return;
    }
    if (player_ == nullptr) {
        const std::string font = sound_font();
        trouble_ = !fluid_synth().library ? tr("To play MIDI files, install FluidSynth.")
                   : font.empty() ? tr("To play MIDI files, install a sound font, such as FluidR3.")
                                  : QString();
        if (trouble_.isEmpty()) {
            player_ = std::make_unique<Player>(bytes_, font);
            if (!player_->isGood()) {
                player_.reset();
                trouble_ = tr("The sound does not start.");
            }
        }
        if (player_ == nullptr) {
            Q_EMIT playingChanged();
            return;
        }
    }
    player_->play(midi_->tick_at(position_ / 1000));
    playing_ = true;
    clock_.start();
    Q_EMIT playingChanged();
}

void MidiViewer::stop() {
    clock_.stop();
    if (std::exchange(playing_, false)) {
        player_->pause();
        Q_EMIT playingChanged();
    }
}

void MidiViewer::seek(double position) {
    if (!midi_) {
        return;
    }
    position_ = std::clamp(position, 0.0, duration());
    if (playing_) {
        player_->seek(midi_->tick_at(position_ / 1000));
    }
    Q_EMIT positionChanged();
}

} // namespace ord
