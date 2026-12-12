#include "code_highlighter.h"

#include <QHash>
#include <QSet>
#include <QTextBlock>

namespace {
constexpr int kSyntaxProperty = QTextFormat::UserProperty + 61;
// Bound the work for pasted/minified data and the number of retained formats.
constexpr int kLineLimit = 4096;
constexpr int kDocumentBudget = 256 * 1024;
constexpr int kRangeLimit = 256;

enum Language { Unknown, Cpp, JavaScript, Python, Json, Shell, Sql };

Language languageFor(const QString &tag)
{
    static const QHash<QString, Language> languages = {
        {QStringLiteral("c"), Cpp}, {QStringLiteral("cpp"), Cpp}, {QStringLiteral("c++"), Cpp},
        {QStringLiteral("cxx"), Cpp}, {QStringLiteral("js"), JavaScript},
        {QStringLiteral("javascript"), JavaScript}, {QStringLiteral("ts"), JavaScript},
        {QStringLiteral("typescript"), JavaScript}, {QStringLiteral("py"), Python},
        {QStringLiteral("python"), Python}, {QStringLiteral("python3"), Python},
        {QStringLiteral("json"), Json}, {QStringLiteral("sh"), Shell},
        {QStringLiteral("bash"), Shell}, {QStringLiteral("shell"), Shell},
        {QStringLiteral("zsh"), Shell}, {QStringLiteral("sql"), Sql}
    };
    return languages.value(tag, Unknown);
}

QSet<QString> words(const QString &text)
{
    const QStringList list = text.split(QLatin1Char(' '));
    return QSet<QString>(list.cbegin(), list.cend());
}

bool isKeyword(Language language, const QString &word)
{
    static const QHash<Language, QSet<QString>> keywords = {
        {Cpp, words(QStringLiteral(
            "alignas auto bool break case catch char class const constexpr continue default delete "
            "do double else enum explicit extern float for friend if inline int long namespace new "
            "noexcept operator override private protected public return short signed sizeof static "
            "struct switch template this throw try typedef typename union unsigned using virtual "
            "void volatile while"))},
        {JavaScript, words(QStringLiteral(
            "as async await boolean break case catch class const continue default delete do else enum "
            "export extends finally for from function if implements import in instanceof interface let "
            "new number of private protected public readonly return static string super switch this "
            "throw try type typeof var void while yield"))},
        {Python, words(QStringLiteral(
            "and as assert async await break class continue def del elif else except finally for "
            "from global if import in is lambda nonlocal not or pass raise return try while with yield"))},
        {Shell, words(QStringLiteral(
            "case cd do done echo elif else esac exit export fi for function if in local printf "
            "read return set source then until while"))},
        {Sql, words(QStringLiteral(
            "add all alter and as asc by case create delete desc distinct drop else end exists from "
            "group having in index inner insert into is join left like limit not offset on or order "
            "outer primary right select set table then union update values when where with"))}
    };
    const auto it = keywords.constFind(language);
    return it != keywords.cend() && it->contains(word);
}

bool identifier(QChar ch)
{
    return ch.isLetterOrNumber() || ch == QLatin1Char('_');
}
}

CodeHighlighter::CodeHighlighter(const QColor &background, bool enabled)
    : m_remaining(enabled ? kDocumentBudget : 0)
{
    const bool dark = qGray(background.rgb()) < 128;
    const QRgb lightColors[] = {0xa52a49, 0x0550ae, 0x116047, 0x6d40ae, 0x596774};
    const QRgb darkColors[] = {0xff92a0, 0x8acbff, 0x9adfbd, 0xd2afff, 0xa1abb8};
    for (int i = 0; i < TokenCount; ++i) {
        m_format[i].setForeground(QColor(dark ? darkColors[i] : lightColors[i]));
        m_format[i].setProperty(kSyntaxProperty, true);
    }
}

