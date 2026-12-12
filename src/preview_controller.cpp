#include "preview_controller.h"

#include "diagnostics.h"
#include "markdown_preview_dock.h"
#include "ndd_plugin_api.h"
#include "reading_settings.h"

#include <QAbstractScrollArea>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QElapsedTimer>
#include <QEvent>
#include <QFileInfo>
#include <QKeySequence>
#include <QKeyEvent>
#include <QLabel>
#include <QLocale>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QScopedValueRollback>
#include <QTextEdit>
#include <QTextDocument>
#include <QStringList>
#include <QTimer>
#include <QVBoxLayout>
#include <QtMath>

namespace {
constexpr int kEditorFallbackPollIntervalMs = 1500;
constexpr int kMinimumRenderDebounceMs = 350;
constexpr int kMaximumRenderDebounceMs = 2000;
constexpr int kRenderDurationMultiplier = 3;
constexpr qint64 kSlowRenderThresholdMs = 750;
constexpr qint64 kLargeDocumentThresholdBytes = 1024 * 1024;
constexpr int kLargeDocumentThresholdChars = 1000000;
constexpr qint64 kConfirmFileBytes = 10 * 1024 * 1024;
constexpr int kConfirmSourceCharacters = 10000000;
constexpr int kNativePreviewCacheCapacity = 3;
}

void PreviewController::PreviewCacheEntry::discardSnapshot()
{
    renderedVersion = 0;
    loadedOversized = false;
    snapshotFilePath.clear();
    headings = QVector<HeadingRecord>();
    codeBlocks = QVector<CodeBlockRecord>();
    mappingError.clear();
}

PreviewController::PreviewController(QWidget *notepad, HostAdapter *hostAdapter)
    : QObject(notepad),
      m_notepad(notepad),
      m_hostAdapter(hostAdapter ? hostAdapter : createNotepadHostAdapter(notepad)),
      m_ownsHostAdapter(!hostAdapter)
{
    Diagnostics::write(this, QStringLiteral("PreviewController constructor entered"));
    m_refreshMode = ReadingSettings::refreshMode();
    m_syncScrolling = ReadingSettings::syncScrolling.load();
    m_dock = new MarkdownPreviewDock(notepad);
    if (auto *mainWindow = qobject_cast<QMainWindow *>(notepad)) {
        mainWindow->addDockWidget(ReadingSettings::dockArea(), m_dock);
        connect(m_dock, &QDockWidget::dockLocationChanged, this,
                [](Qt::DockWidgetArea area) { ReadingSettings::setDockArea(area); });
    } else {
        m_dock->setFloating(true);
        m_dock->resize(520, 720);
    }
    m_dock->setRefreshMode(m_refreshMode);
    m_dock->setSyncScrolling(m_syncScrolling);
    const QPointer<PreviewController> copyGuard(this);
    m_dock->setCodeCopyValidator([copyGuard](QWidget *editor, quint64 version) {
        if (!copyGuard || copyGuard->m_renderInProgress)
            return false;
        const QPointer<QWidget> active = copyGuard->m_hostAdapter->currentEditor();
        return copyGuard && active == editor && editor == copyGuard->m_editor &&
            editor == copyGuard->m_previewEditor && version == copyGuard->m_renderedVersion;
    });
    m_dock->hide();
    m_readingFont = defaultMarkdownFont();
    applyReadingFont();

    m_renderTimer = new QTimer(this);
    m_renderTimer->setSingleShot(true);
    m_renderTimer->setInterval(kMinimumRenderDebounceMs);

    m_sourceNavigationTimer = new QTimer(this);
    m_sourceNavigationTimer->setSingleShot(true);
    m_sourceNavigationTimer->setInterval(32);
    connect(m_sourceNavigationTimer, &QTimer::timeout, this, [this]() {
        if (m_dock && m_dock->hasNavigationTarget() && isPreviewCurrent() &&
            m_sourceNavigationTarget.editor == m_editor &&
            m_sourceNavigationTarget.version == m_contentVersion) {
            const HeadingRecord target = m_sourceNavigationTarget;
            navigateOutlineHeading(target);
        }
    });

    m_pollTimer = new QTimer(this);
    m_pollTimer->setInterval(kEditorFallbackPollIntervalMs);

    m_hostEventTimer = new QTimer(this);
    m_hostEventTimer->setSingleShot(true);
    m_hostEventTimer->setInterval(0);

    connect(m_renderTimer, &QTimer::timeout,
            this, &PreviewController::renderScheduled);
    connect(m_pollTimer, &QTimer::timeout, this, &PreviewController::pollEditor);
    connect(m_hostEventTimer, &QTimer::timeout,
            this, &PreviewController::pollEditor);
    connect(m_dock, &MarkdownPreviewDock::headingActivated,
            this, &PreviewController::navigateOutlineHeading);
    connect(m_dock, &MarkdownPreviewDock::navigationTargetReleased, this, [this]() {
        m_sourceNavigationTimer->stop();
        m_sourceNavigationTarget = HeadingRecord();
    });
    connect(m_dock, &MarkdownPreviewDock::nativeZoomChanged, this, [this](qreal zoom) {
        m_previewZoom = zoom;
    });
    connect(m_dock, &MarkdownPreviewDock::zoomResetRequested,
            this, &PreviewController::restoreHostFontSize);
    connect(m_dock, &MarkdownPreviewDock::exportRequested,
            this, &PreviewController::exportCurrentHtml);
    connect(m_dock, &MarkdownPreviewDock::refreshRequested,
            this, &PreviewController::renderNow);
    connect(m_dock, &MarkdownPreviewDock::displayedPreviewDestroyed, this, [this]() {
        m_previewEditor = nullptr;
        m_renderedVersion = 0;
        if (PreviewCacheEntry *entry = previewCacheEntry(m_editor.data())) {
            entry->discardSnapshot();
        }
        m_hostAdapter->setPreviewCurrent(m_editor.data(), false);
        showCachedPreviewOrMessage();
        publishStatus();
    });
    connect(m_dock, &MarkdownPreviewDock::refreshModeChanged,
            this, &PreviewController::setRefreshMode);
    connect(m_dock, &MarkdownPreviewDock::syncScrollingChanged,
            this, &PreviewController::setSyncScrolling);
    connect(m_dock, &MarkdownPreviewDock::previewScrollRatioChanged,
            this, &PreviewController::scrollEditorToRatio);
    connect(m_dock, &MarkdownPreviewDock::previewScrollRangeChanged,
            this, [this]() {
        // Qt estimates the scrollbar range while a large rich-text document
        // is being laid out.  Reapply the ratio when that estimate changes so
        // the preview cannot remain at an obsolete blank offset.
        m_lastScrollEditor = nullptr;
        updateSynchronizedScroll();
    });
    connect(m_dock, &QDockWidget::visibilityChanged, this, [this](bool visible) {
        Diagnostics::write(this, QStringLiteral("dock visibilityChanged=%1")
                               .arg(visible));
        if (m_toggleAction && (visible || m_dock->isHidden())) {
            // visibilityChanged(false) is also emitted when the main window is
            // minimized.  In that case the dock is not explicitly hidden, so
            // keep the user's requested state and let Qt restore it together
            // with the main window.  Blocking the action also prevents a
            // visibility notification from calling setVisible() recursively.
            const QSignalBlocker blocker(m_toggleAction);
            m_toggleAction->setChecked(visible);
        }
        if (!visible && m_dock->isHidden()) {
            m_previewOpen = false;
        }
        if (visible) {
            beginPreviewOpen();
            // Defer rich-text layout until the dock has finished showing.
            // Using the same debounce timer as editor updates also coalesces
            // a context-menu request with this visibility notification.
            pollEditor();
            scheduleRender(true);
        } else {
            m_renderTimer->stop();
        }
        updatePollTimerState();
    });

    ensureHostEventConnection();
    pollEditor();
    updatePollTimerState();
    publishStatus();
    qApp->installEventFilter(this);
    Diagnostics::write(this, QStringLiteral("PreviewController constructor completed"));
}

