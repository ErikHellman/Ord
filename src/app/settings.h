// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "core/indentation.h"
#include "keymap.h"
#include "shortcut_list.h"

#include <QObject>

#include <QSettings>
#include <QtQmlIntegration/qqmlintegration.h>
#include <memory>
#include <optional>

class QQmlEngine;
class QJSEngine;

namespace ord {

// What the user has chosen. Written to ~/.config/ord/ord.conf.
class Settings : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool wrap READ wrap WRITE setWrap NOTIFY changed FINAL)
    Q_PROPERTY(bool lineNumbers READ lineNumbers WRITE setLineNumbers NOTIFY changed FINAL)
    // Marks for what differs from the last commit
    Q_PROPERTY(bool gitChanges READ gitChanges WRITE setGitChanges NOTIFY changed FINAL)
    Q_PROPERTY(bool smartMarkdown READ smartMarkdown WRITE setSmartMarkdown NOTIFY changed FINAL)
    Q_PROPERTY(
        bool typingAnimations READ typingAnimations WRITE setTypingAnimations NOTIFY changed FINAL)
    // Of the column of a preview: standard, wide or full
    Q_PROPERTY(int previewWidth READ previewWidth WRITE setPreviewWidth NOTIFY changed FINAL)
    // Pictures from other places in previews: ask, never or always
    Q_PROPERTY(int remotePictures READ remotePictures WRITE setRemotePictures NOTIFY changed FINAL)
    // Both only in builds that can send, see telemetry.h
    Q_PROPERTY(bool crashReports READ crashReports WRITE setCrashReports NOTIFY changed FINAL)
    Q_PROPERTY(bool usageCounts READ usageCounts WRITE setUsageCounts NOTIFY changed FINAL)
    // A text and its preview beside it
    Q_PROPERTY(bool syncScrolling READ syncScrolling WRITE setSyncScrolling NOTIFY changed FINAL)
    Q_PROPERTY(QString theme READ theme WRITE setTheme NOTIFY changed FINAL)
    Q_PROPERTY(ord::Settings::Appearance appearance READ appearance WRITE setAppearance NOTIFY
                   changed FINAL)
    Q_PROPERTY(ord::Settings::Motion motion READ motion WRITE setMotion NOTIFY changed FINAL)
    Q_PROPERTY(ord::Settings::Reopen reopen READ reopen WRITE setReopen NOTIFY changed FINAL)
    Q_PROPERTY(
        bool reopenSubfolders READ reopenSubfolders WRITE setReopenSubfolders NOTIFY changed FINAL)
    Q_PROPERTY(bool translucent READ translucent WRITE setTranslucent NOTIFY changed FINAL)
    Q_PROPERTY(bool systemTitleBar READ systemTitleBar WRITE setSystemTitleBar NOTIFY changed FINAL)
    // 0 for tabs, or the number of spaces
    Q_PROPERTY(int spaces READ spaces WRITE setSpaces NOTIFY changed FINAL)
    Q_PROPERTY(ord::ShortcutList* shortcuts READ shortcuts CONSTANT FINAL)
    Q_PROPERTY(ord::Indentation indentation READ indentation NOTIFY changed FINAL)
    Q_PROPERTY(double zoom READ zoom WRITE setZoom NOTIFY changed FINAL)
    Q_PROPERTY(double fontSize READ fontSize NOTIFY changed FINAL)
    Q_PROPERTY(double sidebarWidth READ sidebarWidth WRITE setSidebarWidth NOTIFY changed FINAL)
    // Those of the last annotation in a PDF
    Q_PROPERTY(int markColor READ markColor NOTIFY changed FINAL)
    Q_PROPERTY(double markTextSize READ markTextSize NOTIFY changed FINAL)
    Q_PROPERTY(double penWidth READ penWidth NOTIFY changed FINAL)
    Q_PROPERTY(QString fontFamily READ fontFamily WRITE setFontFamily NOTIFY changed FINAL)

