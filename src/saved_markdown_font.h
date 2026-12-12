#pragma once

#include <QString>
#include <QVersionNumber>
#include <QtGlobal>

struct SavedFontPaths
{
    // Empty paths use Qt's IniFormat/UserScope root and the host executable dir.
    QString userConfigRoot;
    QString applicationDirectory;
    QString snapshotDirectory;
    // Leave null to use the running host executable's file version.
    QVersionNumber hostVersion;
};

struct SavedMarkdownFont
{
    enum class Result { Builtin, Configured, Failed };

    QString family;
    qreal pointSize = 12.0;
    Result result = Result::Builtin;
    QString configuredFamily;
    QString reason;
    bool familyFallback = false;
};

SavedMarkdownFont defaultMarkdownFont();
SavedMarkdownFont readSavedMarkdownFont(const SavedFontPaths &paths = SavedFontPaths());
QString markdownCodeFontFamily(const QString &bodyFamily);