PreviewController::~PreviewController()
{
    qApp->removeEventFilter(this);
    if (m_loadPrompt)
        m_loadPrompt->reject();
    for (const PreviewCacheEntry &entry : m_previewCache) {
        disconnect(entry.textConnection);
        disconnect(entry.destroyedConnection);
    }
    if (m_ownsHostAdapter) {
        delete m_hostAdapter;
    }
}

bool PreviewController::installMenu(QMenu *rootMenu)
{
    if (!rootMenu || !m_dock) {
        return false;
    }
    if (m_rootMenu) {
        return m_rootMenu == rootMenu;
    }

    m_toggleAction = rootMenu->addAction(tr("显示预览(&V)"));
    m_toggleAction->setCheckable(true);
    m_toggleAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_M));
    m_toggleAction->setShortcutContext(Qt::WindowShortcut);
    connect(m_toggleAction, &QAction::toggled,
            this, &PreviewController::togglePreview);

    rootMenu->addSeparator();
    auto *refreshAction = rootMenu->addAction(tr("立即刷新(&U)"));
    m_refreshAction = refreshAction;
    connect(refreshAction, &QAction::triggered,
            this, &PreviewController::renderNow);

    m_refreshModeMenu = rootMenu->addMenu(tr("刷新模式：自动(&M)"));
    auto *modeGroup = new QActionGroup(this);
    modeGroup->setExclusive(true);
    m_automaticAction = m_refreshModeMenu->addAction(tr("自动刷新(&A)"));
    m_manualAction = m_refreshModeMenu->addAction(tr("手动刷新(&M)"));
    for (QAction *action : {m_automaticAction.data(), m_manualAction.data()}) {
        action->setCheckable(true);
        modeGroup->addAction(action);
    }
    connect(m_automaticAction, &QAction::triggered, this, [this]() {
        setRefreshMode(RefreshMode::Automatic);
    });
    connect(m_manualAction, &QAction::triggered, this, [this]() {
        setRefreshMode(RefreshMode::Manual);
    });
    publishStatus();

    rootMenu->addSeparator();
    rootMenu->addAction(m_dock->outlineVisibleAction());
    rootMenu->addAction(m_dock->outlinePositionMenu()->menuAction());
    connect(m_dock->outlineVisibleAction(), &QAction::triggered, this, [this](bool visible) {
        if (visible && m_dock) {
            togglePreview(true);
            m_dock->showCompactOutline();
        }
    });
    auto *searchAction = rootMenu->addAction(tr("在预览中查找(&F)…"));
    searchAction->setObjectName(QStringLiteral("NddMarkdownFindInPreview"));
    connect(searchAction, &QAction::triggered, this, [this]() {
        if (m_dock) {
            togglePreview(true);
            m_dock->openSearch();
        }
    });

    rootMenu->addSeparator();
    m_syncAction = rootMenu->addAction(tr("同步滚动(&S)"));
    m_syncAction->setCheckable(true);
    m_syncAction->setChecked(m_syncScrolling);
    connect(m_syncAction, &QAction::toggled,
            this, &PreviewController::setSyncScrolling);

    auto *restoreFontAction = rootMenu->addAction(tr("重置预览缩放(&R)"));
    restoreFontAction->setObjectName(QStringLiteral("NddMarkdownRestoreHostFontSize"));
    connect(restoreFontAction, &QAction::triggered,
            this, &PreviewController::restoreHostFontSize);

    rootMenu->addSeparator();
    m_exportAction = rootMenu->addAction(tr("导出 HTML(&E)…"));
    connect(m_exportAction, &QAction::triggered,
            this, &PreviewController::exportCurrentHtml);
    updateExportActionState();

    rootMenu->addSeparator();
    auto *aboutAction = rootMenu->addAction(tr("关于 Markdown 预览(&A)"));
    connect(aboutAction, &QAction::triggered,
            this, &PreviewController::showAbout);
    m_rootMenu = rootMenu;
    return true;
}

bool PreviewController::eventFilter(QObject *watched, QEvent *event)
{
    QWidget *input = qobject_cast<QWidget *>(watched);
    if (input && m_editor && m_dock && m_syncScrolling &&
        (input == m_editor || m_editor->isAncestorOf(input)) &&
        m_dock->hasNavigationTarget()) {
        const bool scrollKey = event->type() == QEvent::KeyPress &&
            (static_cast<QKeyEvent *>(event)->key() == Qt::Key_Up ||
             static_cast<QKeyEvent *>(event)->key() == Qt::Key_Down ||
             static_cast<QKeyEvent *>(event)->key() == Qt::Key_PageUp ||
             static_cast<QKeyEvent *>(event)->key() == Qt::Key_PageDown ||
             static_cast<QKeyEvent *>(event)->key() == Qt::Key_Home ||
             static_cast<QKeyEvent *>(event)->key() == Qt::Key_End);
        if (isPreviewCurrent() && (event->type() == QEvent::Wheel || scrollKey ||
            (event->type() == QEvent::MouseButtonPress && qobject_cast<QScrollBar *>(input)))) {
            ++m_navigationGeneration;
            m_dock->releaseNavigationTarget();
            m_lastScrollEditor = nullptr;
            QTimer::singleShot(0, this, &PreviewController::updateSynchronizedScroll);
        }
    }
    if (m_hostAdapter->isFilePathChangeEvent(event)) {
        if (watched == m_editor) {
            handleFilePathChanged();
        } else if (PreviewCacheEntry *entry = previewCacheEntry(
                       qobject_cast<QWidget *>(watched))) {
            entry->filePath = m_hostAdapter->filePath(entry->editor.data());
            entry->contentVersion = ++m_nextContentVersion;
            entry->error.clear();
            m_hostAdapter->setPreviewCurrent(entry->editor.data(), false);
        }
    }

    if (event->type() == QEvent::Show) {
        if (auto *menu = qobject_cast<QMenu *>(watched))
            addSidebarAction(menu);
    }
    return QObject::eventFilter(watched, event);
}

void PreviewController::addSidebarAction(QMenu *menu)
{
    const QPointer<QWidget> editor = m_hostAdapter->currentEditor();
    const int index = m_hostAdapter->sidebarActionIndex(menu, editor);
    const QString name = QStringLiteral("NddMarkdownPreviewInSidebar");
    if (index < 0 || menu->findChild<QAction *>(name, Qt::FindDirectChildrenOnly))
        return;

    auto *action = new QAction(tr("在侧边栏预览 Markdown"), menu);
    action->setObjectName(name);
    const QString path = m_hostAdapter->filePath(editor);
    connect(action, &QAction::triggered, this, [this, editor, path]() {
        // The host may switch tabs or reuse this editor for another document.
        if (!editor || m_hostAdapter->currentEditor() != editor ||
            m_hostAdapter->filePath(editor) != path)
            return;
        synchronizeActiveEditor();
        togglePreview(true);
        scheduleRender(true);
    });
    menu->insertAction(menu->actions().value(index), action);
}

void PreviewController::pollEditor()
{
    ensureHostEventConnection();
    updateSynchronizedScroll();
}

void PreviewController::ensureHostEventConnection()
{
    if (m_activeEditorConnection) {
        return;
    }
    m_activeEditorConnection = m_hostAdapter->connectActiveEditorChanged(
        this, [this]() {
            // The host can emit currentChanged before it finishes updating
            // the new page's dynamic properties. Coalesce the event and read
            // the complete state after the current event has returned.
            m_hostEventTimer->start();
        });
}

