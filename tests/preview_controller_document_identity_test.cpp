#include "markdown_preview_dock.h"
#include "host_adapter.h"
#include "preview_search.h"
#include "heading_outline.h"
#include <QLineEdit>
#include <QSplitter>
#include "preview_controller.h"

#include <QAbstractScrollArea>
#include <QAction>
#include <QDialog>
#include <QClipboard>
#include <QTextBrowser>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QDialogButtonBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSettings>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTextEdit>
#include <QTextCursor>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QtTest>

#include <memory>

class QsciScintilla final : public QAbstractScrollArea
{
    Q_OBJECT

public:
    explicit QsciScintilla(const QString &filePath,
                           const QString &markdown,
                           QWidget *parent = nullptr)
        : QAbstractScrollArea(parent), m_markdown(markdown)
    {
        setProperty("filePath", filePath);
        verticalScrollBar()->setRange(0, 100);
    }

    int renderCount() const
    {
        return m_renderCount;
    }

    void edit(const QString &markdown)
    {
        m_markdown = markdown;
        emit textChanged();
    }

    void renameTo(const QString &filePath)
    {
        setProperty("filePath", filePath);
    }

    void setSimulateDelayedLayout(bool enabled)
    {
        m_simulateDelayedLayout = enabled;
    }

    void setRenderDelayMs(int delayMs)
    {
        m_renderDelayMs = delayMs;
    }

signals:
    void textChanged();

public slots:
    void on_viewMarkdown()
    {
        if (!m_preview) {
            m_preview = new QWidget(this);
            m_preview->setObjectName(QStringLiteral("MarkdownViewClass"));
            auto *layout = new QVBoxLayout(m_preview);
            m_textEdit = new QTextEdit(m_preview);
            m_textEdit->setObjectName(QStringLiteral("textEdit"));
            layout->addWidget(m_textEdit);
        }
        on_updataMarkdown();
    }

    void on_updataMarkdown()
    {
        ++m_renderCount;
        if (m_renderDelayMs > 0) {
            QTest::qWait(m_renderDelayMs);
        }
        if (m_textEdit) {
            m_textEdit->setProperty("layoutFinished", false);
            m_textEdit->setMarkdown(m_markdown);
            if (!m_simulateDelayedLayout) {
                m_textEdit->verticalScrollBar()->setRange(0, 100);
            }
            m_textEdit->verticalScrollBar()->setValue(0);
            if (m_simulateDelayedLayout) {
                QPointer<QTextEdit> textEdit = m_textEdit;
                QTimer::singleShot(10, m_textEdit, [textEdit]() {
                    if (textEdit) {
                        QTextCursor cursor(textEdit->document());
                        cursor.movePosition(QTextCursor::End);
                        cursor.insertText(QStringLiteral("\nDelayed layout paragraph\n").repeated(60));
                    }
                });
                QTimer::singleShot(45, m_textEdit, [textEdit]() {
                    if (textEdit) {
                        QTextCursor cursor(textEdit->document());
                        cursor.movePosition(QTextCursor::End);
                        cursor.insertText(QStringLiteral("\nFinal layout paragraph\n").repeated(60));
                        textEdit->setProperty("layoutFinished", true);
                    }
                });
            }
        }
    }

private:
    QString m_markdown;
    QPointer<QWidget> m_preview;
    QPointer<QTextEdit> m_textEdit;
    int m_renderCount = 0;
    bool m_simulateDelayedLayout = false;
    int m_renderDelayMs = 0;
};

class PreviewControllerDocumentIdentityTest final : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void reorganizedMenuSharesReadingActions();
    void previewScrollCannotMoveNewActiveEditor();
    void previewScrollCannotMoveCachedEditor();
    void previewScrollCanCloseEditor();
    void manualRefreshUsesCurrentTab();
    void rapidSwitchAndTypingKeepLatestDocument();
    void hiddenDockExportRefreshesLatestDocument();
    void rapidSwitchExportUsesCurrentDocument();
    void messageAndMismatchedPreviewCannotBeExported();
    void snapshotWriterHandlesCancelAndAtomicReplacement();
    void filePathChangeRefreshesTypeMetadataAndResources();
    void refreshPreservesReadingPositionOnlyWhenSyncIsDisabled();
    void switchingBackReusesUnchangedNativePreview();
    void largeFileDefersAutomaticRefreshUntilManualRequest();
    void nativePreviewCacheEvictsAndRecreatesLeastRecentlyUsedDocument();
    void tabChangeSynchronizesWithoutPollingDelay();
    void editorRangeChangeUpdatesPreviewRatio();
    void backgroundEditInvalidatesCachedPreview();
    void backgroundPathChangeInvalidatesCachedPreview();
    void reverseScrollReachesHostReceiver();
    void slowDocumentPolicySurvivesTabSwitch();
    void manualModeDoesNotRenderOnShowEditOrReopen();
    void manualTabSwitchUsesOnlyMatchingSnapshot();
    void modeChangesCancelQueuedWorkAndResumeDebounce();
    void protectedDocumentKeepsModeAndFreshnessSeparate();
    void manualHiddenExportUsesCurrentTab();
    void staleSnapshotDisablesBothScrollDirections();
    void failedRefreshRetainsOnlyUntouchedSnapshot_data();
    void failedRefreshRetainsOnlyUntouchedSnapshot();
    void failedInitialRenderProvidesRetry();
    void renderReentrancyCannotPublishChangedSource();
    void manualCacheEvictionNeverRendersImplicitly();
    void manualPathChangeAndUnsupportedState();
    void stateScreenshots();
    void destroyedSnapshotClearsStatusWithoutManualRender();
    void renderTabSwitchAndModeChangeDiscardObsoleteResult();
    void automaticFirstOpenRetainsExistingLargeFilePolicy();
    void persistedPreferencesRestoreAcrossFixtures();
    void oversizedFilesRequireConsent();
    void oversizedExportSavesOnlyAfterConfirmation();
    void oversizedBufferConfirmationFollowsDocument();
    void oversizedBufferCutoffAndSaveAs();
    void oversizedConsentDoesNotFollowTabs();
    void unsavedLargeBufferTriggersProtection();
    void automaticProtectionRechecksSizeAfterDebounce();
    void manualRefreshRechecksBufferSize();
    void bufferThresholdCountsUnicodeScalars();
    void editorClosedDuringSizeCheckCancelsRender();

private:
    std::unique_ptr<QTemporaryDir> m_settingsDir;
};

class TestHostAdapter final : public HostAdapter
{
public:
    explicit TestHostAdapter(QWidget *editor)
        : m_editor(editor)
    {
    }

    QWidget *currentEditor() const override { return m_editor; }
    QMetaObject::Connection connectActiveEditorChanged(
        QObject *, std::function<void()>) override
    {
        return QMetaObject::Connection();
    }
    QString filePath(QWidget *) const override
    {
        return path;
    }
    bool isFilePathChangeEvent(QEvent *) const override { return false; }
    PreviewResult ensureDirectPreview(QWidget *editor) override
    {
        ++directCount;
        return ensurePreview(editor);
    }
    PreviewResult ensurePreview(QWidget *editor) override
    {
        ++ensureCount;
        PreviewResult result;
        if (failEnsure) {
            result.error = QStringLiteral("模拟宿主创建失败");
            return result;
        }
        if (editor != m_editor) {
            result.error = QStringLiteral("unexpected editor");
            return result;
        }
        if (!m_preview) {
            m_preview = new QWidget(editor);
            auto *layout = new QVBoxLayout(m_preview);
            m_textEdit = new QTextEdit(m_preview);
            layout->addWidget(m_textEdit);
            m_textEdit->setMarkdown(QStringLiteral("# Injected adapter"));
            result.rendered = true;
        }
        result.window = m_preview;
        result.textEdit = m_textEdit;
        return result;
    }
    bool refreshPreview(QWidget *, PreviewResult &preview) override
    {
        ++m_refreshCount;
        if (failRefresh) {
            if (mutateOnFailure) {
                m_textEdit->setPlainText(QStringLiteral("Partially overwritten document"));
            }
            preview.error = QStringLiteral("模拟宿主更新失败");
            return false;
        }
        m_textEdit->setMarkdown(QStringLiteral("# Recovered snapshot"));
        if (onRefresh) {
            onRefresh();
        }
        return true;
    }
    bool previewIsCurrent(QWidget *) const override { return m_current; }
    void setPreviewCurrent(QWidget *, bool current) override { m_current = current; }
    qint64 sourceCharacterCount(QWidget *) const override
    {
        ++countRequests;
        if (onCount) {
            onCount();
        }
        return simulatedCharCount;
    }
    SourceReadResult readSource(QWidget *editor) const override
    {
        if (simulatedSource.isNull()) {
            return HostAdapter::readSource(editor);
        }
        return {simulatedSource, QString(), true};
    }
    bool releasePreview(QWidget *, QString *) override
    {
        if (m_preview) {
            m_preview->deleteLater();
            m_preview = nullptr;
            m_textEdit = nullptr;
        }
        m_current = false;
        return true;
    }

    int refreshCount() const { return m_refreshCount; }
    QString path = QStringLiteral("/virtual/injected.md");
    int ensureCount = 0;
    int directCount = 0;
    bool failEnsure = false;
    bool failRefresh = false;
    bool mutateOnFailure = false;
    qint64 simulatedCharCount = -1;
    QString simulatedSource;
    mutable int countRequests = 0;
    std::function<void()> onCount;
    std::function<void()> onRefresh;

private:
    QPointer<QWidget> m_editor;
    QWidget *m_preview = nullptr;
    QTextEdit *m_textEdit = nullptr;
    int m_refreshCount = 0;
    bool m_current = false;
};

namespace {
QString longMarkdown(const QString &heading)
{
    return heading + QStringLiteral("\n\nA paragraph for scrolling.\n").repeated(200);
}

struct Fixture
{
    QMainWindow window;
    QTabWidget tabs;
    QMenu menu;
    PreviewController controller;

    Fixture()
        : menu(&window), controller(&window)
    {
        tabs.setObjectName(QStringLiteral("editTabWidget"));
        window.setCentralWidget(&tabs);
        controller.installMenu(&menu);
        window.resize(900, 600);
        window.show();
        QCoreApplication::processEvents();
    }

    MarkdownPreviewDock *dock()
    {
        return window.findChild<MarkdownPreviewDock *>();
    }

    void renderNow()
    {
        MarkdownPreviewDock *previewDock = dock();
        QVERIFY(previewDock);
        previewDock->show();
        QCoreApplication::processEvents();
        QVERIFY(QMetaObject::invokeMethod(&controller, "renderNow",
                                         Qt::DirectConnection));
    }

    void pollEditor()
    {
        QVERIFY(QMetaObject::invokeMethod(&controller, "pollEditor",
                                         Qt::DirectConnection));
    }

    QAction *action(const QString &text)
    {
        for (QAction *candidate : menu.findChildren<QAction *>()) {
            if (candidate && candidate->text().remove(QRegularExpression(QStringLiteral("\\(&.\\)"))) == text) {
                return candidate;
            }
        }
        return nullptr;
    }
};
}

