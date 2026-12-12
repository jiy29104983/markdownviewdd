#pragma once

#include "preview_status.h"

#include <QSettings>
#include <QString>
#include <QVariant>
#include <QtGlobal>

namespace ReadingSettings {

inline QVariant loadValue(const QString &key, const QVariant &fallback)
{
    const QSettings saved(QSettings::IniFormat, QSettings::UserScope,
                          QStringLiteral("markdownviewdd"), QStringLiteral("reading"));
    return saved.value(key, fallback);
}

inline bool saveValue(const QString &key, const QVariant &value)
{
    QSettings saved(QSettings::IniFormat, QSettings::UserScope,
                    QStringLiteral("markdownviewdd"), QStringLiteral("reading"));
    saved.setValue(key, value);
    saved.sync();
    return saved.status() == QSettings::NoError;
}

struct BooleanSetting
{
    const char *key;
    bool fallback;

    bool load() const { return loadValue(QLatin1String(key), fallback).toBool(); }
    bool save(bool value) const { return saveValue(QLatin1String(key), value); }
};

constexpr BooleanSetting codeVisualWrap{"codeBlocks/visualWrap", true};
constexpr BooleanSetting codeLineNumbers{"codeBlocks/lineNumbers", false};
constexpr BooleanSetting codeHighlight{"codeBlocks/highlight", true};
constexpr BooleanSetting compactLayout{"reading/compact", false};
constexpr BooleanSetting readingStats{"reading/statistics", true};
constexpr BooleanSetting useSansFont{"reading/useSansFont", false};
constexpr BooleanSetting headingIndent{"reading/headingIndent", false};
constexpr BooleanSetting relaxedLineHeight{"reading/relaxedLineHeight", true};
constexpr BooleanSetting limitReadingWidth{"reading/limitWidth", true};
constexpr BooleanSetting syncScrolling{"reading/syncScrolling", true};
constexpr BooleanSetting outlineVisible{"outline/visible", true};
constexpr BooleanSetting outlineOnRight{"outline/onRight", false};

inline QString colorPreset()
{
    const QString name = loadValue(QStringLiteral("reading/theme"), QStringLiteral("host")).toString();
    if (name == QLatin1String("light") || name == QLatin1String("dark") || name == QLatin1String("warm"))
        return name;
    return QStringLiteral("host");
}

inline RefreshMode refreshMode()
{
    const QString value = loadValue(
        QStringLiteral("reading/refreshMode"), QStringLiteral("automatic")).toString().toLower();
    return value == QStringLiteral("manual") ? RefreshMode::Manual : RefreshMode::Automatic;
}

inline bool setRefreshMode(RefreshMode mode)
{
    return saveValue(QStringLiteral("reading/refreshMode"),
                     mode == RefreshMode::Manual ? QStringLiteral("manual")
                                                 : QStringLiteral("automatic"));
}

inline int outlineWidth()
{
    bool ok = false;
    const int width = loadValue(QStringLiteral("outline/width"), 180).toInt(&ok);
    return ok ? qBound(100, width, 500) : 180;
}

inline bool setOutlineWidth(int width)
{
    return saveValue(QStringLiteral("outline/width"), qBound(100, width, 500));
}

inline Qt::DockWidgetArea dockArea()
{
    const QString value = loadValue(
        QStringLiteral("dock/area"), QStringLiteral("right")).toString().toLower();
    return value == QStringLiteral("left") ? Qt::LeftDockWidgetArea : Qt::RightDockWidgetArea;
}

inline bool setDockArea(Qt::DockWidgetArea area)
{
    if (area != Qt::LeftDockWidgetArea && area != Qt::RightDockWidgetArea) {
        return true;
    }
    return saveValue(QStringLiteral("dock/area"),
                     area == Qt::LeftDockWidgetArea ? QStringLiteral("left")
                                                    : QStringLiteral("right"));
}

} // namespace ReadingSettings
