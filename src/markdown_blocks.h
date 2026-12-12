#pragma once

#include <QRegularExpression>
#include <QString>
#include <QVector>

// Keep source headings and code in the same block context. Qt remains the
// authority for the rendered structure. This reader supplies source locations
// and whitespace which QTextDocument no longer retains after Markdown import.
namespace MarkdownBlocks {

inline int whitespaceWidth(QChar ch, int column)
{
    if (ch == QLatin1Char(' '))
        return 1;
    return ch == QLatin1Char('\t') ? 4 - column % 4 : 0;
}

struct Line
{
    QString raw;
    int start = 0;
    int column = 0;
    int indent = 0;
    int whitespaceStart = 0;
    int whitespaceColumn = 0;

    // Markers are ASCII. Keep both QString indices and tab columns so a
    // structural prefix may end partway through a tab.
    void advance(int markerLength)
    {
        start += markerLength;
        column += markerLength;
        whitespaceStart = start;
        whitespaceColumn = column;
        while (start < raw.size()) {
            const int width = whitespaceWidth(raw.at(start), column);
            if (!width)
                break;
            column += width;
            ++start;
        }
        indent = column - whitespaceColumn;
    }

    bool blank() const { return start == raw.size(); }
    QString body() const { return raw.mid(start); }

    bool quote()
    {
        if (indent > 3 || blank() || raw.at(start) != QLatin1Char('>'))
            return false;
        advance(1);
        if (indent)
            --indent;
        return true;
    }

    int listItem()
    {
        static const QRegularExpression marker(QStringLiteral("^(?:[-+*]|[0-9]{1,9}[.)])(?=[ \\t]|$)"));
        const auto match = marker.match(raw.midRef(start));
        if (!match.hasMatch())
            return 0;
        const int width = indent + match.capturedLength();
        advance(match.capturedLength());
        // Five or more columns after a marker can start indented code.
        const int padding = blank() || indent > 4 ? 1 : indent;
        indent = qMax(0, indent - padding);
        return width + padding;
    }

