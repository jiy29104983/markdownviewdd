#pragma once

#include "heading_index.h"
#include <QHash>
#include <QMap>
#include <QTimer>

class PreviewSearch;
class QTextEdit;
class QToolButton;
struct PreviewGeometry;

// A single mouse-transparent layer per displayed viewport. Text selection,
// scrolling, links and document layout remain under QTextEdit's control.
class PreviewDecorations final : public QWidget
{
public:
    PreviewDecorations(QTextEdit *view, PreviewSearch *search);
    ~PreviewDecorations() override;
    void setHeadings(const QVector<HeadingRecord> &headings);
    int anchorPosition(const QString &slug) const;
    void setProgressEnabled(bool enabled);
    void refresh();

protected:
    void paintEvent(QPaintEvent *) override;
    bool eventFilter(QObject *, QEvent *event) override;

private:
    QRect headingRect(int position, const PreviewGeometry &geometry) const;
    void updateHover();

    QTextEdit *m_view;
    PreviewSearch *m_search;
    QPointer<QToolButton> m_copy;
    QTimer m_hoverTimer;
    QTimer m_feedback;
    QMap<int, QString> m_headings;
    QHash<QString, int> m_positions;
    QString m_hovered;
    QPoint m_mouse{-1, -1};
    int m_hoverRow = -1;
    bool m_progress = true;
};