void PreviewController::onEditorTextChanged()
{
    QWidget *changedEditor = qobject_cast<QWidget *>(sender());
    if (!changedEditor) {
        return;
    }
    if (changedEditor != m_editor) {
        m_hostAdapter->setPreviewCurrent(changedEditor, false);
        if (PreviewCacheEntry *entry = previewCacheEntry(changedEditor)) {
            entry->contentVersion = ++m_nextContentVersion;
            entry->error.clear();
        }
        return;
    }
    markPreviewPending();
    scheduleAutomaticRender();
}

bool PreviewController::automaticRenderPending() const
{
    // A paused buffer can shrink. Recheck its size only after typing stops.
    return m_refreshMode == RefreshMode::Automatic && !m_renderInProgress &&
        m_editor && m_previewState != PreviewState::Unsupported &&
        m_dock && m_dock->isVisible() && !isPreviewCurrent() &&
        m_lastRenderDurationMs < kSlowRenderThresholdMs;
}

void PreviewController::scheduleRender(bool allowInitialRender)
{
    if (!automaticRenderPending()) {
        m_renderTimer->stop();
        return;
    }
    const qint64 adaptiveDelay = qBound<qint64>(
        kMinimumRenderDebounceMs,
        m_lastRenderDurationMs * kRenderDurationMultiplier,
        kMaximumRenderDebounceMs);
    m_scheduledEditor = m_editor;
    m_scheduledVersion = m_contentVersion;
    m_scheduledInitialRender = allowInitialRender;
    m_renderTimer->start(static_cast<int>(adaptiveDelay));
}

void PreviewController::scheduleAutomaticRender()
{
    scheduleRender(false);
    publishStatus();
}

void PreviewController::renderScheduled()
{
    const QPointer<QWidget> scheduledEditor = m_scheduledEditor;
    const quint64 scheduledVersion = m_scheduledVersion;
    const bool allowInitialRender = m_scheduledInitialRender;
    synchronizeActiveEditor();
    if (!scheduledEditor || scheduledEditor != m_editor ||
        scheduledVersion != m_contentVersion || !automaticRenderPending()) {
        return;
    }
    renderCurrentDocument(allowInitialRender ? RenderRequest::Initial : RenderRequest::Automatic);
}

void PreviewController::setRefreshMode(RefreshMode mode)
{
    if (m_refreshMode == mode) {
        return;
    }
    m_refreshMode = mode;
    ReadingSettings::setRefreshMode(mode);
    m_renderTimer->stop();
    m_scheduledEditor = nullptr;
    synchronizeActiveEditor();
    if (mode == RefreshMode::Automatic) {
        scheduleAutomaticRender();
    } else {
        publishStatus();
    }
}

PreviewStatus PreviewController::previewStatus() const
{
    PreviewStatus status;
    status.mode = m_refreshMode;
    status.state = m_previewState;
    status.activeEditor = m_editor;
    status.displayedEditor = m_previewEditor;
    status.filePath = m_editorFilePath;
    status.contentVersion = m_contentVersion;
    status.displayedVersion = m_renderedVersion;
    status.performanceProtected = !m_protectionReason.isEmpty();
    status.protectionReason = m_protectionReason;
    status.error = m_lastHostError;
    if (status.state == PreviewState::Pending &&
        m_refreshMode == RefreshMode::Automatic && status.performanceProtected) {
        status.state = PreviewState::Paused;
    }
    return status;
}

void PreviewController::publishStatus()
{
    const PreviewStatus status = previewStatus();
    if (m_refreshModeMenu) {
        m_refreshModeMenu->setTitle(status.mode == RefreshMode::Automatic
                                    ? tr("刷新模式：自动(&M)") : tr("刷新模式：手动(&M)"));
    }
    if (m_automaticAction && m_manualAction) {
        const QSignalBlocker automaticBlocker(m_automaticAction);
        const QSignalBlocker manualBlocker(m_manualAction);
        m_automaticAction->setChecked(status.mode == RefreshMode::Automatic);
        m_manualAction->setChecked(status.mode == RefreshMode::Manual);
    }
    if (m_dock) {
        m_dock->setOutlineStatus(status);
        m_dock->setSearchStatus(status);
        m_dock->setRefreshMode(status.mode);
        m_dock->setDocumentInfo(status.filePath, !status.activeEditor.isNull());
        QString text;
        QString details;
        switch (status.state) {
        case PreviewState::NoDocument:
            text = tr("没有活动文档");
            break;
        case PreviewState::Unsupported:
            text = tr("不支持当前文件类型");
            break;
        case PreviewState::Ready:
            text = tr("已更新");
            if (status.performanceProtected) {
                text += tr(" · 后续自动刷新受性能保护限制");
            }
            details = status.protectionReason;
            break;
        case PreviewState::Paused:
            text = tr("自动刷新已暂停 · 待手工刷新");
            details = status.protectionReason;
            break;
        case PreviewState::Pending:
            text = status.displayedEditor ? tr("待刷新 · 正在显示旧快照")
                                          : tr("待刷新 · 点击刷新生成预览");
            break;
        case PreviewState::Failed:
            text = status.displayedEditor ? tr("刷新失败 · 正在显示旧快照")
                                          : tr("刷新失败 · 点击重试");
            text += tr("：%1").arg(status.error);
            details = status.error;
            break;
        }
        const bool needsRefresh = status.state == PreviewState::Pending ||
            status.state == PreviewState::Paused;
        if (needsRefresh && needsLoadConfirmation()) {
            text = status.displayedEditor ? tr("超大文档 · 正在显示旧快照")
                                          : tr("超大文档 · 待确认加载");
            details = tr("%1。点击“立即刷新”可确认加载。").arg(m_oversizedDescription);
        }
        m_dock->setRefreshStatus(text, details, status.state == PreviewState::Failed, needsRefresh);
    }
    updateExportActionState();
}

void PreviewController::renderNow()
{
    renderCurrentDocument(RenderRequest::Manual);
}

bool PreviewController::needsLoadConfirmation()
{
    if (m_oversizedDescription.isEmpty())
        return false;
    const auto *entry = previewCacheEntry(m_editor);
    return !entry || !entry->loadedOversized;
}

void PreviewController::confirmLargeDocument(RenderRequest request)
{
    if (m_loadPrompt) {
        m_loadPrompt->raise();
        return;
    }

    const bool exporting = request == RenderRequest::Export;
    const auto editor = m_editor;
    const quint64 version = m_contentVersion;
    auto *box = new QDialog(m_notepad);
    m_loadPrompt = box;
    box->setObjectName(QStringLiteral("NddMarkdownLoadPrompt"));
    box->setWindowTitle(tr("加载超大文档 · %1").arg(QFileInfo(m_editorFilePath).fileName()));
    box->setAttribute(Qt::WA_DeleteOnClose);
    auto *layout = new QVBoxLayout(box);
    auto *message = new QLabel(tr("%1。完整排版可能让编辑器暂时无法响应。\n\n"
                                  "加载后自动刷新仍会暂停。需要更新时，请点击“立即刷新”。")
                                   .arg(m_oversizedDescription), box);
    message->setWordWrap(true);
    message->setMinimumWidth(message->fontMetrics().height() * 19);
    layout->addWidget(message);
    auto *buttons = new QDialogButtonBox(box);
    auto *load = buttons->addButton(exporting ? tr("加载并导出…") : tr("加载预览"),
                                    QDialogButtonBox::AcceptRole);
    load->setObjectName(QStringLiteral("NddMarkdownConfirmLoad"));
    auto *cancel = buttons->addButton(QDialogButtonBox::Cancel);
    cancel->setText(tr("取消"));
    cancel->setDefault(true);
    cancel->setFocus();
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, box, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, box, &QDialog::reject);
    connect(box, &QDialog::finished, this, [this]() { m_loadPrompt = nullptr; });
    // Close the prompt before starting the save dialog's nested event loop.
    connect(box, &QDialog::accepted, this, [this, editor, version, request]() {
        // A delayed answer belongs only to the document the prompt described.
        synchronizeActiveEditor();
        if (!editor || editor != m_editor || version != m_contentVersion)
            return;
        const bool rendered = renderCurrentDocument(request, true);
        if (request == RenderRequest::Export && editor == m_editor && version == m_contentVersion)
            saveExport(rendered && isPreviewCurrent() ? m_dock->captureHtml(editor, version) : HtmlSnapshot{});
    }, Qt::QueuedConnection);
    box->open();
}

