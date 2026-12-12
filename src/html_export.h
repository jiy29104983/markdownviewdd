#pragma once

#include <QByteArray>
#include <QString>
#include <QUrl>

class QObject;

enum class ImageScope { DocumentDirectory, AllLocal, ReferencesOnly };

struct ImageExportOptions
{
    ImageScope scope = ImageScope::DocumentDirectory;
    qint64 maxImageBytes = 8 * 1024 * 1024;
    qint64 maxTotalBytes = 32 * 1024 * 1024;
};

struct HtmlExportResult
{
    QByteArray html;
    int embedded = 0;
    int skipped = 0;
    int filesRead = 0;
};

// Freeze the document and its base URL together, before a save dialog can
// switch tabs. Read local resources only once the user chooses an image scope.
struct HtmlSnapshot
{
    QString html;
    QUrl baseUrl;
    QString sourceFilePath;

    HtmlExportResult encode(const QObject *context, ImageExportOptions options = {}) const;
};
