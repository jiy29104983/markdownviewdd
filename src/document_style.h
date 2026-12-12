#pragma once

#include <QFont>
#include <QPalette>

class QTextEdit;

struct DocumentStyle
{
    static constexpr int HeadingToolWidth = 28;
    static constexpr int TableToolHeight = 32;
    static constexpr auto HasImages = "_markdownview_has_images";
    static constexpr auto DocumentRevision = "_markdownview_font_document_revision";
    static constexpr auto ReadingCount = "_markdownview_reading_count";
    static constexpr auto NeedsCodeBoundaries = "_markdownview_needs_code_boundaries";

    bool apply(QTextEdit *view, const QPalette &colors, const QString &styleSheet) const;

    QFont font;
    QString codeFamily;
    qreal zoom = 1.0;
    quint64 revision = 1;
    bool useSans = false;
    bool headingIndent = false;
    bool relaxed = true;
    bool limitWidth = true;
    bool wrapCode = true;
    bool highlightCode = true;
    bool codeLineNumbers = false;
    bool compact = false;
};
