#include "html_export.h"
#include "diagnostics.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMimeDatabase>
#include <QRegularExpression>

namespace {
QString decodeQtHtmlAttribute(QString value)
{
    // Decode Qt's serialization once, preserving whitespace and literal entities.
    return value.replace(QStringLiteral("&quot;"), QStringLiteral("\""))
        .replace(QStringLiteral("&gt;"), QStringLiteral(">"))
        .replace(QStringLiteral("&lt;"), QStringLiteral("<"))
        .replace(QStringLiteral("&amp;"), QStringLiteral("&"));
}

struct Image
{
    QByteArray dataUrl;
    qint64 size = 0;
};

Image readImage(const QString &path, const QString &root, ImageScope scope, qint64 limit)
{
    const QFileInfo info(path);
    if (path.isEmpty() || !info.isFile() || info.size() <= 0 || info.size() > limit) {
        return {};
    }
    const QString canonical = info.canonicalFilePath();
    if (canonical.isEmpty()) {
        return {};
    }
    if (scope == ImageScope::DocumentDirectory) {
        const QString relative = QDir(root).relativeFilePath(canonical);
        if (root.isEmpty() || QDir::isAbsolutePath(relative) || relative.startsWith(QStringLiteral("../"))) {
            return {};
        }
    }

    QFile file(canonical);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    const QString mime = QMimeDatabase().mimeTypeForData(&file).name();
    if (!mime.startsWith(QStringLiteral("image/"))) {
        return {};
    }
    const QByteArray bytes = file.read(info.size());
    if (bytes.size() != info.size() || !file.atEnd() || file.error() != QFile::NoError) {
        return {};
    }
    return {"data:" + mime.toLatin1() + ";base64," + bytes.toBase64(), bytes.size()};
}
}

HtmlExportResult HtmlSnapshot::encode(const QObject *context, ImageExportOptions options) const
{
    HtmlExportResult result;
    if (options.scope == ImageScope::ReferencesOnly) {
        result.html = html.toUtf8();
        return result;
    }

    // Qt writes src first. Alt/title text may itself contain a fake src.
    static const QRegularExpression imageSource(
        QStringLiteral(R"re(<img\s+src\s*=\s*(?:"([^"]*)"|'([^']*)'))re"),
        QRegularExpression::CaseInsensitiveOption);
    const QString root = baseUrl.isLocalFile() ? QDir(baseUrl.toLocalFile()).canonicalPath() : QString();
    QHash<QString, Image> images;
    QStringList skipped;
    qint64 remaining = options.maxTotalBytes;
    int offset = 0;
    auto matches = imageSource.globalMatch(html);
    while (matches.hasNext()) {
        const auto match = matches.next();
        const int capture = match.capturedStart(1) >= 0 ? 1 : 2;
        const QString source = decodeQtHtmlAttribute(match.captured(capture));
        const QUrl url = baseUrl.resolved(QUrl(source));
        // Resolving //host/path against a file base produces a file URL.
        // Leave network references unchanged, even in AllLocal mode.
        if (!url.host().isEmpty() || (!url.isLocalFile() && !url.isRelative())) {
            continue;
        }

        const QString path = url.toLocalFile();
        auto it = images.constFind(path);
        if (it == images.constEnd()) {
            const Image image = readImage(path, root, options.scope,
                                          qMin(options.maxImageBytes, remaining));
            it = images.insert(path, image);
            if (image.size > 0) {
                ++result.filesRead;
            }
        }
        // Each occurrence adds another data URL to the output, even on a cache hit.
        if (it->size == 0 || it->size > remaining) {
            skipped.append(source);
            continue;
        }
        remaining -= it->size;
        ++result.embedded;
        result.html += html.mid(offset, match.capturedStart(capture) - offset).toUtf8();
        result.html += it->dataUrl;
        offset = match.capturedEnd(capture);
    }

    if (!skipped.isEmpty()) {
        skipped.removeDuplicates();
        result.skipped = skipped.size();
        const int bodyEnd = html.lastIndexOf(QStringLiteral("</body>"), -1, Qt::CaseInsensitive);
        const int end = bodyEnd >= offset ? bodyEnd : html.size();
        result.html += html.mid(offset, end - offset).toUtf8();
        result.html += "\n<!-- markdownview-export: local images not embedded: ";
        result.html += skipped.join(QStringLiteral(", ")).toHtmlEscaped()
            .replace(QStringLiteral("--"), QStringLiteral("&#45;&#45;")).toUtf8();
        result.html += " -->\n";
        offset = end;
    }
    result.html += html.mid(offset).toUtf8();
    Diagnostics::write(context,
        QStringLiteral("HTML export embedded=%1, files=%2, source bytes=%3, skipped=%4")
            .arg(result.embedded).arg(result.filesRead)
            .arg(options.maxTotalBytes - remaining).arg(result.skipped));
    return result;
}
