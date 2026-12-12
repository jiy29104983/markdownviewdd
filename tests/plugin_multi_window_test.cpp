#include "markdown_preview_dock.h"
#include "ndd_plugin_api.h"
#include "preview_controller.h"

#include <QAbstractScrollArea>
#include <QAction>
#include <QByteArray>
#include <QCoreApplication>
#include <QEvent>
#include <QMainWindow>
#include <QMenu>
#include <QRegularExpression>
#include <QMenuBar>
#include <QPointer>
#include <QSettings>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTextEdit>
#include <QVBoxLayout>
#include <QtTest>

#include <memory>

extern "C" {
bool NDD_PROC_IDENTIFY(NDD_PROC_DATA *data);
int NDD_PROC_MAIN(QWidget *notepad,
                  const QString &pluginFilePath,
                  NddGetCurrentEditor getCurrentEditor,
                  NddHostCallback hostCallback,
                  NDD_PROC_DATA *data);
}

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
    }

    bool refuseRefresh = false;

    int renderCount() const
    {
        return m_renderCount;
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
        if (m_textEdit && !refuseRefresh) {
            m_textEdit->setMarkdown(m_markdown);
        }
    }

private:
    QString m_markdown;
    QPointer<QWidget> m_preview;
    QPointer<QTextEdit> m_textEdit;
    int m_renderCount = 0;
};

namespace {
struct HostFixture
{
    QMainWindow window;
    QTabWidget tabs;
    QMenu *rootMenu = nullptr;
    QsciScintilla *editor = nullptr;

    HostFixture(const QString &title,
                const QString &filePath,
                const QString &markdown)
    {
        tabs.setObjectName(QStringLiteral("editTabWidget"));
        window.setCentralWidget(&tabs);
        rootMenu = window.menuBar()->addMenu(title);
        editor = new QsciScintilla(filePath, markdown);
        tabs.addTab(editor, title);
        tabs.setCurrentWidget(editor);
        window.resize(720, 480);
        window.show();
        QCoreApplication::processEvents();
    }

    int initialize()
    {
        NDD_PROC_DATA data;
        data.rootMenu = rootMenu;
        return NDD_PROC_MAIN(
            &window, QStringLiteral("markdownviewdd.dll"),
            [](QWidget *) -> QsciScintilla * { return nullptr; },
            [](QWidget *, int, void *) { return false; }, &data);
    }

    PreviewController *controller() const
    {
        return window.findChild<PreviewController *>(
            QString(), Qt::FindDirectChildrenOnly);
    }

    MarkdownPreviewDock *dock() const
    {
        return window.findChild<MarkdownPreviewDock *>(
            QString(), Qt::FindDirectChildrenOnly);
    }

    QAction *action(const QString &text) const
    {
        for (QAction *candidate : rootMenu->findChildren<QAction *>()) {
            if (candidate && candidate->text().remove(QRegularExpression(QStringLiteral("\\(&.\\)"))) == text) {
                return candidate;
            }
        }
        return nullptr;
    }

    void render()
    {
        QAction *toggleAction = action(QStringLiteral("显示预览"));
        QAction *refreshAction = action(QStringLiteral("立即刷新"));
        QVERIFY(toggleAction);
        QVERIFY(refreshAction);
        toggleAction->setChecked(true);
        QCoreApplication::processEvents();
        refreshAction->trigger();
        QCoreApplication::processEvents();
    }
};
}

class PluginMultiWindowTest final : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void initializesAndOperatesEachHostWindowIndependently();
    void repeatedInitializationIsIdempotent();
    void hostPreviewFallbackPreservesEditorCallbacks();
    void closingOneWindowKeepsTheOtherControllerAlive();
    void contextMenuOnlyHandlesItsOwnWindow();
    void contextMenuKeepsHostCommandsAndRejectsStaleTabs();
    void fallbackKeepsExistingHostWindowIndependent();
    void directPreviewNeverUsesFallback();
    void filePathChangeOnlyUpdatesOwningWindow();
    void refreshModesAndContextMenusAreWindowLocal();

private:
    std::unique_ptr<QTemporaryDir> m_settingsDir;
};

void PluginMultiWindowTest::init()
{
    m_settingsDir.reset(new QTemporaryDir);
    QVERIFY(m_settingsDir->isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir->path());
}