void PreviewControllerDocumentIdentityTest::reorganizedMenuSharesReadingActions()
{
    Fixture fixture;
    Fixture other;
    auto *dock = fixture.dock();
    auto *visible = dock->outlineVisibleAction();
    auto *positions = dock->outlinePositionMenu();
    QVERIFY(fixture.menu.actions().contains(visible));
    QVERIFY(fixture.menu.actions().contains(positions->menuAction()));
    QVERIFY(!fixture.action(QStringLiteral("立即刷新"))->isEnabled());
    QVERIFY(!fixture.action(QStringLiteral("导出 HTML…"))->isEnabled());
    fixture.action(QStringLiteral("手动刷新"))->trigger();
    QVERIFY(fixture.action(QStringLiteral("刷新模式：手动")));
    auto *editor = new QsciScintilla(QStringLiteral("menu.md"), QStringLiteral("# Heading\n\nneedle"));
    fixture.tabs.addTab(editor, QStringLiteral("Menu"));
    fixture.pollEditor();
    QVERIFY(fixture.action(QStringLiteral("立即刷新"))->isEnabled());
    dock->hide();
    positions->actions().at(1)->trigger();
    QCOMPARE(positions->title(), QStringLiteral("大纲位置：右侧(&P)"));
    QVERIFY(positions->actions().at(1)->isChecked());
    QVERIFY(!positions->actions().at(0)->isChecked());
    QVERIFY(dock->isHidden());
    QCOMPARE(other.dock()->outlinePositionMenu()->title(), QStringLiteral("大纲位置：左侧(&P)"));
    visible->trigger(); // Hide preference, then explicitly show from the shared action.
    QVERIFY(!visible->isChecked());
    visible->trigger();
    QVERIFY(dock->isVisible());
    QCOMPARE(editor->renderCount(), 0);
    fixture.action(QStringLiteral("立即刷新"))->trigger();
    QCOMPARE(editor->renderCount(), 1);
    auto *splitter = dock->findChild<QSplitter *>();
    auto *outline = dock->findChild<HeadingOutline *>();
    QCOMPARE(splitter->indexOf(outline), 1);
    positions->actions().at(0)->trigger();
    QCOMPARE(splitter->indexOf(outline), 0);
    QCOMPARE(editor->renderCount(), 1);
    editor->edit(QStringLiteral("# Changed")); // Search must retain the displayed old snapshot.
    dock->hide();
    fixture.action(QStringLiteral("在预览中查找…"))->trigger();
    auto *search = dock->findChild<PreviewSearch *>();
    QVERIFY(dock->isVisible());
    QVERIFY(search->isOpen());
    auto *query = search->findChild<QLineEdit *>();
    query->setText(QStringLiteral("needle"));
    QTRY_COMPARE(search->matchCount(), 1);
    fixture.action(QStringLiteral("在预览中查找…"))->trigger();
    QCOMPARE(query->selectedText(), QStringLiteral("needle"));
    QCOMPARE(editor->renderCount(), 1);
    QVERIFY(!other.dock()->findChild<PreviewSearch *>()->isOpen());
    const QString screenshots = qEnvironmentVariable("MARKDOWNVIEW_SCREENSHOT_DIR");
    if (!screenshots.isEmpty()) {
        QDir().mkpath(screenshots);
        fixture.menu.popup(fixture.window.mapToGlobal(QPoint(20, 20)));
        QTest::qWait(30);
        QVERIFY(fixture.menu.grab().save(QDir(screenshots).filePath(QStringLiteral("menu-reading.png"))));
        fixture.menu.hide();
    }
    editor->renameTo(QStringLiteral("menu.txt"));
    fixture.pollEditor();
    QVERIFY(!fixture.action(QStringLiteral("立即刷新"))->isEnabled());
    QVERIFY(!fixture.action(QStringLiteral("导出 HTML…"))->isEnabled());
}

void PreviewControllerDocumentIdentityTest::previewScrollCannotMoveNewActiveEditor()
{
    Fixture fixture;
    auto *editorA = new QsciScintilla(QStringLiteral("a.md"),
                                     QStringLiteral("# A"));
    auto *editorB = new QsciScintilla(QStringLiteral("b.md"),
                                     QStringLiteral("# B"));
    fixture.tabs.addTab(editorA, QStringLiteral("A"));
    fixture.tabs.addTab(editorB, QStringLiteral("B"));
    fixture.tabs.setCurrentWidget(editorA);
    fixture.renderNow();

    QTextEdit *previewTextEdit = fixture.dock()->findChild<QTextEdit *>(
        QStringLiteral("textEdit"));
    QVERIFY(previewTextEdit);
    previewTextEdit->verticalScrollBar()->setRange(0, 100);
    previewTextEdit->verticalScrollBar()->setValue(23);

    editorB->verticalScrollBar()->setValue(17);
    fixture.tabs.setCurrentWidget(editorB);
    QVERIFY(QMetaObject::invokeMethod(fixture.dock(),
                                     "previewScrollRatioChanged",
                                     Qt::DirectConnection,
                                     Q_ARG(double, 0.9)));

    QCOMPARE(editorB->verticalScrollBar()->value(), 17);
    fixture.pollEditor();
    editorB->verticalScrollBar()->setValue(81);
    fixture.pollEditor();
    QCOMPARE(previewTextEdit->verticalScrollBar()->value(), 23);
}

void PreviewControllerDocumentIdentityTest::previewScrollCannotMoveCachedEditor()
{
    Fixture fixture;
    auto *a = new QsciScintilla(QStringLiteral("a.md"), longMarkdown(QStringLiteral("# A")));
    auto *b = new QsciScintilla(QStringLiteral("b.md"), longMarkdown(QStringLiteral("# B")));
    fixture.tabs.addTab(a, QStringLiteral("A"));
    fixture.tabs.addTab(b, QStringLiteral("B"));
    fixture.tabs.setCurrentWidget(b);
    fixture.renderNow();
    b->verticalScrollBar()->setValue(17);
    fixture.tabs.setCurrentWidget(a);
    fixture.renderNow();

    // Deliver A's pending scroll after B becomes active but before the
    // controller processes the queued tab notification.
    fixture.tabs.setCurrentWidget(b);
    QCOMPARE(fixture.controller.previewStatus().displayedEditor.data(), a);
    QVERIFY(QMetaObject::invokeMethod(fixture.dock(), "previewScrollRatioChanged",
                                     Qt::DirectConnection, Q_ARG(double, 1.0)));
    QCOMPARE(fixture.controller.previewStatus().displayedEditor.data(), b);
    QCOMPARE(fixture.controller.previewStatus().state, PreviewState::Ready);
    QCOMPARE(b->verticalScrollBar()->value(), 17);
    QCOMPARE(b->renderCount(), 1);

    // A new event belonging to B remains valid.
    QVERIFY(QMetaObject::invokeMethod(fixture.dock(), "previewScrollRatioChanged",
                                     Qt::DirectConnection, Q_ARG(double, 0.5)));
    QCOMPARE(b->verticalScrollBar()->value(), 50);
}

void PreviewControllerDocumentIdentityTest::previewScrollCanCloseEditor()
{
    Fixture fixture;
    auto *editor = new QsciScintilla(QStringLiteral("a.md"), longMarkdown(QStringLiteral("# A")));
    fixture.tabs.addTab(editor, QStringLiteral("A"));
    fixture.renderNow();
    editor->verticalScrollBar()->setValue(0);
    connect(editor->verticalScrollBar(), &QScrollBar::valueChanged, &fixture.window, [&]() {
        fixture.tabs.removeTab(fixture.tabs.indexOf(editor));
        delete editor;
    });
    QVERIFY(QMetaObject::invokeMethod(fixture.dock(), "previewScrollRatioChanged",
                                     Qt::DirectConnection, Q_ARG(double, 0.8)));
    const PreviewStatus status = fixture.controller.previewStatus();
    QCOMPARE(status.state, PreviewState::NoDocument);
    QVERIFY(!status.displayedEditor);
}

void PreviewControllerDocumentIdentityTest::manualRefreshUsesCurrentTab()
{
    Fixture fixture;
    auto *editorA = new QsciScintilla(QStringLiteral("a.md"),
                                     QStringLiteral("# A"));
    auto *editorB = new QsciScintilla(QStringLiteral("b.md"),
                                     QStringLiteral("# B"));
    fixture.tabs.addTab(editorA, QStringLiteral("A"));
    fixture.tabs.addTab(editorB, QStringLiteral("B"));
    fixture.tabs.setCurrentWidget(editorA);
    fixture.renderNow();

    fixture.tabs.setCurrentWidget(editorB);
    QAction *refreshAction = nullptr;
    for (QAction *action : fixture.menu.actions()) {
        if (action->text().remove(QRegularExpression(QStringLiteral("\\(&.\\)"))) == QStringLiteral("立即刷新")) {
            refreshAction = action;
            break;
        }
    }
    QVERIFY(refreshAction);
    refreshAction->trigger();

    QCOMPARE(editorA->renderCount(), 1);
    QCOMPARE(editorB->renderCount(), 1);
}

void PreviewControllerDocumentIdentityTest::rapidSwitchAndTypingKeepLatestDocument()
{
    Fixture fixture;
    auto *editorA = new QsciScintilla(QStringLiteral("a.md"),
                                     QStringLiteral("# A"));
    auto *editorB = new QsciScintilla(QStringLiteral("b.md"),
                                     QStringLiteral("# B"));
    fixture.tabs.addTab(editorA, QStringLiteral("A"));
    fixture.tabs.addTab(editorB, QStringLiteral("B"));
    fixture.tabs.setCurrentWidget(editorA);
    fixture.renderNow();

    fixture.tabs.setCurrentWidget(editorB);
    fixture.pollEditor();
    fixture.tabs.setCurrentWidget(editorA);
    fixture.pollEditor();
    editorA->edit(QStringLiteral("# A2"));
    editorA->edit(QStringLiteral("# A3"));
    editorA->edit(QStringLiteral("# A4"));

    QTest::qWait(250);
    QCOMPARE(editorA->renderCount(), 1);
    QTRY_COMPARE_WITH_TIMEOUT(editorA->renderCount(), 2, 1000);
    QCOMPARE(editorB->renderCount(), 0);
}

void PreviewControllerDocumentIdentityTest::hiddenDockExportRefreshesLatestDocument()
{
    Fixture fixture;
    auto *editor = new QsciScintilla(QStringLiteral("notes/current.md"),
                                     QStringLiteral("# Initial"));
    fixture.tabs.addTab(editor, QStringLiteral("Current"));
    fixture.tabs.setCurrentWidget(editor);
    fixture.renderNow();
    QCOMPARE(editor->renderCount(), 1);

    fixture.dock()->hide();
    QCoreApplication::processEvents();
    editor->edit(QStringLiteral("# Latest export"));

    QByteArray html;
    QString sourceFilePath;
    QVERIFY(fixture.controller.currentHtmlSnapshot(&html, &sourceFilePath));
    QVERIFY(fixture.dock()->isHidden());
    QCOMPARE(editor->renderCount(), 2);
    QCOMPARE(sourceFilePath, QStringLiteral("notes/current.md"));
    QVERIFY(html.contains("Latest export"));
    QVERIFY(!html.contains("Initial"));
}