    void appendCode(QString &original, QString &rendered) const
    {
        const int boundary = column - indent;
        int i = whitespaceStart;
        int col = whitespaceColumn;
        while (col < boundary)
            col += whitespaceWidth(raw.at(i++), col);
        original += QString(col - boundary, QLatin1Char(' ')) + raw.mid(i);
        rendered += QString(indent, QLatin1Char(' ')) + body();
    }
};

// A blank line terminates normal HTML blocks, even when the opening tag is
// self-closing. Raw text, comments and declarations have explicit terminators.
inline QString htmlTerminator(const QString &body, bool paragraph)
{
    if (!body.startsWith(QLatin1Char('<')))
        return {};
    if (body.startsWith(QStringLiteral("<!--")))
        return QStringLiteral("-->");
    if (body.startsWith(QStringLiteral("<?")))
        return QStringLiteral("?>");
    if (body.startsWith(QStringLiteral("<![CDATA[")))
        return QStringLiteral("]]>");
    if (body.startsWith(QStringLiteral("<!")) && body.size() > 2 && body.at(2).isUpper())
        return QStringLiteral(">");
    static const QRegularExpression raw(QStringLiteral("^<(script|pre|style|textarea)(?:[ \\t>]|$)"),
                                        QRegularExpression::CaseInsensitiveOption);
    const auto match = raw.match(body);
    if (match.hasMatch())
        return QStringLiteral("</") + match.captured(1) + QLatin1Char('>');
    static const QRegularExpression block(QStringLiteral(
        "^</?(?:address|article|aside|base|basefont|blockquote|body|caption|center|col|colgroup|"
        "dd|details|dialog|dir|div|dl|dt|fieldset|figcaption|figure|footer|form|frame|frameset|"
        "h[1-6]|head|header|hr|html|iframe|legend|li|link|main|menu|menuitem|nav|noframes|ol|"
        "optgroup|option|p|param|search|section|summary|table|tbody|td|tfoot|th|thead|title|tr|"
        "track|ul)(?:[ \\t>]|/>|$)"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression tag(QStringLiteral(
        "^</?[A-Za-z][A-Za-z0-9-]*(?:[ \\t]+[A-Za-z_:][A-Za-z0-9_.:-]*"
        "(?:[ \\t]*=[ \\t]*(?:\"[^\"]*\"|'[^']*'|[^ \\t\"'=<>\x60]+))?)*[ \\t]*/?>[ \\t]*$"));
    if (block.match(body).hasMatch() || (!paragraph && tag.match(body).hasMatch()))
        return QStringLiteral("\n");
    return {};
}

class Reader
{
public:
    enum Kind { Boundary, Paragraph, Atx, Setext, FenceStart, Fenced, Indented, RawHtml };
    explicit Reader(const QString &source) : source(source) {}

    Kind kind = Boundary;
    Line line;
    int number = -1;
    int offset = 0;
    int level = 0;
    QString text;
    QChar fence;
    bool first = false;
    bool nestedInList = false;

    bool next()
    {
        if (nextOffset == source.size())
            return false;
        offset = nextOffset;
        ++number;
        const QChar *data = source.constData();
        const int size = source.size();
        while (nextOffset < size) {
            const auto ch = data[nextOffset].unicode();
            if (ch == '\n' || ch == '\r')
                break;
            ++nextOffset;
        }
        line = Line{source.mid(offset, nextOffset - offset)};
        line.advance(0);
        if (nextOffset < source.size() && source.at(nextOffset++) == QLatin1Char('\r') &&
            nextOffset < source.size() && source.at(nextOffset) == QLatin1Char('\n'))
            ++nextOffset;
        kind = classify();
        return true;
    }

    void appendCode(QString &original, QString &rendered) const
    {
        line.appendCode(original, rendered);
        if (offset + line.raw.size() < nextOffset)
            original += QLatin1Char('\n');
        // Qt adds a terminal empty paragraph even without a final newline.
        rendered += QLatin1Char('\n');
    }

private:
    const QString &source;
    int nextOffset = 0;
    QVector<int> containers; // 0 is a quote, positive values are list widths.
    int fenceLength = 0;
    int fenceIndent = 0;
    QString htmlEnd;

    void continueContainers()
    {
        int depth = 0;
        for (int width : qAsConst(containers)) {
            if (width == 0) {
                if (!line.quote())
                    break;
            } else {
                if (!line.blank() && line.indent < width)
                    break;
                line.indent = qMax(0, line.indent - width);
            }
            ++depth;
        }
        if (depth != containers.size()) {
            containers.resize(depth);
            fence = QChar();
            htmlEnd.clear();
            first = true;
        }
    }

    Kind classify()
    {
        static const QRegularExpression delimiter(QStringLiteral("^(`{3,}|~{3,})(.*)$"));
        static const QRegularExpression thematic(QStringLiteral(
            "^(?:(?:\\*[ \\t]*){3,}|(?:-[ \\t]*){3,}|(?:_[ \\t]*){3,})$"));
        static const QRegularExpression atx(QStringLiteral("^(#{1,6})(?:[ \\t]+(.*)|$)"));
        static const QRegularExpression setext(QStringLiteral("^(=+|-+)[ \\t]*$"));
        first = false;
        continueContainers();
        if (!fence.isNull()) {
            const auto close = delimiter.match(line.body());
            if (line.indent < 4 && close.hasMatch() && close.captured(1).at(0) == fence &&
                close.capturedLength(1) >= fenceLength && close.captured(2).trimmed().isEmpty()) {
                fence = QChar();
                return Boundary;
            }
            line.indent = qMax(0, line.indent - fenceIndent);
            return Fenced;
        }
        if (!htmlEnd.isEmpty()) {
            if (htmlEnd == QStringLiteral("\n")) {
                if (line.blank())
                    htmlEnd.clear();
                return Boundary;
            }
            if (line.body().contains(htmlEnd, Qt::CaseInsensitive))
                htmlEnd.clear();
            return RawHtml;
        }

        // A single dash can underline the preceding paragraph or open a list.
        if (!first && kind == Paragraph && line.indent < 4 && setext.match(line.body()).hasMatch()) {
            level = line.body().startsWith(QLatin1Char('=')) ? 1 : 2;
            return Setext;
        }
        bool opened = false;
        nestedInList = false;
        while (!line.blank() && line.indent < 4) {
            const bool insideList = opened && containers.last() > 0;
            if (line.quote()) {
                containers.append(0);
            } else {
                const auto marker = line.raw.at(line.start);
                if (marker != QLatin1Char('-') && marker != QLatin1Char('*') &&
                    marker != QLatin1Char('+') && !marker.isDigit())
                    break;
                if (thematic.match(line.raw.midRef(line.start)).hasMatch())
                    break;
                const int width = line.listItem();
                if (!width)
                    break;
                containers.append(width);
            }
            nestedInList = nestedInList || insideList;
            opened = first = true;
        }
        const bool paragraph = !first && kind == Paragraph;
        if (!paragraph && (line.indent >= 4 || line.blank())) {
            first = first || kind != Indented;
            if (line.blank() && first)
                return Boundary;
            line.indent = qMax(0, line.indent - 4);
            return Indented;
        }
        if (line.blank())
            return Boundary;
        text = line.body();
        if (line.indent < 4) {
            const auto open = delimiter.match(text);
            if (open.hasMatch() && !(open.captured(1).startsWith(QLatin1Char('`')) &&
                                     open.captured(2).contains(QLatin1Char('`')))) {
                fence = open.captured(1).at(0);
                fenceLength = open.capturedLength(1);
                fenceIndent = opened ? 0 : line.indent;
                text = open.captured(2).trimmed();
                return FenceStart;
            }
            htmlEnd = htmlTerminator(text, paragraph);
            if (!htmlEnd.isEmpty()) {
                if (text.contains(htmlEnd, Qt::CaseInsensitive))
                    htmlEnd.clear();
                return Boundary;
            }
            const auto heading = atx.match(text);
            if (heading.hasMatch()) {
                level = heading.capturedLength(1);
                text = heading.captured(2);
                return Atx;
            }
            if (thematic.match(text).hasMatch())
                return Boundary;
        }
        first = !paragraph;
        return Paragraph;
    }
};

} // namespace MarkdownBlocks
