#pragma once

class QContextMenuEvent;
class QPainter;
class QString;
class QTextDocument;
class QTextEdit;
class QVariant;
class QWidget;
struct PreviewGeometry;
struct PreviewTheme;

namespace PreviewAssets {
// Share only images already obtained during document formatting. Calling
// QTextDocument::resource() from an action could cause another external read.
void clearImages(QTextDocument *document);
void rememberImage(QTextDocument *document, const QString &name, const QVariant &resource);
void paint(QPainter &painter, const PreviewGeometry &geometry, const PreviewTheme &theme);
void updateHover(const PreviewGeometry &geometry, const PreviewTheme &theme);
void removeTools(QWidget *viewport);
bool handleContextMenu(QTextEdit *view, QContextMenuEvent *event);
}