void PreviewControllerDocumentIdentityTest::rapidSwitchExportUsesCurrentDocument()
{
    Fixture fixture;
    auto *editorA = new QsciScintilla(QStringLiteral("a.md"),
                                     QStringLiteral("# Document A"));
    auto *editorB = new QsciScintilla(QStringLiteral("b.md"),
                                     QStringLiteral("# Document B"));
    fixture.tabs.addTab(editorA, QStringLiteral("A"));
    fixture.tabs.addTab(editorB, QStringLiteral("B"));
    fixture.tabs.setCurrentWidget(editorA);
    fixture.renderNow();

    fixture.tabs.setCurrentWidget(editorB);
    QByteArray html;
    QString sourceFilePath;
    QVERIFY(fixture.controller.currentHtmlSnapshot(&html, &sourceFilePath));
    QCOMPARE(sourceFilePath, QStringLiteral("b.md"));
    QVERIFY(html.contains("Document B"));
    QVERIFY(!html.contains("Document A"));
    QCOMPARE(editorA->renderCount(), 1);
    QCOMPARE(editorB->renderCount(), 1);
}

void PreviewControllerDocumentIdentityTest::messageAndMismatchedPreviewCannotBeExported()
{
    Fixture fixture;
    auto *editor = new QsciScintilla(QStringLiteral("document.md"),
                                     QStringLiteral("# Document"));
    fixture.tabs.addTab(editor, QStringLiteral("Document"));
    fixture.tabs.setCurrentWidget(editor);
    fixture.renderNow();

    fixture.dock()->showMessage(QStringLiteral("Error"),
                                QStringLiteral("This is not document data"));
    QVERIFY(fixture.dock()->htmlSnapshotFor(editor, 1).isEmpty());

    auto *unsupported = new QsciScintilla(QStringLiteral("notes.txt"),
                                          QStringLiteral("plain text"));
    fixture.tabs.addTab(unsupported, QStringLiteral("Text"));
    fixture.tabs.setCurrentWidget(unsupported);
    fixture.pollEditor();

    QAction *exportAction = fixture.action(QStringLiteral("导出 HTML…"));
    QVERIFY(exportAction);
    QVERIFY(!exportAction->isEnabled());

    QByteArray html;
    QString sourceFilePath;
    QVERIFY(!fixture.controller.currentHtmlSnapshot(&html, &sourceFilePath));
    QVERIFY(html.isEmpty());
    QVERIFY(sourceFilePath.isEmpty());
}

void PreviewControllerDocumentIdentityTest::snapshotWriterHandlesCancelAndAtomicReplacement()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString targetPath = directory.filePath(QStringLiteral("preview.html"));

    QFile existing(targetPath);
    QVERIFY(existing.open(QIODevice::WriteOnly));
    QCOMPARE(existing.write("old"), qint64(3));
    existing.close();

    QString errorMessage;
    QVERIFY(!MarkdownPreviewDock::writeHtmlSnapshot(
        QByteArray(), targetPath, &errorMessage));
    QVERIFY(!errorMessage.isEmpty());
    QVERIFY(existing.open(QIODevice::ReadOnly));
    QCOMPARE(existing.readAll(), QByteArray("old"));
    existing.close();

    errorMessage.clear();
    QVERIFY(!MarkdownPreviewDock::writeHtmlSnapshot(
        QByteArray("new"), QString(), &errorMessage));
    QVERIFY(!errorMessage.isEmpty());

    const QString blockingPath = directory.filePath(QStringLiteral("not-a-directory"));
    QFile blockingFile(blockingPath);
    QVERIFY(blockingFile.open(QIODevice::WriteOnly));
    QCOMPARE(blockingFile.write("sentinel"), qint64(8));
    blockingFile.close();
    errorMessage.clear();
    QVERIFY(!MarkdownPreviewDock::writeHtmlSnapshot(
        QByteArray("new"),
        blockingPath + QStringLiteral("/preview.html"), &errorMessage));
    QVERIFY(!errorMessage.isEmpty());
    QVERIFY(blockingFile.open(QIODevice::ReadOnly));
    QCOMPARE(blockingFile.readAll(), QByteArray("sentinel"));
    blockingFile.close();

    errorMessage.clear();
    QVERIFY(MarkdownPreviewDock::writeHtmlSnapshot(
        QByteArray("new"), targetPath, &errorMessage));
    QVERIFY(errorMessage.isEmpty());
    QVERIFY(existing.open(QIODevice::ReadOnly));
    QCOMPARE(existing.readAll(), QByteArray("new"));
}

void PreviewControllerDocumentIdentityTest::filePathChangeRefreshesTypeMetadataAndResources()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QDir root(directory.path());
    QVERIFY(root.mkpath(QStringLiteral("旧目录")));
    QVERIFY(root.mkpath(QStringLiteral("新 目录")));

    const QString oldPath = root.filePath(QStringLiteral("旧目录/文档.md"));
    const QString newPath = root.filePath(QStringLiteral("新 目录/文档.md"));

    Fixture fixture;
    auto *editor = new QsciScintilla(
        oldPath, QStringLiteral("![image](same-name.png)"));
    fixture.tabs.addTab(editor, QStringLiteral("Document"));
    fixture.tabs.setCurrentWidget(editor);
    fixture.renderNow();

    QTextEdit *previewTextEdit = fixture.dock()->findChild<QTextEdit *>(
        QStringLiteral("textEdit"));
    QVERIFY(previewTextEdit);
    QCOMPARE(previewTextEdit->document()->baseUrl(),
             QUrl::fromLocalFile(QFileInfo(oldPath).absolutePath() + QLatin1Char('/')));

    editor->renameTo(newPath);
    QTRY_COMPARE_WITH_TIMEOUT(editor->renderCount(), 2, 1000);
    QCOMPARE(previewTextEdit->document()->baseUrl(),
             QUrl::fromLocalFile(QFileInfo(newPath).absolutePath() + QLatin1Char('/')));

    QByteArray html;
    QString sourceFilePath;
    QVERIFY(fixture.controller.currentHtmlSnapshot(&html, &sourceFilePath));
    QCOMPARE(sourceFilePath, newPath);

    QAction *exportAction = fixture.action(QStringLiteral("导出 HTML…"));
    QVERIFY(exportAction);
    QVERIFY(exportAction->isEnabled());

    editor->renameTo(root.filePath(QStringLiteral("新 目录/文档.txt")));
    QTRY_VERIFY_WITH_TIMEOUT(!exportAction->isEnabled(), 1000);
    QTRY_VERIFY_WITH_TIMEOUT(!fixture.dock()->hasPreviewFor(editor, 2), 1000);

    editor->renameTo(QString());
    QTRY_VERIFY_WITH_TIMEOUT(exportAction->isEnabled(), 1000);
    editor->renameTo(root.filePath(QStringLiteral("新 目录/未命名.md")));
    QTRY_COMPARE_WITH_TIMEOUT(editor->renderCount(), 3, 1000);
    QVERIFY(fixture.controller.currentHtmlSnapshot(&html, &sourceFilePath));
    QCOMPARE(sourceFilePath,
             root.filePath(QStringLiteral("新 目录/未命名.md")));
}

void PreviewControllerDocumentIdentityTest::refreshPreservesReadingPositionOnlyWhenSyncIsDisabled()
{
    Fixture fixture;
    auto *editorA = new QsciScintilla(QStringLiteral("a.md"),
                                     longMarkdown(QStringLiteral("# A")));
    auto *editorB = new QsciScintilla(QStringLiteral("b.md"),
                                     longMarkdown(QStringLiteral("# B")));
    editorA->setSimulateDelayedLayout(true);
    fixture.tabs.addTab(editorA, QStringLiteral("A"));
    fixture.tabs.addTab(editorB, QStringLiteral("B"));
    fixture.tabs.setCurrentWidget(editorA);
    fixture.renderNow();

    QTextEdit *previewTextEdit = fixture.dock()->findChild<QTextEdit *>(
        QStringLiteral("textEdit"));
    QVERIFY(previewTextEdit);
    QScrollBar *previewBar = previewTextEdit->verticalScrollBar();
    QVERIFY(previewBar);
    QTRY_VERIFY_WITH_TIMEOUT(previewTextEdit->property("layoutFinished").toBool(), 1000);
    QVERIFY(previewBar->maximum() > 0);

    QToolButton *syncButton = nullptr;
    const QList<QToolButton *> buttons = fixture.dock()->findChildren<QToolButton *>();
    for (QToolButton *button : buttons) {
        if (button && button->text() == QStringLiteral("同步滚动")) {
            syncButton = button;
            break;
        }
    }
    QVERIFY(syncButton);
    QVERIFY(syncButton->isChecked());
    syncButton->click();
    QVERIFY(!syncButton->isChecked());

    previewBar->setValue(qRound(previewBar->maximum() * 0.75));
    editorA->edit(longMarkdown(QStringLiteral("# A updated")));
    QTRY_COMPARE_WITH_TIMEOUT(editorA->renderCount(), 2, 1000);
    QTRY_VERIFY_WITH_TIMEOUT(previewTextEdit->property("layoutFinished").toBool(), 1000);
    QTRY_VERIFY_WITH_TIMEOUT(qAbs(fixture.dock()->scrollRatio() - 0.75) < 0.01, 1000);

    QAction *refreshAction = fixture.action(QStringLiteral("立即刷新"));
    QVERIFY(refreshAction);
    previewBar->setValue(qRound(previewBar->maximum() * 0.5));
    refreshAction->trigger();
    QCOMPARE(editorA->renderCount(), 3);
    QTRY_VERIFY_WITH_TIMEOUT(previewTextEdit->property("layoutFinished").toBool(), 1000);
    QTRY_VERIFY_WITH_TIMEOUT(qAbs(fixture.dock()->scrollRatio() - 0.5) < 0.01, 1000);

    fixture.tabs.setCurrentWidget(editorB);
    fixture.renderNow();
    QTextEdit *previewB = nullptr;
    const QList<QTextEdit *> previewEditors =
        fixture.dock()->findChildren<QTextEdit *>(QStringLiteral("textEdit"));
    for (QTextEdit *candidate : previewEditors) {
        if (candidate && candidate->isVisible()) {
            previewB = candidate;
            break;
        }
    }
    QVERIFY(previewB);
    QCOMPARE(previewB->verticalScrollBar()->value(), 0);

    syncButton->click();
    QVERIFY(syncButton->isChecked());
    editorB->verticalScrollBar()->setValue(80);
    editorB->edit(longMarkdown(QStringLiteral("# B updated")));
    QTRY_COMPARE_WITH_TIMEOUT(editorB->renderCount(), 2, 1000);
    QTRY_VERIFY_WITH_TIMEOUT(qAbs(fixture.dock()->scrollRatio() - 0.8) < 0.01, 1000);
}

void PreviewControllerDocumentIdentityTest::switchingBackReusesUnchangedNativePreview()
{
    Fixture fixture;
    auto *editorA = new QsciScintilla(QStringLiteral("a.md"),
                                     QStringLiteral("# A"));
    auto *editorB = new QsciScintilla(QStringLiteral("b.md"),
                                     QStringLiteral("# B"));
    fixture.tabs.addTab(editorA, QStringLiteral("A"));
    fixture.tabs.addTab(editorB, QStringLiteral("B"));
    fixture.tabs.setCurrentWidget(editorA);
    fixture.renderNow();
    fixture.tabs.setCurrentWidget(editorB);
    fixture.renderNow();
    QCOMPARE(editorA->renderCount(), 1);
    QCOMPARE(editorB->renderCount(), 1);

    fixture.tabs.setCurrentWidget(editorA);
    fixture.pollEditor();
    QTest::qWait(450);
    QCOMPARE(editorA->renderCount(), 1);
    QTextEdit *previewTextEdit = fixture.dock()->findChild<QTextEdit *>(
        QStringLiteral("textEdit"));
    QVERIFY(previewTextEdit);
    QVERIFY(previewTextEdit->toPlainText().contains(QStringLiteral("A")));
}

