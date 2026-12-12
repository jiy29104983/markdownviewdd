#include "preview_assets.h"
#include "preview_geometry.h"
#include "preview_theme.h"
#include "preview_ui.h"

#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QDialog>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QPointer>
#include <QScrollArea>
#include <QScrollBar>
#include <QTableView>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextEdit>
#include <QTextTable>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace {
class Images final : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;
    QHash<QString, QVariant> resources;
};

Images *images(QTextDocument *document)
{
    return document->findChild<Images *>(QString(), Qt::FindDirectChildrenOnly);
}

constexpr int kMaxPixels = 16 * 1024 * 1024;
constexpr int kMaxDimension = 16384;
constexpr int kMaxCells = 20000;
constexpr int kMaxTableCharacters = 2 * 1024 * 1024;

bool tableAllowed(QTextTable *table)
{
    return qint64(table->rows()) * table->columns() <= kMaxCells &&
        table->lastPosition() - table->firstPosition() <= kMaxTableCharacters;
}

QToolButton *button(QHBoxLayout *bar, const QString &text, const QString &name)
{
    auto *result = new QToolButton(bar->parentWidget());
    result->setObjectName(name);
    result->setText(text);
    result->setMinimumSize(30, 30);
    result->setFocusPolicy(Qt::StrongFocus);
    bar->addWidget(result);
    return result;
}

class Viewer : public QDialog
{
public:
    explicit Viewer(QTextEdit *view) : QDialog(view, Qt::Window)
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setPalette(view->palette());
        const PreviewTheme theme(view->palette());
        setStyleSheet(theme.buttonStyle() + QStringLiteral(
            "QLabel { color: %1; } QScrollArea { background: %2; }")
            .arg(theme.text.name(), theme.base.name()));
        resize(800, 560);
        column = new QVBoxLayout(this);
        column->setContentsMargins(8, 6, 8, 8);
        bar = new QHBoxLayout;
        bar->setSpacing(4);
        column->addLayout(bar);
    }
    QVBoxLayout *column;
    QHBoxLayout *bar;
};

class ImageViewer final : public Viewer
{
public:
    ImageViewer(QTextEdit *view, const QPixmap &original) : Viewer(view), m_size(original.size())
    {
        setObjectName(QStringLiteral("NddMarkdownImageViewer"));
        setWindowTitle(tr("原图 · %1 × %2").arg(m_size.width()).arg(m_size.height()));
        m_fit = button(bar, tr("适应窗口"), QStringLiteral("NddMarkdownFitImage"));
        m_fit->setCheckable(true);
        m_fit->setChecked(true);
        auto *actual = button(bar, QStringLiteral("100%"), QStringLiteral("NddMarkdownOriginalSize"));
        bar->addStretch();
        m_less = button(bar, QStringLiteral("−"), QStringLiteral("NddMarkdownZoomOutImage"));
        m_less->setAccessibleName(tr("缩小图片"));
        m_percent = new QLabel(this);
        m_percent->setAlignment(Qt::AlignCenter);
        m_percent->setMinimumWidth(fontMetrics().horizontalAdvance(QStringLiteral("100%")) + 8);
        bar->addWidget(m_percent);
        m_more = button(bar, QStringLiteral("+"), QStringLiteral("NddMarkdownZoomInImage"));
        m_more->setAccessibleName(tr("放大图片"));
        m_area = new QScrollArea(this);
        m_area->setFrameShape(QFrame::NoFrame);
        m_area->setAlignment(Qt::AlignCenter);
        m_image = new QLabel;
        m_image->setScaledContents(true);
        m_image->setPixmap(original);
        m_area->setWidget(m_image);
        column->addWidget(m_area);
        m_area->viewport()->installEventFilter(this);
        connect(m_fit, &QToolButton::clicked, this, [this] { fit(); });
        connect(actual, &QToolButton::clicked, this, [this] { zoom(1.0); });
        connect(m_less, &QToolButton::clicked, this, [this] { zoom(m_zoom / 1.25); });
        connect(m_more, &QToolButton::clicked, this, [this] { zoom(m_zoom * 1.25); });
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == m_area->viewport() && event->type() == QEvent::Resize && m_fit->isChecked())
            fit();
        return QDialog::eventFilter(watched, event);
    }

