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

inline bool codeVisualWrap()
{
    return loadValue(QStringLiteral("codeBlocks/visualWrap"), true).toBool();
}

inline bool setCodeVisualWrap(bool enabled)
{
    return saveValue(QStringLiteral("codeBlocks/visualWrap"), enabled);
}

inline bool useSansFont()
{
    return loadValue(QStringLiteral("reading/useSansFont"), false).toBool();
}

inline bool setUseSansFont(bool enabled)
{
    return saveValue(QStringLiteral("reading/useSansFont"), enabled);
}

inline bool headingIndent()
{
    return loadValue(QStringLiteral("reading/headingIndent"), false).toBool();
}

inline bool setHeadingIndent(bool enabled)
{
    return saveValue(QStringLiteral("reading/headingIndent"), enabled);
}

inline bool relaxedLineHeight()
{
    return loadValue(QStringLiteral("reading/relaxedLineHeight"), true).toBool();
}

inline bool setRelaxedLineHeight(bool enabled)
{
    return saveValue(QStringLiteral("reading/relaxedLineHeight"), enabled);
}

inline bool limitReadingWidth()
{
    return loadValue(QStringLiteral("reading/limitWidth"), true).toBool();
}

inline bool setLimitReadingWidth(bool enabled)
{
    return saveValue(QStringLiteral("reading/limitWidth"), enabled);
}

inline bool syncScrolling()
{
    return loadValue(QStringLiteral("reading/syncScrolling"), true).toBool();
}

inline bool setSyncScrolling(bool enabled)
{
    return saveValue(QStringLiteral("reading/syncScrolling"), enabled);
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

inline bool outlineVisible()
{
    return loadValue(QStringLiteral("outline/visible"), true).toBool();
}

inline bool setOutlineVisible(bool visible)
{
    return saveValue(QStringLiteral("outline/visible"), visible);
}

inline bool outlineOnRight()
{
    return loadValue(QStringLiteral("outline/onRight"), false).toBool();
}

inline bool setOutlineOnRight(bool right)
{
    return saveValue(QStringLiteral("outline/onRight"), right);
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
