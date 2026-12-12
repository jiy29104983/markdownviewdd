#pragma once

class QPainter;
class QTextBlock;
class QTextBlockFormat;
struct PreviewGeometry;
struct PreviewTheme;

namespace ProseDecorations
{
void styleQuote(const QTextBlock &block, QTextBlockFormat &format, const PreviewTheme &theme);
void styleAlertMarker(const QTextBlock &block, const QTextBlockFormat &format, const PreviewTheme &theme);
void paint(QPainter &painter, const PreviewGeometry &geometry, const PreviewTheme &theme);
}