void PluginMultiWindowTest::initializesAndOperatesEachHostWindowIndependently()
{
    HostFixture first(QStringLiteral("First"), QStringLiteral("first.md"),
                      QStringLiteral("# First window"));
    HostFixture second(QStringLiteral("Second"), QStringLiteral("second.md"),
                       QStringLiteral("# Second window"));

    QCOMPARE(first.initialize(), 0);
    QCOMPARE(second.initialize(), 0);
    QVERIFY(first.controller());
    QVERIFY(second.controller());
    QVERIFY(first.controller() != second.controller());
    QCOMPARE(first.window.findChildren<PreviewController *>(
                 QString(), Qt::FindDirectChildrenOnly).size(), 1);
    QCOMPARE(second.window.findChildren<PreviewController *>(
                 QString(), Qt::FindDirectChildrenOnly).size(), 1);

    QAction *firstToggle = first.action(QStringLiteral("显示预览"));
    QAction *secondToggle = second.action(QStringLiteral("显示预览"));
    QVERIFY(firstToggle);
    QVERIFY(secondToggle);
    QCOMPARE(firstToggle->shortcut(), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_M));
    QCOMPARE(secondToggle->shortcut(), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_M));
    QCOMPARE(firstToggle->shortcutContext(), Qt::WindowShortcut);
    QCOMPARE(secondToggle->shortcutContext(), Qt::WindowShortcut);

    first.render();
    QVERIFY(first.dock()->isVisible());
    QVERIFY(second.dock()->isHidden());
    QCOMPARE(first.editor->renderCount(), 1);
    QCOMPARE(second.editor->renderCount(), 0);

    QByteArray firstHtml;
    QByteArray secondHtml;
    QString firstPath;
    QString secondPath;
    QVERIFY(first.controller()->currentHtmlSnapshot(&firstHtml, &firstPath));
    QVERIFY(firstHtml.contains("First window"));
    QCOMPARE(firstPath, QStringLiteral("first.md"));

    second.render();
    QVERIFY(second.controller()->currentHtmlSnapshot(&secondHtml, &secondPath));
    QVERIFY(secondHtml.contains("Second window"));
    QVERIFY(!secondHtml.contains("First window"));
    QCOMPARE(secondPath, QStringLiteral("second.md"));
    QCOMPARE(first.editor->renderCount(), 1);
    QCOMPARE(second.editor->renderCount(), 1);
}

void PluginMultiWindowTest::hostPreviewFallbackPreservesEditorCallbacks()
{
    int changes = 0;
    HostFixture host(QStringLiteral("Legacy"), QStringLiteral("legacy.md"),
                     QStringLiteral("# Host preview"));
    connect(host.editor, &QsciScintilla::textChanged, host.editor, [&]() { ++changes; });
    QCOMPARE(host.initialize(), 0);
    host.render();
    QCOMPARE(host.editor->renderCount(), 1);
    emit host.editor->textChanged();
    host.dock()->hide();
    emit host.editor->textChanged();
    QCOMPARE(changes, 2);
}

void PluginMultiWindowTest::repeatedInitializationIsIdempotent()
{
    HostFixture fixture(QStringLiteral("Repeated"), QStringLiteral("repeat.md"),
                        QStringLiteral("# Repeat"));

    QCOMPARE(fixture.initialize(), 0);
    PreviewController *controller = fixture.controller();
    QVERIFY(controller);
    const int actionCount = fixture.rootMenu->actions().size();

    QCOMPARE(fixture.initialize(), 0);
    QCOMPARE(fixture.controller(), controller);
    QCOMPARE(fixture.rootMenu->actions().size(), actionCount);
    QCOMPARE(fixture.window.findChildren<MarkdownPreviewDock *>(
                 QString(), Qt::FindDirectChildrenOnly).size(), 1);
}

void PluginMultiWindowTest::closingOneWindowKeepsTheOtherControllerAlive()
{
    auto *first = new HostFixture(QStringLiteral("First"), QStringLiteral("first.md"),
                                  QStringLiteral("# First"));
    HostFixture second(QStringLiteral("Second"), QStringLiteral("second.md"),
                       QStringLiteral("# Second survives"));
    QCOMPARE(first->initialize(), 0);
    QCOMPARE(second.initialize(), 0);
    QPointer<PreviewController> firstController = first->controller();
    QPointer<PreviewController> secondController = second.controller();
    QVERIFY(firstController);
    QVERIFY(secondController);

    delete first;
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(firstController.isNull());
    QVERIFY(secondController);

    second.render();
    QCOMPARE(second.editor->renderCount(), 1);

    QByteArray html;
    QString path;
    QVERIFY(secondController->currentHtmlSnapshot(&html, &path));
    QVERIFY(html.contains("Second survives"));
    QCOMPARE(path, QStringLiteral("second.md"));
}

