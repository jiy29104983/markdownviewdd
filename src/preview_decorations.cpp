#include "preview_decorations.h"
#include "document_style.h"
#include "preview_assets.h"
#include "preview_geometry.h"
#include "preview_search.h"
#include "preview_theme.h"
#include "preview_ui.h"
#include "prose_decorations.h"

#include <QAbstractTextDocumentLayout>
#include <QClipboard>
#include <QMouseEvent>
#include <QRegularExpression>
#include <QToolButton>
#include <QTextFrame>
#include <QTextTable>
#include <algorithm>

PreviewDecorations::PreviewDecorations(QTextEdit *view, PreviewSearch *search)
    : QWidget(view->viewport()), m_view(view), m_search(search),
      m_copy(new QToolButton(view->viewport()))
{
    setObjectName(QStringLiteral("NddMarkdownDecorations"));
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_NoSystemBackground);
    m_copy->setObjectName(QStringLiteral("NddMarkdownCopyHeadingLink"));
    PreviewUi::setup(m_copy, PreviewUi::Symbol::Link, tr("复制标题链接"));
    m_copy->setFixedSize(DocumentStyle::HeadingToolWidth, DocumentStyle::HeadingToolWidth);
    m_copy->hide();
    m_feedback.setSingleShot(true);
    connect(&m_feedback, &QTimer::timeout, this, [this] {
        m_copy->setIcon(PreviewUi::icon(PreviewUi::Symbol::Link, m_copy));
    });
    connect(m_copy, &QToolButton::clicked, this, [this] {
        if (m_hovered.isEmpty())
            return;
        m_copy->setIcon(PreviewUi::icon(PreviewUi::Symbol::Success, m_copy));
        m_feedback.start(1200);
        QApplication::clipboard()->setText(QStringLiteral("#") + m_hovered);
    });
    m_hoverTimer.setSingleShot(true);
    connect(&m_hoverTimer, &QTimer::timeout, this, &PreviewDecorations::updateHover);
    connect(view, &QTextEdit::selectionChanged, this, qOverload<>(&QWidget::update));
    connect(search, &PreviewSearch::markersChanged, this, qOverload<>(&QWidget::update));
    connect(search, &PreviewSearch::closed, this, qOverload<>(&QWidget::update));
    for (auto *bar : {view->horizontalScrollBar(), view->verticalScrollBar()}) {
        connect(bar, &QScrollBar::valueChanged, this, &PreviewDecorations::refresh);
        connect(bar, &QScrollBar::rangeChanged, this, &PreviewDecorations::refresh);
    }
    view->viewport()->installEventFilter(this);
    refresh();
    show();
}

PreviewDecorations::~PreviewDecorations()
{
    delete m_copy.data();
}

void PreviewDecorations::setHeadings(const QVector<HeadingRecord> &headings)
{
    m_headings.clear();
    m_positions.clear();
    QHash<QString, int> counts;
    static const QRegularExpression punctuation(QStringLiteral("[^\\p{L}\\p{M}\\p{N} _-]"));
    for (const auto &heading : headings) {
        QString base = heading.text.normalized(QString::NormalizationForm_C).toLower()
                           .simplified().remove(punctuation).simplified().replace(' ', '-');
        if (base.isEmpty())
            base = QStringLiteral("section");
        QString slug = base;
        int &suffix = counts[base];
        while (m_positions.contains(slug))
            slug = base + '-' + QString::number(++suffix);
        m_positions.insert(slug, heading.blockPosition);
        m_headings.insert(heading.blockPosition, slug);
    }
    m_copy->hide();
    m_hovered.clear();
    refresh();
}

int PreviewDecorations::anchorPosition(const QString &slug) const
{
    return m_positions.value(slug.normalized(QString::NormalizationForm_C).toLower(), -1);
}

void PreviewDecorations::setProgressEnabled(bool enabled)
{
    m_progress = enabled;
    update();
}

void PreviewDecorations::refresh()
{
    setGeometry(m_view->viewport()->rect());
    m_hoverTimer.start(0);
    update();
}

bool PreviewDecorations::eventFilter(QObject *, QEvent *event)
{
    switch (event->type()) {
    case QEvent::Resize:
    case QEvent::Show:
    case QEvent::PaletteChange:
        refresh();
        break;
    case QEvent::MouseMove: {
        auto *mouse = static_cast<QMouseEvent *>(event);
        m_mouse = mouse->buttons() == Qt::NoButton ? mouse->pos() : QPoint(-1, -1);
        m_hoverTimer.start(0);
        break;
    }
    case QEvent::Hide:
    case QEvent::Leave:
        m_mouse = QPoint(-1, -1);
        m_hoverTimer.start(0);
        break;
    default:
        break;
    }
    return false;
}

