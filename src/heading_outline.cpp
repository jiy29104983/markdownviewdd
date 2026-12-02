#include "heading_outline.h"
#include "preview_ui.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QSignalBlocker>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <functional>

HeadingOutline::HeadingOutline(QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("NddMarkdownOutline"));
    setMinimumWidth(100);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(4);
    auto *headerRow = new QHBoxLayout;
    headerRow->setContentsMargins(2, 0, 0, 0);
    headerRow->setSpacing(2);
    auto *title = new QLabel(tr("大纲"), this);
    QFont titleFont = title->font();
    titleFont.setBold(true);
    title->setFont(titleFont);
    headerRow->addWidget(title, 1);

    m_filterButton = new QToolButton(this);
    m_filterButton->setObjectName(QStringLiteral("NddMarkdownOutlineFilterToggle"));
    PreviewUi::setup(m_filterButton, PreviewUi::Symbol::Filter, tr("筛选标题"));
    m_filterButton->setFixedSize(24, 24);
    m_filterButton->setCheckable(true);
    headerRow->addWidget(m_filterButton);

    m_expandButton = new QToolButton(this);
    m_expandButton->setObjectName(QStringLiteral("NddMarkdownOutlineExpandToggle"));
    PreviewUi::setup(m_expandButton, PreviewUi::Symbol::CollapseAll, tr("全部折叠／展开"));
    m_expandButton->setFixedSize(24, 24);
    headerRow->addWidget(m_expandButton);
    layout->addLayout(headerRow);

    m_filterEdit = new QLineEdit(this);
    m_filterEdit->setObjectName(QStringLiteral("NddMarkdownOutlineFilter"));
    m_filterEdit->setPlaceholderText(tr("筛选标题…"));
    m_filterEdit->setClearButtonEnabled(true);
    m_filterEdit->hide();
    layout->addWidget(m_filterEdit);

    m_state = new QLabel(tr("尚无可用预览"), this);
    m_state->setObjectName(QStringLiteral("NddMarkdownOutlineStatus"));
    m_state->setTextFormat(Qt::PlainText);
    m_state->setWordWrap(true);
    layout->addWidget(m_state);
    m_tree = new QTreeWidget(this);
    m_tree->setObjectName(QStringLiteral("NddMarkdownOutlineTree"));
    m_tree->setAccessibleName(tr("标题大纲"));
    m_tree->setFrameShape(QFrame::NoFrame);
    m_tree->setIndentation(14);
    m_tree->setColumnCount(2);
    m_tree->setHeaderHidden(true);
    m_tree->setUniformRowHeights(true);
    m_tree->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tree->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_tree->header()->setStretchLastSection(false);
    m_tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_tree->header()->setSectionResizeMode(1, QHeaderView::Fixed);
    m_tree->header()->resizeSection(1, 26);
    m_tree->viewport()->installEventFilter(this);
    layout->addWidget(m_tree, 1);

    const auto activate = [this](QTreeWidgetItem *item) {
        if (!item) {
            return;
        }
        const int index = item->data(0, Qt::UserRole).toInt();
        if (index >= 0 && index < m_headings.size()) {
            const HeadingRecord target = m_headings.at(index);
            emit headingActivated(target);
        }
    };
    connect(m_tree, &QTreeWidget::itemClicked, this,
            [activate](QTreeWidgetItem *item, int) { activate(item); });
    connect(m_tree, &QTreeWidget::itemActivated, this,
            [this, activate](QTreeWidgetItem *item, int) {
        if (!m_suppressNextActivate) {
            activate(item);
        }
    });
    connect(m_tree, &QTreeWidget::itemExpanded, this, [this]() {
        updateMarker();
        updateExpandButtonIcon();
    });
    connect(m_tree, &QTreeWidget::itemCollapsed, this, [this]() {
        updateMarker();
        updateExpandButtonIcon();
    });
    connect(m_expandButton, &QToolButton::clicked, this, &HeadingOutline::toggleExpandCollapse);
    connect(m_filterButton, &QToolButton::toggled, this, [this](bool show) {
        m_filterEdit->setVisible(show);
        if (show) {
            m_filterEdit->setFocus(Qt::ShortcutFocusReason);
            m_filterEdit->selectAll();
        } else {
            m_filterEdit->clear();
        }
    });
    connect(m_filterEdit, &QLineEdit::textChanged, this, &HeadingOutline::applyFilter);
    updateExpandButtonIcon();
}