void PluginMultiWindowTest::contextMenuOnlyHandlesItsOwnWindow()
{
    HostFixture first(QStringLiteral("First"), QStringLiteral("first.md"),
                      QStringLiteral("# First context"));
    HostFixture second(QStringLiteral("Second"), QStringLiteral("second.md"),
                       QStringLiteral("# Second context"));
    QCOMPARE(first.initialize(), 0);
    QCOMPARE(second.initialize(), 0);

    QMenu firstContext(first.editor);
    QAction *firstNativeAction = firstContext.addAction(QStringLiteral("Markdown Preview"));
    connect(firstNativeAction, &QAction::triggered,
            first.editor, &QsciScintilla::on_viewMarkdown);
    QEvent firstShow(QEvent::Show);
    QCoreApplication::sendEvent(&firstContext, &firstShow);
    QCOMPARE(firstNativeAction->text(), QStringLiteral("Markdown Preview"));
    auto *firstSidebar = firstContext.findChild<QAction *>(QStringLiteral("NddMarkdownPreviewInSidebar"));
    QVERIFY(firstSidebar);
    firstSidebar->trigger();

    QTRY_VERIFY_WITH_TIMEOUT(first.dock()->isVisible(), 1000);
    QTRY_COMPARE_WITH_TIMEOUT(first.editor->renderCount(), 1, 1500);
    QVERIFY(second.dock()->isHidden());
    QCOMPARE(second.editor->renderCount(), 0);

    QMenu secondContext(second.editor);
    QAction *secondNativeAction = secondContext.addAction(QStringLiteral("Markdown Preview"));
    connect(secondNativeAction, &QAction::triggered,
            second.editor, &QsciScintilla::on_viewMarkdown);
    QEvent secondShow(QEvent::Show);
    QCoreApplication::sendEvent(&secondContext, &secondShow);
    QCOMPARE(secondNativeAction->text(), QStringLiteral("Markdown Preview"));
    auto *secondSidebar = secondContext.findChild<QAction *>(QStringLiteral("NddMarkdownPreviewInSidebar"));
    QVERIFY(secondSidebar);
    secondSidebar->trigger();

    QTRY_COMPARE_WITH_TIMEOUT(second.editor->renderCount(), 1, 1500);
    QCOMPARE(first.editor->renderCount(), 1);
}

