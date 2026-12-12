#include "heading_outline.h"
#include "preview_theme.h"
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

#include <algorithm>
#include <functional>

HeadingOutline::HeadingOutline(QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("NddMarkdownOutline"));
    setAttribute(Qt::WA_StyledBackground);
    setMinimumWidth(100);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(4);
    auto *headerRow = new QHBoxLayout;
    headerRow->setContentsMargins(5, 0, 0, 0);
    headerRow->setSpacing(2);
    auto *title = new QLabel(tr("大纲"), this);
    title->setObjectName(QStringLiteral("NddMarkdownOutlineTitle"));
    title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    QFont titleFont = title->font();
    titleFont.setWeight(QFont::DemiBold);
    title->setFont(titleFont);
    headerRow->addWidget(title, 1);

    m_filterButton = new QToolButton(this);
    m_filterButton->setObjectName(QStringLiteral("NddMarkdownOutlineFilterToggle"));
    PreviewUi::setup(m_filterButton, PreviewUi::Symbol::Filter, tr("筛选标题"));
    m_filterButton->setCheckable(true);
    headerRow->addWidget(m_filterButton);

    m_expandButton = new QToolButton(this);
    m_expandButton->setObjectName(QStringLiteral("NddMarkdownOutlineExpandToggle"));
    PreviewUi::setup(m_expandButton, PreviewUi::Symbol::CollapseAll, tr("全部折叠／展开"));
    headerRow->addWidget(m_expandButton);
    layout->addLayout(headerRow);

    m_filterEdit = new QLineEdit(this);
    m_filterEdit->setObjectName(QStringLiteral("NddMarkdownOutlineFilter"));
    m_filterEdit->setPlaceholderText(tr("筛选标题…"));
    m_filterEdit->setAccessibleName(tr("筛选标题"));
    m_filterEdit->setMinimumHeight(28);
    m_filterEdit->setClearButtonEnabled(true);
    m_filterEdit->hide();
    layout->addWidget(m_filterEdit);

    m_state = new QLabel(tr("尚无可用预览"), this);
    m_state->setObjectName(QStringLiteral("NddMarkdownOutlineStatus"));
    m_state->setTextFormat(Qt::PlainText);
    m_state->setWordWrap(true);
    m_state->setMargin(5);
    layout->addWidget(m_state);
    m_tree = new QTreeWidget(this);
    m_tree->setObjectName(QStringLiteral("NddMarkdownOutlineTree"));
    m_tree->setAccessibleName(tr("标题大纲"));
    m_tree->setFrameShape(QFrame::NoFrame);
    m_tree->setIndentation(14);
    m_tree->setColumnCount(3);
    m_tree->setMouseTracking(true);
    m_tree->setTextElideMode(Qt::ElideRight);
    m_tree->setHeaderHidden(true);
    m_tree->setUniformRowHeights(true);
    m_tree->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tree->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    // The narrow leading column draws the reading marker using a native
    // cell background. Keep the disclosure controls in the title column.
    auto *header = m_tree->header();
    header->setStretchLastSection(false);
    header->setMinimumSectionSize(3);
    header->setSectionResizeMode(0, QHeaderView::Stretch);
    header->setSectionResizeMode(1, QHeaderView::Fixed);
    header->setSectionResizeMode(2, QHeaderView::Fixed);
    header->resizeSection(1, 20);
    header->resizeSection(2, 3);
    header->moveSection(2, 0);
    m_tree->setTreePosition(0);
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
    setTheme(palette());
    updateExpandButtonIcon();
}