void HeadingOutline::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event && (event->type() == QEvent::PaletteChange ||
                  event->type() == QEvent::ApplicationPaletteChange ||
                  event->type() == QEvent::StyleChange)) {
        updateMarker();
        updateExpandButtonIcon();
        if (m_filterButton) {
            m_filterButton->setIcon(PreviewUi::icon(PreviewUi::Symbol::Filter, m_filterButton));
        }
    }
}

bool HeadingOutline::eventFilter(QObject *watched, QEvent *event)
{
    if (m_tree && watched == m_tree->viewport() && event &&
        (event->type() == QEvent::MouseButtonRelease ||
         event->type() == QEvent::MouseButtonDblClick)) {
        m_suppressNextActivate = true;
        QTimer::singleShot(0, this, [this]() { m_suppressNextActivate = false; });
    }
    return QWidget::eventFilter(watched, event);
}

void HeadingOutline::saveExpansion()
{
    if (!m_editor || (m_filterEdit && !m_filterEdit->text().isEmpty())) {
        return;
    }
    QHash<QString, bool> states;
    for (int i = 0; i < m_items.size(); ++i) {
        states.insert(m_expansionKeys.at(i), m_items.at(i)->isExpanded());
    }
    m_expansion[m_editor.data()] = states;
}

void HeadingOutline::clearSnapshot()
{
    saveExpansion();
    m_editor = nullptr;
    m_currentHeading = -1;
    m_headings.clear();
    m_items.clear();
    m_expansionKeys.clear();
    m_tree->clear();
    m_state->setText(tr("尚无可用预览"));
    m_state->show();
    updateExpandButtonIcon();
}

void HeadingOutline::setSnapshot(const QVector<HeadingRecord> &headings,
                                 QWidget *editor, quint64 version)
{
    clearSnapshot();
    if (!editor || version == 0) {
        return;
    }
    if (!m_expansion.contains(editor)) {
        m_expansion.insert(editor, {});
        connect(editor, &QObject::destroyed, this, [this, editor]() {
            m_expansion.remove(editor);
            // QPointer has already cleared by destroyed().
            if (!m_editor) {
                clearSnapshot();
            }
        });
    }
    m_editor = editor;
    m_headings = headings;
    const auto states = m_expansion.value(editor);
    const QSignalBlocker rebuilding(m_tree);
    m_tree->setUpdatesEnabled(false);
    QVector<int> parents;
    QHash<QString, int> occurrences;
    for (int i = 0; i < headings.size(); ++i) {
        const HeadingRecord &heading = headings.at(i);
        const QString key = QString::number(heading.level) + QLatin1Char(':') + heading.text;
        const int occurrence = occurrences.value(key, 0);
        occurrences[key] = occurrence + 1;
        m_expansionKeys.append(QString::number(occurrence) + QLatin1Char(':') + key);
        while (!parents.isEmpty() && headings.at(parents.last()).level >= heading.level) {
            parents.removeLast();
        }
        auto *item = parents.isEmpty() ? new QTreeWidgetItem(m_tree)
                                       : new QTreeWidgetItem(m_items.at(parents.last()));
        item->setText(0, heading.text.isEmpty() ? tr("（空标题）") : heading.text);
        item->setToolTip(0, heading.text);
        item->setData(0, Qt::UserRole, i);
        m_items.append(item);
        parents.append(i);
        item->setExpanded(states.value(m_expansionKeys.at(i), true));
    }
    m_tree->setUpdatesEnabled(true);
    if (m_filterEdit && !m_filterEdit->text().isEmpty()) {
        applyFilter();
    }
    updateExpandButtonIcon();
    setFreshness(false);
}

void HeadingOutline::setFreshness(bool stale)
{
    if (!m_editor) {
        m_state->setText(tr("尚无可用预览"));
    } else if (stale) {
        m_state->setText(tr("基于当前预览，正文待刷新"));
    } else if (m_headings.isEmpty()) {
        m_state->setText(tr("当前文档没有标题"));
    } else {
        m_state->clear();
    }
    m_state->setVisible(!m_state->text().isEmpty());
}

void HeadingOutline::setCurrentBlock(int blockPosition)
{
    int current = -1;
    for (int i = 0; i < m_headings.size(); ++i) {
        if (m_headings.at(i).blockPosition > blockPosition) {
            break;
        }
        current = i;
    }
    if (m_currentHeading != current) {
        m_currentHeading = current;
        updateMarker();
    }
}