void PluginMultiWindowTest::contextMenuKeepsHostCommandsAndRejectsStaleTabs()
{
    HostFixture host(QStringLiteral("Window"), QStringLiteral("first.md"), QStringLiteral("# One"));
    QCOMPARE(host.initialize(), 0);
    QMenu context(host.editor);
    auto *native = context.addAction(QStringLiteral("Markdown 预览"));
    native->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_M));
    connect(native, &QAction::triggered, host.editor, &QsciScintilla::on_viewMarkdown);
    int conversions = 0;
    auto *convert = context.addAction(QStringLiteral("Markdown 转 Html"));
    connect(convert, &QAction::triggered, host.editor, [&]() { ++conversions; });

    context.popup(host.editor->mapToGlobal(QPoint(10, 10)));
    QTRY_VERIFY(context.isVisible());
    auto *sidebar = context.findChild<QAction *>(QStringLiteral("NddMarkdownPreviewInSidebar"));
    QVERIFY(sidebar);
    QCOMPARE(context.actions(), QList<QAction *>({native, sidebar, convert}));
    QCOMPARE(sidebar->text(), QStringLiteral("在侧边栏预览 Markdown"));
    QVERIFY(sidebar->shortcut().isEmpty());
    QCOMPARE(native->text(), QStringLiteral("Markdown 预览"));
    QCOMPARE(native->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_M));
    QCOMPARE(convert->text(), QStringLiteral("Markdown 转 Html"));
    QVERIFY(context.rect().contains(context.actionGeometry(convert)));
    context.hide();
    QEvent show(QEvent::Show);
    QCoreApplication::sendEvent(&context, &show);
    QCOMPARE(context.actions().size(), 3);
    native->trigger();
    convert->trigger();
    QCOMPARE(host.editor->renderCount(), 1);
    QCOMPARE(conversions, 1);
    QVERIFY(host.dock()->isHidden());

    QMenu tools(&host.window);
    tools.addAction(QStringLiteral("Markdown Preview"));
    QCoreApplication::sendEvent(&tools, &show);
    QCOMPARE(tools.actions().size(), 1);
    host.editor->setProperty("filePath", QStringLiteral("replacement.md"));
    sidebar->trigger();
    QVERIFY(host.dock()->isHidden());
    host.editor->setProperty("filePath", QStringLiteral("first.md"));
    auto *next = new QsciScintilla(QStringLiteral("second.md"), QStringLiteral("# Two"));
    host.tabs.addTab(next, QStringLiteral("Two"));
    host.tabs.setCurrentWidget(next);
    sidebar->trigger();
    QVERIFY(host.dock()->isHidden());
    QMenu translated(next);
    translated.addAction(QStringLiteral("Copier"))->setObjectName(QStringLiteral("copy"));
    QCoreApplication::sendEvent(&translated, &show);
    auto *translatedSidebar = translated.findChild<QAction *>(QStringLiteral("NddMarkdownPreviewInSidebar"));
    QVERIFY(translatedSidebar);
    translatedSidebar->trigger();
    QTRY_COMPARE(next->renderCount(), 1);
    QCOMPARE(host.editor->renderCount(), 1);
}

void PluginMultiWindowTest::fallbackKeepsExistingHostWindowIndependent()
{
    HostFixture host(QStringLiteral("Fallback"), QStringLiteral("first.md"), QStringLiteral("# Shared"));
    QCOMPARE(host.initialize(), 0);
    host.editor->on_viewMarkdown();
    QPointer<QWidget> native = host.editor->findChild<QWidget *>(QStringLiteral("MarkdownViewClass"));
    QVERIFY(native);
    native->setWindowFlag(Qt::Window);
    native->setAttribute(Qt::WA_DeleteOnClose);
    native->show();
    auto *text = native->findChild<QTextEdit *>(QStringLiteral("textEdit"));
    const int nativeRevision = text->document()->revision();

    host.render();
    auto *sidebar = host.dock()->findChild<QTextEdit *>(QStringLiteral("textEdit"));
    QVERIFY(sidebar && sidebar->isReadOnly() && sidebar->document() != text->document());
    QCOMPARE(sidebar->toPlainText(), QStringLiteral("Shared"));
    QVERIFY(text->document()->revision() != nativeRevision);
    QCOMPARE(native->parentWidget(), host.editor);
    QVERIFY(native->isVisible());
    const auto base = sidebar->document()->baseUrl();
    QVERIFY(base.isLocalFile());
    host.render();
    QVERIFY(native->isVisible());
    QCOMPARE(sidebar->document()->baseUrl(), base);
    QCOMPARE(host.controller()->previewStatus().state, PreviewState::Ready);
    host.editor->refuseRefresh = true;
    host.render();
    QCOMPARE(host.controller()->previewStatus().state, PreviewState::Failed);
    QCOMPARE(sidebar->toPlainText(), QStringLiteral("Shared"));
    host.editor->refuseRefresh = false;
    host.dock()->close();
    QVERIFY(native->isVisible());
    host.dock()->show();
    native->close();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(!native);
    QVERIFY(host.dock()->isVisible());
    QCOMPARE(sidebar->toPlainText(), QStringLiteral("Shared"));
    host.render();
    QCOMPARE(host.controller()->previewStatus().state, PreviewState::Ready);
}