private:
    void fit()
    {
        const QSize space = m_area->maximumViewportSize();
        zoom(qMin(1.0, qMin(qreal(space.width()) / m_size.width(),
                            qreal(space.height()) / m_size.height())), true);
    }

    void zoom(qreal scale, bool fitting = false)
    {
        const qreal maximum = qMin(8.0, qMin(
            qreal(kMaxDimension) / qMax(m_size.width(), m_size.height()),
            qSqrt(qreal(kMaxPixels) / m_size.width() / m_size.height())));
        m_fit->setChecked(fitting);
        m_zoom = qBound(0.01, scale, maximum);
        m_less->setEnabled(m_zoom > 0.01);
        m_more->setEnabled(m_zoom < maximum);
        m_percent->setText(QStringLiteral("%1%").arg(qRound(m_zoom * 100)));
        m_image->resize((m_size * m_zoom).expandedTo(QSize(1, 1)));
    }

    QSize m_size;
    qreal m_zoom = 1.0;
    QScrollArea *m_area;
    QLabel *m_image;
    QLabel *m_percent;
    QToolButton *m_fit;
    QToolButton *m_less;
    QToolButton *m_more;
};

struct CachedImage
{
    CachedImage(QTextDocument *document, const QString &name)
    {
        if (const auto *cache = images(document))
            resource = cache->resources.value(name);
        bitmap = resource.type() == QVariant::Pixmap;
        size = bitmap ? resource.value<QPixmap>().size() : resource.value<QImage>().size();
    }

    bool allowed() const
    {
        return !size.isEmpty() && size.width() <= kMaxDimension && size.height() <= kMaxDimension &&
            qint64(size.width()) * size.height() <= kMaxPixels;
    }

    void read(QTextEdit *view, bool copy) const
    {
        if (copy) {
            QApplication::clipboard()->setImage(bitmap ? resource.value<QPixmap>().toImage()
                                                      : resource.value<QImage>());
        } else {
            const auto pixmap = bitmap ? resource.value<QPixmap>() : QPixmap::fromImage(resource.value<QImage>());
            (new ImageViewer(view, pixmap))->show();
        }
    }

    QVariant resource;
    bool bitmap;
    QSize size;
};

// A detached snapshot keeps the viewer valid after a preview refresh. The
// first row remains visible as a column header while scrolling long tables.
class TableModel final : public QAbstractTableModel
{
public:
    explicit TableModel(QTextTable *table, QObject *parent) : QAbstractTableModel(parent)
    {
        for (int row = 0; row < table->rows(); ++row) {
            QStringList values;
            for (int col = 0; col < table->columns(); ++col) {
                const auto cell = table->cellAt(row, col);
                QString text;
                if (cell.row() == row && cell.column() == col) {
                    auto cursor = cell.firstCursorPosition();
                    cursor.setPosition(cell.lastPosition(), QTextCursor::KeepAnchor);
                    text = cursor.selectedText();
                    text.replace(QChar::ParagraphSeparator, QLatin1Char(' '));
                    text.replace(QChar::LineSeparator, QLatin1Char(' '));
                    text.replace(QLatin1Char('\t'), QLatin1Char(' '));
                    text.remove(QChar::ObjectReplacementCharacter);
                }
                values.append(text);
            }
            m_rows.append(values);
        }
    }

    int rowCount(const QModelIndex &parent = {}) const override
    {
        return parent.isValid() ? 0 : m_rows.size() - 1;
    }

    int columnCount(const QModelIndex &parent = {}) const override
    {
        return parent.isValid() ? 0 : m_rows.first().size();
    }

    QVariant data(const QModelIndex &index, int role) const override
    {
        if (!index.isValid() || (role != Qt::DisplayRole && role != Qt::ToolTipRole))
            return {};
        return cellValue(index.row() + 1, index.column(), role);
    }