void PreviewControllerDocumentIdentityTest::largeFileDefersAutomaticRefreshUntilManualRequest()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString filePath = directory.filePath(QStringLiteral("large.md"));
    QFile file(filePath);
    QVERIFY(file.open(QIODevice::WriteOnly));
    const QByteArray content(1024 * 1024, 'x');
    QCOMPARE(file.write(content), qint64(content.size()));
    file.close();

    Fixture fixture;
    auto *editor = new QsciScintilla(filePath, QStringLiteral("# Initial"));
    fixture.tabs.addTab(editor, QStringLiteral("Large"));
    fixture.tabs.setCurrentWidget(editor);
    fixture.renderNow();
    QCOMPARE(editor->renderCount(), 1);

    editor->edit(QStringLiteral("# Latest"));
    QTest::qWait(500);
    QCOMPARE(editor->renderCount(), 1);

    QLabel *documentLabel = fixture.dock()->findChild<QLabel *>(
        QStringLiteral("NddMarkdownPreviewDocumentLabel"));
    QVERIFY(documentLabel);
    QCOMPARE(documentLabel->text(), QStringLiteral("large.md"));
    QLabel *statusLabel = fixture.dock()->findChild<QLabel *>(
        QStringLiteral("NddMarkdownPreviewStatusLabel"));
    QVERIFY(statusLabel);
    QVERIFY(statusLabel->text().contains(QStringLiteral("待手工刷新")));

    QAction *refreshAction = fixture.action(QStringLiteral("立即刷新"));
    QVERIFY(refreshAction);
    refreshAction->trigger();
    QCOMPARE(editor->renderCount(), 2);
    QTextEdit *previewTextEdit = fixture.dock()->findChild<QTextEdit *>(
        QStringLiteral("textEdit"));
    QVERIFY(previewTextEdit);
    QVERIFY(previewTextEdit->toPlainText().contains(QStringLiteral("Latest")));
}

void PreviewControllerDocumentIdentityTest::nativePreviewCacheEvictsAndRecreatesLeastRecentlyUsedDocument()
{
    Fixture fixture;
    QList<QsciScintilla *> editors;
    for (int i = 0; i < 4; ++i) {
        auto *editor = new QsciScintilla(
            QStringLiteral("document-%1.md").arg(i),
            longMarkdown(QStringLiteral("# Document %1").arg(i)));
        editors.append(editor);
        fixture.tabs.addTab(editor, QString::number(i));
        fixture.tabs.setCurrentWidget(editor);
        fixture.renderNow();
        if (i == 0) {
            QToolButton *syncButton = nullptr;
            const QList<QToolButton *> buttons =
                fixture.dock()->findChildren<QToolButton *>();
            for (QToolButton *button : buttons) {
                if (button && button->text() == QStringLiteral("同步滚动")) {
                    syncButton = button;
                    break;
                }
            }
            QVERIFY(syncButton);
            syncButton->click();
            QTextEdit *textEdit = fixture.dock()->findChild<QTextEdit *>(
                QStringLiteral("textEdit"));
            QVERIFY(textEdit);
            QTest::qWait(100);
            QVERIFY(textEdit->verticalScrollBar()->maximum() > 0);
            textEdit->verticalScrollBar()->setValue(
                qRound(textEdit->verticalScrollBar()->maximum() * 0.65));
        }
    }

    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
    QCOMPARE(fixture.dock()->findChildren<QWidget *>(
                 QStringLiteral("MarkdownViewClass")).size(), 3);
    QCOMPARE(editors.at(0)->renderCount(), 1);

    fixture.tabs.setCurrentWidget(editors.at(0));
    fixture.renderNow();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();

    QCOMPARE(editors.at(0)->renderCount(), 2);
    QCOMPARE(fixture.dock()->findChildren<QWidget *>(
                 QStringLiteral("MarkdownViewClass")).size(), 3);
    QTextEdit *recreatedTextEdit = nullptr;
    const QList<QTextEdit *> textEdits =
        fixture.dock()->findChildren<QTextEdit *>(QStringLiteral("textEdit"));
    for (QTextEdit *textEdit : textEdits) {
        if (textEdit && textEdit->isVisible()) {
            recreatedTextEdit = textEdit;
            break;
        }
    }
    QVERIFY(recreatedTextEdit);
    QTRY_VERIFY_WITH_TIMEOUT(qAbs(fixture.dock()->scrollRatio() - 0.65) < 0.01, 1000);

    QPointer<QWidget> closingPreview = qobject_cast<QWidget *>(
        editors.at(3)->property("_markdownview_native_preview").value<QObject *>());
    QVERIFY(closingPreview);
    fixture.tabs.removeTab(fixture.tabs.indexOf(editors.at(3)));
    delete editors.at(3);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
    QVERIFY(closingPreview.isNull());
}

void PreviewControllerDocumentIdentityTest::tabChangeSynchronizesWithoutPollingDelay()
{
    Fixture fixture;
    auto *editorA = new QsciScintilla(QStringLiteral("a.md"),
                                     QStringLiteral("# A"));
    auto *editorB = new QsciScintilla(QStringLiteral("b.md"),
                                     QStringLiteral("# B"));
    fixture.tabs.addTab(editorA, QStringLiteral("A"));
    fixture.tabs.addTab(editorB, QStringLiteral("B"));
    fixture.tabs.setCurrentWidget(editorA);
    fixture.renderNow();

    fixture.tabs.setCurrentWidget(editorB);
    QTRY_COMPARE_WITH_TIMEOUT(editorB->renderCount(), 1, 1000);
    QTextEdit *activePreview = nullptr;
    const QList<QTextEdit *> previews =
        fixture.dock()->findChildren<QTextEdit *>(QStringLiteral("textEdit"));
    for (QTextEdit *preview : previews) {
        if (preview && preview->isVisible()) {
            activePreview = preview;
            break;
        }
    }
    QVERIFY(activePreview);
    QVERIFY(activePreview->toPlainText().contains(QStringLiteral("B")));
}

void PreviewControllerDocumentIdentityTest::editorRangeChangeUpdatesPreviewRatio()
{
    Fixture fixture;
    auto *editor = new QsciScintilla(QStringLiteral("range.md"),
                                    QStringLiteral("# Range"));
    fixture.tabs.addTab(editor, QStringLiteral("Range"));
    fixture.tabs.setCurrentWidget(editor);
    fixture.renderNow();

    QTextEdit *preview = fixture.dock()->findChild<QTextEdit *>(
        QStringLiteral("textEdit"));
    QVERIFY(preview);
    preview->verticalScrollBar()->setRange(0, 100);

    editor->verticalScrollBar()->setRange(0, 100);
    editor->verticalScrollBar()->setValue(50);
    QTRY_COMPARE_WITH_TIMEOUT(preview->verticalScrollBar()->value(), 50, 250);

    // Keep value=50 but expand the editor range. The ratio changes from 0.5
    // to 0.25 and must be propagated even though valueChanged is not emitted.
    editor->verticalScrollBar()->setRange(0, 200);
    QTRY_COMPARE_WITH_TIMEOUT(preview->verticalScrollBar()->value(), 25, 250);
}

void PreviewControllerDocumentIdentityTest::backgroundEditInvalidatesCachedPreview()
{
    Fixture fixture;
    auto *a = new QsciScintilla(QStringLiteral("a.md"), QStringLiteral("# Old A"));
    auto *b = new QsciScintilla(QStringLiteral("b.md"), QStringLiteral("# B"));
    fixture.tabs.addTab(a, QStringLiteral("A"));
    fixture.tabs.addTab(b, QStringLiteral("B"));
    fixture.tabs.setCurrentWidget(a);
    fixture.renderNow();
    fixture.tabs.setCurrentWidget(b);
    fixture.renderNow();

    a->edit(QStringLiteral("# New A after replace all"));
    QCOMPARE(a->renderCount(), 1);
    QCOMPARE(b->renderCount(), 1);
    fixture.tabs.setCurrentWidget(a);
    QByteArray html;
    QString source;
    QVERIFY(fixture.controller.currentHtmlSnapshot(&html, &source));
    QVERIFY(html.contains("New A after replace all"));
    QVERIFY(!html.contains("Old A"));
    QCOMPARE(a->renderCount(), 2);

    a->edit(QStringLiteral("# Latest active A"));
    QTRY_COMPARE_WITH_TIMEOUT(a->renderCount(), 3, 1000);
    QVERIFY(fixture.controller.currentHtmlSnapshot(&html, &source));
    QVERIFY(html.contains("Latest active A"));
}

void PreviewControllerDocumentIdentityTest::backgroundPathChangeInvalidatesCachedPreview()
{
    Fixture fixture;
    auto *a = new QsciScintilla(QStringLiteral("old/a.md"), QStringLiteral("# A"));
    auto *b = new QsciScintilla(QStringLiteral("b.md"), QStringLiteral("# B"));
    fixture.tabs.addTab(a, QStringLiteral("A"));
    fixture.tabs.addTab(b, QStringLiteral("B"));
    fixture.tabs.setCurrentWidget(a);
    fixture.renderNow();
    fixture.tabs.setCurrentWidget(b);
    fixture.renderNow();
    a->renameTo(QStringLiteral("new/a.md"));
    QCOMPARE(a->renderCount(), 1);
    fixture.tabs.setCurrentWidget(a);
    QByteArray html;
    QString source;
    QVERIFY(fixture.controller.currentHtmlSnapshot(&html, &source));
    QCOMPARE(source, QStringLiteral("new/a.md"));
    QCOMPARE(a->renderCount(), 2);
}

void PreviewControllerDocumentIdentityTest::reverseScrollReachesHostReceiver()
{
    Fixture fixture;
    auto *editor = new QsciScintilla(QStringLiteral("a.md"), QStringLiteral("# A"));
    fixture.tabs.addTab(editor, QStringLiteral("A"));
    fixture.renderNow();
    QScrollBar *bar = editor->verticalScrollBar();
    bar->setRange(0, 100);
    bar->setValue(0);
    int hostFirstVisibleLine = 0;
    // The real QScintilla handleVSb slot consumes this same signal to scroll
    // its content. Checking only the scrollbar value misses a broken bridge.
    QObject::connect(bar, &QScrollBar::valueChanged, &fixture.window,
                     [&hostFirstVisibleLine](int value) { hostFirstVisibleLine = value; });
    QVERIFY(QMetaObject::invokeMethod(fixture.dock(), "previewScrollRatioChanged",
                                     Qt::DirectConnection, Q_ARG(double, 0.8)));
    QCOMPARE(bar->value(), 80);
    QCOMPARE(hostFirstVisibleLine, 80);
}