void PluginMultiWindowTest::directPreviewNeverUsesFallback()
{
    HostFixture host(QStringLiteral("Large"), QStringLiteral("large.md"), QStringLiteral("# Large"));
    std::unique_ptr<HostAdapter> adapter(createNotepadHostAdapter(&host.window));
    const auto direct = adapter->ensureDirectPreview(host.editor);
    QVERIFY(!direct.isValid() && !direct.error.isEmpty());
    QCOMPARE(host.editor->renderCount(), 0);
    host.editor->on_viewMarkdown();
    host.editor->refuseRefresh = true;
    const auto stale = adapter->ensurePreview(host.editor);
    QVERIFY(!stale.isValid() && !stale.error.isEmpty());
    host.editor->refuseRefresh = false;
    const auto fallback = adapter->ensurePreview(host.editor);
    QVERIFY(fallback.isValid());
    const int renders = host.editor->renderCount();
    const auto blocked = adapter->ensureDirectPreview(host.editor);
    QVERIFY(!blocked.isValid() && !blocked.error.isEmpty());
    QCOMPARE(host.editor->renderCount(), renders);
    QCOMPARE(adapter->ensurePreview(host.editor).window, fallback.window);
    auto *native = host.editor->findChild<QWidget *>(QStringLiteral("MarkdownViewClass"));
    QVERIFY(native);
    QPointer<QWidget> nativeGuard(native);
    QVERIFY(adapter->releasePreview(host.editor, nullptr));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(nativeGuard);
}

void PluginMultiWindowTest::filePathChangeOnlyUpdatesOwningWindow()
{
    HostFixture first(QStringLiteral("First"), QStringLiteral("first.md"),
                      QStringLiteral("# First path"));
    HostFixture second(QStringLiteral("Second"), QStringLiteral("second.md"),
                       QStringLiteral("# Second path"));
    QCOMPARE(first.initialize(), 0);
    QCOMPARE(second.initialize(), 0);
    first.render();
    second.render();

    QAction *firstExport = first.action(QStringLiteral("导出 HTML…"));
    QAction *secondExport = second.action(QStringLiteral("导出 HTML…"));
    QVERIFY(firstExport);
    QVERIFY(secondExport);
    QVERIFY(firstExport->isEnabled());
    QVERIFY(secondExport->isEnabled());

    first.editor->setProperty("filePath", QStringLiteral("renamed.txt"));
    QTRY_VERIFY_WITH_TIMEOUT(!firstExport->isEnabled(), 1000);
    QVERIFY(secondExport->isEnabled());
    QCOMPARE(second.editor->renderCount(), 1);

    QByteArray html;
    QString path;
    QVERIFY(second.controller()->currentHtmlSnapshot(&html, &path));
    QCOMPARE(path, QStringLiteral("second.md"));
    QVERIFY(html.contains("Second path"));
}

void PluginMultiWindowTest::refreshModesAndContextMenusAreWindowLocal()
{
    HostFixture first(QStringLiteral("First"), QStringLiteral("first.md"), QStringLiteral("# First"));
    HostFixture second(QStringLiteral("Second"), QStringLiteral("second.md"), QStringLiteral("# Second"));
    QCOMPARE(first.initialize(), 0);
    QCOMPARE(second.initialize(), 0);
    first.action(QStringLiteral("手动刷新"))->trigger();
    QCOMPARE(first.controller()->previewStatus().mode, RefreshMode::Manual);
    QCOMPARE(second.controller()->previewStatus().mode, RefreshMode::Automatic);
    QVERIFY(first.dock()->findChild<QAction *>(QStringLiteral("NddMarkdownManualMode"))->isChecked());
    QVERIFY(second.dock()->findChild<QAction *>(QStringLiteral("NddMarkdownAutomaticMode"))->isChecked());
    QMenu context(first.editor);
    QAction *native = context.addAction(QStringLiteral("Markdown Preview"));
    connect(native, &QAction::triggered, first.editor, &QsciScintilla::on_viewMarkdown);
    QEvent show(QEvent::Show);
    QCoreApplication::sendEvent(&context, &show);
    auto *sidebar = context.findChild<QAction *>(QStringLiteral("NddMarkdownPreviewInSidebar"));
    QVERIFY(sidebar);
    sidebar->trigger();
    second.action(QStringLiteral("显示预览"))->setChecked(true);
    QTRY_COMPARE_WITH_TIMEOUT(second.editor->renderCount(), 1, 1200);
    QCOMPARE(first.editor->renderCount(), 0);
    QVERIFY(first.dock()->isVisible());
    first.dock()->hide();
    first.dock()->show();
    QCOMPARE(first.initialize(), 0);
    QCOMPARE(first.controller()->previewStatus().mode, RefreshMode::Manual);
    QCOMPARE(first.editor->renderCount(), 0);
}

QTEST_MAIN(PluginMultiWindowTest)

#include "plugin_multi_window_test.moc"
