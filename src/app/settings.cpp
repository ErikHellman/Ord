// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#include "settings.h"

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

Settings* Settings::create(QQmlEngine* /*engine*/, QJSEngine* /*script*/) {
    QJSEngine::setObjectOwnership(the_settings, QJSEngine::CppOwnership);
    return the_settings;
}

void Settings::load() {
    wrap_ = file_.value("wrap"_L1, wrap_).toBool();
    line_numbers_ = file_.value("line-numbers"_L1, line_numbers_).toBool();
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
    reopen_subfolders_ = file_.value("reopen-subfolders"_L1, reopen_subfolders_).toBool();
    const QString reopen = file_.value("reopen-at-launch"_L1).toString();
    reopen_ = reopen == "last"_L1      ? Reopen::LastFile
              : reopen == "nothing"_L1 ? Reopen::Nothing
                                       : Reopen::AllTabs;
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

void Settings::addRecentFile(const QString& path) {
    recent_.removeAll(path);
    recent_.prepend(path);
    recent_ = recent_.first(std::min(recent_.size(), recent_file_count));
    store(u"recent"_s, recent_);
}

} // namespace ord
