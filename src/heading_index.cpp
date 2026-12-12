#include "heading_index.h"
#include "markdown_blocks.h"
#include "source_navigation.h"

#include <QRegularExpression>
#include <QTextBlock>
#include <QTextDocument>

namespace {
struct SourceHeading
{
    int level;
    QString text;
    int line;
    int offset;
};

QString inlineText(const QString &markdown)
{
    static const QString markup = QStringLiteral("\\`*_~[<&");
    bool needsParsing = false;
    for (const QChar character : markdown) {
        if (markup.contains(character)) {
            needsParsing = true;
            break;
        }
    }
    if (!needsParsing) {
        return markdown.simplified();
    }
    // Parse only the small heading fragment for inline markup. The outline's
    // structure always comes from the already-rendered document, never this.
    QTextDocument fragment;
    fragment.setMarkdown(QStringLiteral("# ") + markdown, QTextDocument::MarkdownDialectGitHub);
    return fragment.toPlainText().simplified();
}
}

QVector<HeadingRecord> renderedHeadings(QTextDocument *document,
                                       QWidget *editor, quint64 version)
{
    QVector<HeadingRecord> result;
    if (!document || !editor || version == 0) {
        return result;
    }
    for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
        const int level = block.blockFormat().headingLevel();
        if (level >= 1 && level <= 6) {
            result.append({editor, version, level, block.text(), block.position(), -1, -1});
        }
    }
    return result;
}

bool mapHeadingSource(QVector<HeadingRecord> *headings, const QString &source)
{
    if (!headings) {
        return false;
    }
    for (HeadingRecord &heading : *headings) {
        heading.sourceLine = -1;
        heading.sourceOffset = -1;
    }
    if (headings->isEmpty()) {
        return true;
    }
    static const QRegularExpression closing(QStringLiteral("(?:^|[ \\t]+)#+[ \\t]*$"));
    QVector<SourceHeading> candidates;
    SourceHeading paragraph{};
    using MarkdownBlocks::Reader;
    Reader reader(source);
    while (reader.next()) {
        switch (reader.kind) {
        case Reader::RawHtml:
            // Multiline raw HTML can inject headings into the Qt document.
            return false;
        case Reader::Atx:
        case Reader::Setext: {
            if (reader.nestedInList)
                return false;
            const bool atx = reader.kind == Reader::Atx;
            if (atx)
                reader.text.remove(closing);
            const QString text = inlineText(atx ? reader.text : paragraph.text);
            if (!text.isEmpty()) {
                candidates.append({reader.level, text, atx ? reader.number : paragraph.line,
                                   atx ? reader.offset : paragraph.offset});
            }
            break;
        }
        case Reader::Paragraph:
            if (reader.first)
                paragraph = {0, reader.text, reader.number, reader.offset};
            else
                paragraph.text += QLatin1Char('\n') + reader.text;
            break;
        default:
            break;
        }
    }
    if (candidates.size() != headings->size()) {
        return false;
    }
    for (int i = 0; i < candidates.size(); ++i) {
        if (candidates.at(i).level != headings->at(i).level ||
            candidates.at(i).text != headings->at(i).text.simplified()) {
            return false;
        }
    }
    int scanned = 0;
    int scalarOffset = 0;
    for (int i = 0; i < candidates.size(); ++i) {
        const auto &candidate = candidates.at(i);
        scalarOffset += unicodeScalarCount(QStringView(source).mid(scanned, candidate.offset - scanned));
        scanned = candidate.offset;
        (*headings)[i].sourceLine = candidate.line;
        (*headings)[i].sourceOffset = scalarOffset;
    }
    return true;
}
