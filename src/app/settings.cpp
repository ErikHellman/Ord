// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "settings.h"

#include <QFontDatabase>
#include <QFontInfo>
#include <QJSEngine>

#include <QQmlEngine>
#include <QStandardPaths>

#include <algorithm>

namespace ord {
namespace {

using namespace Qt::StringLiterals;

constexpr qsizetype recent_file_count = 5;

Settings* the_settings = nullptr;

} // namespace

QString Settings::userFile() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) +
           "/ord/ord.conf"_L1;
}

Settings::Settings(const QString& file) : file_(file, QSettings::IniFormat) {
    the_settings = this;
    load();
}

Settings::~Settings() {
    if (the_settings == this) {
        the_settings = nullptr;
    }
}

Settings* Settings::instance() {
    return the_settings;
}

Settings* Settings::create(QQmlEngine* /*engine*/, QJSEngine* /*script*/) {
    QJSEngine::setObjectOwnership(the_settings, QJSEngine::CppOwnership);
    return the_settings;
}

void Settings::load() {
    wrap_ = file_.value("wrap"_L1, wrap_).toBool();
    line_numbers_ = file_.value("line-numbers"_L1, line_numbers_).toBool();
    const QString width = file_.value("preview-width"_L1).toString();
    preview_width_ = width == "full"_L1 ? 2 : width == "wide"_L1 ? 1 : 0;
    const QString remote = file_.value("remote-pictures"_L1).toString();
    remote_pictures_ = remote == "always"_L1 ? Always : remote == "never"_L1 ? Never : Ask;
    crash_reports_ = file_.value("crash-reports"_L1, crash_reports_).toBool();
    usage_counts_ = file_.value("usage-counts"_L1, usage_counts_).toBool();
    privacy_notice_read_ = file_.value("privacy-notice-read"_L1, false).toBool();
    sync_scrolling_ = file_.value("sync-scrolling"_L1, sync_scrolling_).toBool();
    git_changes_ = file_.value("git-changes"_L1, git_changes_).toBool();
    smart_markdown_ = file_.value("smart-markdown"_L1, smart_markdown_).toBool();
    zoom_ = std::clamp(file_.value("zoom"_L1, zoom_).toDouble(), smallest_zoom, largest_zoom);
    font_size_ = std::clamp(file_.value("font-size"_L1, font_size_).toDouble(), 6.0, 72.0);
    font_family_ = file_.value("font"_L1, font_family_).toString();
    indentation_.tabs = file_.value("indent-with-tabs"_L1, indentation_.tabs).toBool();
    indentation_.width = std::clamp(file_.value("indent-width"_L1, indentation_.width).toInt(), 1,
                                    widest_indentation);
    theme_ = file_.value("theme"_L1, theme_).toString();
    const QString appearance = file_.value("appearance"_L1).toString();
    appearance_ = appearance == "light"_L1  ? Appearance::Light
                  : appearance == "dark"_L1 ? Appearance::Dark
                                            : Appearance::System;
    const QString motion = file_.value("motion"_L1).toString();
    motion_ = motion == "full"_L1      ? Motion::Full
              : motion == "reduced"_L1 ? Motion::Reduced
              : motion == "off"_L1     ? Motion::Off
                                       : Motion::System;
    typing_animations_ = file_.value("typing-animations"_L1, typing_animations_).toBool();
    sidebar_width_ = std::clamp(file_.value("sidebar-width"_L1, sidebar_width_).toDouble(),
                                narrowest_sidebar, widest_sidebar);
    mark_color_ = file_.value("mark-color"_L1, mark_color_).toInt();
    mark_text_size_ = file_.value("mark-text-size"_L1, mark_text_size_).toDouble();
    pen_width_ = file_.value("pen-width"_L1, pen_width_).toDouble();
    reopen_subfolders_ = file_.value("reopen-subfolders"_L1, reopen_subfolders_).toBool();
    const QString reopen = file_.value("reopen-at-launch"_L1).toString();
    reopen_ = reopen == "last"_L1      ? Reopen::LastFile
              : reopen == "nothing"_L1 ? Reopen::Nothing
                                       : Reopen::AllTabs;
    translucent_ = file_.value("translucent"_L1, translucent_).toBool();
    system_title_bar_ = file_.value("system-title-bar"_L1, system_title_bar_).toBool();
    // The names of types have a slash, which is a level of the settings.
    for (const QString& entry : file_.value("apps-before"_L1).toStringList()) {
        apps_before_[entry.section(u'=', 0, 0)] = entry.section(u'=', 1);
    }
    file_.beginGroup("keys"_L1);
    for (const Command& command : commands()) {
        const QLatin1StringView name(command.name);
        if (file_.contains(name)) {
            keymap_.set(command, Keymap::fromText(file_.value(name).toString()));
        }
    }
    file_.endGroup();
    recent_ = file_.value("recent"_L1).toStringList();
}

