// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QColor>
#include <QObject>
#include <QtQmlIntegration/qqmlintegration.h>

#include <array>
#include <cstdint>

class QQmlEngine;
class QJSEngine;

namespace ord {

// The colors of all parts of the window. Nothing else names a color.
enum class Token : std::uint8_t {
    Canvas,
    Surface,
    Surface2,
    Surface3,
    Line,
    Fg,
    FgMuted,
    Accent,
    AccentFg,
    AccentInk,
    AccentSoft,
    Focus,
    Danger,
    DangerFill,
    Ok,
    Selection,
    CurrentLine,
    Gutter,
};
inline constexpr std::size_t token_count = 18;

struct Palette {
    std::array<QRgb, token_count> colors;
};

class Theme : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool dark READ isDark WRITE setDark NOTIFY changed FINAL)
    Q_PROPERTY(QString font READ font CONSTANT FINAL)
    // Durations in milliseconds: for colors and fades, and for small movements.
    Q_PROPERTY(int quick READ quick CONSTANT FINAL)
    Q_PROPERTY(int medium READ medium CONSTANT FINAL)
    Q_PROPERTY(QColor canvas READ canvas NOTIFY changed FINAL)
    Q_PROPERTY(QColor surface READ surface NOTIFY changed FINAL)
    Q_PROPERTY(QColor surface2 READ surface2 NOTIFY changed FINAL)
    Q_PROPERTY(QColor surface3 READ surface3 NOTIFY changed FINAL)
    Q_PROPERTY(QColor line READ line NOTIFY changed FINAL)
    Q_PROPERTY(QColor fg READ fg NOTIFY changed FINAL)
    Q_PROPERTY(QColor fgMuted READ fgMuted NOTIFY changed FINAL)
    Q_PROPERTY(QColor accent READ accent NOTIFY changed FINAL)
    Q_PROPERTY(QColor accentFg READ accentFg NOTIFY changed FINAL)
    Q_PROPERTY(QColor accentInk READ accentInk NOTIFY changed FINAL)
    Q_PROPERTY(QColor accentSoft READ accentSoft NOTIFY changed FINAL)
    Q_PROPERTY(QColor focus READ focus NOTIFY changed FINAL)
    Q_PROPERTY(QColor danger READ danger NOTIFY changed FINAL)
    Q_PROPERTY(QColor dangerFill READ dangerFill NOTIFY changed FINAL)
    Q_PROPERTY(QColor ok READ ok NOTIFY changed FINAL)
    Q_PROPERTY(QColor selection READ selection NOTIFY changed FINAL)
    Q_PROPERTY(QColor currentLine READ currentLine NOTIFY changed FINAL)
    Q_PROPERTY(QColor gutter READ gutter NOTIFY changed FINAL)

public:
    // Without a default constructor, because QML would prefer that to create().
    explicit Theme(bool dark);
    ~Theme() override;

    // The one theme of the program, for QML.
    static Theme* create(QQmlEngine* engine, QJSEngine* script);

    bool isDark() const { return dark_; }
    void setDark(bool dark);
    QColor color(Token token) const;

    static QString font() { return QStringLiteral("Nunito"); }
    static int quick() { return 140; }
    static int medium() { return 240; }

    QColor canvas() const { return color(Token::Canvas); }
    QColor surface() const { return color(Token::Surface); }
    QColor surface2() const { return color(Token::Surface2); }
    QColor surface3() const { return color(Token::Surface3); }
    QColor line() const { return color(Token::Line); }
    QColor fg() const { return color(Token::Fg); }
    QColor fgMuted() const { return color(Token::FgMuted); }
    QColor accent() const { return color(Token::Accent); }
    QColor accentFg() const { return color(Token::AccentFg); }
    QColor accentInk() const { return color(Token::AccentInk); }
    QColor accentSoft() const { return color(Token::AccentSoft); }
    QColor focus() const { return color(Token::Focus); }
    QColor danger() const { return color(Token::Danger); }
    QColor dangerFill() const { return color(Token::DangerFill); }
    QColor ok() const { return color(Token::Ok); }
    QColor selection() const { return color(Token::Selection); }
    QColor currentLine() const { return color(Token::CurrentLine); }
    QColor gutter() const { return color(Token::Gutter); }

Q_SIGNALS:
    void changed();

private:
    bool dark_;
};

} // namespace ord
