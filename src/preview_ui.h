#pragma once

#include <QApplication>
#include <QIconEngine>
#include <QPainter>
#include <QPainterPath>
#include <QToolButton>
#include <QPointer>

namespace PreviewUi {
enum class Symbol {
    Refresh, Sync, Search, Settings, Float, Dock, Close, Previous, Next, Copy, Success, Error,
    Outline, ExpandAll, CollapseAll, ExpandCode, Filter, Export, Link
};
enum class BadgeState { None, Pending, Error };

// Vector icons are painted at the requested device scale using the current palette.
class IconEngine final : public QIconEngine
{
public:
    explicit IconEngine(Symbol symbol, QWidget *widget = nullptr, BadgeState badge = BadgeState::None)
        : m_symbol(symbol), m_widget(widget), m_badge(badge) {}
    QIconEngine *clone() const override { return new IconEngine(m_symbol, m_widget, m_badge); }
    void paint(QPainter *p, const QRect &rect, QIcon::Mode mode, QIcon::State state) override
    {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->translate(rect.topLeft());
        p->scale(rect.width() / 16.0, rect.height() / 16.0);
        const QPalette palette = m_widget ? m_widget->palette() : QApplication::palette();
        p->setPen(QPen(palette.color(mode == QIcon::Disabled
            ? QPalette::Disabled : QPalette::Active,
            state == QIcon::On && mode != QIcon::Disabled ? QPalette::Highlight : QPalette::WindowText), 1.5,
            Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->setBrush(Qt::NoBrush);
        QPainterPath path;
        switch (m_symbol) {
        case Symbol::Link:
            path.moveTo(6.5, 5); path.lineTo(9, 2.5);
            path.cubicTo(12.5, -1, 17, 3.5, 13.5, 7); path.lineTo(11, 9.5);
            path.moveTo(9.5, 11); path.lineTo(7, 13.5);
            path.cubicTo(3.5, 17, -1, 12.5, 2.5, 9); path.lineTo(5, 6.5);
            path.moveTo(5.5, 10.5); path.lineTo(10.5, 5.5); break;
        case Symbol::Refresh:
            path.moveTo(13.5, 2); path.lineTo(13.5, 6); path.lineTo(9.5, 6);
            path.moveTo(13.5, 6); path.cubicTo(10.5, 0.5, 2.5, 1.5, 2.5, 8);
            path.cubicTo(2.5, 14, 10.5, 15.5, 13, 10.5); break;
        case Symbol::Sync:
            path.moveTo(2, 5); path.lineTo(13, 5); path.lineTo(10, 2);
            path.moveTo(14, 11); path.lineTo(3, 11); path.lineTo(6, 14); break;
        case Symbol::Search:
            p->drawEllipse(QRectF(2, 2, 8, 8)); p->drawLine(QPointF(9, 9), QPointF(14, 14)); break;
        case Symbol::Settings:
            path.moveTo(2, 5); path.lineTo(4, 5);
            path.addEllipse(QRectF(4, 3, 4, 4));
            path.moveTo(8, 5); path.lineTo(14, 5);
            path.moveTo(2, 11); path.lineTo(8, 11);
            path.addEllipse(QRectF(8, 9, 4, 4));
            path.moveTo(12, 11); path.lineTo(14, 11); break;
        case Symbol::Float:
            path.moveTo(7, 3); path.lineTo(2, 3); path.lineTo(2, 14); path.lineTo(13, 14); path.lineTo(13, 9);
            path.moveTo(7, 9); path.lineTo(14, 2); path.lineTo(9, 2);
            path.moveTo(14, 2); path.lineTo(14, 7); break;
        case Symbol::Dock:
            p->drawRect(QRectF(2, 2, 12, 12)); p->drawLine(10, 2, 10, 14);
            path.moveTo(4, 8); path.lineTo(8, 8); path.lineTo(6, 6);
            path.moveTo(8, 8); path.lineTo(6, 10); break;
        case Symbol::Close:
            p->drawLine(4, 4, 12, 12); p->drawLine(12, 4, 4, 12); break;
        case Symbol::Previous:
        case Symbol::Next: {
            const int sign = m_symbol == Symbol::Previous ? -1 : 1;
            path.moveTo(4, 8 - sign * 2); path.lineTo(8, 8 + sign * 2); path.lineTo(12, 8 - sign * 2); break;
        }
        case Symbol::ExpandCode:
            path.moveTo(6, 4); path.lineTo(10, 8); path.lineTo(6, 12); break;
        case Symbol::Copy:
            p->drawRoundedRect(QRectF(6, 5, 8, 9), 1, 1);
            path.moveTo(4, 11); path.lineTo(2, 11); path.lineTo(2, 2); path.lineTo(10, 2); break;
        case Symbol::Success:
            path.moveTo(3, 8); path.lineTo(7, 12); path.lineTo(14, 3); break;
        case Symbol::Error:
            p->drawEllipse(QRectF(2, 2, 12, 12)); p->drawLine(8, 5, 8, 9); p->drawPoint(8, 12); break;
        case Symbol::Outline:
            path.addRoundedRect(QRectF(1.5, 2.5, 13, 11), 1.5, 1.5);
            path.moveTo(6, 2.5); path.lineTo(6, 13.5); break;
        case Symbol::ExpandAll:
            path.moveTo(4, 4); path.lineTo(8, 8); path.lineTo(12, 4);
            path.moveTo(4, 9); path.lineTo(8, 13); path.lineTo(12, 9); break;
        case Symbol::CollapseAll:
            path.moveTo(4, 7); path.lineTo(8, 3); path.lineTo(12, 7);
            path.moveTo(4, 12); path.lineTo(8, 8); path.lineTo(12, 12); break;
        case Symbol::Filter:
            path.moveTo(2.5, 3.5); path.lineTo(13.5, 3.5); path.lineTo(9.5, 8.2);
            path.lineTo(9.5, 13); path.lineTo(6.5, 11.5); path.lineTo(6.5, 8.2); path.closeSubpath(); break;
        case Symbol::Export:
            path.moveTo(8, 3); path.lineTo(3, 3); path.lineTo(3, 13.5); path.lineTo(13, 13.5); path.lineTo(13, 9);
            path.moveTo(8, 9); path.lineTo(13.5, 2.5);
            path.moveTo(9.5, 2.5); path.lineTo(13.5, 2.5); path.lineTo(13.5, 6.5); break;
        }
        p->drawPath(path);
        if (m_badge != BadgeState::None && mode != QIcon::Disabled) {
            const QColor halo = palette.color(QPalette::Window);
            const QColor fill = m_badge == BadgeState::Error
                ? QColor(217, 48, 37)
                : palette.color(QPalette::Highlight);
            p->setPen(QPen(halo, 1.2));
            p->setBrush(fill);
            p->drawEllipse(QPointF(12.8, 3.2), 2.3, 2.3);
        }
        p->restore();
    }
    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
    {
        QPixmap result(size);
        result.fill(Qt::transparent);
        QPainter painter(&result);
        paint(&painter, QRect(QPoint(), size), mode, state);
        return result;
    }
    void virtual_hook(int id, void *data) override
    {
        if (id == QIconEngine::ScaledPixmapHook) {
            auto *request = static_cast<QIconEngine::ScaledPixmapArgument *>(data);
            request->pixmap = pixmap(request->size * request->scale, request->mode, request->state);
            request->pixmap.setDevicePixelRatio(request->scale);
            return;
        }
        QIconEngine::virtual_hook(id, data);
    }
private:
    Symbol m_symbol;
    QPointer<QWidget> m_widget;
    BadgeState m_badge;
};

inline QIcon icon(Symbol symbol, QWidget *widget = nullptr, BadgeState badge = BadgeState::None)
{
    return QIcon(new IconEngine(symbol, widget, badge));
}
inline void setup(QToolButton *button, Symbol symbol, const QString &name, BadgeState badge = BadgeState::None)
{
    button->setIcon(icon(symbol, button, badge));
    button->setIconSize(QSize(16, 16));
    button->setMinimumSize(28, 28);
    button->setAutoRaise(true);
    button->setCursor(Qt::PointingHandCursor);
    button->setFocusPolicy(Qt::StrongFocus);
    button->setAccessibleName(name);
    button->setToolTip(name);
}
}
