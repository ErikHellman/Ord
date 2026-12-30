// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QDBusVariant>
#include <QList>
#include <QMap>
#include <QObject>
#include <QStringView>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>

#include <chrono>
#include <cstdint>
#include <future>

namespace ord {

// Values are the ones of WindowButton.Kind in QML.
enum class TitleButton : std::uint8_t { Minimize = 0, Maximize = 1, Close = 2 };

struct ButtonLayout {
    QList<int> left;
    QList<int> right;
    bool operator==(const ButtonLayout&) const = default;
};

// Reads a value of org.gnome.desktop.wm.preferences button-layout, such as
// "close,minimize:appmenu". Names that Ord has no button for are left out.
ButtonLayout parse_button_layout(QStringView layout);

// Settings of the desktop that Ord follows, from the settings portal. Without a portal they
// keep their defaults: light, and minimize, maximize and close on the right.
class DesktopSettings : public QObject {
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(bool dark READ isDark NOTIFY changed FINAL)
    Q_PROPERTY(QList<int> leftButtons READ leftButtons NOTIFY changed FINAL)
    Q_PROPERTY(QList<int> rightButtons READ rightButtons NOTIFY changed FINAL)

public:
    // Starts to read on another thread. Needs a QGuiApplication.
    DesktopSettings();
    // Without a portal, for tests
    enum class Source : std::uint8_t { None };
    explicit DesktopSettings(Source /*source*/) {}

    // Waits for the first values, so that the first frame is right. If the portal is slower,
    // the values are applied when they come.
    void waitFor(std::chrono::milliseconds limit);

    // Follows later changes. Blocks for a moment, so call it after the first frame.
    void watch();

    void forceDark(bool dark);
    // One value from the portal
    void apply(const QString& group, const QString& key, const QVariant& value);

    bool isDark() const { return dark_; }
    bool highContrast() const { return high_contrast_; }
    bool reducedMotion() const { return reduced_motion_ || !animations_; }
    QList<int> leftButtons() const { return buttons_.left; }
    QList<int> rightButtons() const { return buttons_.right; }

Q_SIGNALS:
    void changed();

private:
    Q_SLOT void settingChanged(const QString& group, const QString& key, const QDBusVariant& value);

    using Groups = QMap<QString, QVariantMap>;
    static Groups read();
    void takeFirstValues();

    bool dark_ = false;
    bool dark_forced_ = false;
    bool high_contrast_ = false;
    bool reduced_motion_ = false;
    bool animations_ = true;
    ButtonLayout buttons_ = parse_button_layout(u":minimize,maximize,close");
    std::future<Groups> first_; // last, so that its thread ends before the rest goes
};

} // namespace ord
