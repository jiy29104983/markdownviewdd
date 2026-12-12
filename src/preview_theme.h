#pragma once

#include <QPalette>
#include <QString>
#include <QtMath>

// Only plugin-owned widgets receive this palette. "host" always starts with
// the dock's current palette, including after a system theme change.
struct PreviewTheme
{
    static QColor mix(const QColor &a, const QColor &b, qreal weight)
    {
        const auto channel = [weight](int x, int y) { return qRound(x * weight + y * (1 - weight)); };
        return QColor(channel(a.red(), b.red()), channel(a.green(), b.green()),
                      channel(a.blue(), b.blue()));
    }

    static QPalette paletteFor(const QPalette &host, const QString &preset)
    {
        QPalette colors = host;
        const bool dark = preset == QLatin1String("dark");
        const bool warm = preset == QLatin1String("warm");
        if (dark || warm || preset == QLatin1String("light")) {
            const QColor page(dark ? 0x1e2127 : warm ? 0xfffaf0 : 0xffffff);
            const QColor ink(dark ? 0xe2e6ee : warm ? 0x453b30 : 0x24292f);
            const QColor link(dark ? 0x75baff : warm ? 0x96501f : 0x0969da);
            colors.setColor(QPalette::Base, page);
            colors.setColor(QPalette::Text, ink);
            colors.setColor(QPalette::Link, link);
            colors.setColor(QPalette::Highlight, link);
        }
        const PreviewTheme theme(colors);
        colors.setColor(QPalette::Text, theme.text);
        colors.setColor(QPalette::WindowText, theme.text);
        colors.setColor(QPalette::ButtonText, theme.text);
        colors.setColor(QPalette::Window, theme.panel);
        colors.setColor(QPalette::Button, theme.panel);
        colors.setColor(QPalette::AlternateBase, theme.code);
        colors.setColor(QPalette::Midlight, theme.border);
        colors.setColor(QPalette::Mid, theme.muted);
        colors.setColor(QPalette::Highlight, theme.accent);
        colors.setColor(QPalette::HighlightedText, theme.currentMatchText);
        colors.setColor(QPalette::Link, theme.link);
        colors.setColor(QPalette::PlaceholderText, theme.muted);
        for (const auto role : {QPalette::Text, QPalette::WindowText, QPalette::ButtonText})
            colors.setColor(QPalette::Disabled, role, mix(theme.text, theme.base, 0.43));
        return colors;
    }

    static qreal luminance(const QColor &color)
    {
        const auto linear = [](qreal value) {
            return value <= 0.04045 ? value / 12.92 : qPow((value + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF()) +
               0.0722 * linear(color.blueF());
    }

    explicit PreviewTheme(const QPalette &palette)
    {
        base = palette.color(QPalette::Base);
        const qreal page = luminance(base);
        const bool dark = page < 0.179;
        const auto readable = [page, dark](QColor color, QRgb lightInk, QRgb darkInk) {
            for (const auto &ink : {color, QColor(dark ? darkInk : lightInk)}) {
                const qreal value = luminance(ink);
                if ((qMax(page, value) + 0.05) / (qMin(page, value) + 0.05) >= 4.5)
                    return ink;
            }
            return QColor(dark ? Qt::white : Qt::black);
        };
        text = readable(palette.color(QPalette::Text), 0x24292f, 0xe2e6ee);
        accent = readable(palette.color(QPalette::Highlight), 0x0969da, 0x70b9ff);
        link = readable(palette.color(QPalette::Link), 0x0969da, 0x75baff);
        muted = readable(mix(text, base, dark ? 0.70 : 0.68), 0x424a55, 0xc1c9d4);
        const QColor tint = mix(accent, text, 0.34);
        panel = mix(tint, base, dark ? 0.055 : 0.045);
        sidebar = mix(tint, base, dark ? 0.036 : 0.027);
        border = mix(tint, base, dark ? 0.17 : 0.16);
        code = mix(tint, base, dark ? 0.078 : 0.052);
        active = mix(accent, base, dark ? 0.22 : 0.11);
        hover = mix(tint, base, dark ? 0.125 : 0.085);
        pressed = mix(accent, base, dark ? 0.30 : 0.18);
        success = QColor(dark ? 0x58c988 : 0x18834c);
        warning = QColor(dark ? 0xf1b959 : 0x996000);
        error = QColor(dark ? 0xff817a : 0xc0373d);
        match = QColor(dark ? 0x6a5019 : 0xffe797);
        matchText = QColor(dark ? 0xfff4ca : 0x412f03);
        currentMatch = accent;
        currentMatchText = luminance(accent) > 0.179 ? Qt::black : Qt::white;
    }

    QString buttonStyle() const
    {
        return QStringLiteral(
            "QToolButton { color: %5; selection-background-color: %3; background: transparent; border: 1px solid transparent;"
            " border-radius: 5px; padding: 0 3px; }"
            "QToolButton:disabled { color: %6; }"
            "QToolButton::menu-indicator { image: none; width: 0; height: 0; }"
            "QToolButton:enabled:hover { background: %1; }"
            "QToolButton:checked { background: %2; color: %3; }"
            "QToolButton:enabled:pressed, QToolButton:checked:hover { background: %4; }"
            "QToolButton:focus { border-color: %3; }")
            .arg(hover.name(), active.name(), accent.name(), pressed.name(),
                 text.name(), mix(text, base, 0.43).name());
    }

    QString inputStyle() const
    {
        return QStringLiteral(
            "QLineEdit { background: %1; color: %2; padding: 2px 6px;"
            " border: 1px solid %3; border-radius: 5px; }"
            "QLineEdit:focus { border-color: %4; }")
            .arg(base.name(), text.name(), border.name(), accent.name());
    }

    QColor base, text, muted, panel, sidebar, border, accent, link, active, hover, pressed;
    QColor success, warning, error, code, match, currentMatch, matchText, currentMatchText;
};