    QVariant headerData(int section, Qt::Orientation orientation, int role) const override
    {
        if (orientation == Qt::Horizontal && (role == Qt::DisplayRole || role == Qt::ToolTipRole))
            return cellValue(0, section, role);
        return QAbstractTableModel::headerData(section, orientation, role);
    }

    QString tsv() const
    {
        QStringList lines;
        for (const auto &row : m_rows)
            lines.append(row.join(QLatin1Char('\t')));
        return lines.join(QLatin1Char('\n'));
    }

private:
    QVariant cellValue(int row, int column, int role) const
    {
        const auto &text = m_rows.at(row).at(column);
        // Qt automatically interprets rich-text tooltips. Keep literal HTML
        // from code snippets inert, including image references.
        if (role == Qt::ToolTipRole && Qt::mightBeRichText(text))
            return Qt::convertFromPlainText(text);
        return text;
    }

    QVector<QStringList> m_rows;
};

void readTable(QTextEdit *view, QTextTable *table, bool copy)
{
    if (copy) {
        const TableModel model(table, nullptr);
        QApplication::clipboard()->setText(model.tsv());
        return;
    }
    auto *viewer = new Viewer(view);
    viewer->setWindowTitle(QObject::tr("表格 · %1 行 × %2 列").arg(table->rows()).arg(table->columns()));
    viewer->setObjectName(QStringLiteral("NddMarkdownTableViewer"));
    auto *grid = new QTableView(viewer);
    const PreviewTheme theme(view->palette());
    grid->setPalette(view->palette());
    grid->setStyleSheet(QStringLiteral(
        "QTableView { color: %1; background: %2; alternate-background-color: %3;"
        " gridline-color: %4; border: 1px solid %4; }"
        "QHeaderView { background: %2; }"
        "QHeaderView::section, QTableCornerButton::section { color: %1; background: %5;"
        " border: none; border-right: 1px solid %4; border-bottom: 1px solid %4; padding: 4px 8px; }")
        .arg(theme.text.name(), theme.base.name(), theme.code.name(), theme.border.name(), theme.panel.name()));
    auto *model = new TableModel(table, grid);
    grid->setModel(model);
    grid->setEditTriggers(QAbstractItemView::NoEditTriggers);
    grid->setAlternatingRowColors(true);
    grid->setWordWrap(false);
    grid->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    auto *header = grid->horizontalHeader();
    header->setStretchLastSection(true);
    grid->verticalHeader()->setDefaultSectionSize(qMax(30, grid->fontMetrics().height() + 10));
    header->setMinimumSectionSize(88);
    header->setDefaultSectionSize(160);
    if (table->columns() <= 128) {
        header->setResizeContentsPrecision(32);
        header->setMaximumSectionSize(640);
        grid->resizeColumnsToContents();
        header->setMaximumSectionSize(-1);
    }
    viewer->column->addWidget(grid);
    viewer->bar->addWidget(new QLabel(QObject::tr("表格快照"), viewer));
    viewer->bar->addStretch();
    auto *copyAll = button(viewer->bar, QObject::tr("复制全部 TSV"), QStringLiteral("NddMarkdownCopyAllTsv"));
    QObject::connect(copyAll, &QToolButton::clicked, model,
                     [model] { QApplication::clipboard()->setText(model->tsv()); });
    viewer->show();
}

constexpr int kToolWidth = 58;
constexpr int kToolHeight = 28;
constexpr int kToolGap = 3;

// In Qt 5 a collapsed table frame starts at the first cell's text, but its
// size includes frame margins and the outer one-pixel border on both sides.
// Work from that origin and the half-border offsets of the collapsed grid.
QRect tableRect(QTextTable *table, const PreviewGeometry &geometry)
{
    const auto format = table->format();
    const auto frame = table->document()->documentLayout()->frameBoundingRect(table);
    const auto cell = table->cellAt(0, 0).format().toTableCellFormat();
    const auto pad = format.cellPadding();
    const qreal left = cell.hasProperty(QTextFormat::TableCellLeftPadding) ? cell.leftPadding() : pad;
    const qreal scale = geometry.view->viewport()->logicalDpiY() /
        QFontMetricsF(geometry.view->font()).fontDpi();
    const qreal border = format.border();
    return QRect(qFloor(frame.x() - scale * (left + border)),
                 qFloor(frame.y() - scale * (pad + border)),
                 qRound(frame.width() - scale * (format.leftMargin() + format.rightMargin() + 3 * border)),
                 qRound(frame.height() - scale * (format.topMargin() + format.bottomMargin() + 3 * border)))
        .translated(geometry.offset);
}