void Settings::store(const QString& key, const QVariant& value) {
    file_.setValue(key, value);
    Q_EMIT changed();
}

void Settings::setWrap(bool wrap) {
    if (wrap != wrap_) {
        wrap_ = wrap;
        store(u"wrap"_s, wrap);
    }
}

void Settings::setLineNumbers(bool shown) {
    if (shown != line_numbers_) {
        line_numbers_ = shown;
        store(u"line-numbers"_s, shown);
    }
}

void Settings::setGitChanges(bool on) {
    if (on != git_changes_) {
        git_changes_ = on;
        store(u"git-changes"_s, on);
    }
}

void Settings::setSmartMarkdown(bool on) {
    if (on != smart_markdown_) {
        smart_markdown_ = on;
        store(u"smart-markdown"_s, on);
    }
}

void Settings::setPreviewWidth(int width) {
    if (width != preview_width_) {
        preview_width_ = std::clamp(width, 0, 2);
        store(u"preview-width"_s, preview_width_ == 2   ? u"full"_s
                                  : preview_width_ == 1 ? u"wide"_s
                                                        : u"standard"_s);
    }
}

void Settings::setRemotePictures(int choice) {
    if (choice != remote_pictures_) {
        remote_pictures_ = std::clamp<int>(choice, Ask, Always);
        store(u"remote-pictures"_s, remote_pictures_ == Always  ? u"always"_s
                                    : remote_pictures_ == Never ? u"never"_s
                                                                : u"ask"_s);
    }
}

void Settings::setCrashReports(bool on) {
    if (on != crash_reports_) {
        crash_reports_ = on;
        store(u"crash-reports"_s, on);
    }
}

void Settings::setUsageCounts(bool on) {
    if (on != usage_counts_) {
        usage_counts_ = on;
        store(u"usage-counts"_s, on);
    }
}

void Settings::setPrivacyNoticeRead() {
    privacy_notice_read_ = true;
    store(u"privacy-notice-read"_s, true);
}

void Settings::setSyncScrolling(bool on) {
    if (on != sync_scrolling_) {
        sync_scrolling_ = on;
        store(u"sync-scrolling"_s, on);
    }
}

void Settings::setIndentation(Indentation indentation) {
    if (indentation != indentation_) {
        indentation_ = indentation;
        file_.setValue("indent-with-tabs"_L1, indentation.tabs);
        store(u"indent-width"_s, indentation.width);
    }
}

void Settings::setTheme(const QString& name) {
    theme_ = name;
    store(u"theme"_s, name);
}

void Settings::previewTheme(const QString& name) {
    theme_ = name;
    Q_EMIT changed();
}

void Settings::setAppearance(Appearance appearance) {
    appearance_ = appearance;
    store(u"appearance"_s, appearance == Appearance::Light  ? u"light"_s
                           : appearance == Appearance::Dark ? u"dark"_s
                                                            : u"system"_s);
}

void Settings::setMotion(Motion motion) {
    motion_ = motion;
    store(u"motion"_s, motion == Motion::Full      ? u"full"_s
                       : motion == Motion::Reduced ? u"reduced"_s
                       : motion == Motion::Off     ? u"off"_s
                                                   : u"system"_s);
}

void Settings::setTypingAnimations(bool on) {
    typing_animations_ = on;
    store(u"typing-animations"_s, on);
}

void Settings::previewAppearance(Appearance appearance) {
    appearance_ = appearance;
    Q_EMIT changed();
}

