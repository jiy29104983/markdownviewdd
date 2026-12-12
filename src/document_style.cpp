#include "document_style.h"
#include "code_block_tools.h"
#include "code_highlighter.h"
#include "preview_theme.h"
#include "preview_assets.h"
#include "prose_decorations.h"

#include <QFontDatabase>
#include <QFontInfo>
#include <QFontMetricsF>
#include <QImageReader>
#include <QScrollBar>
#include <QTextBlock>
#include <QTextEdit>
#include <QTextFragment>
#include <QTextImageFormat>
#include <QTextTable>

namespace {
constexpr qreal kDefaultDocumentMargin = 14.0;
constexpr qreal kMaxReadingWidth = 780.0;
constexpr auto kLineNumbers = "_markdownview_line_numbers";
constexpr auto kStyleRevision = "_markdownview_font_style_revision";
constexpr auto kImageViewportWidthProperty = "_markdownview_image_viewport_width";
constexpr int kCodeFormatProperty = QTextFormat::UserProperty + 2;

QString sansReadingFontFamily()
{
    const QStringList available = QFontDatabase().families();
#if defined(Q_OS_WIN)
    const QStringList candidates = {
        QStringLiteral("Microsoft YaHei UI"),
        QStringLiteral("Segoe UI"),
        QStringLiteral("Microsoft YaHei")
    };
#elif defined(Q_OS_MAC)
    const QStringList candidates = {
        QStringLiteral("PingFang SC"),
        QStringLiteral("Helvetica Neue")
    };
#else
    const QStringList candidates = {
        QStringLiteral("Noto Sans CJK SC"),
        QStringLiteral("Noto Sans"),
        QStringLiteral("DejaVu Sans")
    };
#endif
    for (const QString &candidate : candidates) {
        if (available.contains(candidate, Qt::CaseInsensitive)) {
            return candidate;
        }
    }
    return QFontInfo(QFontDatabase::systemFont(QFontDatabase::GeneralFont)).family();
}

bool isCodeBlockFormat(const QTextBlockFormat &format)
{
    return format.hasProperty(QTextFormat::BlockCodeFence) ||
        format.hasProperty(QTextFormat::BlockCodeLanguage);
}

bool sameCodeRun(const QTextBlock &a, const QTextBlock &b)
{
    if (!a.isValid() || !b.isValid()) {
        return false;
    }
    const QTextBlockFormat fa = a.blockFormat();
    const QTextBlockFormat fb = b.blockFormat();
    if (!isCodeBlockFormat(fa) || !isCodeBlockFormat(fb)) {
        return false;
    }
    if (fb.hasProperty(CodeBlockTools::BlockStartProperty) ||
        fa.hasProperty(CodeBlockTools::TerminalPaddingProperty)) {
        return false;
    }
    return fa.property(QTextFormat::BlockCodeLanguage) == fb.property(QTextFormat::BlockCodeLanguage) &&
        fa.property(QTextFormat::BlockCodeFence) == fb.property(QTextFormat::BlockCodeFence);
}

QSizeF imageNaturalSize(QTextDocument *document, const QTextImageFormat &format)
{
    if (!document || format.name().isEmpty()) {
        return QSizeF();
    }
    const QUrl raw(format.name());
    const QUrl resolved = raw.isRelative() ? document->baseUrl().resolved(raw) : raw;
    for (const QUrl &candidate : {resolved, raw}) {
        if (!candidate.isValid()) {
            continue;
        }
        const QVariant resource = document->resource(QTextDocument::ImageResource, candidate);
        PreviewAssets::rememberImage(document, format.name(), resource);
        if (resource.type() == QVariant::Image) {
            const QSize size = qvariant_cast<QImage>(resource).size();
            if (size.isValid() && !size.isEmpty()) {
                return QSizeF(size);
            }
        } else if (resource.type() == QVariant::Pixmap) {
            const QSize size = qvariant_cast<QPixmap>(resource).size();
            if (size.isValid() && !size.isEmpty()) {
                return QSizeF(size);
            }
        }
    }
    if (resolved.isLocalFile()) {
        const QSize size = QImageReader(resolved.toLocalFile()).size();
        if (size.isValid() && !size.isEmpty()) {
            return QSizeF(size);
        }
    }
    return QSizeF();
}

qreal headingRatio(int level)
{
    static const qreal ratios[] = {1.0, 2.0, 1.55, 1.28, 1.16, 1.08, 1.0};
    return level >= 1 && level <= 6 ? ratios[level] : 1.0;
}

void applyFrameStyle(QTextFrame *frame, const PreviewTheme &theme, bool compact)
{
    if (auto *table = dynamic_cast<QTextTable *>(frame)) {
        auto format = table->format();
        format.setBorderCollapse(true);
        format.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
        format.setBorder(1);
        format.setBorderBrush(theme.border);
        format.setCellPadding(compact ? 4 : 7);
        format.setCellSpacing(0);
        format.setTopMargin(DocumentStyle::TableToolHeight);
        if (format != table->format())
            table->setFormat(format);

        const QColor stripe = PreviewTheme::mix(theme.code, theme.base, 0.45);
        for (int row = 0; row < table->rows(); ++row) {
            for (int column = 0; column < table->columns(); ++column) {
                auto cell = table->cellAt(row, column);
                if (cell.row() != row || cell.column() != column)
                    continue;
                auto style = cell.format().toTableCellFormat();
                style.setLeftPadding(compact ? 7 : 12);
                style.setRightPadding(compact ? 7 : 12);
                style.setBorder(1);
                style.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
                style.setBorderBrush(theme.border);
                style.setBackground(row == 0 ? theme.hover : row % 2 ? theme.base : stripe);
                if (style != cell.format())
                    cell.setFormat(style);
            }
        }
    }
    for (auto it = frame->begin(); !it.atEnd(); ++it) {
        if (auto *child = it.currentFrame())
            applyFrameStyle(child, theme, compact);
    }
}

} // namespace