bool PreviewController::renderCurrentDocument(RenderRequest request, bool confirmed)
{
    // Synchronous host callbacks can process events. Never start a nested render.
    if (m_renderInProgress) {
        return false;
    }
    const bool automatic = request == RenderRequest::Initial || request == RenderRequest::Automatic;
    if (!automatic) {
        synchronizeActiveEditor();
    }
    m_renderTimer->stop();
    m_scheduledEditor = nullptr;
    QScopedValueRollback<bool> rendering(m_renderInProgress, true);
    if (!m_dock) {
        return false;
    }

    if (!m_editor || !isMarkdownDocument(m_editorFilePath)) {
        showCachedPreviewOrMessage();
        publishStatus();
        return false;
    }
    const QString filePath = m_editorFilePath;

    QPointer<QWidget> renderEditor = m_editor;
    const quint64 renderVersion = m_contentVersion;
    const QString previousSizeNotice = m_oversizedDescription;
    const bool measuredSource = measureDocumentSize();
    synchronizeActiveEditor();
    if (!renderEditor || renderEditor != m_editor || renderVersion != m_contentVersion) {
        QTimer::singleShot(0, this, &PreviewController::scheduleAutomaticRender);
        return false;
    }
    if (!m_previewEditor && m_lastHostError.isEmpty() && previousSizeNotice != m_oversizedDescription)
        showCachedPreviewOrMessage();
    if (!confirmed && needsLoadConfirmation()) {
        publishStatus();
        // Unattended refresh and snapshot requests must never open a dialog.
        if (request == RenderRequest::Manual || request == RenderRequest::Export)
            confirmLargeDocument(request);
        return false;
    }
    if (automatic) {
        const PreviewCacheEntry *entry = previewCacheEntry(renderEditor);
        const bool firstOpen = request == RenderRequest::Initial && entry && !entry->hasRendered;
        if (m_refreshMode != RefreshMode::Automatic || !m_dock->isVisible() ||
            (!m_protectionReason.isEmpty() && !firstOpen)) {
            publishStatus();
            return false;
        }
    }
    double preservedScrollRatio = 0.0;
    const bool preserveScroll = !m_syncScrolling &&
        m_dock->nativeScrollRatioFor(renderEditor.data(),
                                     &preservedScrollRatio);
    QElapsedTimer elapsed;
    elapsed.start();
    HostAdapter::PreviewResult preview;
    if (!activateNativePreview(request == RenderRequest::Manual, preview)) {
        synchronizeActiveEditor();
        if (m_editor != renderEditor || m_contentVersion != renderVersion) {
            // A new document/version is scheduled only after this call unwinds.
            QTimer::singleShot(0, this, &PreviewController::scheduleAutomaticRender);
            return false;
        }
        if (m_lastHostError.isEmpty()) {
            m_lastHostError = tr("宿主未提供可用的原生 Markdown 预览能力。");
        }
        if (PreviewCacheEntry *entry = previewCacheEntry(renderEditor.data())) {
            entry->error = m_lastHostError;
        }
        showCachedPreviewOrMessage();
        m_previewState = PreviewState::Failed;
        m_hostAdapter->setPreviewCurrent(renderEditor.data(), false);
        m_dock->markPreviewStale();
        publishStatus();
        return false;
    }

    synchronizeActiveEditor();
    if (m_editor != renderEditor || m_contentVersion != renderVersion) {
        Diagnostics::write(this, QStringLiteral("renderNow discarded: editor state changed"));
        if (PreviewCacheEntry *entry = previewCacheEntry(renderEditor.data())) {
            // The native QTextDocument was mutated but has no accepted version.
            entry->discardSnapshot();
            m_hostAdapter->setPreviewCurrent(renderEditor.data(), false);
        }
        showCachedPreviewOrMessage();
        publishStatus();
        QTimer::singleShot(0, this, &PreviewController::scheduleAutomaticRender);
        return false;
    }

    const PreviewCacheEntry *indexed = previewCacheEntry(renderEditor.data());
    if (indexed && (preview.rendered || indexed->renderedVersion != renderVersion)) {
        const QPointer<QTextEdit> textEdit = indexed->previewTextEdit;
        // The Qt renderer and indexes share one source read for this version.
        SourceReadResult &source = preview.source;
        if (!source.available && source.error.isEmpty()) {
            source = m_hostAdapter->readSource(renderEditor);
            synchronizeActiveEditor();
        }
        // Fetch the entry again after any host callback.
        PreviewCacheEntry *entry = previewCacheEntry(renderEditor);
        if (!entry || !textEdit || renderEditor != m_editor || renderVersion != m_contentVersion) {
            if (entry && preview.rendered) {
                entry->discardSnapshot();
                m_hostAdapter->setPreviewCurrent(renderEditor, false);
            }
            showCachedPreviewOrMessage();
            publishStatus();
            QTimer::singleShot(0, this, &PreviewController::scheduleAutomaticRender);
            return false;
        }
        entry->headings = renderedHeadings(textEdit->document(), renderEditor, renderVersion);
        entry->mappingError = source.error;
        if (source.available && !mapHeadingSource(&entry->headings, source.text)) {
            entry->mappingError = tr("标题与源码的对应关系尚不能可靠确认。仅定位预览。");
        }
        entry->codeBlocks = indexCodeBlocks(textEdit->document(), renderEditor, renderVersion,
                                            source.available ? &source.text : nullptr);
        if (source.available && !measuredSource && m_fileBytes <= kConfirmFileBytes) {
            // A source-only adapter may not implement sourceCharacterCount().
            entry->sourceCharacters = source.text.size() >= kLargeDocumentThresholdChars
                ? unicodeScalarCount(source.text) : source.text.size();
        }
    }
    const qint64 operationDurationMs = elapsed.elapsed();
    Diagnostics::write(this, QStringLiteral("renderNow completed in %1 ms")
                           .arg(operationDurationMs));
    if (preview.rendered) {
        m_lastRenderDurationMs = operationDurationMs;
        if (PreviewCacheEntry *entry = previewCacheEntry(renderEditor.data())) {
            entry->lastFullRenderDurationMs = m_lastRenderDurationMs;
        }
    }
    updateLargeDocumentPolicy();

    m_previewEditor = renderEditor;
    m_renderedVersion = renderVersion;
    m_previewState = PreviewState::Ready;
    m_lastHostError.clear();
    if (PreviewCacheEntry *entry = previewCacheEntry(renderEditor.data())) {
        entry->renderedVersion = renderVersion;
        entry->snapshotFilePath = filePath;
        entry->hasRendered = true;
        entry->loadedOversized = !m_oversizedDescription.isEmpty();
        entry->error.clear();
        m_dock->setHeadingSnapshot(entry->headings, renderEditor, renderVersion);
        m_dock->setCodeSnapshot(entry->codeBlocks, renderEditor, renderVersion);
    }
    m_hostAdapter->setPreviewCurrent(renderEditor.data(), true);
    m_lastScrollEditor = nullptr;
    if (m_syncScrolling) {
        QTimer::singleShot(0, this, &PreviewController::updateSynchronizedScroll);
    } else if (preserveScroll) {
        m_dock->preserveNativeScrollRatio(
            renderEditor.data(), renderVersion, preservedScrollRatio);
    }
    m_renderInProgress = false;
    publishStatus();
    return true;
}

