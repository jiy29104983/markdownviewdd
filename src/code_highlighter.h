#pragma once

#include <QTextLayout>

// One pass in document order, inside the preview's existing format edit block.
// Recognises C/C++, JS/TS, Python, JSON, shell and SQL fences. Unlabelled or
// unfamiliar code stays plain. Only layout foreground colours are changed.
class CodeHighlighter
{
public:
    CodeHighlighter(const QColor &background, bool enabled);
    void apply(const QTextBlock &block, bool firstLine = false);
    bool needsBoundaries() const { return m_needsBoundaries; }

private:
    enum Token { Keyword, Literal, String, Name, Comment, TokenCount };
    void scan(const QString &line, QVector<QTextLayout::FormatRange> &ranges);

    QTextCharFormat m_format[TokenCount];
    QString m_language;
    QString m_terminator;
    int m_nextPosition = -1;
    int m_remaining;
    bool m_inKnownFence = false;
    bool m_needsBoundaries = false;
};
