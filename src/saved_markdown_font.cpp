#include "saved_markdown_font.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFontInfo>
#include <QSettings>
#include <QStringList>
#include <QTemporaryFile>
#include <QUuid>

#if defined(Q_OS_WIN)
#include <qt_windows.h>
#include <winver.h>
#endif

namespace {
// Official Windows releases and the public source tags use different theme
// tables. The release orders are pinned in tests/fixtures/host-theme-maps/.
const QStringList kCommonThemes = {
    QStringLiteral("Default"), QStringLiteral("Bespin"), QStringLiteral("Black board"),
    QStringLiteral("Blue light")
};
const QStringList kLegacyThemes = kCommonThemes + QStringList{
    QStringLiteral("Choco"), QStringLiteral("DansLeRuSH-Dark"),
    QStringLiteral("Deep Black"), QStringLiteral("HotFudgeSundae"), QStringLiteral("Monokai"),
    QStringLiteral("One Dark"), QStringLiteral("Twilight"), QStringLiteral("yellow rice"),
    QStringLiteral("bean green")
};
const QStringList kThemes393 = kCommonThemes + QStringList{
    QStringLiteral("Deep Black"), QStringLiteral("Monokai"), QStringLiteral("One Dark"),
    QStringLiteral("yellow rice"), QStringLiteral("bean green")
};

QVersionNumber executableVersion()
{
#if defined(Q_OS_WIN)
    const auto path = QDir::toNativeSeparators(QCoreApplication::applicationFilePath()).toStdWString();
    DWORD handle = 0;
    const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &handle);
    if (!size)
        return {};
    QByteArray data(int(size), Qt::Uninitialized);
    if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data()))
        return {};

    void *block = nullptr;
    UINT length = 0;
    if (!VerQueryValueW(data.constData(), L"\\", &block, &length) || length < sizeof(VS_FIXEDFILEINFO))
        return {};
    const auto *info = static_cast<const VS_FIXEDFILEINFO *>(block);
    if (info->dwSignature != VS_FFI_SIGNATURE)
        return {};
    return {HIWORD(info->dwFileVersionMS), LOWORD(info->dwFileVersionMS),
            HIWORD(info->dwFileVersionLS), LOWORD(info->dwFileVersionLS)};
#else
    return {};
#endif
}

const QStringList *releaseThemes(const QVersionNumber &version)
{
    if (QVersionNumber(3, 9, 3).isPrefixOf(version))
        return &kThemes393;
    if (QVersionNumber(3, 8, 3).isPrefixOf(version) ||
        QVersionNumber(3, 9, 0).isPrefixOf(version) ||
        QVersionNumber(3, 9, 1).isPrefixOf(version) ||
        QVersionNumber(3, 9, 2).isPrefixOf(version))
        return &kLegacyThemes;
    return nullptr;
}

QString builtinFamily()
{
#if defined(Q_OS_WIN)
    return QStringLiteral("Courier New");
#elif defined(Q_OS_MAC)
    return QStringLiteral("Menlo");
#else
    return QStringLiteral("Courier 10 Pitch");
#endif
}

bool familyAvailable(const QString &family)
{
    return QFontDatabase().families().contains(family, Qt::CaseInsensitive);
}

QString userConfigRoot()
{
    // Never instantiate a reader on a live host path: destruction of such a
    // QSettings reader can flush the host's pending, shared-cache writes.
    const QString organization = QStringLiteral("notepad/markdownview-path-%1")
        .arg(QUuid::createUuid().toString(QUuid::Id128));
    QSettings locator(QSettings::IniFormat, QSettings::UserScope, organization);
    QDir directory = QFileInfo(locator.fileName()).absoluteDir();
    directory.cdUp();
    return directory.absolutePath();
}

bool copySnapshot(const QString &path, const QString &directory, QTemporaryFile &file)
{
    file.setFileTemplate(QDir(directory.isEmpty() ? QDir::tempPath() : directory)
                             .filePath(QStringLiteral("markdownview-font-XXXXXX.ini")));
    QFile source(path);
    if (!source.open(QIODevice::ReadOnly) || !file.open()) {
        return false;
    }
    const QByteArray bytes = source.readAll();
    if (source.error() != QFile::NoError || file.write(bytes) != bytes.size() || !file.flush()) {
        return false;
    }
    file.close();
    return true;
}

bool decodeFont(const QVariant &value, QString *family, qreal *pointSize)
{
    const QStringList fields = value.toStringList();
    if (fields.size() != 5 || fields.at(0).trimmed().isEmpty()) {
        return false;
    }
    bool valid = false;
    const int points = fields.at(1).toInt(&valid);
    if (!valid || points <= 0) {
        return false;
    }
    for (int index = 2; index < 5; ++index) {
        const int flag = fields.at(index).toInt(&valid);
        if (!valid || (flag != 0 && flag != 1)) {
            return false;
        }
    }
    *family = fields.at(0);
    *pointSize = points;
    return true;
}
}