void PreviewControllerDocumentIdentityTest::slowDocumentPolicySurvivesTabSwitch()
{
    Fixture fixture;
    auto *a = new QsciScintilla(QStringLiteral("slow.md"), QStringLiteral("# Slow"));
    auto *b = new QsciScintilla(QStringLiteral("b.md"), QStringLiteral("# B"));
    a->setRenderDelayMs(800);
    fixture.tabs.addTab(a, QStringLiteral("Slow"));
    fixture.tabs.addTab(b, QStringLiteral("B"));
    fixture.tabs.setCurrentWidget(a);
    fixture.renderNow();
    fixture.tabs.setCurrentWidget(b);
    fixture.renderNow();
    b->edit(QStringLiteral("# Normal automatic refresh"));
    QTRY_COMPARE_WITH_TIMEOUT(b->renderCount(), 2, 1000);
    fixture.tabs.setCurrentWidget(a);
    QByteArray html;
    QString source;
    QVERIFY(fixture.controller.currentHtmlSnapshot(&html, &source));
    QCOMPARE(a->renderCount(), 1);
    a->edit(QStringLiteral("# Slow edit after switching back"));
    QTest::qWait(2200);
    QCOMPARE(a->renderCount(), 1);

    // Only a genuine fast full render can re-enable automatic refresh.
    a->setRenderDelayMs(0);
    QAction *refresh = fixture.action(QStringLiteral("立即刷新"));
    QVERIFY(refresh);
    refresh->trigger();
    QCOMPARE(a->renderCount(), 2);
    a->edit(QStringLiteral("# Fast again"));
    QTRY_COMPARE_WITH_TIMEOUT(a->renderCount(), 3, 1000);
}


void PreviewControllerDocumentIdentityTest::manualModeDoesNotRenderOnShowEditOrReopen()
{
    Fixture fixture;
    auto *editor = new QsciScintilla(QStringLiteral("manual.md"), QStringLiteral("# Initial"));
    fixture.tabs.addTab(editor, QStringLiteral("Manual"));
    fixture.action(QStringLiteral("手动刷新"))->trigger();
    fixture.dock()->show();
    for (int i = 0; i < 20; ++i) {
        editor->edit(QStringLiteral("# Edit %1").arg(i));
        QTest::qWait(10);
    }
    fixture.dock()->hide();
    fixture.dock()->show();
    QTest::qWait(2100);
    QCOMPARE(editor->renderCount(), 0);
    const PreviewStatus status = fixture.controller.previewStatus();
    QCOMPARE(status.mode, RefreshMode::Manual);
    QCOMPARE(status.state, PreviewState::Pending);
    QCOMPARE(status.activeEditor.data(), editor);
    QVERIFY(!status.displayedEditor);
    QCOMPARE(status.displayedVersion, quint64(0));
    QCOMPARE(fixture.dock()->findChild<QLabel *>(
        QStringLiteral("NddMarkdownPreviewDocumentLabel"))->text(), QStringLiteral("manual.md"));
    QVERIFY(fixture.dock()->findChild<QAction *>(QStringLiteral("NddMarkdownManualMode"))->isChecked());
    QVERIFY(fixture.action(QStringLiteral("手动刷新"))->isChecked());
    QVERIFY(!fixture.action(QStringLiteral("自动刷新"))->isChecked());
}

void PreviewControllerDocumentIdentityTest::manualTabSwitchUsesOnlyMatchingSnapshot()
{
    Fixture fixture;
    auto *a = new QsciScintilla(QStringLiteral("a.md"), QStringLiteral("# Cached A"));
    auto *b = new QsciScintilla(QStringLiteral("b.md"), QStringLiteral("# Unseen B"));
    fixture.tabs.addTab(a, QStringLiteral("A"));
    fixture.tabs.addTab(b, QStringLiteral("B"));
    fixture.renderNow();
    const quint64 originalVersion = fixture.controller.previewStatus().displayedVersion;
    fixture.controller.setRefreshMode(RefreshMode::Manual);
    a->edit(QStringLiteral("# New A"));
    fixture.tabs.setCurrentWidget(b);
    fixture.pollEditor();
    auto *browser = fixture.dock()->findChild<QTextBrowser *>();
    QVERIFY(browser->isVisible());
    QVERIFY(browser->toPlainText().contains(QStringLiteral("点击")));
    QVERIFY(!browser->toPlainText().contains(QStringLiteral("Cached A")));
    QVERIFY(!fixture.controller.previewStatus().displayedEditor);
    a->edit(QStringLiteral("# Background A"));
    fixture.tabs.setCurrentWidget(a);
    fixture.pollEditor();
    const PreviewStatus status = fixture.controller.previewStatus();
    QCOMPARE(status.displayedEditor.data(), a);
    QCOMPARE(status.displayedVersion, originalVersion);
    QVERIFY(status.contentVersion > status.displayedVersion);
    QCOMPARE(status.mode, RefreshMode::Manual);
    QCOMPARE(status.state, PreviewState::Pending);
    QVERIFY(!browser->isVisible());
    QTextEdit *preview = fixture.dock()->findChild<QTextEdit *>(QStringLiteral("textEdit"));
    QVERIFY(preview->toPlainText().contains(QStringLiteral("Cached A")));
    QVERIFY(fixture.dock()->htmlSnapshotFor(a, originalVersion).isEmpty());
    QCOMPARE(a->renderCount(), 1);
    QCOMPARE(b->renderCount(), 0);
}

void PreviewControllerDocumentIdentityTest::modeChangesCancelQueuedWorkAndResumeDebounce()
{
    Fixture fixture;
    auto *a = new QsciScintilla(QStringLiteral("a.md"), QStringLiteral("# A"));
    auto *b = new QsciScintilla(QStringLiteral("b.md"), QStringLiteral("# B"));
    fixture.tabs.addTab(a, QStringLiteral("A"));
    fixture.tabs.addTab(b, QStringLiteral("B"));
    fixture.renderNow();
    a->edit(QStringLiteral("# Pending A"));
    fixture.action(QStringLiteral("手动刷新"))->trigger();
    QVERIFY(QMetaObject::invokeMethod(&fixture.controller, "renderScheduled", Qt::DirectConnection));
    QCOMPARE(a->renderCount(), 1);
    fixture.tabs.setCurrentWidget(b);
    QVERIFY(QMetaObject::invokeMethod(&fixture.controller, "renderScheduled", Qt::DirectConnection));
    QCOMPARE(b->renderCount(), 0);
    fixture.dock()->findChild<QAction *>(QStringLiteral("NddMarkdownAutomaticMode"))->trigger();
    QVERIFY(fixture.action(QStringLiteral("自动刷新"))->isChecked());
    for (int i = 0; i < 4; ++i) {
        b->edit(QStringLiteral("# Final B %1").arg(i));
        QTest::qWait(100);
        QCOMPARE(b->renderCount(), 0);
    }
    QTRY_COMPARE_WITH_TIMEOUT(b->renderCount(), 1, 1200);
    QByteArray html;
    QString path;
    QVERIFY(fixture.controller.currentHtmlSnapshot(&html, &path));
    QVERIFY(html.contains("Final B 3"));
    QCOMPARE(a->renderCount(), 1);

    // A queued timeout from A must only schedule B's work after synchronizing.
    fixture.tabs.setCurrentWidget(a);
    fixture.pollEditor();
    fixture.tabs.setCurrentWidget(b);
    QVERIFY(QMetaObject::invokeMethod(&fixture.controller, "renderScheduled", Qt::DirectConnection));
    QCOMPARE(a->renderCount(), 1);
    QCOMPARE(b->renderCount(), 1);
}

void PreviewControllerDocumentIdentityTest::protectedDocumentKeepsModeAndFreshnessSeparate()
{
    QTemporaryDir directory;
    QFile large(directory.filePath(QStringLiteral("protected.md")));
    QVERIFY(large.open(QIODevice::WriteOnly));
    QVERIFY(large.resize(1024 * 1024));
    large.close();
    Fixture fixture;
    auto *a = new QsciScintilla(large.fileName(), QStringLiteral("# Large"));
    auto *b = new QsciScintilla(QStringLiteral("normal.md"), QStringLiteral("# Normal"));
    fixture.tabs.addTab(a, QStringLiteral("Large"));
    fixture.tabs.addTab(b, QStringLiteral("Normal"));
    fixture.renderNow();
    QVERIFY(fixture.controller.previewStatus().performanceProtected);
    QCOMPARE(fixture.controller.previewStatus().state, PreviewState::Ready);
    fixture.controller.setRefreshMode(RefreshMode::Manual);
    a->edit(QStringLiteral("# Large pending"));
    QCOMPARE(fixture.controller.previewStatus().state, PreviewState::Pending);
    fixture.controller.setRefreshMode(RefreshMode::Automatic);
    QCOMPARE(fixture.controller.previewStatus().state, PreviewState::Paused);
    QVERIFY(QMetaObject::invokeMethod(&fixture.controller, "renderScheduled", Qt::DirectConnection));
    fixture.dock()->hide();
    fixture.dock()->show();
    QTest::qWait(450);
    QCOMPARE(a->renderCount(), 1);
    fixture.tabs.setCurrentWidget(b);
    QTRY_COMPARE_WITH_TIMEOUT(b->renderCount(), 1, 1200);
    QVERIFY(!fixture.controller.previewStatus().performanceProtected);
    fixture.tabs.setCurrentWidget(a);
    fixture.pollEditor();
    QCOMPARE(fixture.controller.previewStatus().state, PreviewState::Paused);
    QTest::qWait(450);
    QCOMPARE(a->renderCount(), 1);
    fixture.action(QStringLiteral("立即刷新"))->trigger();
    QCOMPARE(a->renderCount(), 2);
    QCOMPARE(fixture.controller.previewStatus().state, PreviewState::Ready);
    QVERIFY(fixture.controller.previewStatus().performanceProtected);
    QCOMPARE(fixture.controller.previewStatus().mode, RefreshMode::Automatic);
}

void PreviewControllerDocumentIdentityTest::manualHiddenExportUsesCurrentTab()
{
    Fixture fixture;
    auto *a = new QsciScintilla(QStringLiteral("a.md"), QStringLiteral("# A"));
    auto *b = new QsciScintilla(QStringLiteral("b.md"), QStringLiteral("# B"));
    fixture.tabs.addTab(a, QStringLiteral("A"));
    fixture.tabs.addTab(b, QStringLiteral("B"));
    fixture.renderNow();
    fixture.controller.setRefreshMode(RefreshMode::Manual);
    fixture.dock()->hide();
    fixture.tabs.setCurrentWidget(b);
    b->edit(QStringLiteral("# Latest hidden B"));
    QByteArray html;
    QString path;
    QVERIFY(fixture.controller.currentHtmlSnapshot(&html, &path));
    QVERIFY(fixture.dock()->isHidden());
    QVERIFY(html.contains("Latest hidden B"));
    QCOMPARE(path, QStringLiteral("b.md"));
    QCOMPARE(a->renderCount(), 1);
    QCOMPARE(b->renderCount(), 1);
    QCOMPARE(fixture.controller.previewStatus().mode, RefreshMode::Manual);
    QCOMPARE(fixture.controller.previewStatus().state, PreviewState::Ready);
    b->edit(QStringLiteral("# Newer hidden B"));
    fixture.action(QStringLiteral("立即刷新"))->trigger();
    QCOMPARE(b->renderCount(), 2);
    QVERIFY(fixture.dock()->isHidden());
    QCOMPARE(fixture.controller.previewStatus().mode, RefreshMode::Manual);
}

