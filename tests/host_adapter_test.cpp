#include "host_adapter.h"
#include "markdown_preview_dock.h"
#include "preview_controller.h"

#include <QAction>
#include <QMainWindow>
#include <QMenu>
#include <QSettings>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextEdit>
#include <QtTest>
#include <memory>

// QTextEdit supplies QAccessibleTextInterface without linking QScintilla.
// Mirror the typed self-connection installed by the Windows host.
class QsciScintilla final : public QTextEdit
{
    Q_OBJECT
public:
    int immediateRenders = 0;
public slots:
    void on_viewMarkdown()
    {
        connect(this, &QTextEdit::textChanged, this, &QsciScintilla::on_updataMarkdown);
        on_updataMarkdown();
    }

    void on_updataMarkdown() { ++immediateRenders; }
};

class HostAdapterTest final : public QObject
{
    Q_OBJECT
private slots:
    void manualModePreservesEditorConnections();
    void deferredDeletionKeepsReplacement();
    void sidebarPlacementLeavesHostActionsAlone();
    void sidebarWithOpenNativePreview();
};

void HostAdapterTest::manualModePreservesEditorConnections()
{
    QTemporaryDir settings;
    QVERIFY(settings.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    QMainWindow window;
    auto *tabs = new QTabWidget(&window);
    tabs->setObjectName(QStringLiteral("editTabWidget"));
    window.setCentralWidget(tabs);
    auto *editor = new QsciScintilla;
    editor->setProperty("filePath", QStringLiteral("demo.md"));
    editor->setPlainText(QStringLiteral("# 原文"));
    tabs->addTab(editor, QStringLiteral("demo.md"));

    int editorNotifications = 0;
    connect(editor, &QTextEdit::textChanged, editor, [&]() { ++editorNotifications; });
    PreviewController controller(&window);
    controller.setRefreshMode(RefreshMode::Manual);
    auto *dock = window.findChild<MarkdownPreviewDock *>();
    QVERIFY(dock);
    window.show();
    dock->show();
    QVERIFY(QMetaObject::invokeMethod(&controller, "renderNow"));
    auto *view = dock->findChild<QTextEdit *>(QStringLiteral("textEdit"));
    QVERIFY(view && view->isReadOnly());
    QCOMPARE(view->toPlainText(), QStringLiteral("原文"));
    QCOMPARE(view->document()->firstBlock().blockFormat().headingLevel(), 1);

    editor->setPlainText(QStringLiteral("# 修改"));
    QCoreApplication::processEvents();
    QCOMPARE(editorNotifications, 1);
    QCOMPARE(editor->immediateRenders, 0);
    QCOMPARE(view->toPlainText(), QStringLiteral("原文"));
    QVERIFY(QMetaObject::invokeMethod(&controller, "renderNow"));
    QCOMPARE(view->toPlainText(), QStringLiteral("修改"));
    dock->hide();
    editor->setPlainText(QStringLiteral("# 隐藏"));
    QCOMPARE(editorNotifications, 2);
    QCOMPARE(view->toPlainText(), QStringLiteral("修改"));
}

void HostAdapterTest::deferredDeletionKeepsReplacement()
{
    QsciScintilla editor;
    std::unique_ptr<HostAdapter> adapter(createNotepadHostAdapter(&editor));
    editor.setPlainText(QStringLiteral("**first**"));
    const auto first = adapter->ensurePreview(&editor);
    QVERIFY(first.isValid());
    QCOMPARE(first.source.text, editor.toPlainText());
    QPointer<QWidget> old = first.window;
    QVERIFY(adapter->releasePreview(&editor, nullptr));
    editor.setPlainText(QStringLiteral("**second**"));
    const auto replacement = adapter->ensurePreview(&editor);
    QVERIFY(replacement.isValid());
    QCOMPARE(replacement.source.text, editor.toPlainText());
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(!old);
    const auto reused = adapter->ensurePreview(&editor);
    QCOMPARE(reused.window, replacement.window);
    QVERIFY(!reused.rendered);
    QVERIFY(reused.source.text.isEmpty());
}

void HostAdapterTest::sidebarPlacementLeavesHostActionsAlone()
{
    QsciScintilla editor;
    std::unique_ptr<HostAdapter> adapter(createNotepadHostAdapter(&editor));
    QMenu menu(&editor);
    menu.addAction(QStringLiteral("Markdown 转 Html"));
    menu.addAction(QStringLiteral("Export Markdown"));
    QCOMPARE(adapter->sidebarActionIndex(&menu, &editor), -1);
    auto *copy = menu.addAction(QStringLiteral("Copier"));
    copy->setObjectName(QStringLiteral("copy"));
    QCOMPARE(adapter->sidebarActionIndex(&menu, &editor), menu.actions().size());
    QAction *preview = menu.addAction(QStringLiteral("Markdown &View"));
    menu.addAction(QStringLiteral("Word count"));
    for (const auto &label : {QStringLiteral("Markdown &View"), QStringLiteral("Markdown Preview"),
                              QStringLiteral("预览 MarkDown"), QStringLiteral("Markdown 预览")}) {
        preview->setText(label);
        QCOMPARE(adapter->sidebarActionIndex(&menu, &editor), 4);
        QCOMPARE(preview->text(), label);
    }

    // The host's "mark with color" submenu also has the editor as its parent.
    QMenu colors(&editor);
    menu.addMenu(&colors);
    colors.addAction(QStringLiteral("Markdown"));
    QCOMPARE(adapter->sidebarActionIndex(&colors, &editor), -1);
}

void HostAdapterTest::sidebarWithOpenNativePreview()
{
    QsciScintilla editor;
    std::unique_ptr<HostAdapter> adapter(createNotepadHostAdapter(&editor));
    editor.setPlainText(QStringLiteral("# Sidebar"));
    auto *native = new QWidget(&editor, Qt::Window);
    native->setObjectName(QStringLiteral("MarkdownViewClass"));
    native->setAttribute(Qt::WA_DeleteOnClose);
    auto *text = new QTextEdit(native);
    text->setObjectName(QStringLiteral("textEdit"));
    text->setPlainText(QStringLiteral("Native"));
    native->show();
    auto sidebar = adapter->ensureDirectPreview(&editor);
    QVERIFY(sidebar.isValid());
    QCOMPARE(sidebar.textEdit->toPlainText(), QStringLiteral("Sidebar"));
    QCOMPARE(text->toPlainText(), QStringLiteral("Native"));
    QCOMPARE(native->parentWidget(), &editor);
    QVERIFY(native->isVisible());
    QPointer<QWidget> guard(native);
    native->close();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(guard.isNull());
    editor.setPlainText(QStringLiteral("Updated"));
    QVERIFY(adapter->refreshPreview(&editor, sidebar));
    QCOMPARE(sidebar.textEdit->toPlainText(), QStringLiteral("Updated"));
    QCOMPARE(editor.immediateRenders, 0);
}

QTEST_MAIN(HostAdapterTest)
#include "host_adapter_test.moc"
