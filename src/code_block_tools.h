#pragma once

#include "code_block_index.h"
#include "preview_status.h"
#include <QWidget>
#include <QHash>
#include <QMetaObject>
#include <QTextFormat>
#include <functional>

class QMenu;
class QTextDocument;
class QTextEdit;
class QTimer;

// Owns the commands and the visible headers attached to the preview viewport.
class CodeBlockTools final : public QWidget
{
    Q_OBJECT
public:
    using ClipboardWriter = std::function<bool(const QString &)>;
    explicit CodeBlockTools(QWidget *parent = nullptr);
    ~CodeBlockTools() override;
    void setSnapshot(QTextEdit *edit, const QVector<CodeBlockRecord> &records,
                     QWidget *editor, quint64 version);
    void clearSnapshot();
    void setStatus(const PreviewStatus &status);
    void setFormatting(bool formatting);
    void revealPosition(int position);
    // Space above the first native line, including its top padding.
    static constexpr int HeaderHeight = 40;
    static constexpr int BlockMargin = 8;
    static constexpr int BlockStartProperty = QTextFormat::UserProperty + 50;
    static constexpr int TerminalPaddingProperty = QTextFormat::UserProperty + 52;
    static constexpr int ImageOriginalWidthProperty = QTextFormat::UserProperty + 53;
    static constexpr int ImageOriginalHeightProperty = QTextFormat::UserProperty + 54;
    static constexpr int LineGutterProperty = QTextFormat::UserProperty + 55;
    static QString htmlForExport(const QTextDocument *document);
    void setClipboardWriter(ClipboardWriter writer);
    void setSnapshotValidator(std::function<bool(QWidget *, quint64)> validator) { m_validator = std::move(validator); }
    bool copyBlock(int ordinal);
    const QVector<CodeBlockRecord> &records() const { return m_records; }

signals:
    void foldChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void markBlockBoundaries();
    QVector<int>::const_iterator firstRenderedAtOrAfter(int position) const;
    int blockAt(int position) const;
    class Cards;
    class Header;
    Header *createHeader(int ordinal);
    void schedulePositions();
    void updatePositions();
    void updateHeaders();
    bool acceptsAction(quint64 generation);
    bool isFolded(int ordinal) const;
    void setFolded(int ordinal, bool folded);
    void addBlockActions(QMenu *menu, int ordinal);
    void addCopyAction(QMenu *menu, int ordinal);
    void addEmptyBlocks(QMenu *menu, int from, int to);
    QString snapshotHint() const;
    QPointer<Cards> m_cards;
    QHash<int, QPointer<Header>> m_headers;
    QTimer *m_layoutTimer;
    int m_feedbackOrdinal = -1;
    bool m_copySucceeded = false;
    QString m_feedbackText;
    QTimer *m_feedbackTimer;
    QPointer<QMenu> m_menu;
    QPointer<QTextEdit> m_edit;
    QPointer<QTextDocument> m_document;
    QPointer<QWidget> m_editor;
    QVector<CodeBlockRecord> m_records;
    QVector<int> m_rendered;
    QVector<int> m_empty;
    QVector<QMetaObject::Connection> m_connections;
    quint64 m_version = 0;
    quint64 m_generation = 0;
    bool m_formatting = false;
    bool m_showSnapshotNotice = false;
    ClipboardWriter m_writer;
    std::function<bool(QWidget *, quint64)> m_validator;
};