void HeadingOutline::updateMarker()
{
    // Never setCurrentItem(), scrollToItem(), setExpanded() or setFocus().
    const QBrush clearBrush;
    for (QTreeWidgetItem *item : m_items) {
        item->setText(1, QString());
        item->setToolTip(1, QString());
        item->setBackground(0, clearBrush);
        item->setBackground(1, clearBrush);
    }
    if (m_currentHeading < 0 || m_currentHeading >= m_items.size()) {
        return;
    }
    QTreeWidgetItem *actual = m_items.at(m_currentHeading);
    QTreeWidgetItem *visible = actual;
    for (QTreeWidgetItem *parent = actual->parent(); parent; parent = parent->parent()) {
        if (!parent->isExpanded()) {
            visible = parent;
        }
    }
    QColor highlight = palette().color(QPalette::Highlight);
    highlight.setAlpha(38);
    const QBrush highlightBrush(highlight);
    visible->setText(1, visible == actual ? QStringLiteral("●") : QStringLiteral("◌"));
    visible->setToolTip(1, visible == actual ? tr("当前阅读章节") : tr("后代包含当前阅读章节"));
    visible->setBackground(0, highlightBrush);
    visible->setBackground(1, highlightBrush);
}

void HeadingOutline::applyFilter()
{
    if (!m_tree || !m_filterEdit) {
        return;
    }
    const QString query = m_filterEdit->text().trimmed();
    const QSignalBlocker blocking(m_tree);
    m_tree->setUpdatesEnabled(false);
    if (query.isEmpty()) {
        const auto states = m_editor ? m_expansion.value(m_editor.data()) : QHash<QString, bool>();
        for (int i = 0; i < m_items.size(); ++i) {
            m_items.at(i)->setHidden(false);
            m_items.at(i)->setExpanded(states.value(m_expansionKeys.at(i), true));
        }
    } else {
        std::function<bool(QTreeWidgetItem *)> filterItem = [&](QTreeWidgetItem *item) {
            bool anyChildVisible = false;
            for (int c = 0; c < item->childCount(); ++c) {
                if (filterItem(item->child(c))) {
                    anyChildVisible = true;
                }
            }
            const bool selfMatches = item->text(0).contains(query, Qt::CaseInsensitive);
            const bool visible = selfMatches || anyChildVisible;
            item->setHidden(!visible);
            if (anyChildVisible) {
                item->setExpanded(true);
            }
            return visible;
        };
        for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
            filterItem(m_tree->topLevelItem(i));
        }
    }
    m_tree->setUpdatesEnabled(true);
    updateMarker();
    updateExpandButtonIcon();
}

void HeadingOutline::toggleExpandCollapse()
{
    if (!m_tree || m_items.isEmpty()) {
        return;
    }
    bool anyCollapsed = false;
    for (QTreeWidgetItem *item : m_items) {
        if (!item->isHidden() && item->childCount() > 0 && !item->isExpanded()) {
            anyCollapsed = true;
            break;
        }
    }
    {
        const QSignalBlocker blocking(m_tree);
        m_tree->setUpdatesEnabled(false);
        if (anyCollapsed) {
            m_tree->expandAll();
        } else {
            m_tree->collapseAll();
        }
        m_tree->setUpdatesEnabled(true);
    }
    saveExpansion();
    updateMarker();
    updateExpandButtonIcon();
}

void HeadingOutline::updateExpandButtonIcon()
{
    if (!m_expandButton) {
        return;
    }
    bool hasChildren = false;
    bool anyCollapsed = false;
    for (QTreeWidgetItem *item : m_items) {
        if (!item->isHidden() && item->childCount() > 0) {
            hasChildren = true;
            if (!item->isExpanded()) {
                anyCollapsed = true;
                break;
            }
        }
    }
    m_expandButton->setEnabled(hasChildren);
    m_expandButton->setIcon(PreviewUi::icon(
        anyCollapsed ? PreviewUi::Symbol::ExpandAll : PreviewUi::Symbol::CollapseAll,
        m_expandButton));
    const QString tip = anyCollapsed ? tr("展开全部标题") : tr("折叠全部标题");
    m_expandButton->setToolTip(tip);
    m_expandButton->setAccessibleName(tip);
}