void PreviewController::togglePreview(bool visible)
{
    Diagnostics::write(this, QStringLiteral("togglePreview entered: %1").arg(visible));
    if (!m_dock) {
        return;
    }
    if (visible) {
        beginPreviewOpen();
    } else {
        m_previewOpen = false;
    }
    m_dock->setVisible(visible);
    Diagnostics::write(this, QStringLiteral("dock setVisible returned"));
    if (visible) {
        Diagnostics::write(this, QStringLiteral("calling dock raise"));
        m_dock->raise();
        Diagnostics::write(this, QStringLiteral("dock raise returned"));
    }
}

void PreviewController::beginPreviewOpen()
{
    if (m_previewOpen || !m_dock) {
        return;
    }
    // Set before invoking the adapter or changing layout: show/menu callbacks
    // during this operation belong to the same open, including a failed read.
    m_previewOpen = true;
    m_readingFont = m_hostAdapter->savedMarkdownFont();
    if (m_readingFont.family.isEmpty() || !qIsFinite(m_readingFont.pointSize) ||
        m_readingFont.pointSize <= 0.0) {
        m_readingFont = defaultMarkdownFont();
        m_readingFont.result = SavedMarkdownFont::Result::Failed;
        m_readingFont.reason = QStringLiteral("invalid-adapter-font");
    }
    if (!m_readingFont.reason.isEmpty()) {
        Diagnostics::write(this, QStringLiteral("preview font fallback: %1")
                                   .arg(m_readingFont.reason));
    }
    applyReadingFont();
}

void PreviewController::applyReadingFont()
{
    if (m_dock) {
        QFont font(m_readingFont.family);
        font.setPointSizeF(m_readingFont.pointSize);
        m_dock->setReadingFont(font, m_previewZoom);
    }
}

void PreviewController::restoreHostFontSize()
{
    m_previewZoom = 1.0;
    applyReadingFont();
}

void PreviewController::setSyncScrolling(bool enabled)
{
    if (m_syncScrolling != enabled) {
        m_syncScrolling = enabled;
        ReadingSettings::syncScrolling.save(enabled);
    }
    if (m_syncAction && m_syncAction->isChecked() != enabled) {
        m_syncAction->setChecked(enabled);
    }
    if (m_dock) {
        m_dock->setSyncScrolling(enabled);
    }
    m_lastScrollEditor = nullptr;
    if (enabled) {
        updateSynchronizedScroll();
    }
}

void PreviewController::scrollEditorToRatio(double ratio)
{
    // The host can switch tabs before its queued currentChanged is handled.
    // Synchronization may immediately adopt a *different* up-to-date preview.
    const QPointer<QWidget> origin = m_previewEditor;
    const quint64 version = m_renderedVersion;
    synchronizeActiveEditor();
    if (!origin || origin != m_previewEditor || version != m_renderedVersion ||
        !isPreviewCurrent() || !m_dock->isVisible() || !m_syncScrolling ||
        m_dock->hasNavigationTarget()) {
        return;
    }

    QAbstractScrollArea *editorArea =
        qobject_cast<QAbstractScrollArea *>(m_editor.data());
    const QPointer<QScrollBar> editorBar = editorArea ? editorArea->verticalScrollBar() : nullptr;
    if (!editorBar || editorBar->maximum() <= editorBar->minimum()) {
        return;
    }

    ratio = qBound(0.0, ratio, 1.0);
    const int value = editorBar->minimum() +
        qRound(ratio * static_cast<double>(
            editorBar->maximum() - editorBar->minimum()));
    // QScintilla consumes valueChanged to scroll its document. Only suppress
    // our own feedback callback, never the host's scrollbar signal receivers.
    const QPointer<PreviewController> self(this);
    const bool wasSyncing = m_syncingEditorScroll;
    m_syncingEditorScroll = true;
    editorBar->setValue(value);
    if (!self) {
        return;
    }
    m_syncingEditorScroll = wasSyncing;
    // A synchronous valueChanged handler may have closed or switched tabs.
    if (!editorBar || origin != m_editor || version != m_contentVersion) {
        return;
    }

    // Remember the complete programmatic state so the event callback and the
    // fallback poll cannot echo this write back to the preview.
    m_lastScrollEditor = m_editor;
    m_lastEditorScrollMinimum = editorBar->minimum();
    m_lastEditorScrollMaximum = editorBar->maximum();
    m_lastEditorScrollValue = editorBar->value();
}

bool PreviewController::currentHtmlSnapshot(QByteArray *html,
                                            QString *sourceFilePath)
{
    if (!html || !sourceFilePath) {
        return false;
    }

    const HtmlSnapshot snapshot = captureCurrentHtml(RenderRequest::Snapshot);
    *html = snapshot.encode(this).html;
    *sourceFilePath = snapshot.sourceFilePath;
    return !html->isEmpty();
}

HtmlSnapshot PreviewController::captureCurrentHtml(RenderRequest request)
{
    synchronizeActiveEditor();
    updateExportActionState();
    if (!m_editor || !isMarkdownDocument(m_editorFilePath)) {
        return {};
    }

    if (!isPreviewCurrent() && !renderCurrentDocument(request)) {
        return {};
    }

    synchronizeActiveEditor();
    if (!isPreviewCurrent()) {
        Diagnostics::write(this,
            QStringLiteral("export snapshot discarded: editor state changed"));
        return {};
    }

    return m_dock->captureHtml(m_editor, m_contentVersion);
}

void PreviewController::exportCurrentHtml()
{
    const HtmlSnapshot snapshot = captureCurrentHtml(RenderRequest::Export);
    if (!m_loadPrompt)
        saveExport(snapshot);
}

void PreviewController::saveExport(const HtmlSnapshot &snapshot)
{
    if (snapshot.html.isEmpty()) {
        QMessageBox::warning(
            m_notepad, tr("无法导出 HTML"),
            m_lastHostError.isEmpty()
                ? tr("当前活动 Markdown 文档没有可导出的最新有效预览。请确认文档类型后重试。")
                : m_lastHostError);
        return;
    }
    m_dock->saveHtmlSnapshot(m_notepad, snapshot);
}

void PreviewController::showAbout()
{
    QMessageBox::about(
        m_notepad,
        tr("关于 Markdown 预览"),
        tr("<p><b>markdownview--</b> v%1</p>"
           "<p>为 notepad-- 提供 Markdown 侧栏预览。</p>"
           "<p>自动与手动刷新 · 标题大纲 · 同步滚动<br>"
           "预览内搜索 · 代码块复制 · HTML 导出</p>"
           "<p><a href=\"https://github.com/jiy29104983/markdownviewdd\">项目主页</a>"
           " · <a href=\"https://github.com/jiy29104983/markdownviewdd/issues\">问题反馈</a><br>"
           "开源许可：GPL-3.0-or-later</p>")
            .arg(QStringLiteral(NDD_MARKDOWN_VIEW_VERSION)));
}

