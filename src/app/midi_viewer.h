// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "background.h"
#include "viewer.h"

#include "core/midi.h"

#include <QTimer>
#include <QVariant>

#include <memory>

namespace ord {

// A MIDI file: its facts, and FluidSynth plays it if that and a sound font are installed.
class MidiViewer : public Viewer {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Made by the document")
    Q_PROPERTY(QString title READ title NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList facts READ facts NOTIFY changed FINAL)
    Q_PROPERTY(bool playing READ isPlaying NOTIFY playingChanged FINAL)
    Q_PROPERTY(double duration READ duration NOTIFY changed FINAL) // in ms
    Q_PROPERTY(double position READ position NOTIFY positionChanged FINAL)
    // Why it does not play, or empty
    Q_PROPERTY(QString trouble READ trouble NOTIFY playingChanged FINAL)

public:
    explicit MidiViewer(std::filesystem::path file, QObject* parent = nullptr);
    ~MidiViewer() override;

    QString page() const override { return QStringLiteral("MidiPage.qml"); }
    void checkDisk() override;

    QString title() const;
    QVariantList facts() const { return facts_; }
    bool isPlaying() const { return playing_; }
    double duration() const { return midi_ ? midi_->seconds * 1000 : 0; }
    double position() const { return position_; }
    QString trouble() const { return trouble_; }
    Q_INVOKABLE void toggle();
    Q_INVOKABLE void seek(double position);

Q_SIGNALS:
    void changed();
    void playingChanged();
    void positionChanged();

private:
    class Player;
    void open();
    void stop();

    std::filesystem::path file_;
    FileStamp stamp_;
    std::string bytes_;
    std::optional<Midi> midi_;
    QVariantList facts_;
    bool playing_ = false;
    double position_ = 0;
    QString trouble_;
    std::unique_ptr<Player> player_;
    QTimer clock_;
    Background background_;
};

} // namespace ord