public:
    static constexpr double smallest_zoom = 0.6;
    static constexpr double largest_zoom = 3.0;

    // The file of the user. No default constructor, because QML would prefer that to create().
    static QString userFile();
    // In another file, for tests.
    explicit Settings(const QString& file);
    ~Settings() override;

    static Settings* instance();
    static Settings* create(QQmlEngine* engine, QJSEngine* script);

    bool wrap() const { return wrap_; }
    void setWrap(bool wrap);
    bool lineNumbers() const { return line_numbers_; }
    void setLineNumbers(bool shown);
    bool gitChanges() const { return git_changes_; }
    void setGitChanges(bool on);
    bool smartMarkdown() const { return smart_markdown_; }
    void setSmartMarkdown(bool on);
    int previewWidth() const { return preview_width_; }
    void setPreviewWidth(int width);
    enum RemotePictures : std::uint8_t { Ask, Never, Always };
    int remotePictures() const { return remote_pictures_; }
    void setRemotePictures(int choice);
    bool crashReports() const { return crash_reports_; }
    void setCrashReports(bool on);
    bool usageCounts() const { return usage_counts_; }
    void setUsageCounts(bool on);
    // The user knows that these two are on.
    bool privacyNoticeRead() const { return privacy_notice_read_; }
    void setPrivacyNoticeRead();
    bool syncScrolling() const { return sync_scrolling_; }
    void setSyncScrolling(bool on);
    // Of new texts, and of those that say nothing about it
    Indentation indentation() const { return indentation_; }
    void setIndentation(Indentation indentation);
    // One of Theme::names()
    QString theme() const { return theme_; }
    void setTheme(const QString& name);
    // Shows it, but does not keep it.
    Q_INVOKABLE void previewTheme(const QString& name);
    enum class Appearance : std::uint8_t { System, Light, Dark };
    enum class Motion : std::uint8_t { System, Full, Reduced, Off };
    Q_ENUM(Appearance)
    Q_ENUM(Motion)
    Motion motion() const { return motion_; }
    void setMotion(Motion motion);
    // The caret glides, brackets pulse, new colors fade in.
    bool typingAnimations() const { return typing_animations_; }
    void setTypingAnimations(bool on);
    Appearance appearance() const { return appearance_; }
    void setAppearance(Appearance appearance);
    void previewAppearance(Appearance appearance);
    // The size of text in all windows. 1 is the size that the user has chosen.
    double zoom() const { return zoom_; }
    void setZoom(double zoom);
    Q_INVOKABLE void zoomBy(double factor) { setZoom(zoom_ * factor); }
    double fontSize() const { return font_size_ * zoom_; }
    QString fontFamily() const { return font_family_; }
    void setFontFamily(const QString& family);
    // The installed families whose letters all have the same width. The first one is "monospace",
    // the choice of the system.
    Q_INVOKABLE static QStringList monospacedFonts();
    // How a family is shown to the user
    Q_INVOKABLE static QString titleOfFont(const QString& family);
    int spaces() const { return indentation_.tabs ? 0 : indentation_.width; }
    void setSpaces(int spaces);
    // The title bar of the desktop instead of the one of Ord, for windows that open later
    bool translucent() const { return translucent_; }
    void setTranslucent(bool on);
    bool systemTitleBar() const { return system_title_bar_; }
    void setSystemTitleBar(bool on);

    // The apps that opened files before Ord, by type. Empty if the user had not chosen one.
    QVariantMap appsBefore() const { return apps_before_; }
    void setAppsBefore(const QVariantMap& apps);

    const Keymap& keymap() const { return keymap_; }
    // Without a list of keys, the usual ones
    void setKeys(const Command& command, const std::optional<QList<int>>& keys);
    void restoreAllKeys();
    ShortcutList* shortcuts();

    static constexpr double narrowest_sidebar = 180;
    static constexpr double default_sidebar = 230;
    static constexpr double widest_sidebar = 400;
    double sidebarWidth() const { return sidebar_width_; }
    int markColor() const { return mark_color_; }
    double markTextSize() const { return mark_text_size_; }
    double penWidth() const { return pen_width_; }
    Q_INVOKABLE void rememberMark(int color, double text_size, double pen_width);
    void setSidebarWidth(double width);
    // The folders that were open in a sidebar open again.
    bool reopenSubfolders() const { return reopen_subfolders_; }
    void setReopenSubfolders(bool on);

    // What a launch without a file opens
    enum class Reopen : std::uint8_t { AllTabs, LastFile, Nothing };
    Q_ENUM(Reopen)
    Reopen reopen() const { return reopen_; }
    void setReopen(Reopen reopen);

    // The files and folders that were used last. A folder has a '/' at its end.
    QStringList recentFiles() const { return recent_; }
    void addRecentFile(const QString& path);
    void forgetRecentFile(const QString& path);

Q_SIGNALS:
    void changed();

private:
    void load();
    void store(const QString& key, const QVariant& value);
    void storeKeys();

    QSettings file_;
    bool wrap_ = false;
    bool line_numbers_ = true;
    bool git_changes_ = true;
    int preview_width_ = 0;
    int remote_pictures_ = Ask;
    bool crash_reports_ = true;
    bool usage_counts_ = true;
    bool privacy_notice_read_ = false;
    bool sync_scrolling_ = true;
    bool smart_markdown_ = true;
    Indentation indentation_;
    QString theme_ = QStringLiteral("honey");
    Appearance appearance_ = Appearance::System;
    Motion motion_ = Motion::System;
    bool typing_animations_ = true;
    double zoom_ = 1;
    double font_size_ = 14;
    QString font_family_ = QStringLiteral("monospace");
    double sidebar_width_ = default_sidebar;
    bool translucent_ = true;
    int mark_color_ = 0;
    double mark_text_size_ = 14;
    double pen_width_ = 3;
    bool reopen_subfolders_ = true;
    bool system_title_bar_ = false;
    Keymap keymap_;
    QVariantMap apps_before_;
    std::unique_ptr<ShortcutList> shortcuts_; // for the window with the settings
    Reopen reopen_ = Reopen::AllTabs;
    QStringList recent_;
};

} // namespace ord
