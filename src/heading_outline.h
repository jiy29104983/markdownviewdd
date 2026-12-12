#pragma once

#include "heading_index.h"
#include <QHash>
#include <QWidget>

class QLabel;
class QLineEdit;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;

class HeadingOutline final : public QWidget
{
    Q_OBJECT
public:
    explicit HeadingOutline(QWidget *parent = nullptr);
    void setTheme(const QPalette &colors);
    void setSnapshot(const QVector<HeadingRecord> &headings, QWidget *editor, quint64 version);
    void clearSnapshot();
    void setFreshness(bool stale);
    void setCurrentBlock(int blockPosition);
    const QVector<HeadingRecord> &headings() const { return m_headings; }
    int currentHeading() const { return m_currentHeading; }

signals:
    void headingActivated(const HeadingRecord &heading);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void saveExpansion();
    void updateMarker();
    void updateStatus();
    void applyFilter();
    void toggleExpandCollapse();
    void updateExpandButtonIcon();

    QTreeWidget *m_tree = nullptr;
    QLabel *m_state = nullptr;
    QLineEdit *m_filterEdit = nullptr;
    QToolButton *m_expandButton = nullptr;
    QToolButton *m_filterButton = nullptr;
    QVector<HeadingRecord> m_headings;
    QVector<QTreeWidgetItem *> m_items;
    QVector<QString> m_expansionKeys;
    QPointer<QWidget> m_editor;
    QTreeWidgetItem *m_marker = nullptr;
    int m_currentHeading = -1;
    bool m_stale = false;
    bool m_filterApplied = false;
    bool m_noResults = false;
    bool m_suppressNextActivate = false;
    QHash<QWidget *, QHash<QString, bool>> m_expansion;
};
