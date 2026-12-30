// SPDX-FileCopyrightText: 2026 The Ord authors
// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <QColor>
#include <QObject>
#include <QVariantAnimation>
#include <QtQmlIntegration/qqmlintegration.h>

#include <array>
#include <cstdint>
#include <span>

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
    SynKeyword,
    SynString,
    SynNumber,
    SynComment,
    SynFunction,
    SynType,
    SynProperty,
    SynTag,
    SynAttribute,
    SynPunctuation,
    SynHeading,
    SynEscape,
};
inline constexpr std::size_t token_count = 30;

struct Palette {
    std::array<QRgb, token_count> colors;
    bool operator==(const Palette&) const = default;
};

// What may move in the window: nothing, only fades, or all.
enum class Motion : std::uint8_t { None, Fades, Full };

class Theme : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool dark READ isDark WRITE setDark NOTIFY changed FINAL)
    // Changes with all colors, for what reads color().
    Q_PROPERTY(int revision READ revision NOTIFY changed FINAL)
    Q_PROPERTY(QString font READ font CONSTANT FINAL)
    // Durations of fades in milliseconds. 0 without any motion.
    Q_PROPERTY(int quick READ quick NOTIFY motionChanged FINAL)
    Q_PROPERTY(int medium READ medium NOTIFY motionChanged FINAL)
    // The same for what moves or grows. 0 also with reduced motion.
    Q_PROPERTY(int quickMove READ quickMove NOTIFY motionChanged FINAL)
    Q_PROPERTY(int mediumMove READ mediumMove NOTIFY motionChanged FINAL)
    // Springs have no duration, so they ask for this.
    Q_PROPERTY(bool moves READ moves NOTIFY motionChanged FINAL)
    Q_PROPERTY(bool highContrast READ highContrast NOTIFY contrastChanged FINAL)
    // The width of the lines around panels
    Q_PROPERTY(int outline READ outline NOTIFY contrastChanged FINAL)
    Q_PROPERTY(int motion READ motionLevel NOTIFY motionChanged FINAL)
    Q_PROPERTY(QColor canvas READ canvas NOTIFY changed FINAL)
    // The canvas of a window that shows a blurred desktop
    Q_PROPERTY(QColor glass READ glass NOTIFY changed FINAL)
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
    // From Token::SynKeyword to Token::SynEscape
    Q_PROPERTY(QList<QColor> syntax READ syntax NOTIFY changed FINAL)

public:
    // Without a default constructor, because QML would prefer that to create().
    explicit Theme(bool dark);
    ~Theme() override;

    // The one theme of the program, for QML.
    static Theme* create(QQmlEngine* engine, QJSEngine* script);

    bool isDark() const { return dark_; }
    void setDark(bool dark);
    bool highContrast() const { return high_contrast_; }
    void setHighContrast(bool high);
    int outline() const { return high_contrast_ ? 2 : 1; }
    static std::span<const char* const> names(); // Honey is the first one.
    // Honey, if there is no theme with this name
    void setName(const QString& name);
    QColor color(Token token) const {
        return QColor::fromRgb(now_.colors.at(static_cast<std::size_t>(token)));
    }
    // What the colors will be when nothing fades.
    const Palette& palette() const;
    int revision() const { return revision_; }

    static QString font() { return QStringLiteral("Nunito"); }
    // The one of the program. Null in some tests.
    static const Theme* instance();
    void setMotion(Motion motion);
    int motionLevel() const { return static_cast<int>(motion_); }
    bool moves() const { return motion_ == Motion::Full; }
    int quick() const { return motion_ == Motion::None ? 0 : 140; }
    int medium() const { return motion_ == Motion::None ? 0 : 240; }
    int quickMove() const { return moves() ? quick() : 0; }
    int mediumMove() const { return moves() ? medium() : 0; }

    QColor canvas() const { return color(Token::Canvas); }
    // So clear that text is still easy to read, and symbols are easy to see, over a black and
    // over a white desktop
    static constexpr double glass_light = 0.82;
    static constexpr double glass_dark = 0.75;
    QColor glass() const {
        QColor glass = canvas();
        glass.setAlphaF(static_cast<float>(dark_ ? glass_dark : glass_light));
        return glass;
    }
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
    QList<QColor> syntax() const;

Q_SIGNALS:
    void changed();
    void motionChanged();
    void contrastChanged();

private:
    void changePalette();

    std::size_t name_ = 0;
    bool dark_;
    bool high_contrast_ = false;
    Motion motion_ = Motion::Full;
    Palette from_{};
    Palette now_{};
    int revision_ = 0;
    QVariantAnimation fade_;
};

} // namespace ord