QRect PreviewDecorations::headingRect(int position, const PreviewGeometry &geometry) const
{
    const QTextBlock block = m_view->document()->findBlock(position);
    if (!block.isValid() || !block.isVisible() || !block.blockFormat().headingLevel())
        return {};
    auto *layout = m_view->document()->documentLayout();
    QRect area = layout->blockBoundingRect(block).translated(geometry.offset).toAlignedRect();
    area.setLeft(m_view->cursorRect(QTextCursor(block)).left());
    const int margin = qRound(m_view->document()->rootFrame()->frameFormat().rightMargin());
    area.setRight(qMin(area.right() + DocumentStyle::HeadingToolWidth, width() - margin - 1));
    return area;
}

void PreviewDecorations::updateHover()
{
    if (!isVisible())
        return;
    const PreviewGeometry geo(m_view, m_mouse);
    const PreviewTheme theme(m_view->palette());
    PreviewAssets::updateHover(geo, theme);
    QString hovered;
    int rowStart = -1;
    if (rect().contains(m_mouse)) {
        const auto cursor = m_view->cursorForPosition(m_mouse);
        if (auto *table = cursor.currentTable()) {
            const auto cell = table->cellAt(cursor);
            if (cell.isValid())
                rowStart = table->cellAt(cell.row(), 0).firstPosition();
        }
        const int position = cursor.block().position();
        const auto it = m_headings.constFind(position);
        if (it != m_headings.cend()) {
            const QRect area = headingRect(position, geo);
            if (area.width() >= 44 && area.contains(m_mouse)) {
                hovered = it.value();
                m_copy->move(area.right() - m_copy->width() + 1, area.center().y() - m_copy->height() / 2 + 1);
            }
        }
    }
    if (hovered != m_hovered) {
        m_feedback.stop();
        m_copy->setIcon(PreviewUi::icon(PreviewUi::Symbol::Link, m_copy));
        m_hovered = hovered;
        m_copy->setToolTip(tr("复制标题链接 #%1").arg(hovered));
    }
    if (!hovered.isEmpty() && m_copy->styleSheet() != theme.buttonStyle())
        m_copy->setStyleSheet(theme.buttonStyle());
    m_copy->setVisible(!hovered.isEmpty());
    if (m_hoverRow != rowStart) {
        m_hoverRow = rowStart;
        update();
    }
}

void PreviewDecorations::paintEvent(QPaintEvent *)
{
    const PreviewGeometry geo(m_view, m_mouse);
    const PreviewTheme theme(m_view->palette());
    QPainter painter(this);
    painter.save();
    ProseDecorations::paint(painter, geo, theme);
    painter.restore();
    painter.save();
    PreviewAssets::paint(painter, geo, theme);
    painter.restore();

    const auto *document = m_view->document();
    const int start = document->findBlock(geo.first).position();
    for (auto it = m_headings.lowerBound(start); it != m_headings.cend() && it.key() <= geo.last; ++it) {
        const int level = document->findBlock(it.key()).blockFormat().headingLevel();
        if (level == 1 || level == 2) {
            const QRect area = headingRect(it.key(), geo);
            painter.fillRect(area.left(), area.bottom() + 4, area.width(), level == 1 ? 2 : 1, theme.border);
        }
    }

    auto *bar = m_view->verticalScrollBar();
    if (bar->maximum() <= 0)
        return;
    if (m_progress)
        painter.fillRect(0, 0, qRound(width() * (double(bar->value()) / bar->maximum())), 2, theme.accent);

    // Group matches by pixel. A long page may have many hits in a single row.
    if (m_search->isOpen() && m_search->matchCount() && height() > 4) {
        const auto &matches = m_search->matchPositions();
        const int length = document->characterCount();
        const int x = m_view->isRightToLeft() ? 0 : width() - 4;
        const auto row = [this, length](int pos) { return qint64(pos) * (height() - 3) / length; };
        auto it = matches.cbegin();
        while (it != matches.cend()) {
            const int y = int(row(*it));
            painter.fillRect(x, y, 4, 2, theme.warning);
            ++it;
            if (it != matches.cend() && row(*it) == y)
                it = std::lower_bound(it, matches.cend(), y + 1,
                    [row](int pos, int next) { return row(pos) < next; });
        }
        if (m_search->currentPosition() >= 0)
            painter.fillRect(x, int(row(m_search->currentPosition())), 4, 3, theme.accent);
    }
}