void Settings::setZoom(double zoom) {
    zoom = std::clamp(zoom, smallest_zoom, largest_zoom);
    if (zoom != zoom_) {
        zoom_ = zoom;
        store(u"zoom"_s, zoom);
    }
}

void Settings::rememberMark(int color, double text_size, double pen_width) {
    if (color != mark_color_) {
        mark_color_ = color;
        store(u"mark-color"_s, color);
    }
    if (text_size != mark_text_size_) {
        mark_text_size_ = text_size;
        store(u"mark-text-size"_s, text_size);
    }
    if (pen_width != pen_width_) {
        pen_width_ = pen_width;
        store(u"pen-width"_s, pen_width);
    }
}

void Settings::setSidebarWidth(double width) {
    width = std::clamp(width, narrowest_sidebar, widest_sidebar);
    if (width != sidebar_width_) {
        sidebar_width_ = width;
        store(u"sidebar-width"_s, width);
    }
}

void Settings::setReopenSubfolders(bool on) {
    reopen_subfolders_ = on;
    store(u"reopen-subfolders"_s, on);
}

void Settings::setReopen(Reopen reopen) {
    reopen_ = reopen;
    store(u"reopen-at-launch"_s, reopen == Reopen::LastFile  ? u"last"_s
                                 : reopen == Reopen::Nothing ? u"nothing"_s
                                                             : u"all"_s);
}

void Settings::setFontFamily(const QString& family) {
    font_family_ = family;
    store(u"font"_s, family);
}

QStringList Settings::monospacedFonts() {
    QStringList families{u"monospace"_s};
    for (const QString& family : QFontDatabase::families()) {
        // Fonts for symbols and for other alphabets cannot show a program.
        if (QFontDatabase::isFixedPitch(family) && !QFontDatabase::isPrivateFamily(family) &&
            QFontDatabase::writingSystems(family).contains(QFontDatabase::Latin)) {
            families.append(family);
        }
    }
    return families;
}

QString Settings::titleOfFont(const QString& family) {
    return family == "monospace"_L1 ? tr("System (%1)").arg(QFontInfo(QFont(family)).family())
                                    : family;
}

void Settings::setSpaces(int spaces) {
    setIndentation({.tabs = spaces == 0, .width = spaces == 0 ? indentation_.width : spaces});
}

void Settings::setTranslucent(bool on) {
    translucent_ = on;
    store(u"translucent"_s, on);
}

void Settings::setSystemTitleBar(bool on) {
    system_title_bar_ = on;
    store(u"system-title-bar"_s, on);
}

void Settings::setAppsBefore(const QVariantMap& apps) {
    apps_before_ = apps;
    QStringList entries;
    for (const auto& [type, app] : apps.asKeyValueRange()) {
        entries.append(type + u'=' + app.toString());
    }
    store(u"apps-before"_s, entries);
}

void Settings::setKeys(const Command& command, const std::optional<QList<int>>& keys) {
    if (keys) {
        keymap_.set(command, *keys);
    } else {
        keymap_.restore(command);
    }
    storeKeys();
}

void Settings::restoreAllKeys() {
    keymap_.restoreAll();
    storeKeys();
}

void Settings::storeKeys() {
    file_.remove("keys"_L1);
    file_.beginGroup("keys"_L1);
    for (const Command& command : commands()) {
        if (keymap_.isChanged(command)) {
            file_.setValue(QLatin1StringView(command.name), Keymap::toText(keymap_.keys(command)));
        }
    }
    file_.endGroup();
    Q_EMIT changed();
}

ShortcutList* Settings::shortcuts() {
    if (shortcuts_ == nullptr) {
        shortcuts_ = std::make_unique<ShortcutList>(*this);
        QJSEngine::setObjectOwnership(shortcuts_.get(), QJSEngine::CppOwnership);
    }
    return shortcuts_.get();
}

void Settings::forgetRecentFile(const QString& path) {
    if (recent_.removeAll(path) > 0) {
        store(u"recent"_s, recent_);
    }
}

void Settings::addRecentFile(const QString& path) {
    recent_.removeAll(path);
    recent_.prepend(path);
    recent_ = recent_.first(std::min(recent_.size(), recent_file_count));
    store(u"recent"_s, recent_);
}

} // namespace ord