void PreviewController::attachEditor(QWidget *editor)
{
    if (m_loadPrompt)
        m_loadPrompt->reject();
    rememberCurrentPreviewScroll();
    disconnect(m_editorScrollValueConnection);
    disconnect(m_editorScrollRangeConnection);

    ++m_navigationGeneration;
    m_editor = editor;
    observeEditor(editor);
    const PreviewCacheEntry *entry = previewCacheEntry(editor);
    m_editorFilePath = entry ? entry->filePath : QString();
    m_contentVersion = entry ? entry->contentVersion : 0;
    m_lastRenderDurationMs = entry ? entry->lastFullRenderDurationMs : 0;
    m_lastHostError = entry ? entry->error : QString();
    m_previewEditor = nullptr;
    m_renderedVersion = 0;
    m_previewState = m_editor ? PreviewState::Pending : PreviewState::NoDocument;
    if (m_dock) {
        m_dock->invalidatePreview();
    }
    m_lastScrollEditor = nullptr;

    if (m_editor) {
        Diagnostics::write(this, QStringLiteral("attaching editor class=%1")
                               .arg(QString::fromLatin1(m_editor->metaObject()->className())));
        auto *area = qobject_cast<QAbstractScrollArea *>(m_editor.data());
        QScrollBar *bar = area ? area->verticalScrollBar() : nullptr;
        if (bar) {
            const auto onScrollChanged = [this]() {
                if (!m_syncingEditorScroll) {
                    if (m_dock && m_dock->hasNavigationTarget() && isPreviewCurrent() &&
                        m_sourceNavigationTarget.editor == m_editor &&
                        m_sourceNavigationTarget.version == m_contentVersion) {
                        m_sourceNavigationTimer->start();
                    } else {
                        updateSynchronizedScroll();
                    }
                }
            };
            m_editorScrollValueConnection = connect(
                bar, &QScrollBar::valueChanged, this, onScrollChanged);
            m_editorScrollRangeConnection = connect(
                bar, &QScrollBar::rangeChanged, this, onScrollChanged);
        }
    }
    measureDocumentSize();
    showCachedPreviewOrMessage();
    publishStatus();
}

void PreviewController::observeEditor(QWidget *editor)
{
    if (!editor) {
        return;
    }
    const QString filePath = m_hostAdapter->filePath(editor);
    if (PreviewCacheEntry *entry = previewCacheEntry(editor)) {
        if (entry->filePath != filePath) {
            entry->filePath = filePath;
            entry->contentVersion = ++m_nextContentVersion;
            entry->error.clear();
            m_hostAdapter->setPreviewCurrent(editor, false);
        }
        return;
    }

    PreviewCacheEntry entry;
    entry.editor = editor;
    entry.filePath = filePath;
    entry.contentVersion = ++m_nextContentVersion;
    entry.textConnection = connect(editor, SIGNAL(textChanged()),
                                   this, SLOT(onEditorTextChanged()),
                                   Qt::UniqueConnection);
    entry.destroyedConnection = connect(editor, &QObject::destroyed,
                                        this, &PreviewController::onEditorDestroyed);
    m_previewCache.append(entry);
    Diagnostics::write(this, QStringLiteral("runtime textChanged connection=%1")
                               .arg(static_cast<bool>(entry.textConnection)));
}

void PreviewController::onEditorDestroyed(QObject *editor)
{
    // QWidget can emit destroyed before its QPointer is cleared. Remove both
    // that exact entry and entries whose guards have already become null.
    for (int i = m_previewCache.size() - 1; i >= 0; --i) {
        if (!m_previewCache.at(i).editor || m_previewCache.at(i).editor == editor) {
            m_previewCache.removeAt(i);
        }
    }
    if (m_editor && m_editor != editor) {
        return;
    }
    m_renderTimer->stop();
    attachEditor(nullptr);
    m_hostEventTimer->start();
}

void PreviewController::handleFilePathChanged()
{
    if (!m_editor) {
        return;
    }

    const QString filePath = m_hostAdapter->filePath(m_editor.data());
    if (filePath == m_editorFilePath) {
        return;
    }

    Diagnostics::write(this, QStringLiteral("editor filePath changed: %1 -> %2")
                           .arg(Diagnostics::pathIdentity(m_editorFilePath),
                                Diagnostics::pathIdentity(filePath)));
    m_editorFilePath = filePath;
    if (PreviewCacheEntry *entry = previewCacheEntry(m_editor.data())) {
        entry->filePath = filePath;
    }
    markPreviewPending();
    measureDocumentSize();
    showCachedPreviewOrMessage();
    scheduleAutomaticRender();
}

bool PreviewController::measureDocumentSize()
{
    const QFileInfo file(m_editorFilePath);
    m_fileBytes = !m_editorFilePath.isEmpty() && file.isFile() ? file.size() : 0;
    const QPointer<QWidget> editor = m_editor;
    const quint64 version = m_contentVersion;
    // QScintilla counts characters by scanning the buffer. An oversized file
    // already has a definitive answer before we ask the editor for anything.
    const qint64 count = m_fileBytes <= kConfirmFileBytes && editor && isMarkdownDocument(m_editorFilePath)
        ? m_hostAdapter->sourceCharacterCount(editor) : -1;
    // Querying accessibility can re-enter Qt and mutate the editor cache.
    if (count >= 0 && editor && editor == m_editor && version == m_contentVersion) {
        if (PreviewCacheEntry *entry = previewCacheEntry(editor)) {
            entry->sourceCharacters = count;
        }
    }
    updateLargeDocumentPolicy();
    return count >= 0;
}

void PreviewController::updateLargeDocumentPolicy()
{
    auto *entry = previewCacheEntry(m_editor.data());
    const qint64 characters = entry ? entry->sourceCharacters : -1;
    const bool bufferIsLarge = characters >= kLargeDocumentThresholdChars;
    const bool wasProtected = !m_protectionReason.isEmpty();
    m_oversizedDescription.clear();
    if (m_fileBytes > kConfirmFileBytes) {
        m_oversizedDescription = tr("文件大小为 %1 字节，超过 10 MiB").arg(QLocale().toString(m_fileBytes));
    } else if (characters > kConfirmSourceCharacters) {
        m_oversizedDescription = tr("当前文档有 %1 个字符，超过 1,000 万字符").arg(QLocale().toString(characters));
    }
    if (entry && (m_oversizedDescription.isEmpty() || entry->snapshotFilePath != m_editorFilePath)) {
        entry->loadedOversized = false;
    }
    if (!m_oversizedDescription.isEmpty()) {
        m_protectionReason = tr("%1，自动刷新已暂停。").arg(m_oversizedDescription);
    } else if (m_lastRenderDurationMs >= kSlowRenderThresholdMs) {
        m_protectionReason = tr("最近完整渲染耗时达到 750 ms，后续自动刷新受性能保护限制。");
    } else if (m_fileBytes >= kLargeDocumentThresholdBytes) {
        m_protectionReason = tr("文件大小达到 1 MiB，后续自动刷新受性能保护限制。");
    } else if (bufferIsLarge) {
        m_protectionReason = tr("文档内容达到 100 万字符，后续自动刷新受性能保护限制。");
    } else {
        m_protectionReason.clear();
    }
    if (!m_protectionReason.isEmpty() && !wasProtected) {
        Diagnostics::write(this,
            QStringLiteral("performance protection enabled: fileBytes=%1, bufferLarge=%2, renderMs=%3")
                .arg(m_fileBytes)
                .arg(bufferIsLarge)
                .arg(m_lastRenderDurationMs));
    }
}

void PreviewController::synchronizeActiveEditor()
{
    QWidget *current = m_hostAdapter->currentEditor();
    if (current == m_editor) {
        handleFilePathChanged();
        return;
    }

    Diagnostics::write(this, QStringLiteral("active editor changed: 0x%1")
                           .arg(reinterpret_cast<quintptr>(current), 0, 16));
    attachEditor(current);
    if (m_dock && m_dock->isVisible()) {
        scheduleRender(true);
    }
}