SavedMarkdownFont defaultMarkdownFont()
{
    SavedMarkdownFont font;
    font.family = builtinFamily();
    if (!familyAvailable(font.family)) {
        font.family = QFontInfo(QFontDatabase::systemFont(QFontDatabase::GeneralFont)).family();
        font.familyFallback = true;
    }
    return font;
}

QString markdownCodeFontFamily(const QString &bodyFamily)
{
    const QFontDatabase database;
    const QStringList families = database.families();
    for (const QString &family : {bodyFamily, QStringLiteral("Consolas"), builtinFamily(),
                                  QStringLiteral("DejaVu Sans Mono")}) {
        if (families.contains(family, Qt::CaseInsensitive) && database.isFixedPitch(family)) {
            return family;
        }
    }
    return QFontInfo(QFontDatabase::systemFont(QFontDatabase::FixedFont)).family();
}

SavedMarkdownFont readSavedMarkdownFont(const SavedFontPaths &paths)
{
    SavedMarkdownFont font = defaultMarkdownFont();
    const auto fail = [&font](const QString &reason) {
        font.result = SavedMarkdownFont::Result::Failed;
        font.reason = reason;
        return font;
    };
    const QDir root(paths.userConfigRoot.isEmpty() ? userConfigRoot() : paths.userConfigRoot);
    const QString generalPath = root.filePath(QStringLiteral("notepad/nddsets.ini"));
    int themeId = 0;
    if (QFileInfo::exists(generalPath)) {
        QTemporaryFile snapshot;
        if (!copySnapshot(generalPath, paths.snapshotDirectory, snapshot)) {
            return fail(QStringLiteral("main-config-read-failed"));
        }
        QSettings general(snapshot.fileName(), QSettings::IniFormat);
        general.setFallbacksEnabled(false);
        general.setIniCodec("UTF-8");
        bool valid = false;
        themeId = general.value(QStringLiteral("skinid"), 0).toString().toInt(&valid);
        if (!valid || themeId < 0 || general.status() != QSettings::NoError) {
            return fail(QStringLiteral("invalid-saved-theme"));
        }
    }

    // Old theme files can survive an in-place upgrade. Never infer the
    // selected theme from the directories still present on disk.
    QString theme = kCommonThemes.value(themeId);
    if (theme.isEmpty()) {
        const auto *themes = releaseThemes(paths.hostVersion.isNull()
            ? executableVersion() : paths.hostVersion);
        if (!themes)
            return fail(QStringLiteral("unknown-host-theme-map"));
        theme = themes->value(themeId);
        if (theme.isEmpty())
            return fail(QStringLiteral("invalid-saved-theme"));
    }
    QString sourcePath = root.filePath(
        QStringLiteral("notepad/userstyle/%1/markdown.ini").arg(theme));
    if (!QFileInfo::exists(sourcePath)) {
        const QDir application(paths.applicationDirectory.isEmpty()
            ? QCoreApplication::applicationDirPath() : paths.applicationDirectory);
        sourcePath = application.filePath(QStringLiteral("themes/%1/markdown.ini").arg(theme));
        if (!QFileInfo::exists(sourcePath)) {
            return font;
        }
    }

    QTemporaryFile snapshot;
    if (!copySnapshot(sourcePath, paths.snapshotDirectory, snapshot)) {
        return fail(QStringLiteral("markdown-config-read-failed"));
    }
    QSettings settings(snapshot.fileName(), QSettings::IniFormat);
    settings.setFallbacksEnabled(false);
    QString key = QStringLiteral("Scintilla/Markdown/style0/font");
    if (!settings.contains(key)) {
        // Only non-Default themes load defaultfont before initializing style0.
        key = QStringLiteral("Scintilla/Markdown/defaultfont");
        if (themeId == 0 || !settings.contains(key)) {
            return settings.status() == QSettings::NoError ? font
                : fail(QStringLiteral("invalid-markdown-ini"));
        }
    }
    QString family;
    qreal points = 0.0;
    if (!decodeFont(settings.value(key), &family, &points) ||
        settings.status() != QSettings::NoError) {
        return fail(QStringLiteral("invalid-markdown-font"));
    }
    font.configuredFamily = family;
    font.pointSize = points;
    font.result = SavedMarkdownFont::Result::Configured;
    font.familyFallback = !familyAvailable(family);
    if (!font.familyFallback) {
        font.family = family;
    } else {
        font.reason = QStringLiteral("font-family-unavailable");
    }
    return font;
}
