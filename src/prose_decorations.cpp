#include "prose_decorations.h"
#include "preview_geometry.h"
#include "preview_theme.h"

#include <QAbstractTextDocumentLayout>
#include <QPainter>
#include <QPainterPath>
#include <QTextBlock>
#include <QTextTable>

namespace {
constexpr int kAlertProperty = QTextFormat::UserProperty + 67;
constexpr qreal kQuoteIndent = 14.0;
enum Alert { Plain, Note, Tip, Important, Warning, Caution };
const char *const kTags[] = {"", "[!NOTE]", "[!TIP]", "[!IMPORTANT]", "[!WARNING]", "[!CAUTION]"};

Alert alertFor(const QTextBlock &block)
{
    if (block.textList() || block.blockFormat().headingLevel() || block.begin().atEnd())
        return Plain;
    const auto first = block.begin().fragment();
    const auto format = first.charFormat();
    if (format.isAnchor() || format.fontFixedPitch() || format.hasProperty(QTextFormat::FontStyleHint))
        return Plain;
    const auto text = block.text();
    for (Alert kind : {Note, Tip, Important, Warning, Caution}) {
        const QLatin1String tag(kTags[kind]);
        if (first.length() >= tag.size() && text.startsWith(tag, Qt::CaseInsensitive) &&
            (text.size() == tag.size() || text.at(tag.size()).isSpace()))
            return kind;
    }
    return Plain;
}

QColor railColor(Alert kind, const PreviewTheme &theme)
{
    const bool dark = PreviewTheme::luminance(theme.base) < 0.179;
    switch (kind) {
    case Note: return QColor(dark ? 0x75baff : 0x0969da);
    case Tip: return theme.success;
    case Important: return QColor(dark ? 0xc7a2ff : 0x7541b4);
    case Warning: return theme.warning;
    case Caution: return theme.error;
    default: return PreviewTheme::mix(theme.accent, theme.base, 0.50);
    }
}

void drawIcon(QPainter &p, const QRectF &rect, Alert kind, const QColor &ink)
{
    p.save();
    p.translate(rect.topLeft());
    p.scale(rect.width() / 16, rect.height() / 16);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(ink, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    if (kind == Tip) {
        QPainterPath bulb;
        bulb.moveTo(6, 12);
        bulb.cubicTo(6, 10, 3, 9, 3, 6);
        bulb.cubicTo(3, -0.5, 13, -0.5, 13, 6);
        bulb.cubicTo(13, 9, 10, 10, 10, 12);
        bulb.closeSubpath();
        p.drawPath(bulb);
        p.drawLine(7, 15, 9, 15);
    } else {
        if (kind == Warning)
            p.drawPolygon(QPolygonF() << QPointF(8, 1) << QPointF(15, 14) << QPointF(1, 14));
        else if (kind == Important)
            p.drawPolygon(QPolygonF() << QPointF(8, 1) << QPointF(15, 8) << QPointF(8, 15) << QPointF(1, 8));
        else
            p.drawEllipse(QRectF(1.3, 1.3, 13.4, 13.4));
        if (kind == Note) {
            p.drawPoint(8, 5);
            p.drawLine(8, 8, 8, 11);
        } else {
            p.drawLine(8, kind == Warning ? 6 : 5, 8, 8);
            p.drawPoint(8, 11);
        }
    }
    p.restore();
}

// Keep the original range in the document for copy, find and HTML. Only
// replace its pixels when the entire tag fits on one unselected line.
void drawTag(QPainter &p, const QRectF &rect, Alert kind, const QColor &ink, const QColor &paper)
{
    QString label = QString::fromLatin1(kTags[kind] + 2).chopped(1).toLower();
    label[0] = label.at(0).toUpper();
    QFont font = p.font();
    font.setWeight(QFont::DemiBold);
    font.setPixelSize(qMax(1, qRound(rect.height() * 0.64)));
    const QFontMetricsF metrics(font);
    const qreal gap = rect.height() * 0.16;
    const qreal labelWidth = metrics.horizontalAdvance(label);
    // A short marker such as [!TIP] leaves less room in proportional fonts.
    const qreal icon = qMin(rect.height() * 0.69, rect.width() - labelWidth - gap);
    if (icon < rect.height() * 0.42)
        return;
    const qreal width = labelWidth + gap + icon;
    p.fillRect(rect.toAlignedRect(), paper);
    const QPointF left(rect.left() + (rect.width() - width) * 0.4, rect.center().y() - icon / 2);
    drawIcon(p, QRectF(left, QSizeF(icon, icon)), kind, ink);
    p.save();
    p.setPen(ink);
    p.setFont(font);
    p.drawText(rect.adjusted(left.x() - rect.left() + icon + gap, 0, 0, 0),
               Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, label);
    p.restore();
}

int quoteDepth(const QTextBlock &block)
{
    const auto f = block.blockFormat();
    return f.hasProperty(QTextFormat::BlockCodeLanguage) || f.hasProperty(QTextFormat::BlockCodeFence)
        ? 0 : f.intProperty(QTextFormat::BlockQuoteLevel);
}

void drawRails(QPainter &p, const QTextBlock &block, const QRectF &bounds, qreal indent,
               Alert kind, const PreviewTheme &theme)
{
    const auto next = block.next();
    const int depth = quoteDepth(block);
    const int shared = kind == Plain && next.isValid() && next.isVisible() &&
        !next.blockFormat().hasProperty(kAlertProperty) ? qMin(depth, quoteDepth(next)) : 0;
    const qreal extent = shared ? block.document()->documentLayout()->blockBoundingRect(next).top() -
        block.document()->documentLayout()->blockBoundingRect(block).top() : 0;
    const qreal width = indent * 0.24;
    const qreal pad = qMin<qreal>(6, block.blockFormat().topMargin() * 0.6);
    p.setPen(Qt::NoPen);
    if (kind != Plain) {
        // Extend the existing QTextBlock background into its margins. Cutting
        // out the native box keeps selections and wrapped lines untouched.
        const auto line = block.layout()->lineAt(0).rect().translated(bounds.topLeft());
        const QRectF inner(line.left(), line.top(), line.width(), bounds.height());
        QPainterPath band;
        band.addRoundedRect(inner.adjusted(-indent, -pad, indent * 0.7, pad), 5, 5);
        band.addRect(inner.toRect().adjusted(0, 1, 0, -1));
        p.fillPath(band, block.blockFormat().background());
    }
    for (int i = 0; i < depth; ++i) {
        p.setBrush(railColor(i + 1 == depth ? kind : Plain, theme));
        const qreal height = i < shared ? extent : bounds.height();
        p.drawRoundedRect(QRectF(bounds.x() + i * indent, bounds.y() - pad, width, height + 2 * pad),
                          width / 2, width / 2);
    }
}

void drawTask(QPainter &p, QRectF line, bool checked, const QColor &paper, const PreviewTheme &theme)
{
    const qreal size = qRound(line.height() * 0.73);
    p.fillRect(QRectF(line.left() - 1.7 * size, line.top(), 1.7 * size, line.height()), paper);
    const QRectF box(qRound(line.left() - size * 1.43), qRound(line.center().y() - size / 2), size, size);
    p.setPen(QPen(checked ? theme.accent : theme.muted, 1.4));
    p.setBrush(checked ? theme.accent : paper);
    p.drawRoundedRect(box, size * 0.24, size * 0.24);
    if (checked) {
        p.setPen(QPen(theme.currentMatchText, size * 0.13, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolyline(QPolygonF() << box.topLeft() + QPointF(size * 0.21, size * 0.51)
                                   << box.topLeft() + QPointF(size * 0.42, size * 0.72)
                                   << box.topLeft() + QPointF(size * 0.80, size * 0.29));
    }
}

// Qt paints the run background below the glyphs. Mask only its four corners,
// leaving all shaping, wrapping, selection and the glyphs themselves to Qt.
void roundCodeCorners(QPainter &p, const QRectF &rect, const QColor &paper, const QColor &code,
                      bool spaceBefore, bool spaceAfter)
{
    const qreal radius = qMin<qreal>(4, rect.height() * 0.18);
    QRectF box = rect.toAlignedRect();
    if (spaceBefore) {
        box.adjust(-2, 0, 0, 0);
        p.fillRect(QRectF(box.left(), box.top(), 2, box.height()), code);
    }
    if (spaceAfter) {
        box.adjust(0, 0, 2, 0);
        p.fillRect(QRectF(box.right() - 2, box.top(), 2, box.height()), code);
    }
    QPainterPath mask;
    mask.addRect(box);
    mask.addRoundedRect(box, radius, radius);
    p.fillPath(mask, paper);
}
}

void ProseDecorations::styleQuote(const QTextBlock &block, QTextBlockFormat &format,
                                  const PreviewTheme &theme)
{
    const Alert kind = alertFor(block);
    if (kind != Plain)
        format.setProperty(kAlertProperty, int(kind));
    else
        format.clearProperty(kAlertProperty);
    if (!format.headingLevel()) {
        format.setLeftMargin(kQuoteIndent * format.intProperty(QTextFormat::BlockQuoteLevel));
        format.setRightMargin(kQuoteIndent);
    }
    if (kind == Plain) {
        format.clearBackground();
        if (!format.headingLevel()) {
            format.setTopMargin(qMin<qreal>(4, format.topMargin()));
            format.setBottomMargin(qMin<qreal>(4, format.bottomMargin()));
        }
    } else {
        format.setBackground(PreviewTheme::mix(railColor(kind, theme), theme.base,
            PreviewTheme::luminance(theme.base) < 0.179 ? 0.11 : 0.055));
    }
}

void ProseDecorations::styleAlertMarker(const QTextBlock &block, const QTextBlockFormat &format,
                                       const PreviewTheme &theme)
{
    const Alert kind = Alert(format.intProperty(kAlertProperty));
    if (kind == Plain)
        return;
    QTextCursor marker(block);
    marker.setPosition(block.position() + QLatin1String(kTags[kind]).size(), QTextCursor::KeepAnchor);
    QTextCharFormat style;
    style.setForeground(railColor(kind, theme));
    style.setFontWeight(QFont::DemiBold);
    marker.mergeCharFormat(style);
}

void ProseDecorations::paint(QPainter &p, const PreviewGeometry &g, const PreviewTheme &theme)
{
    const auto cursor = g.view->textCursor();
    const auto highlights = g.view->extraSelections();
    const auto selected = [&](int start, int end) {
        const auto overlaps = [=](const QTextCursor &c) {
            return c.hasSelection() && c.selectionStart() < end && c.selectionEnd() > start;
        };
        if (overlaps(cursor))
            return true;
        for (const auto &item : highlights)
            if (overlaps(item.cursor))
                return true;
        return false;
    };
    const auto *doc = g.view->document();
    const qreal indent = kQuoteIndent * g.view->viewport()->logicalDpiY() /
        QFontMetricsF(doc->defaultFont()).fontDpi();
    p.save();
    p.setClipRect(g.viewport, Qt::IntersectClip);
    p.setRenderHint(QPainter::Antialiasing);
    p.setFont(doc->defaultFont());
    auto top = doc->findBlock(g.first);
    // A continuous rail can cross the viewport edge in the paragraph gap.
    if (top.previous().isValid() && quoteDepth(top.previous()) > 0)
        top = top.previous();
    for (auto b = top; b.isValid() && b.position() <= g.last; b = b.next()) {
        // In a table's outer margins Qt can return positions before the first
        // and after the last row for a viewport showing only a few cells.
        // Leave cell backgrounds to Qt and the dedicated table layer.
        if (auto *table = QTextCursor(b).currentTable()) {
            b = doc->findBlock(table->lastPosition());
            continue;
        }
        const auto f = b.blockFormat();
        if (!b.isVisible() || f.hasProperty(QTextFormat::BlockCodeFence) ||
            f.hasProperty(QTextFormat::BlockCodeLanguage))
            continue;
        const auto bounds = doc->documentLayout()->blockBoundingRect(b).translated(g.offset);
        const auto *layout = b.layout();
        if (!layout->lineCount())
            continue;
        const auto first = layout->lineAt(0);
        const auto origin = bounds.topLeft();
        const auto line = first.rect().translated(origin);
        const auto paper = f.background().style() == Qt::NoBrush ? theme.base : f.background().color();
        if (f.hasProperty(QTextFormat::BlockTrailingHorizontalRulerWidth) && b.length() == 1) {
            if (!selected(b.position(), b.position() + 1)) {
                p.fillRect(line.toAlignedRect().adjusted(-1, 0, 1, 0), paper);
                p.fillRect(QRectF(line.left(), qFloor(line.center().y()), line.width(), 1.5), theme.border);
            }
            continue;
        }
        if (quoteDepth(b) > 0) {
            const Alert kind = Alert(f.intProperty(kAlertProperty));
            drawRails(p, b, bounds, indent, kind, theme);
            const int length = QLatin1String(kTags[kind]).size();
            if (kind != Plain && length <= first.textLength() && !selected(b.position(), b.position() + length)) {
                const auto tag = line.adjusted(first.cursorToX(0) - first.x(), 0,
                                               first.cursorToX(length) - first.x() - first.width(), 0);
                drawTag(p, tag, kind, railColor(kind, theme), paper);
            }
        }
        if (f.marker() != QTextBlockFormat::MarkerType::NoMarker && b.textList() &&
            b.textDirection() == Qt::LeftToRight) {
            const QFontMetricsF metrics(doc->defaultFont(), g.view->viewport());
            const QRectF task(line.left(), line.top() + first.ascent() - metrics.ascent(),
                              line.width(), metrics.height());
            drawTask(p, task, f.marker() == QTextBlockFormat::MarkerType::Checked, paper, theme);
        }

        for (auto it = b.begin(); !it.atEnd(); ++it) {
            const auto fragment = it.fragment();
            const int start = fragment.position();
            const int end = start + fragment.length();
            if (start > g.last)
                break;
            if (end <= g.first || !fragment.charFormat().fontFixedPitch() || selected(start, end))
                continue;
            auto run = layout->lineForTextPosition(qMax(start, g.first) - b.position());
            while (run.isValid() && run.textStart() + b.position() < end && run.y() + origin.y() < g.viewport.height()) {
                const int from = qMax(start - b.position(), run.textStart());
                const int to = qMin(end - b.position(), run.textStart() + run.textLength());
                const qreal x1 = run.cursorToX(from), x2 = run.cursorToX(to);
                const bool before = from > run.textStart() && doc->characterAt(b.position() + from - 1).isSpace();
                const bool after = to < run.textStart() + run.textLength() && doc->characterAt(b.position() + to).isSpace();
                roundCodeCorners(p, QRectF(origin.x() + x1, origin.y() + run.y(), x2 - x1, run.height())
                                     .normalized(), paper, theme.hover, before, after);
                if (run.lineNumber() + 1 == layout->lineCount())
                    break;
                run = layout->lineAt(run.lineNumber() + 1);
            }
        }
    }
    p.restore();
}