void PreviewControllerDocumentIdentityTest::staleSnapshotDisablesBothScrollDirections()
{
    Fixture fixture;
    auto *editor = new QsciScintilla(QStringLiteral("a.md"), longMarkdown(QStringLiteral("# A")));
    fixture.tabs.addTab(editor, QStringLiteral("A"));
    fixture.renderNow();
    QCoreApplication::processEvents();
    auto *preview = fixture.dock()->findChild<QTextEdit *>(QStringLiteral("textEdit"));
    QVERIFY(preview);
    fixture.controller.setRefreshMode(RefreshMode::Manual);
    editor->edit(longMarkdown(QStringLiteral("# A changed")));
    const int originalPreviewValue = preview->verticalScrollBar()->value();
    editor->verticalScrollBar()->setValue(73);
    fixture.pollEditor();
    QCOMPARE(preview->verticalScrollBar()->value(), originalPreviewValue);
    QVERIFY(QMetaObject::invokeMethod(fixture.dock(), "previewScrollRatioChanged",
                                     Qt::DirectConnection, Q_ARG(double, 0.2)));
    QCOMPARE(editor->verticalScrollBar()->value(), 73);
    fixture.action(QStringLiteral("立即刷新"))->trigger();
    QVERIFY(QMetaObject::invokeMethod(fixture.dock(), "previewScrollRatioChanged",
                                     Qt::DirectConnection, Q_ARG(double, 0.2)));
    QCOMPARE(editor->verticalScrollBar()->value(), 20);
}

void PreviewControllerDocumentIdentityTest::failedRefreshRetainsOnlyUntouchedSnapshot_data()
{
    QTest::addColumn<bool>("mutates");
    QTest::newRow("untouched") << false;
    QTest::newRow("partially-mutated") << true;
}

void PreviewControllerDocumentIdentityTest::failedRefreshRetainsOnlyUntouchedSnapshot()
{
    QFETCH(bool, mutates);
    QMainWindow window;
    auto *editor = new QsciScintilla(QStringLiteral("injected.md"), QStringLiteral("# Source"));
    window.setCentralWidget(editor);
    TestHostAdapter adapter(editor);
    PreviewController controller(&window, &adapter);
    auto *dock = window.findChild<MarkdownPreviewDock *>();
    window.resize(900, 600);
    window.show();
    dock->show();
    controller.setRefreshMode(RefreshMode::Manual);
    QVERIFY(QMetaObject::invokeMethod(&controller, "renderNow", Qt::DirectConnection));
    const quint64 version = controller.previewStatus().displayedVersion;
    adapter.failRefresh = true;
    adapter.mutateOnFailure = mutates;
    editor->edit(QStringLiteral("# New source"));
    QVERIFY(QMetaObject::invokeMethod(&controller, "renderNow", Qt::DirectConnection));
    QCOMPARE(controller.previewStatus().state, PreviewState::Failed);
    QCOMPARE(controller.previewStatus().mode, RefreshMode::Manual);
    QCOMPARE(controller.previewStatus().displayedVersion, mutates ? quint64(0) : version);
    QVERIFY(dock->htmlSnapshotFor(editor, version).isEmpty());
    auto *browser = dock->findChild<QTextBrowser *>();
    QCOMPARE(browser->isVisible(), mutates);
    auto *retry = dock->findChild<QToolButton *>(QStringLiteral("NddMarkdownRetryButton"));
    QVERIFY(retry->isVisible());
    const QString screenshotDir = qEnvironmentVariable("MARKDOWNVIEW_SCREENSHOT_DIR");
    if (!screenshotDir.isEmpty()) {
        QVERIFY(QDir().mkpath(screenshotDir));
        QCoreApplication::processEvents();
        QVERIFY(dock->grab().save(QDir(screenshotDir).filePath(mutates
            ? QStringLiteral("10-failure-no-snapshot.png")
            : QStringLiteral("09-failure-old-snapshot.png"))));
    }
    dock->findChild<QToolButton *>(QStringLiteral("NddMarkdownStatusDetails"))->click();
    auto *detailsDialog = dock->findChild<QDialog *>(QStringLiteral("NddMarkdownDetailsDialog"));
    QVERIFY(detailsDialog);
    detailsDialog->findChild<QToolButton *>(QStringLiteral("NddMarkdownCopyDetails"))->click();
    detailsDialog->close();
    QVERIFY(QApplication::clipboard()->text().contains(QStringLiteral("模拟宿主更新失败")));
    QByteArray html;
    QString path;
    QVERIFY(!controller.currentHtmlSnapshot(&html, &path));
    QVERIFY(html.isEmpty());
    adapter.failRefresh = false;
    retry->click();
    QCOMPARE(controller.previewStatus().state, PreviewState::Ready);
    QCOMPARE(controller.previewStatus().mode, RefreshMode::Manual);
    QVERIFY(controller.currentHtmlSnapshot(&html, &path));
    QVERIFY(html.contains("Recovered snapshot"));
    QVERIFY(!html.contains("Partially overwritten"));
}

void PreviewControllerDocumentIdentityTest::failedInitialRenderProvidesRetry()
{
    QMainWindow window;
    auto *editor = new QsciScintilla(QStringLiteral("injected.md"), QStringLiteral("# Source"));
    window.setCentralWidget(editor);
    TestHostAdapter adapter(editor);
    adapter.failEnsure = true;
    PreviewController controller(&window, &adapter);
    controller.setRefreshMode(RefreshMode::Manual);
    QByteArray html;
    QString path;
    QVERIFY(!controller.currentHtmlSnapshot(&html, &path));
    QCOMPARE(controller.previewStatus().state, PreviewState::Failed);
    QVERIFY(!controller.previewStatus().displayedEditor);
    adapter.failEnsure = false;
    QVERIFY(controller.currentHtmlSnapshot(&html, &path));
    QVERIFY(html.contains("Injected adapter"));
    QCOMPARE(controller.previewStatus().mode, RefreshMode::Manual);
}

void PreviewControllerDocumentIdentityTest::renderReentrancyCannotPublishChangedSource()
{
    QMainWindow window;
    auto *editor = new QsciScintilla(QStringLiteral("injected.md"), QStringLiteral("# Source"));
    window.setCentralWidget(editor);
    TestHostAdapter adapter(editor);
    PreviewController controller(&window, &adapter);
    controller.setRefreshMode(RefreshMode::Manual);
    QByteArray html;
    QString path;
    QVERIFY(controller.currentHtmlSnapshot(&html, &path));
    editor->edit(QStringLiteral("# Start refresh"));
    adapter.onRefresh = [&]() {
        editor->edit(QStringLiteral("# Changed during render"));
        QVERIFY(QMetaObject::invokeMethod(&controller, "renderNow", Qt::DirectConnection));
    };
    QVERIFY(!controller.currentHtmlSnapshot(&html, &path));
    QCOMPARE(adapter.refreshCount(), 1);
    QVERIFY(html.isEmpty());
    QVERIFY(!controller.previewStatus().displayedEditor);
    QCOMPARE(controller.previewStatus().state, PreviewState::Pending);
    QCoreApplication::processEvents();
    QCOMPARE(adapter.refreshCount(), 1);
    adapter.onRefresh = nullptr;
    QVERIFY(controller.currentHtmlSnapshot(&html, &path));
    QCOMPARE(adapter.refreshCount(), 2);
}

void PreviewControllerDocumentIdentityTest::manualCacheEvictionNeverRendersImplicitly()
{
    Fixture fixture;
    fixture.controller.setRefreshMode(RefreshMode::Manual);
    QList<QsciScintilla *> editors;
    for (int i = 0; i < 4; ++i) {
        auto *editor = new QsciScintilla(QStringLiteral("%1.md").arg(i), QStringLiteral("# Cached"));
        editors.append(editor);
        fixture.tabs.addTab(editor, QString::number(i));
        fixture.tabs.setCurrentWidget(editor);
        fixture.renderNow();
    }
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    fixture.tabs.setCurrentWidget(editors.first());
    fixture.pollEditor();
    QVERIFY(!fixture.controller.previewStatus().displayedEditor);
    QTest::qWait(450);
    QCOMPARE(editors.first()->renderCount(), 1);
    QCOMPARE(fixture.controller.previewStatus().mode, RefreshMode::Manual);
}

void PreviewControllerDocumentIdentityTest::manualPathChangeAndUnsupportedState()
{
    Fixture fixture;
    auto *editor = new QsciScintilla(QStringLiteral("old/a.md"), QStringLiteral("# A"));
    fixture.tabs.addTab(editor, QStringLiteral("A"));
    fixture.renderNow();
    fixture.controller.setRefreshMode(RefreshMode::Manual);
    const quint64 originalVersion = fixture.controller.previewStatus().displayedVersion;
    editor->renameTo(QStringLiteral("new/b.md"));
    QCOMPARE(fixture.controller.previewStatus().displayedVersion, originalVersion);
    QCOMPARE(fixture.controller.previewStatus().state, PreviewState::Pending);
    QCOMPARE(fixture.dock()->findChild<QLabel *>(QStringLiteral("NddMarkdownPreviewDocumentLabel"))->text(),
             QStringLiteral("b.md"));
    editor->renameTo(QStringLiteral("unsupported.txt"));
    QCOMPARE(fixture.controller.previewStatus().state, PreviewState::Unsupported);
    QVERIFY(!fixture.controller.previewStatus().displayedEditor);
    QCOMPARE(editor->renderCount(), 1);
    fixture.tabs.removeTab(0);
    delete editor;
    QCoreApplication::processEvents();
    QCOMPARE(fixture.controller.previewStatus().state, PreviewState::NoDocument);
}

void PreviewControllerDocumentIdentityTest::stateScreenshots()
{
    // Optional evidence output from real Qt widgets, never generated illustrations.
    const QString output = qEnvironmentVariable("MARKDOWNVIEW_SCREENSHOT_DIR");
    if (output.isEmpty()) {
        return;
    }
    QVERIFY(QDir().mkpath(output));
    Fixture fixture;
    fixture.dock()->show();
    auto capture = [&](const QString &name) {
        QCoreApplication::processEvents();
        QVERIFY(fixture.dock()->grab().save(QDir(output).filePath(name + QStringLiteral(".png"))));
    };
    capture(QStringLiteral("01-no-document"));
    auto *editor = new QsciScintilla(QStringLiteral("阅读示例.md"), longMarkdown(QStringLiteral("# 阅读示例")));
    fixture.tabs.addTab(editor, QStringLiteral("Markdown"));
    fixture.controller.setRefreshMode(RefreshMode::Manual);
    capture(QStringLiteral("02-manual-no-cache"));
    fixture.renderNow();
    capture(QStringLiteral("03-manual-synchronized"));
    editor->edit(QStringLiteral("# 待刷新"));
    capture(QStringLiteral("04-manual-pending"));
    fixture.controller.setRefreshMode(RefreshMode::Automatic);
    QTRY_COMPARE_WITH_TIMEOUT(editor->renderCount(), 2, 1200);
    capture(QStringLiteral("05-automatic-synchronized"));
    QTemporaryDir directory;
    QFile large(directory.filePath(QStringLiteral("large.md")));
    QVERIFY(large.open(QIODevice::WriteOnly));
    QVERIFY(large.resize(1024 * 1024));
    large.close();
    editor->renameTo(large.fileName());
    capture(QStringLiteral("06-protection-paused"));
    fixture.renderNow();
    capture(QStringLiteral("07-synchronized-protected"));
    editor->renameTo(QStringLiteral("unsupported.txt"));
    capture(QStringLiteral("08-unsupported"));
}

void PreviewControllerDocumentIdentityTest::destroyedSnapshotClearsStatusWithoutManualRender()
{
    Fixture fixture;
    auto *editor = new QsciScintilla(QStringLiteral("a.md"), QStringLiteral("# A"));
    fixture.tabs.addTab(editor, QStringLiteral("A"));
    fixture.renderNow();
    fixture.controller.setRefreshMode(RefreshMode::Manual);
    delete fixture.dock()->findChild<QWidget *>(QStringLiteral("MarkdownViewClass"));
    QCOMPARE(fixture.controller.previewStatus().state, PreviewState::Pending);
    QVERIFY(!fixture.controller.previewStatus().displayedEditor);
    QCOMPARE(fixture.controller.previewStatus().displayedVersion, quint64(0));
    QCOMPARE(editor->renderCount(), 1);
    fixture.renderNow();
    QCOMPARE(editor->renderCount(), 2);
    QCOMPARE(fixture.controller.previewStatus().state, PreviewState::Ready);
}