void CodeHighlighter::apply(const QTextBlock &block, bool firstLine)
{
    const auto format = block.blockFormat();
    if (!format.hasProperty(QTextFormat::BlockCodeLanguage))
        return;

    QTextLayout *layout = block.layout();
    const auto previous = layout->formats();
    QVector<QTextLayout::FormatRange> ranges;
    for (const auto &range : previous) {
        if (!range.format.boolProperty(kSyntaxProperty))
            ranges.append(range);
    }

    const int length = block.length() - 1;
    if (block.position() != m_nextPosition)
        m_inKnownFence = false;
    if (firstLine) {
        m_inKnownFence = true;
        m_terminator.clear();
    }
    // Until the source index arrives, Qt's trailing empty paragraph is
    // indistinguishable from a blank line between two lines of a comment.
    if (!length && !m_inKnownFence && !m_terminator.isEmpty()) {
        m_needsBoundaries = true;
    } else if (length <= kLineLimit && length <= m_remaining) {
        const QString language = format.stringProperty(QTextFormat::BlockCodeLanguage).toLower();
        if (block.position() != m_nextPosition || language != m_language)
            m_terminator.clear();
        m_language = language;
        m_nextPosition = block.position() + block.length();
        if (length)
            scan(block.text(), ranges);
    }
    if (ranges != previous)
        layout->setFormats(ranges);
}

void CodeHighlighter::scan(const QString &line, QVector<QTextLayout::FormatRange> &ranges)
{
    const Language lang = languageFor(m_language);
    if (lang == Unknown)
        return;
    m_remaining -= line.size();
    const bool slash = lang == Cpp || lang == JavaScript;
    const int limit = ranges.size() + kRangeLimit;
    int i = 0;
    while (i < line.size() && ranges.size() < limit) {
        const int start = i;
        const QChar ch = line.at(i);
        const QChar next = i + 1 < line.size() ? line.at(i + 1) : QChar();
        Token token;
        if (m_terminator.isEmpty()) {
            if ((slash || lang == Sql) && ch == '/' && next == '*') {
                m_terminator = QStringLiteral("*/");
                i += 2;
            } else if (lang == Python && (ch == '\'' || ch == '"') && ch == next &&
                       i + 2 < line.size() && line.at(i + 2) == ch) {
                m_terminator = QString(3, ch);
                i += 3;
            }
        }
        if (!m_terminator.isEmpty()) {
            token = m_terminator == QLatin1String("*/") ? Comment : String;
            const int end = line.indexOf(m_terminator, i);
            i = end < 0 ? line.size() : end + m_terminator.size();
            if (end >= 0)
                m_terminator.clear();
        } else if ((slash && ch == '/' && next == '/') ||
                   (lang == Sql && ch == '-' && next == '-') ||
                   ((lang == Python || lang == Shell) && ch == '#')) {
            token = Comment;
            i = line.size();
        } else if (ch == '"' || (ch == '\'' && lang != Json) ||
                   (ch == '`' && (lang == JavaScript || lang == Sql || lang == Shell))) {
            ++i;
            while (i < line.size()) {
                const QChar current = line.at(i++);
                if (current == ch)
                    break;
                if (current == '\\' && i < line.size() && !(lang == Shell && ch == '\''))
                    ++i;
            }
            token = lang == Json && line.midRef(i).trimmed().startsWith(QLatin1Char(':')) ? Name : String;
        } else if (ch.isDigit()) {
            ++i;
            while (i < line.size() && (identifier(line.at(i)) || line.at(i) == '.'))
                ++i;
            token = Literal;
        } else if ((lang == Cpp && ch == '#') || (lang == Shell && ch == '$')) {
            ++i;
            while (i < line.size() && identifier(line.at(i)))
                ++i;
            token = lang == Cpp ? Keyword : Name;
        } else if (identifier(ch)) {
            ++i;
            while (i < line.size() && identifier(line.at(i)))
                ++i;
            QString word = line.mid(start, i - start);
            if (lang == Sql)
                word = word.toLower();
            if (isKeyword(lang, word))
                token = Keyword;
            else if (word == QLatin1String("true") || word == QLatin1String("false") ||
                     word == QLatin1String("null") || word == QLatin1String("nullptr") ||
                     word == QLatin1String("undefined") || word == QLatin1String("True") ||
                     word == QLatin1String("False") || word == QLatin1String("None"))
                token = Literal;
            else if (i < line.size() && line.at(i) == '(')
                token = Name;
            else
                continue;
        } else {
            ++i;
            continue;
        }
        ranges.append({start, i - start, m_format[token]});
    }
}