void PreviewController::markPreviewPending()
{
    if (m_loadPrompt)
        m_loadPrompt->reject();
    if (!m_editor) {
        return;
    }
    ++m_navigationGeneration;
    m_contentVersion = ++m_nextContentVersion;
    if (PreviewCacheEntry *entry = previewCacheEntry(m_editor.data())) {
        entry->contentVersion = m_contentVersion;
        entry->error.clear();
    }
    m_lastHostError.clear();
    if (m_previewState != PreviewState::Unsupported) {
        m_previewState = PreviewState::Pending;
    }
    m_hostAdapter->setPreviewCurrent(m_editor.data(), false);
    if (m_dock) {
        m_dock->markPreviewStale();
    }
}

void PreviewController::showCachedPreviewOrMessage()
{
    if (!m_dock) {
        return;
    }
    m_previewEditor = nullptr;
    m_renderedVersion = 0;
    m_dock->invalidatePreview();
    if (!m_editor) {
        m_previewState = PreviewState::NoDocument;
        m_dock->showMessage(tr("没有活动文档"), tr("打开一个 Markdown 文件后即可预览。"));
        return;
    }
    if (!isMarkdownDocument(m_editorFilePath)) {
        m_previewState = PreviewState::Unsupported;
        m_dock->showMessage(tr("当前文档不是 Markdown 文件"),
                           tr("支持 .md、.markdown、.mdown、.mkd、.mkdn 和 .mdwn 文件。"));
        return;
    }
    const PreviewCacheEntry *cached = previewCacheEntry(m_editor.data());
    if (cached && cached->renderedVersion && cached->previewWindow && cached->previewTextEdit) {
        // Copy before adoption: Qt signals may re-enter the controller.
        const PreviewCacheEntry entry = *cached;
        const bool current = entry.error.isEmpty() &&
            entry.renderedVersion == m_contentVersion &&
            m_hostAdapter->previewIsCurrent(m_editor.data());
        if (m_dock->adoptNativePreview(entry.previewWindow, entry.previewTextEdit,
                                      entry.snapshotFilePath, m_editor.data(),
                                      entry.renderedVersion, current)) {
            m_previewEditor = m_editor;
            m_renderedVersion = entry.renderedVersion;
            m_previewState = !entry.error.isEmpty() ? PreviewState::Failed
                : current ? PreviewState::Ready : PreviewState::Pending;
            m_dock->setHeadingSnapshot(entry.headings, m_editor, entry.renderedVersion);
            m_dock->setCodeSnapshot(entry.codeBlocks, m_editor, entry.renderedVersion);
            touchPreviewCache(m_editor.data());
            return;
        }
    }
    m_previewState = m_lastHostError.isEmpty() ? PreviewState::Pending : PreviewState::Failed;
    if (m_lastHostError.isEmpty() && !m_oversizedDescription.isEmpty()) {
        m_dock->showMessage(tr("超大文档暂未加载"),
            tr("%1。完整排版可能需要较长时间。点击工具栏的“立即刷新”可确认加载。")
                .arg(m_oversizedDescription));
        return;
    }
    m_dock->showMessage(m_lastHostError.isEmpty() ? tr("尚无可用预览") : tr("刷新失败"),
                       m_lastHostError.isEmpty() ? tr("点击“刷新”生成当前文档的预览。")
                                                 : m_lastHostError);
}

bool PreviewController::isPreviewCurrent() const
{
    return !m_renderInProgress && m_previewState == PreviewState::Ready && m_editor &&
        m_previewEditor == m_editor && m_renderedVersion == m_contentVersion &&
        m_dock && m_dock->hasPreviewFor(m_editor.data(), m_contentVersion);
}

void PreviewController::updateExportActionState()
{
    const bool enabled = m_editor && m_previewState != PreviewState::Unsupported;
    if (m_refreshAction) {
        m_refreshAction->setEnabled(enabled);
    }
    if (m_exportAction) {
        m_exportAction->setEnabled(enabled);
    }
    if (m_dock) {
        m_dock->setExportEnabled(enabled);
    }
}

bool PreviewController::activateNativePreview(bool forceHostUpdate,
                                               HostAdapter::PreviewResult &preview)
{
    const QPointer<QWidget> editor = m_editor;
    const quint64 version = m_contentVersion;
    if (!editor || !m_dock) {
        return false;
    }
    m_lastHostError.clear();
    preview = m_oversizedDescription.isEmpty()
        ? m_hostAdapter->ensurePreview(editor.data())
        : m_hostAdapter->ensureDirectPreview(editor.data());
    Diagnostics::write(this,
        QStringLiteral("host preview ensure created=%1, duration=%2 ms, error=%3")
            .arg(preview.rendered).arg(preview.durationMs).arg(preview.error));
    synchronizeActiveEditor();
    if (!preview.isValid() || !editor || editor != m_editor || version != m_contentVersion) {
        m_lastHostError = preview.error;
        if (preview.isValid() && editor) {
            // A first host render may have processed events and changed source.
            m_hostAdapter->setPreviewCurrent(editor.data(), false);
        }
        return false;
    }
    const bool reusablePreview = m_hostAdapter->previewIsCurrent(editor.data());
    QPointer<QTextEdit> textEdit = preview.textEdit;
    QPointer<QWidget> previewWindow = preview.window;
    if (!m_dock->adoptNativePreview(previewWindow, textEdit, m_editorFilePath,
                                    editor.data(), version)) {
        return false;
    }
    if (PreviewCacheEntry *entry = previewCacheEntry(editor.data())) {
        entry->previewWindow = previewWindow;
        entry->previewTextEdit = textEdit;
    }
    touchPreviewCache(editor.data());
    if (preview.rendered || (reusablePreview && !forceHostUpdate)) {
        if (preview.rendered && !m_syncScrolling) {
            const PreviewCacheEntry *entry = previewCacheEntry(editor.data());
            if (entry && entry->hasScrollRatio) {
                m_dock->preserveNativeScrollRatio(editor.data(), version, entry->scrollRatio);
            }
        }
        enforcePreviewCacheLimit();
        return true;
    }

    // Do not clone the entire rich-text document on every refresh. Keep the
    // last successful snapshot only if a failed host call left it untouched.
    const QPointer<QTextDocument> previousDocument = textEdit->document();
    bool documentChanged = previousDocument->signalsBlocked();
    const QMetaObject::Connection contentConnection = connect(
        previousDocument, &QTextDocument::contentsChanged, this,
        [&documentChanged]() { documentChanged = true; }, Qt::DirectConnection);
    preview.rendered = m_hostAdapter->refreshPreview(editor.data(), preview);
    disconnect(contentConnection);
    Diagnostics::write(this,
        QStringLiteral("host preview refresh returned: %1, duration=%2 ms, error=%3")
            .arg(preview.rendered).arg(preview.durationMs).arg(preview.error));
    if (!preview.rendered) {
        if (!textEdit || !previousDocument || textEdit->document() != previousDocument ||
            documentChanged) {
            if (PreviewCacheEntry *entry = previewCacheEntry(editor.data())) {
                entry->discardSnapshot();
            }
        }
        m_lastHostError = preview.error;
        m_hostAdapter->setPreviewCurrent(editor.data(), false);
    } else if (editor && editor == m_editor && version == m_contentVersion &&
               previewWindow && textEdit) {
        QElapsedTimer styleElapsed;
        styleElapsed.start();
        m_dock->refreshDocumentStyle(editor.data(), version);
        Diagnostics::write(this, QStringLiteral("document style refresh duration=%1 ms")
                               .arg(styleElapsed.elapsed()));
    }
    enforcePreviewCacheLimit();
    return preview.rendered && previewWindow && textEdit;
}

