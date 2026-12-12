#pragma once

#include <QPoint>
#include <QRect>
#include <QScrollBar>
#include <QTextEdit>

// All decoration coordinates are logical viewport pixels. Qt scales document
// margins for the paint device, so use the laid-out rectangles for positioning.
struct PreviewGeometry
{
    explicit PreviewGeometry(QTextEdit *edit, QPoint cursor = QPoint(-1, -1))
        : view(edit), viewport(edit->viewport()->rect()), mouse(cursor)
    {
        auto *bar = edit->horizontalScrollBar();
        offset = QPoint(edit->isRightToLeft() ? bar->value() - bar->maximum() : -bar->value(),
                        -edit->verticalScrollBar()->value());
        first = edit->cursorForPosition(viewport.topLeft()).position();
        last = edit->cursorForPosition(viewport.bottomRight()).position();
        if (first > last)
            qSwap(first, last);
    }

    QTextEdit *view;
    QPoint offset;
    QRect viewport;
    int first;
    int last;
    QPoint mouse;
};
