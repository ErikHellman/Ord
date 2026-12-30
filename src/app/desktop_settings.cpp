// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "desktop_settings.h"

#include "startup_trace.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>

namespace ord {
namespace {

using namespace Qt::StringLiterals;

constexpr auto service = "org.freedesktop.portal.Desktop"_L1;
constexpr auto path = "/org/freedesktop/portal/desktop"_L1;
constexpr auto interface = "org.freedesktop.portal.Settings"_L1;

constexpr auto appearance = "org.freedesktop.appearance"_L1;
constexpr auto gnome_interface = "org.gnome.desktop.interface"_L1;
constexpr auto gnome_accessibility = "org.gnome.desktop.a11y.interface"_L1;
constexpr auto kde = "org.kde.kdeglobals.KDE"_L1;
constexpr auto window_manager = "org.gnome.desktop.wm.preferences"_L1;

constexpr int call_timeout_ms = 1000;

QList<int> parse_side(QStringView names) {
    QList<int> buttons;
    for (const QStringView name : names.split(u',')) {
        if (name == u"minimize") {
            buttons.append(static_cast<int>(TitleButton::Minimize));
        } else if (name == u"maximize") {
            buttons.append(static_cast<int>(TitleButton::Maximize));
        } else if (name == u"close") {
            buttons.append(static_cast<int>(TitleButton::Close));
        }
    }
    return buttons;
}

} // namespace

ButtonLayout parse_button_layout(QStringView layout) {
    const qsizetype colon = layout.indexOf(u':');
    if (colon < 0) {
        return {.left = parse_side(layout), .right = {}};
    }
    return {.left = parse_side(layout.first(colon)), .right = parse_side(layout.sliced(colon + 1))};
}

DesktopSettings::DesktopSettings()
    : first_(std::async(std::launch::async, [this] {
          Groups groups = read();
          trace::mark("settings_read");
          QMetaObject::invokeMethod(this, &DesktopSettings::takeFirstValues, Qt::QueuedConnection);
          return groups;
      })) {}

DesktopSettings::Groups DesktopSettings::read() {
    QDBusMessage call = QDBusMessage::createMethodCall(service, path, interface, u"ReadAll"_s);
    call << QStringList{appearance, window_manager, gnome_interface, gnome_accessibility, kde};
    const QDBusMessage reply =
        QDBusConnection::sessionBus().call(call, QDBus::Block, call_timeout_ms);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
        return {};
    }
    return qdbus_cast<Groups>(reply.arguments().constFirst());
}

void DesktopSettings::waitFor(std::chrono::milliseconds limit) {
    if (first_.valid() && first_.wait_for(limit) == std::future_status::ready) {
        takeFirstValues();
    }
}

void DesktopSettings::takeFirstValues() {
    if (!first_.valid()) {
        return; // waitFor has them
    }
    const Groups groups = first_.get();
    for (const auto& [group, values] : groups.asKeyValueRange()) {
        for (const auto& [key, value] : values.asKeyValueRange()) {
            apply(group, key, value);
        }
    }
}

void DesktopSettings::watch() {
    QDBusConnection::sessionBus().connect(service, path, interface, u"SettingChanged"_s, this,
                                          SLOT(settingChanged(QString, QString, QDBusVariant)));
}

void DesktopSettings::forceDark(bool dark) {
    dark_ = dark;
    dark_forced_ = true;
}

void DesktopSettings::settingChanged(const QString& group, const QString& key,
                                     const QDBusVariant& value) {
    apply(group, key, value.variant());
}

void DesktopSettings::apply(const QString& group, const QString& key, const QVariant& value) {
    if (group == appearance && key == "color-scheme"_L1 && !dark_forced_) {
        dark_ = value.toUInt() == 1; // 0: no preference, 1: dark, 2: light
        Q_EMIT changed();
    } else if (group == window_manager && key == "button-layout"_L1) {
        buttons_ = parse_button_layout(value.toString());
        Q_EMIT changed();
    } else if ((group == appearance && key == "contrast"_L1) ||
               (group == gnome_accessibility && key == "high-contrast"_L1)) {
        high_contrast_ = value.toUInt() == 1; // or true
        Q_EMIT changed();
    } else if (group == appearance && key == "reduced-motion"_L1) {
        reduced_motion_ = value.toUInt() == 1;
        Q_EMIT changed();
    } else if (group == gnome_interface && key == "enable-animations"_L1) {
        animations_ = value.toBool();
        Q_EMIT changed();
    } else if (group == kde && key == "AnimationDurationFactor"_L1) {
        animations_ = value.toString().toDouble() > 0;
        Q_EMIT changed();
    }
}

} // namespace ord