// Only standalone images get a frame. Inline icons, badges and images in
// cells retain their original line metrics and keyboard/context-menu actions.
QRect imageRect(const QTextBlock &block, const PreviewGeometry &geometry, QTextImageFormat &format)
{
    if (block.length() != 2 || !block.isVisible())
        return {};
    const auto character = block.begin().fragment().charFormat();
    if (!character.isImageFormat())
        return {};
    format = character.toImageFormat();
    const auto box = block.document()->documentLayout()->blockBoundingRect(block);
    const auto *layout = block.layout();
    if (!layout->lineCount())
        return {};
    const auto rect = layout->lineAt(0).naturalTextRect().translated(box.topLeft()).toRect();
    return rect.width() >= 80 && rect.height() >= 38 ? rect.translated(geometry.offset) : QRect();
}

void drawFrame(QPainter &painter, const QRect &rect, const PreviewTheme &theme)
{
    const QRectF edge = QRectF(rect).adjusted(0.5, 0.5, -0.5, -0.5);
    QPainterPath mask;
    mask.addRect(rect);
    mask.addRoundedRect(edge, 6, 6);
    painter.fillPath(mask, theme.base);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(theme.border);
    painter.drawRoundedRect(edge, 6, 6);
}

void drawTable(QPainter &painter, const PreviewGeometry &geometry, const PreviewTheme &theme,
               QTextTable *table)
{
    const QRect rect = tableRect(table, geometry);
    const QRect visible = rect.intersected(geometry.viewport);
    if (visible.isEmpty())
        return;
    if (visible.contains(geometry.mouse)) {
        const auto cell = table->cellAt(geometry.view->cursorForPosition(geometry.mouse));
        if (cell.isValid() && cell.row() > 0) {
            // A row can contain wrapped text. Use consecutive row origins so
            // all columns receive exactly the same highlight.
            auto *layout = table->document()->documentLayout();
            const auto top = [table, layout](int row) {
                return layout->blockBoundingRect(table->cellAt(row, 0).firstCursorPosition().block()).top();
            };
            const auto start = top(0);
            const auto y = [&](int row) {
                return row == table->rows() ? rect.bottom() : rect.top() + qRound(top(row) - start);
            };
            const int first = y(cell.row());
            QColor tint = theme.accent;
            tint.setAlpha(22);
            painter.fillRect(rect.left() + 1, first + 1, rect.width() - 2, y(cell.row() + 1) - first - 1, tint);
        }
    }
    drawFrame(painter, rect, theme);

    const QRect label(visible.left(), rect.top() - kToolHeight - kToolGap,
                      visible.width() - kToolWidth - 8, kToolHeight);
    QFont font = geometry.view->font();
    font.setPixelSize(12);
    painter.setFont(font);
    const QString text = QObject::tr("%1 行 × %2 列").arg(table->rows()).arg(table->columns());
    if (table->format().topMargin() < kToolHeight + kToolGap ||
        label.width() < painter.fontMetrics().horizontalAdvance(text) + 21)
        return;
    painter.setPen(QPen(theme.muted, 1));
    const QRectF icon(label.left() + 0.5, label.top() + 8.5, 13, 11);
    painter.drawRoundedRect(icon, 1.5, 1.5);
    painter.drawLine(icon.topLeft() + QPointF(0, 4), icon.topRight() + QPointF(0, 4));
    painter.drawLine(icon.topLeft() + QPointF(5, 4), icon.bottomLeft() + QPointF(5, 0));
    painter.drawText(label.adjusted(21, 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft, text);
}

void drawMissing(QPainter &painter, const QRect &rect, const QTextImageFormat &format, const PreviewTheme &theme)
{
    painter.fillRect(rect, theme.base);
    painter.setPen(QPen(theme.border, 1, Qt::DashLine));
    painter.setBrush(theme.panel);
    painter.drawRoundedRect(QRectF(rect).adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
    const QRectF icon(rect.left() + 12, rect.center().y() - 7, 16, 14);
    painter.setPen(QPen(theme.muted, 1.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawRoundedRect(icon, 2, 2);
    painter.drawEllipse(icon.topLeft() + QPointF(4, 4), 1.0, 1.0);
    QPainterPath hill;
    hill.moveTo(icon.bottomLeft() + QPointF(2, -2));
    hill.lineTo(icon.topLeft() + QPointF(6, 8));
    hill.lineTo(icon.topLeft() + QPointF(8, 10));
    hill.lineTo(icon.topLeft() + QPointF(12, 6));
    hill.lineTo(icon.bottomRight() + QPointF(0, -4));
    painter.drawPath(hill);
    QFont font = painter.font();
    font.setPixelSize(13);
    painter.setFont(font);
    const auto alt = format.property(QTextFormat::ImageAltText).toString().simplified();
    const auto text = alt.isEmpty() ? QObject::tr("图片未加载") : QObject::tr("图片未加载 · %1").arg(alt);
    const auto label = rect.adjusted(37, 0, -9, 0);
    painter.drawText(label, Qt::AlignVCenter | Qt::AlignLeft,
                     painter.fontMetrics().elidedText(text, Qt::ElideRight, label.width()));
}

// One lazily created toolbar per viewport, independent of the number of
// assets. A refresh invalidates the target even if Qt reuses the document.
class AssetTools final : public QFrame
{
    Q_OBJECT
public:
    explicit AssetTools(QTextEdit *view) : QFrame(view->viewport()), m_view(view)
    {
        setObjectName(QStringLiteral("NddMarkdownAssetTools"));
        setCursor(Qt::ArrowCursor);
        auto *bar = new QHBoxLayout(this);
        bar->setContentsMargins(2, 2, 2, 2);
        bar->setSpacing(2);
        m_info = new QLabel(this);
        bar->addWidget(m_info);
        m_copy = action(bar, QStringLiteral("NddMarkdownAssetCopy"));
        m_open = action(bar, QStringLiteral("NddMarkdownAssetOpen"));
        connect(m_copy, &QToolButton::clicked, this, [this] { activate(true); });
        connect(m_open, &QToolButton::clicked, this, [this] { activate(false); });
        connect(view, &QTextEdit::textChanged, this, &QWidget::hide);
        m_feedback.setSingleShot(true);
        connect(&m_feedback, &QTimer::timeout, this, [this] {
            m_copy->setIcon(PreviewUi::icon(PreviewUi::Symbol::Copy, m_copy));
        });
    }

    void present(const PreviewTheme &theme, QRect area, QTextTable *table, const QString &name, QSize size)
    {
        auto *doc = m_view->document();
        if (m_background != theme.base || m_foreground != theme.text || m_border != theme.border) {
            m_background = theme.base;
            m_foreground = theme.text;
            m_border = theme.border;
            setStyleSheet(theme.buttonStyle() + QStringLiteral(
                "QFrame#NddMarkdownAssetTools { background: %1; border: 1px solid %2; border-radius: 7px; }"
                "QLabel { color: %3; font-size: 12px; }")
                .arg(theme.base.name(), theme.border.name(), theme.muted.name()));
        }
        if (m_document != doc || m_revision != doc->revision() || m_table != table || m_name != name) {
            m_document = doc;
            m_revision = doc->revision();
            m_table = table;
            m_name = name;
            m_feedback.stop();
            setup(m_copy, PreviewUi::Symbol::Copy, table ? tr("复制表格 TSV") : tr("复制图片"));
            setup(m_open, PreviewUi::Symbol::Float, table ? tr("在独立窗口查看表格") : tr("查看原图"));
        }
        const bool details = !table && area.width() >= 220;
        m_info->setVisible(details);
        if (details)
            m_info->setText(QStringLiteral("  %1 × %2  ").arg(size.width()).arg(size.height()));
        const int width = kToolWidth + (details ? m_info->sizeHint().width() + 2 : 0);
        setGeometry(area.right() - width + 1, area.top(), width, kToolHeight);
        show();
    }

private:
    static QToolButton *action(QHBoxLayout *bar, const QString &id)
    {
        auto *tool = new QToolButton(bar->parentWidget());
        tool->setObjectName(id);
        bar->addWidget(tool);
        return tool;
    }

    static void setup(QToolButton *tool, PreviewUi::Symbol icon, const QString &title)
    {
        tool->setDown(false);
        PreviewUi::setup(tool, icon, title);
        tool->setFixedSize(26, 24);
        tool->setFocusPolicy(Qt::NoFocus);
    }

    void activate(bool copy)
    {
        if (!isVisible() || !m_document || m_view->document() != m_document ||
            m_document->revision() != m_revision || (!m_table && m_name.isEmpty()))
            return;
        const CachedImage image(m_document, m_name);
        if (m_table ? !tableAllowed(m_table) : !image.allowed())
            return;
        if (copy) {
            m_copy->setIcon(PreviewUi::icon(PreviewUi::Symbol::Success, m_copy));
            m_feedback.start(1300);
        }
        if (m_table)
            readTable(m_view, m_table, copy);
        else
            image.read(m_view, copy);
    }

    QTextEdit *m_view;
    QPointer<QTextDocument> m_document;
    QPointer<QTextTable> m_table;
    int m_revision = -1;
    QString m_name;
    QColor m_background, m_foreground, m_border;
    QLabel *m_info;
    QToolButton *m_copy;
    QToolButton *m_open;
    QTimer m_feedback;
};

QString imageAtCursor(QTextCursor cursor)
{
    const int pos = cursor.position();
    for (int index : {pos, pos - 1}) {
        if (index >= 0 && cursor.document()->characterAt(index) == QChar::ObjectReplacementCharacter) {
            cursor.setPosition(index + 1);
            if (cursor.charFormat().isImageFormat())
                return cursor.charFormat().toImageFormat().name();
        }
    }
    return {};
}
}

void PreviewAssets::clearImages(QTextDocument *document)
{
    if (auto *cache = images(document))
        cache->resources.clear();
}

void PreviewAssets::rememberImage(QTextDocument *document, const QString &name, const QVariant &resource)
{
    if (resource.type() != QVariant::Image && resource.type() != QVariant::Pixmap)
        return;
    auto *cache = images(document);
    if (!cache)
        cache = new Images(document);
    cache->resources.insert(name, resource);
}

void PreviewAssets::paint(QPainter &painter, const PreviewGeometry &geometry, const PreviewTheme &theme)
{
    auto *doc = geometry.view->document();
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    for (auto block = doc->findBlock(geometry.first); block.isValid() && block.position() <= geometry.last;) {
        if (auto *table = QTextCursor(block).currentTable()) {
            drawTable(painter, geometry, theme, table);
            block = doc->findBlock(table->lastPosition() + 1);
            continue;
        }
        QTextImageFormat format;
        const auto rect = imageRect(block, geometry, format);
        if (rect.intersects(geometry.viewport)) {
            if (CachedImage(doc, format.name()).size.isEmpty())
                drawMissing(painter, rect, format, theme);
            else
                drawFrame(painter, rect, theme);
        }
        block = block.next();
    }
    painter.restore();
}

void PreviewAssets::removeTools(QWidget *viewport)
{
    if (viewport)
        delete viewport->findChild<AssetTools *>(QString(), Qt::FindDirectChildrenOnly);
}

void PreviewAssets::updateHover(const PreviewGeometry &geometry, const PreviewTheme &theme)
{
    auto *view = geometry.view;
    auto *tools = view->viewport()->findChild<AssetTools *>(QString(), Qt::FindDirectChildrenOnly);
    if (geometry.viewport.contains(geometry.mouse)) {
        const auto cursor = view->cursorForPosition(geometry.mouse);
        auto *table = cursor.currentTable();
        QRect area;
        QTextImageFormat format;
        QSize size;
        if (table && tableAllowed(table) && table->format().topMargin() >= kToolHeight + kToolGap) {
            auto rect = tableRect(table, geometry);
            rect.setTop(rect.top() - kToolHeight - kToolGap);
            if (rect.contains(geometry.mouse) && rect.top() >= 0)
                area = geometry.viewport.intersected(rect);
        } else if (!table) {
            const auto rect = imageRect(cursor.block(), geometry, format);
            if (rect.contains(geometry.mouse)) {
                const CachedImage image(view->document(), format.name());
                if (image.allowed()) {
                    size = image.size;
                    area = geometry.viewport.intersected(rect).adjusted(6, 6, -6, -6);
                }
            }
        }
        if (area.width() >= kToolWidth && area.height() >= kToolHeight) {
            if (!tools)
                tools = new AssetTools(view);
            tools->present(theme, area, table, format.name(), size);
            return;
        }
    }
    if (tools)
        tools->hide();
}

bool PreviewAssets::handleContextMenu(QTextEdit *view, QContextMenuEvent *event)
{
    const bool keyboard = event->reason() == QContextMenuEvent::Keyboard;
    auto *document = view->document();
    const auto cursor = keyboard ? view->textCursor() : view->cursorForPosition(event->pos());
    auto *layout = document->documentLayout();
    const PreviewGeometry geometry(view, event->pos());
    const QPoint point = event->pos() - geometry.offset;
    const QString name = keyboard ? imageAtCursor(cursor) : layout->imageAt(point);
    const QPointer<QTextTable> table(cursor.currentTable());
    const bool inTable = table && (keyboard || tableRect(table, geometry).contains(event->pos()));
    if (name.isEmpty() && !inTable)
        return false;

    auto *menu = view->createStandardContextMenu(keyboard ? view->cursorRect().center() : event->pos());
    menu->setParent(view, menu->windowFlags());
    menu->setObjectName(QStringLiteral("NddMarkdownAssetMenu"));
    menu->setAttribute(Qt::WA_DeleteOnClose);
    QObject::connect(view, &QTextEdit::textChanged, menu, &QMenu::close);
    const auto current = [view, doc = QPointer<QTextDocument>(document), revision = document->revision()] {
        return doc && view->isVisible() && view->document() == doc && doc->revision() == revision;
    };
    menu->addSeparator();
    if (!name.isEmpty()) {
        const CachedImage image(document, name);
        if (!image.allowed()) {
            menu->addAction(image.size.isEmpty() ? QObject::tr("图片尚未加载") : QObject::tr("图片过大"))->setEnabled(false);
        } else {
            for (bool copy : {false, true}) {
                auto *action = menu->addAction(copy ? QObject::tr("复制图片") : QObject::tr("查看原图"));
                action->setObjectName(copy ? QStringLiteral("NddMarkdownCopyImage") : QStringLiteral("NddMarkdownViewImage"));
                QObject::connect(action, &QAction::triggered, view, [view, current, image, copy] {
                    if (current())
                        image.read(view, copy);
                });
            }
        }
    }
    if (inTable) {
        if (!tableAllowed(table)) {
            menu->addAction(QObject::tr("表格过大，请选择部分内容复制"))->setEnabled(false);
        } else {
            for (bool copy : {false, true}) {
                auto *action = menu->addAction(copy ? QObject::tr("复制表格 TSV") : QObject::tr("在独立窗口查看表格"));
                action->setObjectName(copy ? QStringLiteral("NddMarkdownCopyTsv") : QStringLiteral("NddMarkdownViewTable"));
                QObject::connect(action, &QAction::triggered, view, [view, current, table, copy] {
                    if (current() && table)
                        readTable(view, table, copy);
                });
            }
        }
    }
    menu->popup(keyboard ? view->viewport()->mapToGlobal(view->cursorRect().bottomLeft()) : event->globalPos());
    return true;
}

#include "preview_assets.moc"