void PreviewControllerDocumentIdentityTest::renderTabSwitchAndModeChangeDiscardObsoleteResult()
{
    Fixture fixture;
    auto *a = new QsciScintilla(QStringLiteral("a.md"), QStringLiteral("# A"));
    auto *b = new QsciScintilla(QStringLiteral("b.md"), QStringLiteral("# B"));
    fixture.tabs.addTab(a, QStringLiteral("A"));
    fixture.tabs.addTab(b, QStringLiteral("B"));
    fixture.renderNow();
    a->setRenderDelayMs(100);
    QTimer::singleShot(0, &fixture.window, [&]() {
        fixture.controller.setRefreshMode(RefreshMode::Manual);
        fixture.tabs.setCurrentWidget(b);
        fixture.pollEditor();
        fixture.action(QStringLiteral("立即刷新"))->trigger();
    });
    fixture.action(QStringLiteral("立即刷新"))->trigger();
    QCOMPARE(a->renderCount(), 2);
    QCOMPARE(b->renderCount(), 0);
    QCOMPARE(fixture.controller.previewStatus().activeEditor.data(), b);
    QVERIFY(!fixture.controller.previewStatus().displayedEditor);
    QCOMPARE(fixture.controller.previewStatus().mode, RefreshMode::Manual);
    fixture.tabs.setCurrentWidget(a);
    fixture.pollEditor();
    QVERIFY(!fixture.controller.previewStatus().displayedEditor);
    QCOMPARE(a->renderCount(), 2);
}