void PreviewController::rememberCurrentPreviewScroll()
{
    if (!m_editor || !m_dock) {
        return;
    }
    double ratio = 0.0;
    if (!m_dock->nativeScrollRatioFor(m_editor.data(), &ratio)) {
        return;
    }
    if (PreviewCacheEntry *entry = previewCacheEntry(m_editor.data())) {
        entry->scrollRatio = ratio;
        entry->hasScrollRatio = true;
    }
}

void PreviewController::touchPreviewCache(QWidget *editor)
{
    if (!editor) {
        return;
    }
    prunePreviewCache();
    for (int i = 0; i < m_previewCache.size(); ++i) {
        if (m_previewCache.at(i).editor == editor) {
            m_previewCache.move(i, m_previewCache.size() - 1);
            return;
        }
    }
}

void PreviewController::enforcePreviewCacheLimit()
{
    prunePreviewCache();
    for (;;) {
        int cachedPreviewCount = 0;
        QPointer<QWidget> oldest;
        for (const PreviewCacheEntry &entry : m_previewCache) {
            if (!entry.previewWindow) {
                continue;
            }
            ++cachedPreviewCount;
            if (!oldest && entry.editor != m_editor) {
                oldest = entry.editor;
            }
        }
        if (cachedPreviewCount <= kNativePreviewCacheCapacity || !oldest) {
            return;
        }

        QString error;
        const bool released = m_hostAdapter->releasePreview(oldest, &error);
        if (released) {
            if (PreviewCacheEntry *entry = previewCacheEntry(oldest)) {
                entry->previewWindow = nullptr;
                entry->previewTextEdit = nullptr;
                entry->discardSnapshot();
            }
            --cachedPreviewCount;
        }
        Diagnostics::write(this,
            QStringLiteral("native preview cache evicted: released=%1, remaining=%2, error=%3")
                .arg(released).arg(cachedPreviewCount).arg(error));
        if (!released) {
            return;
        }
    }
}

PreviewController::PreviewCacheEntry *PreviewController::previewCacheEntry(
    QWidget *editor)
{
    prunePreviewCache();
    for (PreviewCacheEntry &entry : m_previewCache) {
        if (entry.editor == editor) {
            return &entry;
        }
    }
    return nullptr;
}

void PreviewController::prunePreviewCache()
{
    for (int i = m_previewCache.size() - 1; i >= 0; --i) {
        if (m_previewCache.at(i).editor.isNull()) {
            m_previewCache.removeAt(i);
        }
    }
}

void PreviewController::updateSynchronizedScroll()
{
    synchronizeActiveEditor();
    if (!isPreviewCurrent() || !m_dock->isVisible() || !m_syncScrolling ||
        m_dock->hasNavigationTarget()) {
        return;
    }

    QAbstractScrollArea *editorArea =
        qobject_cast<QAbstractScrollArea *>(m_editor.data());
    QScrollBar *editorBar = editorArea ? editorArea->verticalScrollBar() : nullptr;
    if (!editorBar || editorBar->maximum() <= editorBar->minimum()) {
        return;
    }

    const int scrollMinimum = editorBar->minimum();
    const int scrollMaximum = editorBar->maximum();
    const int scrollValue = editorBar->value();
    if (m_lastScrollEditor == m_editor &&
        scrollMinimum == m_lastEditorScrollMinimum &&
        scrollMaximum == m_lastEditorScrollMaximum &&
        scrollValue == m_lastEditorScrollValue) {
        return;
    }

    m_lastScrollEditor = m_editor;
    m_lastEditorScrollMinimum = scrollMinimum;
    m_lastEditorScrollMaximum = scrollMaximum;
    m_lastEditorScrollValue = scrollValue;
    const double ratio = static_cast<double>(scrollValue - editorBar->minimum()) /
        static_cast<double>(editorBar->maximum() - editorBar->minimum());
    m_dock->scrollToRatio(ratio);
}

void PreviewController::updatePollTimerState()
{
    if (!m_pollTimer || !m_dock) {
        return;
    }
    if (m_dock->isVisible()) {
        if (!m_pollTimer->isActive()) {
            m_pollTimer->start();
        }
    } else {
        m_pollTimer->stop();
    }
}

bool PreviewController::isMarkdownDocument(const QString &filePath) const
{
    if (filePath.isEmpty()) {
        return true;
    }

    const QFileInfo info(filePath);
    const QString suffix = info.suffix().toLower();
    if (suffix.isEmpty() && !info.exists()) {
        return true;
    }

    static const QStringList extensions = {
        QStringLiteral("md"), QStringLiteral("markdown"),
        QStringLiteral("mdown"), QStringLiteral("mkd"),
        QStringLiteral("mkdn"), QStringLiteral("mdwn")
    };
    return extensions.contains(suffix);
}

void PreviewController::navigateOutlineHeading(const HeadingRecord &requestedHeading)
{
    const HeadingRecord heading = requestedHeading;
    synchronizeActiveEditor();
    if (!m_dock || !heading.editor || heading.editor != m_editor ||
        heading.version != m_renderedVersion || m_renderInProgress) {
        return;
    }
    const PreviewCacheEntry *entry = previewCacheEntry(m_editor);
    if (!entry) {
        return;
    }
    // Copy trusted records; never accept a source location supplied by the UI.
    HeadingRecord target;
    QString mappingError = entry->mappingError;
    for (const HeadingRecord &record : entry->headings) {
        if (record.blockPosition == heading.blockPosition && record.version == heading.version &&
            record.editor == heading.editor && record.level == heading.level && record.text == heading.text) {
            target = record;
            break;
        }
    }
    if (!target.editor || !m_dock->navigateHeading(target)) {
        return;
    }
    const quint64 generation = ++m_navigationGeneration;
    m_sourceNavigationTimer->stop();
    m_sourceNavigationTarget = HeadingRecord();
    if (!isPreviewCurrent()) {
        m_dock->setNavigationFeedback(tr("已定位当前预览。请先刷新，再让源码与预览共同跳转。"));
        return;
    }
    if (target.sourceLine < 0 || target.sourceOffset < 0) {
        m_dock->setNavigationFeedback(mappingError.isEmpty()
            ? tr("已定位预览；源码定位能力不可用。") : mappingError);
        return;
    }
    const QPointer<PreviewController> self(this);
    const QPointer<QWidget> editor = target.editor;
    const quint64 version = target.version;
    auto valid = [self, editor, version, generation]() {
        return self && editor && self->m_navigationGeneration == generation &&
            self->m_editor == editor && self->m_hostAdapter->currentEditor() == editor &&
            self->m_contentVersion == version && self->m_renderedVersion == version &&
            self->isPreviewCurrent();
    };
    m_syncingEditorScroll = true;
    const SourceNavigationResult result = m_hostAdapter->navigateSource(
        editor, target.sourceLine, target.sourceOffset, valid);
    if (!self) {
        return;
    }
    m_syncingEditorScroll = false;
    if (!valid()) {
        synchronizeActiveEditor();
        if (m_dock && m_editor == editor) {
            m_dock->setNavigationFeedback(tr("文档已变化，本次源码定位已停止。"));
        }
        return;
    }
    if (result.reached) {
        m_sourceNavigationTarget = target;
    }
    m_dock->setNavigationFeedback(result.reached ? QString() : result.error);
    // Its snapshot-bound target remains active through queued range changes,
    // ratio restoration and fallback polling until a new user scroll.
    Diagnostics::write(this, QStringLiteral("outline source navigation reached=%1, line=%2")
        .arg(result.reached).arg(target.sourceLine));
}
