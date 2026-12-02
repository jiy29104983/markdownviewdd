#include "heading_index.h"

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
    static const QRegularExpression atx(QStringLiteral("^ {0,3}(#{1,6})(?:[ \\t]+(.*)|$)"));
    static const QRegularExpression closing(QStringLiteral("(?:^|[ \\t]+)#+[ \\t]*$"));
    static const QRegularExpression fence(QStringLiteral("^ {0,3}(`{3,}|~{3,})(.*)$"));
    static const QRegularExpression setext(QStringLiteral("^ {0,3}(=+|-+)[ \\t]*$"));
    static const QRegularExpression thematicBreak(QStringLiteral(
        "^ {0,3}(?:(?:\\*[ \\t]*){3,}|(?:-[ \\t]*){3,}|(?:_[ \\t]*){3,})$"));
    static const QRegularExpression quote(QStringLiteral("^ {0,3}>[ \\t]?"));
    static const QRegularExpression list(QStringLiteral("^ {0,3}(?:[-+*]|[0-9]{1,9}[.)])[ \\t]+"));
    // Recognize ordinary URI/email autolinks before rejecting raw HTML. The
    // email subset starts with an alphanumeric character so declarations and
    // comments cannot be mistaken for links (for example, <!DOCTYPE@x>).
    static const QRegularExpression autolink(QStringLiteral(
        "^<(?:[A-Za-z][A-Za-z0-9+.-]{1,31}:[^\\x00-\\x20<>]*|"
        "[A-Za-z0-9][A-Za-z0-9.!#$%&'*+/=?^_`{|}~-]*@"
        "[A-Za-z0-9](?:[A-Za-z0-9.-]*[A-Za-z0-9])?)>"));
    static const QRegularExpression singleLineComment(QStringLiteral(
        "^<!--(?:(?!-->).)*-->$"));
    static const QRegularExpression safeSingleLineHtml(QStringLiteral(
        "^<(?:[A-Za-z][A-Za-z0-9-]*\\b[^>]*/>|"
        "(?:kbd|a|span|sup|sub|u|b|i|em|strong|code|del|ins|mark|small|s)\\b[^>]*>.*</\\s*(?:kbd|a|span|sup|sub|u|b|i|em|strong|code|del|ins|mark|small|s)\\s*>)$"),
        QRegularExpression::CaseInsensitiveOption);
    QVector<SourceHeading> candidates;
    QChar fenceChar;
    int fenceLength = 0;
    int fenceQuoteDepth = 0;
    int fenceListIndent = 0;
    int listIndent = 0;
    int listQuoteDepth = 0;
    QString paragraph;
    int paragraphLine = -1;
    int paragraphOffset = -1;
    int lineNumber = 0;
    int scalarOffset = 0;
    int start = 0;
    while (start < source.size()) {
        int end = start;
        while (end < source.size() && source.at(end) != QLatin1Char('\n') &&
               source.at(end) != QLatin1Char('\r')) {
            ++end;
        }
        int next = end;
        if (next < source.size() && source.at(next++) == QLatin1Char('\r') &&
            next < source.size() && source.at(next) == QLatin1Char('\n')) {
            ++next;
        }
        const QString originalLine = source.mid(start, end - start);
        QString line = originalLine;
        int quoteDepth = 0;
        if (!fenceChar.isNull()) {
            // Only strip the opening fence's containers. Extra quote/list
            // markers inside code are literal, not new containers or closers.
            while (quoteDepth < fenceQuoteDepth) {
                const auto match = quote.match(line);
                if (!match.hasMatch()) {
                    break;
                }
                line.remove(0, match.capturedLength());
                ++quoteDepth;
            }
            int indent = 0;
            while (indent < line.size() && line.at(indent) == QLatin1Char(' ')) {
                ++indent;
            }
            if (quoteDepth < fenceQuoteDepth ||
                (!line.trimmed().isEmpty() && indent < fenceListIndent)) {
                // Leaving a container implicitly closes its fenced code block.
                fenceChar = QChar();
                line = originalLine;
            } else {
                line.remove(0, qMin(indent, fenceListIndent));
            }
        }
        if (fenceChar.isNull()) {
            quoteDepth = 0;
            for (;;) {
                const auto match = quote.match(line);
                if (!match.hasMatch()) {
                    break;
                }
                line.remove(0, match.capturedLength());
                ++quoteDepth;
            }
            if (quoteDepth != listQuoteDepth) {
                listIndent = 0;
            }
            listQuoteDepth = quoteDepth;
            int indent = 0;
            while (indent < line.size() && line.at(indent) == QLatin1Char(' ')) {
                ++indent;
            }
            if (indent >= listIndent) {
                line.remove(0, listIndent);
            } else if (!line.trimmed().isEmpty()) {
                listIndent = 0;
            }
            const auto listMatch = list.match(line);
            if (listMatch.hasMatch()) {
                const bool isThematicBreak = thematicBreak.match(line).hasMatch();
                listIndent += listMatch.capturedLength();
                line.remove(0, listMatch.capturedLength());
                // This scanner only tracks quotes outside a list. An inner
                // quote/list can hide both a real heading and its code fence,
                // then leave a same-named code line as a plausible candidate.
                // Reject unsupported stacks instead of assigning a source line.
                if (quote.match(line).hasMatch() ||
                    (!isThematicBreak && !thematicBreak.match(line).hasMatch() &&
                     list.match(line).hasMatch())) {
                    return false;
                }
            }
        }
        const QString trimmed = line.trimmed();
        const auto fenceMatch = fence.match(line);
        if (!fenceChar.isNull()) {
            if (fenceMatch.hasMatch() && fenceMatch.captured(1).at(0) == fenceChar &&
                fenceMatch.capturedLength(1) >= fenceLength && fenceMatch.captured(2).trimmed().isEmpty()) {
                fenceChar = QChar();
            }
            paragraph.clear();
        } else if (fenceMatch.hasMatch() &&
                   !(fenceMatch.captured(1).startsWith(QLatin1Char('`')) &&
                     fenceMatch.captured(2).contains(QLatin1Char('`')))) {
            fenceChar = fenceMatch.captured(1).at(0);
            fenceLength = fenceMatch.capturedLength(1);
            fenceQuoteDepth = quoteDepth;
            fenceListIndent = listIndent;
            paragraph.clear();
        } else if (trimmed.isEmpty()) {
            paragraph.clear();
        } else if (trimmed.startsWith(QLatin1Char('<')) &&
                   !line.startsWith(QStringLiteral("    ")) && !line.startsWith(QLatin1Char('\t')) &&
                   !autolink.match(trimmed).hasMatch()) {
            if (singleLineComment.match(trimmed).hasMatch() ||
                safeSingleLineHtml.match(trimmed).hasMatch()) {
                paragraph.clear();
            } else {
                // Multi-line raw HTML blocks (script/style/comments/etc.) have
                // different closing rules; fail closed rather than mis-mapping.
                return false;
            }
        } else {
            const auto heading = atx.match(line);
            const auto underline = setext.match(line);
            if (heading.hasMatch()) {
                QString body = heading.captured(2);
                body.remove(closing);
                // An ATX closing sequence may occupy the entire body. Qt does
                // not emit an indexed block for an empty ATX heading.
                const QString text = inlineText(body);
                if (!text.isEmpty()) {
                    candidates.append({heading.capturedLength(1), text, lineNumber, scalarOffset});
                }
                paragraph.clear();
            } else if (underline.hasMatch() && !paragraph.isEmpty()) {
                candidates.append({underline.captured(1).startsWith(QLatin1Char('=')) ? 1 : 2,
                                   inlineText(paragraph), paragraphLine, paragraphOffset});
                paragraph.clear();
            } else if (!line.startsWith(QStringLiteral("    ")) && !line.startsWith(QLatin1Char('\t'))) {
                if (paragraph.isEmpty()) {
                    paragraphLine = lineNumber;
                    paragraphOffset = scalarOffset;
                } else {
                    paragraph += QLatin1Char('\n');
                }
                paragraph += line;
            } else {
                paragraph.clear();
            }
        }
        scalarOffset += source.mid(start, next - start).toUcs4().size();
        start = next;
        ++lineNumber;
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
    for (int i = 0; i < candidates.size(); ++i) {
        (*headings)[i].sourceLine = candidates.at(i).line;
        (*headings)[i].sourceOffset = candidates.at(i).offset;
    }
    return true;
}