void HeadingOutline::setTheme(const QPalette &colors)
{
    const PreviewTheme theme(colors);
    const QString style = theme.buttonStyle() + theme.inputStyle() + QStringLiteral(
        "QWidget#NddMarkdownOutline, QTreeWidget { background: %1; color: %2; }"
        "QLabel#NddMarkdownOutlineTitle { color: %2; }"
        "QLabel#NddMarkdownOutlineStatus { color: %3; }"
        "QTreeWidget { selection-background-color: %6; selection-color: %2; }"
        "QTreeWidget::item { height: %4px; }"
        "QTreeWidget::item:hover { background: %5; }"
        "QTreeWidget::item:selected { background: %6; color: %2; }"
        "QTreeWidget::item:selected:focus { color: %7; }")
        .arg(theme.sidebar.name(), theme.text.name(), theme.muted.name(),
             QString::number(qMax(28, fontMetrics().height() + 6)),
             theme.hover.name(), theme.pressed.name(), theme.accent.name());
    if (styleSheet() != style) {
        setStyleSheet(style);
        // Apply a saved preset even if the Dock hasn't been shown yet.
        ensurePolished();
    }
    setPalette(colors);
    updateMarker();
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
    if (!m_editor || m_filterApplied) {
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
    m_marker = nullptr;
    m_currentHeading = -1;
    m_stale = false;
    m_filterApplied = false;
    m_noResults = false;
    m_headings.clear();
    m_items.clear();
    m_expansionKeys.clear();
    m_tree->clear();
    updateStatus();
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
        item->setToolTip(0, item->text(0));
        if (parents.isEmpty()) {
            QFont topLevel;
            topLevel.setWeight(QFont::DemiBold);
            item->setFont(0, topLevel);
        }
        item->setTextAlignment(1, Qt::AlignCenter);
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
    m_stale = stale;
    updateStatus();
}

void HeadingOutline::updateStatus()
{
    if (!m_editor) {
        m_state->setText(tr("尚无可用预览"));
    } else if (m_noResults) {
        m_state->setText(m_stale ? tr("无匹配标题，正文待刷新") : tr("无匹配标题"));
    } else if (m_stale) {
        m_state->setText(tr("正文待刷新"));
    } else if (m_headings.isEmpty()) {
        m_state->setText(tr("当前文档没有标题"));
    } else {
        m_state->clear();
    }
    m_state->setVisible(!m_state->text().isEmpty());
}

void HeadingOutline::setCurrentBlock(int blockPosition)
{
    const auto next = std::upper_bound(m_headings.cbegin(), m_headings.cend(), blockPosition,
        [](int value, const HeadingRecord &heading) { return value < heading.blockPosition; });
    const int current = int(next - m_headings.cbegin()) - 1;
    if (m_currentHeading != current) {
        m_currentHeading = current;
        updateMarker();
    }
}

void HeadingOutline::updateMarker()
{
    // Never setCurrentItem(), scrollToItem(), setExpanded() or setFocus().
    if (m_marker) {
        m_marker->setText(1, QString());
        m_marker->setToolTip(1, QString());
        m_marker->setBackground(0, QBrush());
        m_marker->setBackground(1, QBrush());
        m_marker->setBackground(2, QBrush());
        m_marker->setForeground(0, QBrush());
        m_marker->setForeground(1, QBrush());
        m_marker = nullptr;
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
    const PreviewTheme theme(palette());
    m_marker = visible;
    QFont markerFont;
    markerFont.setPixelSize(10);
    visible->setFont(1, markerFont);
    visible->setText(1, visible == actual ? QStringLiteral("●") : QStringLiteral("◌"));
    visible->setToolTip(1, visible == actual ? tr("当前阅读章节") : tr("后代包含当前阅读章节"));
    visible->setForeground(0, theme.accent);
    visible->setForeground(1, theme.accent);
    visible->setBackground(0, theme.active);
    visible->setBackground(1, theme.active);
    visible->setBackground(2, theme.accent);
}

void HeadingOutline::applyFilter()
{
    const QString query = m_filterEdit->text().trimmed();
    if (!m_filterApplied && query.isEmpty())
        return;
    if (!m_filterApplied)
        saveExpansion();
    m_filterApplied = !query.isEmpty();
    m_noResults = false;
    const QSignalBlocker blocking(m_tree);
    m_tree->setUpdatesEnabled(false);
    if (!m_filterApplied) {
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
        m_noResults = !m_items.isEmpty();
        for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
            if (filterItem(m_tree->topLevelItem(i)))
                m_noResults = false;
        }
    }
    m_tree->setUpdatesEnabled(true);
    updateStatus();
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