void PreviewControllerDocumentIdentityTest::automaticFirstOpenRetainsExistingLargeFilePolicy()
{
    QTemporaryDir directory;
    QFile file(directory.filePath(QStringLiteral("large.md")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(file.resize(1024 * 1024));
    file.close();
    Fixture fixture;
    auto *editor = new QsciScintilla(file.fileName(), QStringLiteral("# First open"));
    fixture.tabs.addTab(editor, QStringLiteral("Large"));
    fixture.dock()->show();
    QTRY_COMPARE_WITH_TIMEOUT(editor->renderCount(), 1, 1200);
    QCOMPARE(fixture.controller.previewStatus().state, PreviewState::Ready);
    QVERIFY(fixture.controller.previewStatus().performanceProtected);
}

void PreviewControllerDocumentIdentityTest::init()
{
    m_settingsDir.reset(new QTemporaryDir);
    QVERIFY(m_settingsDir->isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir->path());
}

void PreviewControllerDocumentIdentityTest::persistedPreferencesRestoreAcrossFixtures()
{
    {
        Fixture first;
        auto *dock = first.dock();
        QVERIFY(dock);
        first.action(QStringLiteral("手动刷新"))->trigger();
        first.action(QStringLiteral("同步滚动"))->setChecked(false);
        dock->outlinePositionMenu()->actions().at(1)->trigger();
        dock->outlineVisibleAction()->setChecked(false);
        auto *sansAction = dock->findChild<QAction *>(QStringLiteral("NddMarkdownSansReadingFont"));
        QVERIFY(sansAction);
        sansAction->setChecked(true);
        first.window.addDockWidget(Qt::LeftDockWidgetArea, dock);
        QCoreApplication::processEvents();
    }

    Fixture second;
    auto *dock = second.dock();
    QVERIFY(dock);
    QCOMPARE(second.controller.previewStatus().mode, RefreshMode::Manual);
    QVERIFY(!second.action(QStringLiteral("同步滚动"))->isChecked());
    QVERIFY(dock->outlinePositionMenu()->actions().at(1)->isChecked());
    QVERIFY(!dock->outlineVisibleAction()->isChecked());
    auto *sansAction = dock->findChild<QAction *>(QStringLiteral("NddMarkdownSansReadingFont"));
    QVERIFY(sansAction);
    QVERIFY(sansAction->isChecked());
    QCOMPARE(second.window.dockWidgetArea(dock), Qt::LeftDockWidgetArea);
}

void PreviewControllerDocumentIdentityTest::unsavedLargeBufferTriggersProtection()
{
    QMainWindow window;
    auto *editor = new QTextEdit(&window);
    window.setCentralWidget(editor);
    TestHostAdapter adapter(editor);
    adapter.simulatedCharCount = 1000000;
    PreviewController controller(&window, &adapter);
    auto *dock = window.findChild<MarkdownPreviewDock *>();
    QVERIFY(dock);
    auto *dockExportAction = dock->findChild<QAction *>(QStringLiteral("NddMarkdownDockExportHtml"));
    QVERIFY(dockExportAction);
    QVERIFY(dockExportAction->isEnabled());
    window.resize(900, 600);
    window.show();
    dock->show();
    QCoreApplication::processEvents();
    QTRY_COMPARE_WITH_TIMEOUT(controller.previewStatus().state, PreviewState::Ready, 1200);
    QVERIFY(controller.previewStatus().performanceProtected);
    QVERIFY(controller.previewStatus().protectionReason.contains(QStringLiteral("100 万字符")));
    QCOMPARE(adapter.refreshCount(), 0);
    editor->setPlainText(QStringLiteral("# Updated"));
    QCOMPARE(controller.previewStatus().state, PreviewState::Paused);
    QTest::qWait(450);
    QCOMPARE(adapter.refreshCount(), 0);
    QMetaObject::invokeMethod(&controller, "renderNow", Qt::DirectConnection);
    QCOMPARE(adapter.refreshCount(), 1);
    QVERIFY(dockExportAction->isEnabled());
}

void PreviewControllerDocumentIdentityTest::automaticProtectionRechecksSizeAfterDebounce()
{
    QMainWindow window;
    auto *editor = new QTextEdit(&window);
    window.setCentralWidget(editor);
    TestHostAdapter adapter(editor);
    adapter.simulatedCharCount = 999999;
    PreviewController controller(&window, &adapter);
    window.show();
    window.findChild<MarkdownPreviewDock *>()->show();
    QVERIFY(QMetaObject::invokeMethod(&controller, "renderNow", Qt::DirectConnection));
    QVERIFY(!controller.previewStatus().performanceProtected);

    const int initialRequests = adapter.countRequests;
    adapter.simulatedCharCount = 1000000;
    for (int i = 0; i < 5; ++i) {
        editor->append(QString::number(i));
    }
    QCOMPARE(adapter.countRequests, initialRequests);
    QTRY_COMPARE_WITH_TIMEOUT(controller.previewStatus().state, PreviewState::Paused, 1200);
    QCOMPARE(adapter.countRequests, initialRequests + 1);
    QCOMPARE(adapter.refreshCount(), 0);

    adapter.simulatedCharCount = 999999;
    editor->clear();
    QCOMPARE(adapter.countRequests, initialRequests + 1);
    QTRY_COMPARE_WITH_TIMEOUT(controller.previewStatus().state, PreviewState::Ready, 1200);
    QVERIFY(!controller.previewStatus().performanceProtected);
    QCOMPARE(adapter.refreshCount(), 1);
}

void PreviewControllerDocumentIdentityTest::manualRefreshRechecksBufferSize()
{
    QMainWindow window;
    auto *editor = new QTextEdit(&window);
    TestHostAdapter adapter(editor);
    adapter.simulatedCharCount = 0;
    PreviewController controller(&window, &adapter);
    controller.setRefreshMode(RefreshMode::Manual);
    const int initialRequests = adapter.countRequests;
    adapter.simulatedCharCount = 1000000;
    editor->append(QStringLiteral("large"));
    QCOMPARE(adapter.countRequests, initialRequests);
    QVERIFY(QMetaObject::invokeMethod(&controller, "renderNow", Qt::DirectConnection));
    QVERIFY(controller.previewStatus().performanceProtected);

    adapter.simulatedCharCount = 999999;
    editor->clear();
    QVERIFY(QMetaObject::invokeMethod(&controller, "renderNow", Qt::DirectConnection));
    QVERIFY(!controller.previewStatus().performanceProtected);
    QCOMPARE(controller.previewStatus().mode, RefreshMode::Manual);
}

void PreviewControllerDocumentIdentityTest::bufferThresholdCountsUnicodeScalars()
{
    QMainWindow window;
    auto *editor = new QTextEdit(&window);
    TestHostAdapter adapter(editor);
    PreviewController controller(&window, &adapter);
    controller.setRefreshMode(RefreshMode::Manual);

    // A supplementary character is one scalar but occupies two UTF-16 units.
    adapter.simulatedSource = QString(999998, QLatin1Char('a')) + QStringLiteral("\U0001F600");
    QCOMPARE(adapter.simulatedSource.size(), 1000000);
    QVERIFY(QMetaObject::invokeMethod(&controller, "renderNow", Qt::DirectConnection));
    QVERIFY(!controller.previewStatus().performanceProtected);
    adapter.simulatedSource += QLatin1Char('b');
    QVERIFY(QMetaObject::invokeMethod(&controller, "renderNow", Qt::DirectConnection));
    QVERIFY(controller.previewStatus().performanceProtected);
    QVERIFY(controller.previewStatus().protectionReason.contains(QStringLiteral("100 万字符")));
}

void PreviewControllerDocumentIdentityTest::editorClosedDuringSizeCheckCancelsRender()
{
    QMainWindow window;
    auto *editor = new QTextEdit(&window);
    window.setCentralWidget(editor);
    TestHostAdapter adapter(editor);
    PreviewController controller(&window, &adapter);
    window.show();
    window.findChild<MarkdownPreviewDock *>()->show();
    adapter.simulatedCharCount = 1000000;
    adapter.onCount = [editor]() { delete editor; };
    QVERIFY(QMetaObject::invokeMethod(&controller, "renderScheduled", Qt::DirectConnection));
    const PreviewStatus status = controller.previewStatus();
    QCOMPARE(status.state, PreviewState::NoDocument);
    QVERIFY(!status.performanceProtected);
    QVERIFY(!status.displayedEditor);
    QCOMPARE(adapter.refreshCount(), 0);
}

void PreviewControllerDocumentIdentityTest::oversizedFilesRequireConsent()
{
    QTemporaryDir dir;
    QFile file(dir.filePath(QStringLiteral("huge.md")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(file.resize(10 * 1024 * 1024 + 1));
    file.close();

    Fixture f;
    auto *large = new QsciScintilla(file.fileName(), QStringLiteral("# Large"));
    f.tabs.addTab(large, QStringLiteral("Large"));
    f.dock()->show();
    QTRY_COMPARE(f.controller.previewStatus().state, PreviewState::Paused);
    QVERIFY(f.controller.previewStatus().protectionReason.contains(QStringLiteral("10 MiB")));
    auto *placeholder = f.dock()->findChild<QTextBrowser *>(QStringLiteral("NddMarkdownPreviewBrowser"));
    QVERIFY(placeholder && placeholder->toPlainText().contains(QStringLiteral("超大文档")));
    QVERIFY(QMetaObject::invokeMethod(&f.controller, "renderScheduled", Qt::DirectConnection));
    QCOMPARE(large->renderCount(), 0);
    QVERIFY(!f.window.findChild<QDialog *>(QStringLiteral("NddMarkdownLoadPrompt")));

    // A hidden export must not bypass consent or accidentally show host output.
    f.dock()->hide();
    QByteArray html;
    QString path;
    QVERIFY(!f.controller.currentHtmlSnapshot(&html, &path));
    QVERIFY(html.isEmpty());
    QVERIFY(!f.window.findChild<QDialog *>(QStringLiteral("NddMarkdownLoadPrompt")));
    QVERIFY(QMetaObject::invokeMethod(&f.controller, "exportCurrentHtml", Qt::DirectConnection));
    QPointer<QDialog> prompt = f.window.findChild<QDialog *>(QStringLiteral("NddMarkdownLoadPrompt"));
    QVERIFY(prompt && prompt->isVisible());
    auto *button = prompt->findChild<QPushButton *>(QStringLiteral("NddMarkdownConfirmLoad"));
    QVERIFY(button && button->text().contains(QStringLiteral("导出")));
    QTest::keyClick(prompt, Qt::Key_Return);
    QTRY_VERIFY(!prompt);
    QCOMPARE(large->renderCount(), 0);

    // The fake editor has no accessible source. The host fallback must not run.
    f.renderNow();
    prompt = f.window.findChild<QDialog *>(QStringLiteral("NddMarkdownLoadPrompt"));
    QVERIFY(prompt);
    prompt->findChild<QPushButton *>(QStringLiteral("NddMarkdownConfirmLoad"))->click();
    QTRY_COMPARE(f.controller.previewStatus().state, PreviewState::Failed);
    QCOMPARE(large->renderCount(), 0);
    QVERIFY(f.controller.previewStatus().error.contains(QStringLiteral("直接读取")));
    QVERIFY(!f.controller.previewStatus().displayedEditor);
}

void PreviewControllerDocumentIdentityTest::oversizedExportSavesOnlyAfterConfirmation()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QMainWindow window;
    auto *editor = new QTextEdit(&window);
    window.setCentralWidget(editor);
    TestHostAdapter adapter(editor);
    adapter.path = dir.filePath(QStringLiteral("export.md"));
    adapter.simulatedCharCount = 10000001;
    PreviewController controller(&window, &adapter);
    window.show();
    auto *dock = window.findChild<MarkdownPreviewDock *>();
    QVERIFY(dock && !dock->isVisible());
    QVERIFY(QMetaObject::invokeMethod(&controller, "exportCurrentHtml", Qt::DirectConnection));
    QPointer<QDialog> prompt = window.findChild<QDialog *>(QStringLiteral("NddMarkdownLoadPrompt"));
    QVERIFY(prompt && prompt->isVisible());
    QCOMPARE(adapter.ensureCount, 0);

    // Drive the real offscreen save dialog, including its nested event loop.
    QFile html(dir.filePath(QStringLiteral("export.html")));
    QTimer acceptSave;
    connect(&acceptSave, &QTimer::timeout, &window, [&]() {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog || dialog == prompt)
            return;
        acceptSave.stop();
        auto *save = qobject_cast<QFileDialog *>(dialog);
        if (save && QFileInfo(save->selectedFiles().value(0)) == QFileInfo(html))
            dialog->accept();
        else
            dialog->reject();
    });
    acceptSave.start(50);
    prompt->findChild<QPushButton *>(QStringLiteral("NddMarkdownConfirmLoad"))->click();
    QTRY_VERIFY(html.exists());
    QVERIFY(html.open(QIODevice::ReadOnly));
    QVERIFY(html.readAll().contains("Injected adapter"));
    QCOMPARE(adapter.directCount, 1);
    QVERIFY(!dock->isVisible());
}

void PreviewControllerDocumentIdentityTest::oversizedBufferConfirmationFollowsDocument()
{
    QMainWindow window;
    auto *editor = new QTextEdit(&window);
    window.setCentralWidget(editor);
    TestHostAdapter adapter(editor);
    adapter.simulatedCharCount = 10000001;
    PreviewController controller(&window, &adapter);
    auto *dock = window.findChild<MarkdownPreviewDock *>();
    window.show();
    dock->show();
    QTRY_COMPARE(controller.previewStatus().state, PreviewState::Paused);
    QVERIFY(controller.previewStatus().protectionReason.contains(QStringLiteral("1,000 万")));
    QVERIFY(QMetaObject::invokeMethod(&controller, "renderScheduled", Qt::DirectConnection));
    QCOMPARE(adapter.ensureCount, 0);
    QVERIFY(!window.findChild<QDialog *>(QStringLiteral("NddMarkdownLoadPrompt")));

    const auto refresh = [&] { return QMetaObject::invokeMethod(&controller, "renderNow", Qt::DirectConnection); };
    QVERIFY(refresh());
    QPointer<QDialog> prompt = window.findChild<QDialog *>(QStringLiteral("NddMarkdownLoadPrompt"));
    QVERIFY(prompt && prompt->isVisible());
    auto *buttons = prompt->findChild<QDialogButtonBox *>();
    QVERIFY(buttons && buttons->button(QDialogButtonBox::Cancel));
    QVERIFY(buttons->button(QDialogButtonBox::Cancel)->isDefault());
    QVERIFY(refresh());
    QCOMPARE(window.findChildren<QDialog *>(QStringLiteral("NddMarkdownLoadPrompt")).size(), 1);
    editor->append(QStringLiteral("edit before confirmation"));
    QTRY_VERIFY(!prompt);
    QCOMPARE(adapter.ensureCount, 0);

    QVERIFY(refresh());
    prompt = window.findChild<QDialog *>(QStringLiteral("NddMarkdownLoadPrompt"));
    QVERIFY(prompt);
    auto *load = prompt->findChild<QPushButton *>(QStringLiteral("NddMarkdownConfirmLoad"));
    QVERIFY(load);
    load->click();
    QTRY_COMPARE(controller.previewStatus().state, PreviewState::Ready);
    QCOMPARE(adapter.directCount, 1);
    QTRY_VERIFY(!prompt);
    QByteArray html;
    QString path;
    QVERIFY(controller.currentHtmlSnapshot(&html, &path));
    QCOMPARE(adapter.ensureCount, 1);

    // Later edits stay paused. A manual update of the same large file does
    // not need another confirmation while its preview remains in the cache.
    editor->append(QStringLiteral("manual update"));
    QCOMPARE(controller.previewStatus().state, PreviewState::Paused);
    QVERIFY(QMetaObject::invokeMethod(&controller, "renderScheduled", Qt::DirectConnection));
    QCOMPARE(adapter.refreshCount(), 0);
    QVERIFY(refresh());
    QCOMPARE(adapter.refreshCount(), 1);
    QVERIFY(!window.findChild<QDialog *>(QStringLiteral("NddMarkdownLoadPrompt")));

    adapter.simulatedCharCount = 100;
    editor->clear();
    QTRY_COMPARE_WITH_TIMEOUT(controller.previewStatus().state, PreviewState::Ready, 1600);
    QVERIFY(!controller.previewStatus().performanceProtected);
    adapter.simulatedCharCount = 10000001;
    editor->append(QStringLiteral("huge again"));
    QVERIFY(refresh());
    prompt = window.findChild<QDialog *>(QStringLiteral("NddMarkdownLoadPrompt"));
    QVERIFY(prompt);
    delete editor;
    QTRY_VERIFY(!prompt);
    QCOMPARE(controller.previewStatus().state, PreviewState::NoDocument);
}

void PreviewControllerDocumentIdentityTest::oversizedBufferCutoffAndSaveAs()
{
    QMainWindow window;
    auto *editor = new QTextEdit(&window);
    window.setCentralWidget(editor);
    TestHostAdapter adapter(editor);
    adapter.simulatedCharCount = 10000000;
    PreviewController controller(&window, &adapter);
    auto *dock = window.findChild<MarkdownPreviewDock *>();
    window.show();
    dock->show();
    QTRY_COMPARE(controller.previewStatus().state, PreviewState::Ready);
    QCOMPARE(adapter.ensureCount, 1);
    QCOMPARE(adapter.directCount, 0);

    adapter.simulatedCharCount++;
    editor->append(QStringLiteral("x"));
    const auto refresh = [&] { return QMetaObject::invokeMethod(&controller, "renderNow", Qt::DirectConnection); };
    QVERIFY(refresh());
    QPointer<QDialog> prompt = window.findChild<QDialog *>(QStringLiteral("NddMarkdownLoadPrompt"));
    QVERIFY(prompt && prompt->windowTitle().contains(QStringLiteral("injected.md")));
    QCOMPARE(adapter.ensureCount, 1);
    auto *status = dock->findChild<QLabel *>(QStringLiteral("NddMarkdownPreviewStatusLabel"));
    QVERIFY(status && status->text().contains(QStringLiteral("旧快照")));
    prompt->findChild<QPushButton *>(QStringLiteral("NddMarkdownConfirmLoad"))->click();
    QTRY_VERIFY(!prompt);
    QCOMPARE(adapter.directCount, 1);

    adapter.path = QStringLiteral("/virtual/renamed.md");
    QVERIFY(refresh());
    prompt = window.findChild<QDialog *>(QStringLiteral("NddMarkdownLoadPrompt"));
    QVERIFY(prompt && prompt->windowTitle().contains(QStringLiteral("renamed.md")));
    prompt->reject();
    QTRY_VERIFY(!prompt);
    QCOMPARE(adapter.directCount, 1);
    QCOMPARE(controller.previewStatus().state, PreviewState::Paused);
}

void PreviewControllerDocumentIdentityTest::oversizedConsentDoesNotFollowTabs()
{
    Fixture f;
    QTemporaryDir dir;
    QFile file(dir.filePath(QStringLiteral("cutoff.md")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(file.resize(10 * 1024 * 1024));
    file.close();
    auto *first = new QsciScintilla(file.fileName(), QStringLiteral("# First"));
    auto *second = new QsciScintilla(QStringLiteral("second.md"), QStringLiteral("# Second"));
    f.tabs.addTab(first, QStringLiteral("First"));
    f.tabs.addTab(second, QStringLiteral("Second"));
    f.controller.setRefreshMode(RefreshMode::Manual);
    f.renderNow();
    QCOMPARE(first->renderCount(), 1);
    QVERIFY(!f.window.findChild<QDialog *>(QStringLiteral("NddMarkdownLoadPrompt")));
    QVERIFY(file.resize(10 * 1024 * 1024 + 1));
    first->edit(QStringLiteral("# Huge"));
    f.renderNow();
    QPointer<QDialog> prompt = f.window.findChild<QDialog *>(QStringLiteral("NddMarkdownLoadPrompt"));
    QVERIFY(prompt);
    QCOMPARE(f.controller.previewStatus().displayedEditor.data(), first);
    f.tabs.setCurrentWidget(second);
    // The active tab changed before its deferred signal has been delivered.
    prompt->findChild<QPushButton *>(QStringLiteral("NddMarkdownConfirmLoad"))->click();
    QTRY_VERIFY(!prompt);
    QCOMPARE(first->renderCount(), 1);
    QCOMPARE(second->renderCount(), 0);
    QCOMPARE(f.controller.previewStatus().activeEditor.data(), second);
    QVERIFY(!f.controller.previewStatus().displayedEditor);
}

QTEST_MAIN(PreviewControllerDocumentIdentityTest)

#include "preview_controller_document_identity_test.moc"