bool DocumentStyle::apply(QTextEdit *textEdit, const QPalette &colors, const QString &styleSheet) const
{
    if (!textEdit || !textEdit->document()) {
        return false;
    }
    QFont bodyFont = font;
    if (useSans) {
        bodyFont.setFamily(sansReadingFontFamily());
    }
    bodyFont.setPointSizeF(font.pointSizeF() * zoom);
    textEdit->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    const PreviewTheme theme(colors);
    const QString nativeCodeFamily = QFontDatabase::systemFont(QFontDatabase::FixedFont).family();
    QTextDocument *document = textEdit->document();
    if (!qFuzzyCompare(document->documentMargin(), kDefaultDocumentMargin))
        document->setDocumentMargin(kDefaultDocumentMargin);
    auto rootFormat = document->rootFrame()->frameFormat();
    // A new Markdown import can reuse a root frame that had a leading code header.
    const bool firstHeader = document->begin().blockFormat().hasProperty(CodeBlockTools::BlockStartProperty);
    const qreal topMargin = kDefaultDocumentMargin + (firstHeader ? CodeBlockTools::HeaderHeight : 0);
    // An as-needed vertical scrollbar must not change the width used to
    // decide whether to centre text or how tall a fitted image will be.
    // Otherwise a document near one screen high can alternate between fitting
    // and overflowing on every viewport resize, without any user input.
    const int viewportWidth = textEdit->isVisible() ? textEdit->maximumViewportSize().width() : 0;
    const int scrollBarReserve = textEdit->verticalScrollBarPolicy() == Qt::ScrollBarAsNeeded
        ? textEdit->verticalScrollBar()->sizeHint().width() : 0;
    // QTextDocument scales image dimensions and margins for its paint device.
    // Convert the available pixels back to document units before fitting.
    const int imageViewportWidth = qFloor(qMax(0, viewportWidth - scrollBarReserve) *
        QFontMetricsF(bodyFont).fontDpi() / textEdit->viewport()->logicalDpiY());
    qreal horizontalMargin = kDefaultDocumentMargin;
    if (limitWidth) {
        if (!compact && viewportWidth >= 360)
            horizontalMargin = viewportWidth < 540 ? 20.0 : viewportWidth < 720 ? 26.0 : 32.0;
        horizontalMargin = qMax<qreal>(horizontalMargin, qFloor((viewportWidth - kMaxReadingWidth) / 2.0));
    }
    const bool showNumbers = codeLineNumbers && viewportWidth >= 410;
    const int gutter = showNumbers ? 16 + 8 * qMax(2, QString::number(document->blockCount()).size()) : 0;
    const bool hasImages = document->property(HasImages).toBool();
    const bool currentContent = document->property(DocumentRevision).toInt() == document->revision();
    const bool rootMarginsMatch = qFuzzyCompare(rootFormat.topMargin(), topMargin) &&
        qFuzzyCompare(rootFormat.leftMargin(), horizontalMargin) &&
        qFuzzyCompare(rootFormat.rightMargin(), horizontalMargin);
    const bool imageWidthMatch = !hasImages ||
        document->property(kImageViewportWidthProperty).toInt() == imageViewportWidth;
    if (textEdit->palette() == colors &&
        textEdit->font().pointSizeF() == bodyFont.pointSizeF() &&
        textEdit->font().family() == bodyFont.family() &&
        document->defaultFont() == bodyFont &&
        rootMarginsMatch &&
        imageWidthMatch && document->property(kLineNumbers).toBool() == showNumbers &&
        document->property(kStyleRevision).toULongLong() == revision &&
        currentContent) {
        return false;
    }
    if (textEdit->palette() != colors) {
        textEdit->setPalette(colors);
    }

    // Batch formatting so QTextDocument does not lay out the entire document
    // after each fragment. Preserve the user's cursor/selection and all semantic
    // properties; use absolute sizes, never multiply previously styled values.
    QTextCursor edit(document);
    edit.beginEditBlock();
    // QTextEdit's native zoom starts from QWidget::font(), not the document
    // default. Keep both at the displayed size, including after a zoom reset.
    if (textEdit->font().pointSizeF() != bodyFont.pointSizeF() ||
        textEdit->font().family() != bodyFont.family()) {
        textEdit->setFont(bodyFont);
    }
    document->setDefaultFont(bodyFont);
    document->setDefaultStyleSheet(styleSheet);
    if (!rootMarginsMatch || rootFormat.background() != colors.brush(QPalette::Base)) {
        rootFormat = document->rootFrame()->frameFormat();
        rootFormat.setTopMargin(topMargin);
        rootFormat.setLeftMargin(horizontalMargin);
        rootFormat.setRightMargin(horizontalMargin);
        // Qt exports the root frame background as the HTML page colour.
        rootFormat.setBackground(colors.brush(QPalette::Base));
        document->rootFrame()->setFrameFormat(rootFormat);
    }
    PreviewAssets::clearImages(document);
    bool foundImage = false;
    const QColor quoteForeground = PreviewTheme::mix(theme.text, theme.base, 0.83);
    CodeHighlighter highlighter(theme.code, highlightCode);
    const bool recount = !currentContent || !document->property(ReadingCount).isValid();
    int readingCount = 0;
    for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
        QTextBlockFormat blockFormat = block.blockFormat();
        const int headingLevel = blockFormat.headingLevel();
        const int quoteLevel = blockFormat.property(QTextFormat::BlockQuoteLevel).toInt();
        const bool codeBlock = isCodeBlockFormat(blockFormat);
        QTextCursor blockCursor(block);
        const bool inTable = blockCursor.currentTable() != nullptr;
        if (recount && !codeBlock) {
            const QString value = block.text();
            for (const QChar c : value) {
                if (!c.isSpace() && !c.isLowSurrogate() && c != QChar::ObjectReplacementCharacter)
                    ++readingCount;
            }
        }
        if (headingLevel > 0) {
            blockFormat.setTopMargin(compact ? 14.0 : headingLevel <= 2 ? 24.0 : 18.0);
            blockFormat.setBottomMargin((compact ? 5.0 : 9.0) + (headingLevel <= 2 ? 6 : 0));
            blockFormat.setRightMargin(HeadingToolWidth);
            blockFormat.setLeftMargin(14.0 * qMax(0, quoteLevel) +
                (headingIndent ? 12.0 * (headingLevel - 1) * zoom : 0.0));
        } else if (!codeBlock && !inTable) {
            const qreal gap = block.textList() ? (compact ? 1.0 : 3.0) : (compact ? 5.0 : 9.0);
            blockFormat.setTopMargin(gap);
            blockFormat.setBottomMargin(gap);
        }
        if (quoteLevel > 0 && !codeBlock)
            ProseDecorations::styleQuote(block, blockFormat, theme);
        if (codeBlock) {
            const QTextBlock prev = block.previous();
            const QTextBlock next = block.next();
            const bool start = !sameCodeRun(prev, block);
            const bool end = !sameCodeRun(block, next);
            const bool terminal = blockFormat.hasProperty(CodeBlockTools::TerminalPaddingProperty) ||
                (end && !start && block.text().isEmpty());
            blockFormat.setNonBreakableLines(!wrapCode);
            blockFormat.setBackground(colors.brush(QPalette::AlternateBase));
            const int padding = compact ? 8 : 12;
            if (showNumbers)
                blockFormat.setProperty(CodeBlockTools::LineGutterProperty, gutter);
            else
                blockFormat.clearProperty(CodeBlockTools::LineGutterProperty);
            blockFormat.setLeftMargin(padding + gutter);
            blockFormat.setRightMargin(padding);
            const bool hasHeader = blockFormat.hasProperty(CodeBlockTools::BlockStartProperty);
            blockFormat.setTopMargin(start ? CodeBlockTools::BlockMargin +
                (hasHeader ? CodeBlockTools::HeaderHeight : 0) : 0);
            blockFormat.setBottomMargin(end ? CodeBlockTools::BlockMargin : 0);
            if (terminal)
                blockFormat.setProperty(CodeBlockTools::TerminalPaddingProperty, true);
            else
                blockFormat.clearProperty(CodeBlockTools::TerminalPaddingProperty);
        }
        // Qt paints only each line box. A proportional code line height would
        // leave unpainted stripes across the background between source lines.
        const bool standaloneImage = !inTable && block.length() == 2 &&
            document->characterAt(block.position()) == QChar::ObjectReplacementCharacter;
        if (!codeBlock && !inTable && !standaloneImage && headingLevel == 0 && relaxed) {
            blockFormat.setLineHeight(compact ? 125.0 : block.textList() ? 135.0 : 150.0,
                                      QTextBlockFormat::ProportionalHeight);
        } else if (blockFormat.lineHeightType() != QTextBlockFormat::SingleHeight) {
            blockFormat.clearProperty(QTextFormat::LineHeight);
            blockFormat.clearProperty(QTextFormat::LineHeightType);
        }
        if (block.blockFormat() != blockFormat) {
            blockCursor.setBlockFormat(blockFormat);
        }
        const qreal points = codeBlock && blockFormat.hasProperty(CodeBlockTools::TerminalPaddingProperty)
            ? 4.0 : bodyFont.pointSizeF() * headingRatio(headingLevel);
        auto styledFormat = [&](QTextCharFormat format) {
            // Qt 5.15.2 imports code with setFont(systemFont(FixedFont)); on
            // Windows that QFont can have fixedPitch()==false. Its explicit
            // font properties still distinguish it from ordinary Markdown text.
            // Remember that distinction before normalizing the font family.
            const bool code = codeBlock || (format.hasProperty(kCodeFormatProperty)
                ? format.boolProperty(kCodeFormatProperty)
                : format.fontFixedPitch() ||
                    (format.hasProperty(QTextFormat::FontFixedPitch) &&
                     format.hasProperty(QTextFormat::FontStyleHint) &&
                     (format.fontFamily() == nativeCodeFamily ||
                      format.fontFamilies().toStringList().contains(nativeCodeFamily))));
            format.setProperty(kCodeFormatProperty, code);
            format.setFontFamily(code ? codeFamily : bodyFont.family());
            // setFont() can also store FontFamilies/StyleName. They must not
            // override our selected family or Markdown's bold/italic semantics.
            format.clearProperty(QTextFormat::FontFamilies);
            format.clearProperty(QTextFormat::FontStyleName);
            format.clearProperty(QTextFormat::FontSizeAdjustment);
            format.clearProperty(QTextFormat::FontPixelSize);
            format.setFontPointSize(points);
            format.setForeground(quoteLevel > 0 && !code
                ? QBrush(quoteForeground) : colors.brush(QPalette::Text));
            if (headingLevel > 0) {
                format.setFontWeight(QFont::Bold);
            }
            if (code) {
                format.setFontFixedPitch(true);
                format.setBackground(codeBlock ? theme.code : theme.hover);
            }
            if (format.isAnchor()) {
                format.setForeground(colors.brush(QPalette::Link));
                format.setFontUnderline(true);
            }
            return format;
        };
        const QTextCharFormat blockChars = styledFormat(block.charFormat());
        if (block.charFormat() != blockChars) {
            blockCursor.setBlockCharFormat(blockChars);
        }
        struct FragmentStyle {
            int position;
            int length;
            QTextCharFormat format;
        };
        QVector<FragmentStyle> fragmentStyles;
        for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid()) {
                continue;
            }
            if (fragment.charFormat().isImageFormat()) {
                foundImage = true;
                QTextImageFormat imageFormat = fragment.charFormat().toImageFormat();
                if (!imageFormat.hasProperty(CodeBlockTools::ImageOriginalWidthProperty)) {
                    imageFormat.setProperty(CodeBlockTools::ImageOriginalWidthProperty,
                        imageFormat.hasProperty(QTextFormat::ImageWidth) ? imageFormat.width() : 0.0);
                    imageFormat.setProperty(CodeBlockTools::ImageOriginalHeightProperty,
                        imageFormat.hasProperty(QTextFormat::ImageHeight) ? imageFormat.height() : 0.0);
                }
                const qreal origW = imageFormat.property(CodeBlockTools::ImageOriginalWidthProperty).toDouble();
                const qreal origH = imageFormat.property(CodeBlockTools::ImageOriginalHeightProperty).toDouble();
                const QSizeF natural = imageNaturalSize(document, imageFormat);
                const qreal baseW = origW > 0.0 ? origW : natural.width();
                const qreal baseH = origH > 0.0 ? origH
                    : (natural.width() > 0.0 && origW > 0.0
                        ? natural.height() * (origW / natural.width()) : natural.height());
                const qreal availWidth = viewportWidth >= 200
                    ? qMax(120.0, imageViewportWidth - 2.0 * horizontalMargin -
                                      16.0 - blockFormat.leftMargin() - blockFormat.rightMargin())
                    : 0.0;
                if (standaloneImage && baseW <= 0 && baseH <= 0 && availWidth > 0) {
                    imageFormat.setWidth(qMin(availWidth, 224.0));
                    imageFormat.setHeight(42);
                } else if (availWidth > 0.0 && baseW > availWidth && baseH > 0.0) {
                    imageFormat.setWidth(availWidth);
                    imageFormat.setHeight(qRound(baseH * (availWidth / baseW)));
                } else {
                    if (origW > 0.0) {
                        imageFormat.setWidth(origW);
                    } else {
                        imageFormat.clearProperty(QTextFormat::ImageWidth);
                    }
                    if (origH > 0.0) {
                        imageFormat.setHeight(origH);
                    } else {
                        imageFormat.clearProperty(QTextFormat::ImageHeight);
                    }
                }
                if (imageFormat != fragment.charFormat()) {
                    fragmentStyles.append({fragment.position(), fragment.length(), imageFormat});
                }
                continue;
            }
            const QTextCharFormat format = styledFormat(fragment.charFormat());
            if (format != fragment.charFormat()) {
                fragmentStyles.append({fragment.position(), fragment.length(), format});
            }
        }
        // Setting a format can merge adjacent fragments and invalidate the
        // iterator. Character positions remain stable during formatting.
        for (const FragmentStyle &style : fragmentStyles) {
            QTextCursor cursor(document);
            cursor.setPosition(style.position);
            cursor.setPosition(style.position + style.length, QTextCursor::KeepAnchor);
            cursor.setCharFormat(style.format);
        }
        if (quoteLevel > 0 && !codeBlock)
            ProseDecorations::styleAlertMarker(block, blockFormat, theme);
        if (codeBlock)
            highlighter.apply(block, blockFormat.hasProperty(CodeBlockTools::BlockStartProperty));
    }
    document->setProperty(NeedsCodeBoundaries, highlighter.needsBoundaries());
    applyFrameStyle(document->rootFrame(), theme, compact);
    if (recount)
        document->setProperty(ReadingCount, readingCount);
    edit.endEditBlock();
    document->setProperty(kStyleRevision, QVariant::fromValue(revision));
    document->setProperty(DocumentRevision, document->revision());
    document->setProperty(HasImages, foundImage);
    document->setProperty(kLineNumbers, showNumbers);
    document->setProperty(kImageViewportWidthProperty, imageViewportWidth);
    textEdit->viewport()->update();
    return true;
}
