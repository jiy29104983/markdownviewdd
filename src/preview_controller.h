#pragma once

#include "preview_status.h"
#include "host_adapter.h"
#include "heading_index.h"
#include "code_block_index.h"

#include <QByteArray>
#include <QList>
#include <QMetaObject>
#include <QObject>
#include <QPointer>
#include <QtGlobal>

struct HtmlSnapshot;
class QAction;
class QEvent;
class MarkdownPreviewDock;
class QMenu;
class QMessageBox;
class QTimer;
class QTextEdit;
class QWidget;

class PreviewController final : public QObject
{
    Q_OBJECT

public:
    explicit PreviewController(QWidget *notepad, HostAdapter *hostAdapter = nullptr);
    ~PreviewController() override;

    bool installMenu(QMenu *rootMenu);
    bool currentHtmlSnapshot(QByteArray *html, QString *sourceFilePath);
    PreviewStatus previewStatus() const;
    SavedMarkdownFont readingFont() const { return m_readingFont; }
    qreal previewZoom() const { return m_previewZoom; }

public slots:
    void setRefreshMode(RefreshMode mode);
    void restoreHostFontSize();

private slots:
    void pollEditor();
    void onEditorTextChanged();
    void onEditorDestroyed(QObject *editor);
    void renderScheduled();
    void renderNow();
    void togglePreview(bool visible);
    void setSyncScrolling(bool enabled);
    void scrollEditorToRatio(double ratio);
    void exportCurrentHtml();
    void showAbout();
    void navigateOutlineHeading(const HeadingRecord &heading);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    enum class RenderRequest { Initial, Automatic, Manual, Export, Snapshot };

    struct PreviewCacheEntry {
        QPointer<QWidget> editor;
        QString filePath;
        QMetaObject::Connection textConnection;
        QMetaObject::Connection destroyedConnection;
        qint64 lastFullRenderDurationMs = 0;
        double scrollRatio = 0.0;
        bool hasScrollRatio = false;
        bool hasRendered = false;
        QPointer<QWidget> previewWindow;
        QPointer<QTextEdit> previewTextEdit;
        QString snapshotFilePath;
        QString error;
        quint64 contentVersion = 0;
        quint64 renderedVersion = 0;
        QVector<HeadingRecord> headings;
        QVector<CodeBlockRecord> codeBlocks;
        QString mappingError;
        qint64 sourceCharacters = -1;
        bool loadedOversized = false;

        void discardSnapshot();
    };

    void beginPreviewOpen();
    void applyReadingFont();
    void addSidebarAction(QMenu *menu);
    void attachEditor(QWidget *editor);
    void observeEditor(QWidget *editor);
    void synchronizeActiveEditor();
    void handleFilePathChanged();
    void markPreviewPending();
    void scheduleRender(bool allowInitialRender);
    void scheduleAutomaticRender();
    bool measureDocumentSize();
    void updateLargeDocumentPolicy();
    bool isPreviewCurrent() const;
    bool renderCurrentDocument(RenderRequest request, bool confirmed = false);
    bool needsLoadConfirmation();
    void confirmLargeDocument(RenderRequest request);
    HtmlSnapshot captureCurrentHtml(RenderRequest request);
    void saveExport(const HtmlSnapshot &snapshot);
    void updateExportActionState();
    void publishStatus();
    void showCachedPreviewOrMessage();
    bool automaticRenderPending() const;
    bool activateNativePreview(bool forceHostUpdate, HostAdapter::PreviewResult &preview);
    void rememberCurrentPreviewScroll();
    void touchPreviewCache(QWidget *editor);
    void enforcePreviewCacheLimit();
    PreviewCacheEntry *previewCacheEntry(QWidget *editor);
    void prunePreviewCache();
    void updateSynchronizedScroll();
    void ensureHostEventConnection();
    void updatePollTimerState();
    bool isMarkdownDocument(const QString &filePath) const;

    QPointer<QWidget> m_notepad;
    HostAdapter *m_hostAdapter = nullptr;
    bool m_ownsHostAdapter = false;
    QPointer<QWidget> m_editor;
    QPointer<QWidget> m_previewEditor;
    QPointer<MarkdownPreviewDock> m_dock;
    QPointer<QMenu> m_rootMenu;
    QPointer<QAction> m_toggleAction;
    QPointer<QAction> m_refreshAction;
    QPointer<QMenu> m_refreshModeMenu;
    QPointer<QAction> m_syncAction;
    QPointer<QAction> m_exportAction;
    QPointer<QAction> m_automaticAction;
    QPointer<QAction> m_manualAction;
    QTimer *m_pollTimer = nullptr;
    QTimer *m_hostEventTimer = nullptr;
    QTimer *m_renderTimer = nullptr;
    QTimer *m_sourceNavigationTimer = nullptr;
    HeadingRecord m_sourceNavigationTarget;
    SavedMarkdownFont m_readingFont;
    qreal m_previewZoom = 1.0;
    bool m_previewOpen = false;
    bool m_syncScrolling = true;
    QPointer<QWidget> m_lastScrollEditor;
    int m_lastEditorScrollMinimum = 0;
    int m_lastEditorScrollMaximum = 0;
    int m_lastEditorScrollValue = 0;
    bool m_syncingEditorScroll = false;
    quint64 m_navigationGeneration = 0;
    QMetaObject::Connection m_activeEditorConnection;
    QMetaObject::Connection m_editorScrollValueConnection;
    QMetaObject::Connection m_editorScrollRangeConnection;
    qint64 m_lastRenderDurationMs = 0;
    RefreshMode m_refreshMode = RefreshMode::Automatic;
    qint64 m_fileBytes = 0;
    QString m_protectionReason;
    QString m_oversizedDescription;
    QPointer<QMessageBox> m_loadPrompt;
    bool m_renderInProgress = false;
    bool m_scheduledInitialRender = false;
    QPointer<QWidget> m_scheduledEditor;
    quint64 m_scheduledVersion = 0;
    quint64 m_nextContentVersion = 0;
    QString m_editorFilePath;
    QString m_lastHostError;
    quint64 m_contentVersion = 0;
    quint64 m_renderedVersion = 0;
    PreviewState m_previewState = PreviewState::NoDocument;
    QList<PreviewCacheEntry> m_previewCache;
};
