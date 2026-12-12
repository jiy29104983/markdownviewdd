#include "code_block_index.h"
#include "code_block_tools.h"
#include "document_style.h"
#include "host_adapter.h"
#include "markdown_preview_dock.h"
#include "preview_controller.h"
#include "preview_search.h"
#include "preview_theme.h"
#include <QAction>
#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QLabel>
#include <QWheelEvent>
#include <QDir>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenu>
#include <QScrollBar>
#include <QSettings>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextEdit>
#include <QTextLayout>
#include <QTextFrame>
#include <QTextTable>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtTest>
#include <memory>

namespace {
class CodeAdapter final : public HostAdapter
{
public:
    explicit CodeAdapter(QTabWidget *tabs) : tabs(tabs) {}
    struct Cache { QPointer<QWidget> window; QPointer<QTextEdit> preview; bool current = false; };
    QTabWidget *tabs;
    QHash<QWidget *, Cache> cache;
    int renders = 0;
    mutable int reads = 0;
    bool readable = true;
    bool failRefresh = false;
    std::function<void()> duringRead;
    QWidget *currentEditor() const override { return tabs->currentWidget(); }
    QMetaObject::Connection connectActiveEditorChanged(QObject *context, std::function<void()> fn) override
    { return QObject::connect(tabs, &QTabWidget::currentChanged, context, [fn]() { fn(); }); }
    QString filePath(QWidget *editor) const override { return editor->property("filePath").toString(); }
    bool isFilePathChangeEvent(QEvent *event) const override { return event->type() == QEvent::DynamicPropertyChange; }
    bool isEditorContextMenu(QMenu *, QWidget *) const override { return false; }
    bool isMarkdownContextAction(QAction *) const override { return false; }
    bool bridgeMarkdownContextAction(QAction *, QWidget *) override { return false; }
    PreviewResult ensurePreview(QWidget *editor) override
    {
        Cache &item = cache[editor];
        const bool created = !item.window;
        if (created) {
            item.window = new QWidget(editor);
            auto *layout = new QVBoxLayout(item.window);
            item.preview = new QTextEdit(item.window);
            item.preview->setReadOnly(true);
            layout->addWidget(item.preview);
            item.preview->setMarkdown(qobject_cast<QTextEdit *>(editor)->toPlainText());
            ++renders;
        }
        return {item.window, item.preview, QString(), 0, created};
    }
    bool refreshPreview(QWidget *editor, PreviewResult &) override
    {
        cache[editor].preview->setMarkdown(qobject_cast<QTextEdit *>(editor)->toPlainText());
        ++renders;
        return !failRefresh;
    }
    bool previewIsCurrent(QWidget *editor) const override { return cache.value(editor).current; }
    void setPreviewCurrent(QWidget *editor, bool current) override { cache[editor].current = current; }
    bool releasePreview(QWidget *editor, QString *) override
    {
        if (cache[editor].window) cache[editor].window->deleteLater();
        cache.remove(editor);
        return true;
    }
    SourceReadResult readSource(QWidget *editor) const override
    {
        ++reads;
        const QString text = qobject_cast<QTextEdit *>(editor)->toPlainText();
        if (duringRead) duringRead();
        return {text, readable ? QString() : QStringLiteral("源码读取不可用"), readable};
    }
};

struct Fixture
{
    QMainWindow window;
    QTabWidget *tabs = new QTabWidget(&window);
    CodeAdapter adapter{tabs};
    std::unique_ptr<PreviewController> controller;
    MarkdownPreviewDock *dock = nullptr;
    QTextEdit *editor = nullptr;
    explicit Fixture(const QString &text = QStringLiteral("needle middle needle"))
    {
        window.setCentralWidget(tabs);
        editor = add(text);
        controller.reset(new PreviewController(&window, &adapter));
        dock = window.findChild<MarkdownPreviewDock *>();
        window.resize(1100, 650);
        window.show();
        dock->show();
        refresh();
        QCoreApplication::processEvents();
    }
    QTextEdit *add(const QString &text)
    {
        auto *edit = new QTextEdit;
        edit->setPlainText(text);
        edit->setProperty("filePath", QStringLiteral("outline-%1.md").arg(tabs->count()));
        tabs->addTab(edit, QStringLiteral("Document %1").arg(tabs->count()));
        return edit;
    }
    void refresh() { QMetaObject::invokeMethod(controller.get(), "renderNow", Qt::DirectConnection); }
    QTextEdit *preview() { return adapter.cache.value(tabs->currentWidget()).preview; }
};
CodeBlockTools *tools(Fixture &f) { return f.dock->findChild<CodeBlockTools *>(); }
QPointer<QToolButton> headerButton(Fixture &f, const QString &name, int ordinal)
{
    // Layout creates and retires buttons asynchronously; callers wait for their
    // required state without processing events inside this lookup.
    if (!f.preview())
        return nullptr;
    const auto buttons = f.preview()->findChildren<QToolButton *>(name);
    for (auto i = buttons.crbegin(); i != buttons.crend(); ++i) {
        if ((*i)->property("codeBlockOrdinal").toInt() == ordinal &&
            (*i)->parentWidget() && (*i)->parentWidget()->isEnabled())
            return *i;
    }
    return nullptr;
}
QPointer<QToolButton> copyButton(Fixture &f, int ordinal = 0)
{
    return headerButton(f, QStringLiteral("NddMarkdownCopyCode"), ordinal);
}
QPointer<QToolButton> foldButton(Fixture &f, int ordinal = 0)
{
    return headerButton(f, QStringLiteral("NddMarkdownCodeFoldButton"), ordinal);
}
QMenu *openContextMenu(Fixture &f)
{
    QContextMenuEvent context(QContextMenuEvent::Keyboard, QPoint(), QPoint());
    QCoreApplication::sendEvent(f.preview(), &context);
    for (auto *menu : tools(f)->findChildren<QMenu *>()) {
        if (menu->isVisible())
            return menu;
    }
    return nullptr;
}
QString feedback(Fixture &f)
{
    const auto button = copyButton(f);
    return button ? button->accessibleDescription() : QString();
}
}

class CodeBlockTest final : public QObject
{
    Q_OBJECT
private slots:
    void init();
    void extraction_data();
    void extraction();
    void uncertainMapping();
    void independentMapping();
    void clipboardAndKeyboard();
    void manualAndCacheIdentity();
    void sourceReadReentry();
    void failureAndInvalidation();
    void wrapStyleSearchAndExport();
    void preferenceAndWindows();
    void contextMenuAndReentrantClipboard();
    void screenshots();
    void attachedButtonsFollowLayout();
    void codeHeaderTracksThemeChanges();
    void exportOmitsHeadingAndTableTools();
    void lineNumbersStayOutsideDocument();
    void cardKeepsLongLinesUncovered();
    void attachedButtonsVirtualized();
    void emptyFenceMenuScalesWithDocument();
    void adjacentBlocksKeepBoundaries();
    void foldedBlocksKeepSearchAndSelection();
    void foldedBlocksStayWithSnapshot();
    void emptyFenceLeavesTableMenuAccessible();
    void codeBlockMarginsAndSafeHtmlTolerance();

private:
    std::unique_ptr<QTemporaryDir> m_settingsDir;
};

void CodeBlockTest::init()
{
    m_settingsDir.reset(new QTemporaryDir);
    QVERIFY(m_settingsDir->isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir->path());
}

void CodeBlockTest::extraction_data()
{
    QTest::addColumn<QString>("source");
    QTest::addColumn<QStringList>("expected");
    QTest::addColumn<QStringList>("languages");
    QTest::newRow("space-tab-blank-special") << QStringLiteral("```cpp\n  a\t b  \n\n*[]<>`中文😀\n```\n")
        << QStringList{QStringLiteral("  a\t b  \n\n*[]<>`中文😀\n")} << QStringList{QStringLiteral("cpp")};
    QTest::newRow("leading-tabs") << QStringLiteral("```\n\ta\n  \tb\n```")
        << QStringList{QStringLiteral("\ta\n  \tb\n")} << QStringList{QString()};
    QTest::newRow("empty") << QStringLiteral("```\n```") << QStringList{QString()} << QStringList{QString()};
    QTest::newRow("blank-line") << QStringLiteral("```\n\n```") << QStringList{QStringLiteral("\n")} << QStringList{QString()};
    QTest::newRow("empty-between") << QStringLiteral("before\n\n```\n```\n\nafter") << QStringList{QString()} << QStringList{QString()};
    QTest::newRow("multiple-adjacent") << QStringLiteral("```x\na\n```\n```x\na\n```\n```\n```\n```odd-lang extra\nb\n```\n")
        << QStringList{QStringLiteral("a\n"), QStringLiteral("a\n"), QString(), QStringLiteral("b\n")}
        << QStringList{QStringLiteral("x"), QStringLiteral("x"), QString(), QStringLiteral("odd-lang")};
    QTest::newRow("unclosed-no-newline") << QStringLiteral("```\na") << QStringList{QStringLiteral("a")} << QStringList{QString()};
    QTest::newRow("unclosed-with-newline") << QStringLiteral("```\na\n") << QStringList{QStringLiteral("a\n")} << QStringList{QString()};
    QTest::newRow("trailing-blank") << QStringLiteral("```\na\n\n```\n") << QStringList{QStringLiteral("a\n\n")} << QStringList{QString()};
    QTest::newRow("embedded-fence") << QStringLiteral("````md\n```cpp\n> - x\n```\n````\n")
        << QStringList{QStringLiteral("```cpp\n> - x\n```\n")} << QStringList{QStringLiteral("md")};
    QTest::newRow("tilde") << QStringLiteral("~~~mystery\n ~~~ literal\n~~~\n")
        << QStringList{QStringLiteral(" ~~~ literal\n")} << QStringList{QStringLiteral("mystery")};
    QTest::newRow("fence-indent") << QStringLiteral("  ```\n    a\n b\n  ```\n")
        << QStringList{QStringLiteral("  a\nb\n")} << QStringList{QString()};
    QTest::newRow("fence-indent-tab") << QStringLiteral("  ```\n\ta\n  ```")
        << QStringList{QStringLiteral("  a\n")} << QStringList{QString()};
    QTest::newRow("indented") << QStringLiteral("    a\t b\n\n    c\n\nparagraph\n")
        << QStringList{QStringLiteral("a\t b\n\nc\n")} << QStringList{QString()};
    QTest::newRow("indented-blank-spaces") << QStringLiteral("    a\n      \n    b\n")
        << QStringList{QStringLiteral("a\n  \nb\n")} << QStringList{QString()};
    QTest::newRow("tab-indent") << QStringLiteral("\ta\tb\n\t  c\n")
        << QStringList{QStringLiteral("a\tb\n  c\n")} << QStringList{QString()};
    QTest::newRow("consecutive-tab-indent") << QStringLiteral("\t\tcode\n\t\tmore\n")
        << QStringList{QStringLiteral("\tcode\n\tmore\n")} << QStringList{QString()};
    QTest::newRow("mixed-space-tab-indent") << QStringLiteral(" \t\tcode\n   \t\tmore\n")
        << QStringList{QStringLiteral("\tcode\n\tmore\n")} << QStringList{QString()};
    QTest::newRow("consecutive-tab-blank-indent") << QStringLiteral("\t\tcode\n\t\t\n\t\tmore\n")
        << QStringList{QStringLiteral("\tcode\n\t\n\tmore\n")} << QStringList{QString()};
    QTest::newRow("quote") << QStringLiteral("> ```js\n>   a\n> \tb\n> ```\n")
        << QStringList{QStringLiteral("  a\n\tb\n")} << QStringList{QStringLiteral("js")};
    QTest::newRow("quote-tab-indent") << QStringLiteral(">\t\tcode\n>\t\t\tmore\n")
        << QStringList{QStringLiteral("  code\n  \tmore\n")} << QStringList{QString()};
    QTest::newRow("quote-tab-fenced-content") << QStringLiteral("> ```cpp\n>\t\tcode\n> ```\n")
        << QStringList{QStringLiteral("  \tcode\n")} << QStringList{QStringLiteral("cpp")};
    QTest::newRow("quote-tab-opening-fence") << QStringLiteral(">\t```cpp\n>  code\n>\t```\n")
        << QStringList{QStringLiteral(" code\n")} << QStringList{QStringLiteral("cpp")};
    QTest::newRow("quote-tab-fence-and-content") << QStringLiteral(">\t```cpp\n>\t\tcode\n>\t```\n")
        << QStringList{QStringLiteral("  \tcode\n")} << QStringList{QStringLiteral("cpp")};
    QTest::newRow("quote-tab-padding-preserves-code-spaces") << QStringLiteral(">\t```cpp\n>\t  \tcode\n>\t```\n")
        << QStringList{QStringLiteral("    \tcode\n")} << QStringList{QStringLiteral("cpp")};
    QTest::newRow("quote-list-tab-fenced-content") << QStringLiteral("> - ```cpp\n> \t\tcode\n>   ```\n")
        << QStringList{QStringLiteral("\tcode\n")} << QStringList{QStringLiteral("cpp")};
    QTest::newRow("nested-quote") << QStringLiteral("> > ```\n> > > literal\n> > ```\n")
        << QStringList{QStringLiteral("> literal\n")} << QStringList{QString()};
    QTest::newRow("list") << QStringLiteral("- ```cpp\n  a\n  ```\n\nend")
        << QStringList{QStringLiteral("a\n")} << QStringList{QStringLiteral("cpp")};
    QTest::newRow("list-tab-fenced-content") << QStringLiteral("- ```cpp\n\t\tcode\n  ```\n")
        << QStringList{QStringLiteral("  \tcode\n")} << QStringList{QStringLiteral("cpp")};
    QTest::newRow("indented-list-tab-fenced-content") << QStringLiteral("  - ```cpp\n\t\tcode\n    ```\n")
        << QStringList{QStringLiteral("\tcode\n")} << QStringList{QStringLiteral("cpp")};
    QTest::newRow("tab-block-preserves-other-block-copy") << QStringLiteral("```cpp\nnormal\n```\n\n\t\tcode\n")
        << QStringList{QStringLiteral("normal\n"), QStringLiteral("\tcode\n")}
        << QStringList{QStringLiteral("cpp"), QString()};
    QTest::newRow("list-indented") << QStringLiteral("- item\n\n      a\n      b\n")
        << QStringList{QStringLiteral("a\nb\n")} << QStringList{QString()};
    QTest::newRow("list-leading-indented") << QStringLiteral("-     # A\n")
        << QStringList{QStringLiteral("# A\n")} << QStringList{QString()};
    QTest::newRow("nested-list-fence") << QStringLiteral("- - ```cpp\n    \tx\n    ```\n")
        << QStringList{QStringLiteral("\tx\n")} << QStringList{QStringLiteral("cpp")};
    QTest::newRow("nested-list-after-html-lookalike") << QStringLiteral(
        "<div>\n```cpp\n    x\n```\n</div>\n\n- - ```cpp\n    \tx\n    ```\n")
        << QStringList{QStringLiteral("\tx\n")} << QStringList{QStringLiteral("cpp")};
    QTest::newRow("nested-list-in-quote") << QStringLiteral("> - 1. ```cpp\n>      \tx\n>      ```\n")
        << QStringList{QStringLiteral("\tx\n")} << QStringList{QStringLiteral("cpp")};
    QTest::newRow("indented-after-heading-and-rule") << QStringLiteral(
        "# title\n    code\n\n---\n    other\n\nTitle\n===\n    third\n")
        << QStringList{QStringLiteral("code\n"), QStringLiteral("other\n"), QStringLiteral("third\n")}
        << QStringList{QString(), QString(), QString()};
    QTest::newRow("raw-html-fake-fences") << QStringLiteral(
        "<pre>\n\n```cpp\n    x\n```\n</pre>\n\n<hr />\n```\n```\n\n```cpp\n\tx\n```\n")
        << QStringList{QStringLiteral("\tx\n")} << QStringList{QStringLiteral("cpp")};
    QTest::newRow("quote-implicit-end") << QStringLiteral("> ```\n> a\n\n```\nb\n```\n")
        << QStringList{QStringLiteral("a\n"), QStringLiteral("b\n")} << QStringList{QString(), QString()};
    QTest::newRow("crlf") << QStringLiteral("```\r\n  a\r\n\r\nb\r\n```\r\n")
        << QStringList{QStringLiteral("  a\n\nb\n")} << QStringList{QString()};
    QTest::newRow("cr") << QStringLiteral("```\r  a\rb\r```\r")
        << QStringList{QStringLiteral("  a\nb\n")} << QStringList{QString()};
    QTest::newRow("inline-excluded") << QStringLiteral("`x` and text\n    continuation\n") << QStringList{} << QStringList{};
}

void CodeBlockTest::extraction()
{
    QFETCH(QString, source);
    QFETCH(QStringList, expected);
    QFETCH(QStringList, languages);
    QWidget editor;
    QTextDocument document;
    document.setMarkdown(source);
    const auto records = indexCodeBlocks(&document, &editor, 7, &source);
    QCOMPARE(records.size(), expected.size());
    for (int i = 0; i < records.size(); ++i) {
        QVERIFY2(records.at(i).reliable, qPrintable(records.at(i).error));
        QCOMPARE(records.at(i).text, expected.at(i));
        QCOMPARE(records.at(i).language, languages.at(i));
        QCOMPARE(records.at(i).editor.data(), &editor);
        QCOMPARE(records.at(i).version, quint64(7));
    }
}

void CodeBlockTest::uncertainMapping()
{
    QWidget editor;
    QTextDocument doc;
    doc.setMarkdown(QStringLiteral("```\nold\n```"));
    const QString changed = QStringLiteral("```\nnew\n```");
    auto records = indexCodeBlocks(&doc, &editor, 1, &changed);
    QCOMPARE(records.size(), 1);
    QVERIFY(!records.first().reliable);
    QVERIFY(records.first().text.isEmpty());
    records = indexCodeBlocks(&doc, &editor, 1, nullptr);
    QVERIFY(!records.first().reliable);
    QVERIFY(records.first().error.contains(QStringLiteral("源码")));
}

void CodeBlockTest::independentMapping()
{
    QWidget editor;
    QTextDocument doc;
    const QString source = QStringLiteral("```cpp\n\tfirst\n```\n\nbody\n\n```\nold\n```\n");
    doc.setMarkdown(QString(source).replace(QStringLiteral("old"), QStringLiteral("changed\nline")));
    auto records = indexCodeBlocks(&doc, &editor, 1, &source);
    QCOMPARE(records.size(), 2);
    QVERIFY(records.first().reliable);
    QCOMPARE(records.first().text, QStringLiteral("\tfirst\n"));
    QVERIFY(!records.last().reliable);
    QVERIFY(records.last().text.isEmpty());
    QVERIFY(!records.last().error.isEmpty());

    // A lone rendered run cannot distinguish these two source spellings.
    const QString ambiguous = source + QStringLiteral("\n```cpp\n    first\n```\n");
    records = indexCodeBlocks(&doc, &editor, 1, &ambiguous);
    QCOMPARE(records.size(), 2);
    QVERIFY(!records.first().reliable);
    QVERIFY(records.first().text.isEmpty());

    // The same sequence of Qt paragraphs may also represent two adjacent blocks.
    doc.setMarkdown(QStringLiteral("```\nfirst\n```\n```\nsecond\n```\n"));
    const QString joined = QStringLiteral("```\nfirst\n\nsecond\n```\n\n```\nextra\n```\n");
    records = indexCodeBlocks(&doc, &editor, 1, &joined);
    QCOMPARE(records.size(), 1);
    QVERIFY(!records.first().reliable);
}

void CodeBlockTest::clipboardAndKeyboard()
{
    Fixture f(QStringLiteral("```cpp\n  a\tb\n\n[]*\n```\n\n```\n```"));
    auto *code = tools(f);
    QCOMPARE(code->records().size(), 2);
    QString copied;
    code->setClipboardWriter([&](const QString &text) { copied = text; return true; });
    QPointer<QToolButton> button;
    QTRY_VERIFY((button = copyButton(f)) && button->isVisible());
    button->setFocus();
    QTest::keyClick(button, Qt::Key_Space);
    QCOMPARE(copied, QStringLiteral("  a\tb\n\n[]*\n"));
    QCOMPARE(button->palette().color(QPalette::WindowText), PreviewTheme(f.preview()->palette()).success);
    auto *menu = openContextMenu(f);
    QVERIFY(menu);
    QVERIFY(menu->actions().last()->text().contains(QStringLiteral("空代码块")));
    menu->actions().last()->trigger();
    menu->close();
    QCOMPARE(copied, QString());
    code->setClipboardWriter({});
    QVERIFY(code->copyBlock(0));
    QString actual = QApplication::clipboard()->text();
    actual.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    QCOMPARE(actual, QStringLiteral("  a\tb\n\n[]*\n"));
    const QSize before = f.preview()->viewport()->size();
    QVERIFY(code->copyBlock(1));
    QCoreApplication::processEvents();
    QCOMPARE(f.preview()->viewport()->size(), before);
}

void CodeBlockTest::manualAndCacheIdentity()
{
    Fixture f(QStringLiteral("```\nA old\n```"));
    auto *code = tools(f);
    QString copied;
    code->setClipboardWriter([&](const QString &text) { copied = text; return true; });
    f.controller->setRefreshMode(RefreshMode::Manual);
    f.editor->setPlainText(QStringLiteral("```\nA new\n```"));
    const int reads = f.adapter.reads;
    const int renders = f.adapter.renders;
    QVERIFY(code->copyBlock(0));
    QCOMPARE(copied, QStringLiteral("A old\n"));
    QTRY_VERIFY(feedback(f).contains(QStringLiteral("当前预览")));
    QCOMPARE(f.adapter.reads, reads);
    QCOMPARE(f.adapter.renders, renders);
    f.add(QStringLiteral("```\nB\n```"));
    f.tabs->setCurrentIndex(1);
    QTRY_VERIFY(code->records().isEmpty());
    QVERIFY(!code->copyBlock(0));
    f.refresh();
    QVERIFY(code->copyBlock(0));
    QCOMPARE(copied, QStringLiteral("B\n"));
    f.tabs->setCurrentIndex(0);
    QVERIFY(!code->copyBlock(0)); // Deferred tab notification cannot authorize B.
    QTRY_VERIFY(!code->records().isEmpty() && code->records().first().editor == f.editor);
    QVERIFY(code->copyBlock(0));
    QCOMPARE(copied, QStringLiteral("A old\n"));
    f.refresh();
    QVERIFY(code->copyBlock(0));
    QCOMPARE(copied, QStringLiteral("A new\n"));
    for (int i = 0; i < 3; ++i) {
        f.add(QStringLiteral("```\nother\n```"));
        f.tabs->setCurrentIndex(f.tabs->count() - 1);
        QCoreApplication::processEvents();
        f.refresh();
    }
    f.tabs->setCurrentIndex(0);
    QTRY_VERIFY(code->records().isEmpty());
    QVERIFY(!code->copyBlock(0));
}

void CodeBlockTest::sourceReadReentry()
{
    Fixture f(QStringLiteral("```\nold\n```"));
    f.controller->setRefreshMode(RefreshMode::Manual);
    f.editor->setPlainText(QStringLiteral("```\nnew\n```"));
    f.adapter.duringRead = [&]() { f.editor->setPlainText(QStringLiteral("```\nchanged during read\n```")); };
    f.refresh();
    QVERIFY(tools(f)->records().isEmpty());
    QVERIFY(!tools(f)->copyBlock(0));
    f.adapter.duringRead = {};
    f.refresh();
    QCOMPARE(tools(f)->records().first().text, QStringLiteral("changed during read\n"));
}

void CodeBlockTest::failureAndInvalidation()
{
    Fixture f(QStringLiteral("```\nx\n```"));
    auto *code = tools(f);
    code->setClipboardWriter([](const QString &) { return false; });
    QVERIFY(!code->copyBlock(0));
    QTRY_VERIFY(feedback(f).contains(QStringLiteral("失败")));
    QCOMPARE(copyButton(f)->palette().color(QPalette::WindowText), PreviewTheme(f.preview()->palette()).error);
    f.adapter.readable = false;
    f.refresh();
    QVERIFY(!code->records().first().reliable);
    QPointer<QToolButton> button;
    QTRY_VERIFY((button = copyButton(f)) && !button->isEnabled());
    QVERIFY(!code->copyBlock(0));
    f.adapter.readable = true;
    f.refresh();
    f.preview()->setMarkdown(QStringLiteral("```\nmutated externally\n```"));
    QVERIFY(code->records().isEmpty());
    f.refresh();
    QVERIFY(!code->records().isEmpty());
    delete f.preview()->document();
    QVERIFY(code->records().isEmpty());
    QVERIFY(!code->copyBlock(0));
}

void CodeBlockTest::wrapStyleSearchAndExport()
{
    const QString line(500, QLatin1Char('x'));
    Fixture f(QStringLiteral("ordinary paragraph\n\n```cpp\n  ") + line + QStringLiteral("\t end\n```\n\n| a | b |\n|---|---|\n| c | d |"));
    auto *code = tools(f);
    const QString expected = QStringLiteral("  ") + line + QStringLiteral("\t end\n");
    auto *wrap = f.dock->findChild<QAction *>(QStringLiteral("NddMarkdownCodeWrap"));
    wrap->setChecked(true);
    const int position = code->records().first().position;
    QTextCursor selection(f.preview()->document());
    selection.setPosition(position + 2);
    selection.setPosition(position + 12, QTextCursor::KeepAnchor);
    f.preview()->setTextCursor(selection);
    const QString selected = selection.selectedText();
    const int renders = f.adapter.renders;
    const int reads = f.adapter.reads;
    auto *search = f.dock->findChild<PreviewSearch *>();
    search->openSearch();
    search->findChild<QLineEdit *>()->setText(QStringLiteral("xxx"));
    QTest::qWait(150);
    for (bool enabled : {false, true}) {
        wrap->setChecked(enabled);
        QCoreApplication::processEvents();
        const auto block = f.preview()->document()->findBlock(position);
        QCOMPARE(block.blockFormat().nonBreakableLines(), !enabled);
        f.preview()->document()->documentLayout()->documentSize();
        if (enabled)
            QVERIFY(block.layout()->lineCount() > 1);
        else {
            QCOMPARE(block.layout()->lineCount(), 1);
            auto *horizontal = f.preview()->horizontalScrollBar();
            QVERIFY(horizontal->maximum() > 0);
            horizontal->setValue(horizontal->maximum());
            QPointer<QToolButton> copy;
            QTRY_VERIFY((copy = copyButton(f)) && copy->isVisible() &&
                        f.preview()->viewport()->rect().contains(copy->parentWidget()->geometry()));
            QVERIFY(copy->parentWidget()->geometry().bottom() <
                    f.preview()->cursorRect(QTextCursor(block)).top());
            horizontal->setValue(0);
        }
        QCOMPARE(f.preview()->textCursor().selectedText(), selected);
        QCOMPARE(code->records().first().text, expected);
        QVERIFY(!f.preview()->document()->begin().blockFormat().nonBreakableLines());
    }
    const QPointF point(f.preview()->viewport()->rect().center());
    QWheelEvent wheel(point, f.preview()->viewport()->mapToGlobal(point.toPoint()),
                      QPoint(), QPoint(0, 120), Qt::NoButton, Qt::ControlModifier,
                      Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(f.preview()->viewport(), &wheel);
    QVERIFY(!code->records().isEmpty());
    QCOMPARE(code->records().first().text, expected);
    f.dock->setReadingFont(QFont(QStringLiteral("monospace"), 14), 1.25);
    QPalette dark = f.dock->palette();
    dark.setColor(QPalette::Base, Qt::black);
    dark.setColor(QPalette::Text, Qt::white);
    f.dock->setPalette(dark);
    QTRY_COMPARE(f.preview()->palette().color(QPalette::Base), QColor(Qt::black));
    QVERIFY(!code->records().isEmpty());
    QCOMPARE(code->records().first().text, expected);
    QPointer<QToolButton> headerCopy;
    QTRY_VERIFY((headerCopy = copyButton(f)) && headerCopy->isVisible() &&
                headerCopy->parentWidget()->palette().color(QPalette::AlternateBase) ==
                f.preview()->palette().color(QPalette::AlternateBase));
    QString copied;
    code->setClipboardWriter([&](const QString &text) { copied = text; return true; });
    QVERIFY(code->copyBlock(0));
    QCOMPARE(copied, expected);
    const QByteArray html = f.dock->htmlSnapshotFor(f.editor, code->records().first().version);
    QVERIFY(!html.isEmpty());
    QVERIFY(!html.contains("NddMarkdownCopyCode"));
    QVERIFY(!html.contains(QStringLiteral("复制").toUtf8()));
    QVERIFY(!html.contains("cpp"));
    QCOMPARE(f.adapter.renders, renders);
    QCOMPARE(f.adapter.reads, reads);
}

void CodeBlockTest::preferenceAndWindows()
{
    Fixture first(QStringLiteral("```\nfirst\n```"));
    auto *wrap = first.dock->findChild<QAction *>(QStringLiteral("NddMarkdownCodeWrap"));
    wrap->setChecked(false);
    Fixture second(QStringLiteral("```\nsecond\n```"));
    auto *other = second.dock->findChild<QAction *>(QStringLiteral("NddMarkdownCodeWrap"));
    QVERIFY(!other->isChecked());
    other->setChecked(true);
    QVERIFY(!wrap->isChecked());
    first.refresh();
    QVERIFY(first.preview()->document()->begin().blockFormat().nonBreakableLines());
    QCOMPARE(tools(first)->records().first().text, QStringLiteral("first\n"));
    QCOMPARE(tools(second)->records().first().text, QStringLiteral("second\n"));
}


void CodeBlockTest::contextMenuAndReentrantClipboard()
{
    Fixture f(QStringLiteral("```cpp\nfirst\n```\n```js\nsecond\n```"));
    auto *code = tools(f);
    QString copied;
    code->setClipboardWriter([&](const QString &text) { copied = text; return true; });
    QTextCursor cursor(f.preview()->document());
    cursor.setPosition(code->records().at(1).position);
    f.preview()->setTextCursor(cursor);
    QPointer<QMenu> menu = openContextMenu(f);
    QVERIFY(menu);
    QVERIFY(!menu->findChild<QAction *>(QStringLiteral("NddMarkdownViewCode")));
    QPointer<QAction> action = menu->actions().last();
    QVERIFY(action->text().contains(QStringLiteral("js")));
    action->trigger();
    QCOMPARE(copied, QStringLiteral("second\n"));
    copied.clear();
    f.controller->setRefreshMode(RefreshMode::Manual);
    f.editor->setPlainText(QStringLiteral("```\nnew\n```"));
    f.refresh();
    if (action)
        action->trigger();
    QCOMPARE(copied, QString());
    QVERIFY(!menu || !menu->isVisible());
    code->setClipboardWriter([&](const QString &text) {
        copied = text;
        f.preview()->setMarkdown(QStringLiteral("reentered"));
        return true;
    });
    QVERIFY(code->copyBlock(0));
    QCOMPARE(copied, QStringLiteral("new\n"));
    QVERIFY(code->records().isEmpty());
    QVERIFY(!code->copyBlock(0));
    f.adapter.failRefresh = true;
    f.refresh();
    QVERIFY(code->records().isEmpty());
}

void CodeBlockTest::attachedButtonsFollowLayout()
{
    Fixture f(QStringLiteral("```cpp\nfirst\n```\n\nparagraph\n\n```python\nsecond\n```"));
    auto *code = tools(f);
    QPointer<QToolButton> first;
    QPointer<QToolButton> second;
    QTRY_VERIFY((first = copyButton(f, 0)) && (second = copyButton(f, 1)) &&
                first->isVisible() && second->isVisible());
    auto *status = f.dock->findChild<QWidget *>(QStringLiteral("NddMarkdownStatusRow"));
    QVERIFY(status && !status->findChild<QToolButton *>(QStringLiteral("NddMarkdownCopyCode")));
    QVERIFY(!f.dock->findChild<QToolButton *>(QStringLiteral("NddMarkdownCodeSelector")));
    for (int i = 0; i < 2; ++i) {
        auto *header = copyButton(f, i)->parentWidget();
        QCOMPARE(header->objectName(), QStringLiteral("NddMarkdownCodeHeader"));
        QCOMPARE(header->parentWidget(), f.preview()->viewport());
        auto *label = header->findChild<QLabel *>(QStringLiteral("NddMarkdownCodeLanguage"));
        QVERIFY(label && label->isVisible());
        QCOMPARE(label->text(), code->records().at(i).language);
        const auto fold = foldButton(f, i);
        QVERIFY(!fold || !fold->isVisible() || !fold->isEnabled());
    }
    QString copied;
    code->setClipboardWriter([&](const QString &text) { copied = text; return true; });
    QTest::mouseClick(second, Qt::LeftButton);
    QCOMPARE(copied, QStringLiteral("second\n"));
    QTest::mouseClick(first, Qt::LeftButton);
    QCOMPARE(copied, QStringLiteral("first\n"));
    const auto record = code->records().first();
    QTextCursor cursor(f.preview()->document());
    cursor.setPosition(record.position);
    const QRect textRect = f.preview()->cursorRect(cursor);
    QVERIFY(first->parentWidget()->geometry().bottom() < textRect.top());
    const QString exported = CodeBlockTools::htmlForExport(f.preview()->document());
    QVERIFY(!exported.contains(QStringLiteral("margin-top:%1px").arg(
        CodeBlockTools::BlockMargin + CodeBlockTools::HeaderHeight)));
    const int oldRight = first->parentWidget()->geometry().right();
    f.window.resize(1400, 650);
    f.window.resizeDocks({f.dock}, {720}, Qt::Horizontal);
    QTRY_VERIFY((first = copyButton(f, 0)) && first->parentWidget() &&
                first->parentWidget()->geometry().right() > oldRight);
    const qreal margin = cursor.blockFormat().topMargin();
    f.dock->setReadingFont(QFont(QStringLiteral("monospace"), 14), 1.25);
    QTRY_VERIFY((first = copyButton(f, 0)) && first->isVisible());
    QCOMPARE(cursor.blockFormat().topMargin(), margin);
    QCOMPARE(CodeBlockTools::htmlForExport(f.preview()->document()).count(QStringLiteral("first")), 1);
    QPointer<QToolButton> old = first;
    QTest::mousePress(old, Qt::LeftButton);
    copied.clear();
    f.refresh();
    if (old) {
        QVERIFY(!old->isVisible() && !old->isEnabled());
        QTest::mouseRelease(old, Qt::LeftButton);
    }
    QVERIFY(copied.isEmpty());
    QTRY_VERIFY((first = copyButton(f, 0)) && first->isVisible());
    f.editor->setPlainText(QStringLiteral("ordinary paragraph\n\nanother paragraph"));
    f.refresh();
    QVERIFY(tools(f)->records().isEmpty());
    QCOMPARE(f.preview()->document()->rootFrame()->frameFormat().topMargin(),
             f.preview()->document()->documentMargin());
}

void CodeBlockTest::codeHeaderTracksThemeChanges()
{
    Fixture f(QStringLiteral("```python\nfirst\nsecond\n```"));
    f.dock->findChild<QAction *>(QStringLiteral("NddMarkdownOutlineVisible"))->setChecked(false);
    f.window.resizeDocks({f.dock}, {600}, Qt::Horizontal);
    QTRY_VERIFY(copyButton(f) && copyButton(f)->isVisible());
    QPointer<QWidget> header = copyButton(f)->parentWidget();
    for (const auto &name : {QStringLiteral("light"), QStringLiteral("dark"),
                             QStringLiteral("warm"), QStringLiteral("light")}) {
        f.dock->findChild<QAction *>(QStringLiteral("NddMarkdownTheme_") + name)->trigger();
        const auto theme = PreviewTheme::paletteFor(f.dock->palette(), name);
        QTRY_COMPARE(f.preview()->palette().color(QPalette::Base), theme.color(QPalette::Base));
        QTRY_VERIFY(header && header->isVisible() &&
                    header->palette().color(QPalette::AlternateBase) == theme.color(QPalette::AlternateBase));
        const auto image = header->grab().toImage();
        const auto background = image.pixelColor(image.rect().center());
        QCOMPARE(background.lightness() < 128, name == QLatin1String("dark"));
    }
}

void CodeBlockTest::exportOmitsHeadingAndTableTools()
{
    // Isolate both cases from root reading margins and other decorations.
    QTextDocument heading;
    QTextCursor headingCursor(&heading);
    QTextBlockFormat format;
    format.setHeadingLevel(2);
    format.setRightMargin(DocumentStyle::HeadingToolWidth);
    headingCursor.setBlockFormat(format);
    headingCursor.insertText(QStringLiteral("Title"));
    QVERIFY(heading.toHtml().contains(QStringLiteral("margin-right:28px")));
    QVERIFY(!CodeBlockTools::htmlForExport(&heading).contains(QStringLiteral("margin-right:28px")));
    QCOMPARE(heading.begin().blockFormat().rightMargin(), 28.0);

    QTextDocument cells;
    QTextTableFormat tableFormat;
    tableFormat.setTopMargin(DocumentStyle::TableToolHeight);
    auto *table = QTextCursor(&cells).insertTable(1, 1, tableFormat);
    table->cellAt(0, 0).firstCursorPosition().insertText(QStringLiteral("Cell"));
    QVERIFY(cells.toHtml().contains(QStringLiteral("margin-top:32px")));
    const auto html = CodeBlockTools::htmlForExport(&cells);
    QVERIFY(!html.contains(QStringLiteral("margin-top:32px")));
    QVERIFY(html.contains(QStringLiteral("Cell")));
    QCOMPARE(table->format().topMargin(), 32.0);
}

void CodeBlockTest::lineNumbersStayOutsideDocument()
{
    Fixture f(QStringLiteral("```cpp\nfirst line\n\nlast line\n```\n\n```cpp\nnext\n```"));
    auto *numbers = f.dock->findChild<QAction *>(QStringLiteral("NddMarkdownCodeLineNumbers"));
    QVERIFY(numbers && !numbers->isChecked());
    f.dock->findChild<QAction *>(QStringLiteral("NddMarkdownOutlineVisible"))->setChecked(false);
    f.window.resizeDocks({f.dock}, {640}, Qt::Horizontal);
    auto *view = f.preview();
    auto *doc = view->document();
    auto *cards = view->viewport()->findChild<QWidget *>(QStringLiteral("NddMarkdownCodeCards"));
    QVERIFY(cards && cards->testAttribute(Qt::WA_TransparentForMouseEvents));
    QTRY_VERIFY(cards->isVisible() && cards->size() == view->viewport()->size() && cards->width() >= 410);
    QTRY_VERIFY(copyButton(f) && copyButton(f, 1));
    auto *header = copyButton(f)->parentWidget();
    auto *count = header->findChild<QLabel *>(QStringLiteral("NddMarkdownCodeLineCount"));
    QVERIFY(count && count->isVisible());
    QCOMPARE(count->text(), QStringLiteral("3 行"));
    const auto first = doc->begin();
    const auto gutter = [&]() { return first.blockFormat().intProperty(CodeBlockTools::LineGutterProperty); };
    QCOMPARE(gutter(), 0);
    const int x = view->cursorRect(QTextCursor(first)).left();
    QVERIFY(header->x() < x);
    const auto html = CodeBlockTools::htmlForExport(doc);
    const auto text = doc->toPlainText();
    const int reads = f.adapter.reads;
    const int renders = f.adapter.renders;
    view->setTextCursor(doc->find(QStringLiteral("last line")));
    numbers->setChecked(true);
    QTRY_VERIFY(gutter() > 0);
    QVERIFY(view->cursorRect(QTextCursor(first)).left() > x);
    QCOMPARE(view->textCursor().selectedText(), QStringLiteral("last line"));
    QCOMPARE(doc->toPlainText(), text);
    QCOMPARE(CodeBlockTools::htmlForExport(doc), html);
    QVERIFY(doc->find(QStringLiteral("3")).isNull());
    QString copied;
    tools(f)->setClipboardWriter([&](const QString &value) { copied = value; return true; });
    QVERIFY(tools(f)->copyBlock(0));
    QCOMPARE(copied, QStringLiteral("first line\n\nlast line\n"));
    foldButton(f)->click();
    QTRY_VERIFY(!count->isVisible());
    QVERIFY(!first.next().isVisible());
    f.window.resizeDocks({f.dock}, {320}, Qt::Horizontal);
    QTRY_COMPARE(gutter(), 0);
    QVERIFY(numbers->isChecked());
    f.window.resizeDocks({f.dock}, {640}, Qt::Horizontal);
    QTRY_VERIFY(gutter() > 0);
    QVERIFY(!first.next().isVisible());
    foldButton(f)->click();
    QTRY_VERIFY(first.next().isVisible() && count->isVisible());
    numbers->setChecked(false);
    QTRY_COMPARE(gutter(), 0);
    QCOMPARE(f.adapter.reads, reads);
    QCOMPARE(f.adapter.renders, renders);
}

void CodeBlockTest::cardKeepsLongLinesUncovered()
{
    Fixture f(QStringLiteral("```cpp\nshort\n") + QString(160, QLatin1Char('M')) +
              QStringLiteral("\nlast\n```"));
    f.dock->findChild<QAction *>(QStringLiteral("NddMarkdownOutlineVisible"))->setChecked(false);
    f.dock->findChild<QAction *>(QStringLiteral("NddMarkdownCodeLineNumbers"))->setChecked(true);
    f.window.resizeDocks({f.dock}, {560}, Qt::Horizontal);
    auto *view = f.preview();
    auto *cards = view->viewport()->findChild<QWidget *>(QStringLiteral("NddMarkdownCodeCards"));
    const auto line = view->document()->begin().next();
    QTRY_VERIFY(copyButton(f) && cards && cards->isVisible() && cards->size() == view->viewport()->size() &&
                line.blockFormat().intProperty(CodeBlockTools::LineGutterProperty) > 0 &&
                line.layout()->lineCount() > 1);
    const auto capture = [cards]() {
        QImage image(cards->size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        cards->render(&image, QPoint(), QRegion(), QWidget::RenderFlags());
        return image;
    };
    // Compare the same narrow strip of the gutter on two visual lines of
    // one paragraph. Sample inside each line to avoid fractional leading.
    const auto numbersFollowWrap = [&]() {
        if (!copyButton(f) || line.layout()->lineCount() < 2)
            return false;
        const auto image = capture();
        const int left = copyButton(f)->parentWidget()->x();
        const int gutter = line.blockFormat().intProperty(CodeBlockTools::LineGutterProperty);
        const auto row = view->cursorRect(QTextCursor(line));
        const int second = row.top() + qRound(line.layout()->lineAt(1).y() - line.layout()->lineAt(0).y());
        if (row.top() < 0 || second + row.height() > image.height())
            return false;
        const auto numbered = [&](int top) {
            for (int y = top + row.height() / 4; y < top + 3 * row.height() / 4; ++y)
                for (int x = left + 4; x < left + gutter - 4; ++x)
                    if (image.pixel(x, y) != image.pixel(left + 3, y))
                        return true;
            return false;
        };
        return numbered(row.top()) && !numbered(second);
    };
    QTRY_VERIFY(numbersFollowWrap());
    const int left = copyButton(f)->parentWidget()->x();
    f.dock->findChild<QAction *>(QStringLiteral("NddMarkdownCodeWrap"))->setChecked(false);
    auto *horizontal = view->horizontalScrollBar();
    QTRY_VERIFY(horizontal->maximum() > 0 && line.layout()->lineCount() == 1);
    horizontal->triggerAction(QAbstractSlider::SliderToMaximum);
    // The shorter first row must not determine the right edge of later rows.
    const int y = view->cursorRect(QTextCursor(line)).center().y();
    const auto visible = [&]() {
        const auto image = capture();
        const int end = image.width() - left - qRound(line.blockFormat().rightMargin());
        if (y < 0 || y >= image.height() || qAlpha(image.pixel(image.width() - left - 3, y)) == 0)
            return false;
        for (int x = 0; x < end - 1; ++x)
            if (qAlpha(image.pixel(x, y)) != 0)
                return false;
        return true;
    };
    QTRY_VERIFY(visible());
}

void CodeBlockTest::attachedButtonsVirtualized()
{
    QString source;
    for (int i = 0; i < 100; ++i)
        source += QStringLiteral("```cpp\nline %1\n```\n\n").arg(i);
    Fixture f(source);
    QPointer<QToolButton> initial;
    QTRY_VERIFY((initial = copyButton(f, 0)) && initial->isVisible());
    QVERIFY(f.preview()->findChildren<QToolButton *>(QStringLiteral("NddMarkdownCopyCode")).size() < 12);
    QMetaObject::invokeMethod(f.controller.get(), "setSyncScrolling", Qt::DirectConnection, Q_ARG(bool, false));
    QTRY_VERIFY(f.preview()->document()->lastBlock().layout() &&
                f.preview()->document()->lastBlock().layout()->lineCount() > 0);
    f.preview()->verticalScrollBar()->setValue(f.preview()->verticalScrollBar()->maximum());
    QVERIFY(!initial || !initial->isVisible());
    QPointer<QToolButton> last;
    QTRY_VERIFY((last = copyButton(f, 99)) && last->isVisible());
    QVERIFY(!copyButton(f, 0));
    QString copied;
    tools(f)->setClipboardWriter([&](const QString &text) { copied = text; return true; });
    QTest::mouseClick(last, Qt::LeftButton);
    QCOMPARE(copied, QStringLiteral("line 99\n"));
    f.preview()->verticalScrollBar()->setValue(0);
    QTRY_VERIFY((initial = copyButton(f, 0)) && initial->isVisible());
    QVERIFY(!copyButton(f, 99));
    QTest::mouseClick(initial, Qt::LeftButton);
    QCOMPARE(copied, QStringLiteral("line 0\n"));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(f.preview()->findChildren<QToolButton *>(QStringLiteral("NddMarkdownCopyCode")).size() < 12);
}

void CodeBlockTest::emptyFenceMenuScalesWithDocument()
{
    Fixture f(QStringLiteral("```\n```\n\n").repeated(100));
    QString copied = QStringLiteral("unchanged");
    tools(f)->setClipboardWriter([&](const QString &text) { copied = text; return true; });
    auto *menu = openContextMenu(f);
    QVERIFY(menu && menu->actions().size() < 24);
    auto *group = menu->actions().last()->menu();
    QVERIFY(group && group->isEmpty());
    group->popup(QPoint());
    QVERIFY(!group->isEmpty());
    QVERIFY(group->actions().last()->text().contains(QStringLiteral("100")));
    group->actions().last()->trigger();
    QCOMPARE(copied, QString());
    group->close();
    menu->close();
}

void CodeBlockTest::adjacentBlocksKeepBoundaries()
{
    Fixture f(QStringLiteral("```cpp\na\n```\n```cpp\nb\n```\n"));
    auto *code = tools(f);
    auto *document = f.preview()->document();
    QCOMPARE(code->records().size(), 2);
    for (int pass = 0; pass < 2; ++pass) {
        if (pass)
            f.dock->findChild<QAction *>(QStringLiteral("NddMarkdownCodeWrap"))->toggle();
        for (int ordinal = 0; ordinal < code->records().size(); ++ordinal) {
            const auto &record = code->records().at(ordinal);
            const QTextBlock first = document->findBlock(record.position);
            const QTextBlock last = document->findBlock(record.endPosition - 1);
            QVERIFY(first.blockFormat().boolProperty(CodeBlockTools::BlockStartProperty));
            QPointer<QToolButton> copy;
            QTRY_VERIFY((copy = copyButton(f, ordinal)) && copy->isVisible());
            const auto header = copy->parentWidget()->geometry();
            QVERIFY(header.top() >= 0);
            QVERIFY(header.bottom() < f.preview()->cursorRect(QTextCursor(first)).top());
            if (ordinal) {
                const auto previous = document->findBlock(code->records().at(ordinal - 1).position);
                QVERIFY(f.preview()->cursorRect(QTextCursor(previous)).bottom() < header.top());
            }
            QCOMPARE(first.blockFormat().bottomMargin(), 0.0);
            QVERIFY(last.blockFormat().boolProperty(CodeBlockTools::TerminalPaddingProperty));
            QCOMPARE(last.blockFormat().topMargin(), 0.0);
            QCOMPARE(last.blockFormat().bottomMargin(), 8.0);
            QCOMPARE(last.blockFormat().lineHeightType(), int(QTextBlockFormat::SingleHeight));
            QCOMPARE(last.charFormat().fontPointSize(), 4.0);
        }
    }
    QCOMPARE(document->rootFrame()->frameFormat().topMargin(),
             document->documentMargin() + CodeBlockTools::HeaderHeight);
    const QString exported = CodeBlockTools::htmlForExport(document);
    QVERIFY(!exported.contains(QStringLiteral("font-size:4pt")));
    QVERIFY(!exported.contains(QStringLiteral("margin-top:%1px").arg(
        CodeBlockTools::BlockMargin + CodeBlockTools::HeaderHeight)));
}

void CodeBlockTest::foldedBlocksKeepSearchAndSelection()
{
    Fixture f(QStringLiteral("```cpp\nint main() {\n\n\treturn needle;\n}\n```\n"
                             "```cpp\nnext\n```"));
    auto *code = tools(f);
    auto *doc = f.preview()->document();
    const auto record = code->records().first();
    const auto next = doc->findBlock(code->records().at(1).position);
    const auto first = doc->findBlock(record.position);
    const auto hidden = doc->find(QStringLiteral("needle"));
    const auto terminal = doc->findBlock(record.endPosition - 1);
    const qreal height = doc->size().height();
    const int reads = f.adapter.reads;
    const int renders = f.adapter.renders;
    const QString text = doc->toPlainText();
    const auto html = f.dock->htmlSnapshotFor(f.editor, record.version);
    const int revision = doc->revision();
    f.preview()->setTextCursor(hidden);
    QSignalSpy folded(code, &CodeBlockTools::foldChanged);
    QPointer<QToolButton> fold;
    QTRY_VERIFY((fold = foldButton(f)) && fold->isVisible());
    QVERIFY(fold->accessibleName().contains(QStringLiteral("折叠")));
    QPointer<QToolButton> second;
    QTRY_VERIFY((second = copyButton(f, 1)) && second->isVisible());
    const int secondTop = second->parentWidget()->geometry().top();
    QTest::mouseClick(fold, Qt::LeftButton);
    QCOMPARE(folded.count(), 1);
    QVERIFY(first.isVisible() && terminal.isVisible() && next.isVisible());
    QVERIFY(!first.next().isVisible() && !hidden.block().isVisible());
    QCOMPARE(hidden.block().lineCount(), 0);
    QVERIFY(doc->size().height() < height);
    QCOMPARE(f.preview()->textCursor().selectedText(), QStringLiteral("needle"));
    QTRY_VERIFY((fold = foldButton(f)) && fold->accessibleName().contains(QStringLiteral("展开")));
    auto *language = fold->parentWidget()->findChild<QLabel *>(QStringLiteral("NddMarkdownCodeLanguage"));
    QVERIFY(language && language->text().contains(QStringLiteral("已折叠 3 行")));
    QTRY_VERIFY((second = copyButton(f, 1)) && second->isVisible() &&
                second->parentWidget()->geometry().top() < secondTop);
    QVERIFY(second->parentWidget()->geometry().bottom() < f.preview()->cursorRect(QTextCursor(next)).top());
    QCOMPARE(doc->revision(), revision);
    QCOMPARE(doc->toPlainText(), text);
    QCOMPARE(f.dock->htmlSnapshotFor(f.editor, record.version), html);
    QString copied;
    code->setClipboardWriter([&](const QString &value) { copied = value; return true; });
    second->click();
    QCOMPARE(copied, QStringLiteral("next\n"));
    QPointer<QToolButton> copy;
    QTRY_VERIFY((copy = copyButton(f)) && copy->isVisible());
    copy->click();
    QCOMPARE(copied, QStringLiteral("int main() {\n\n\treturn needle;\n}\n"));

    auto *search = f.dock->findChild<PreviewSearch *>();
    search->openSearch();
    auto *query = search->findChild<QLineEdit *>();
    query->setText(QStringLiteral("return"));
    QTRY_VERIFY(!search->isSearching() && search->matchCount() == 1);
    QVERIFY(!hidden.block().isVisible()); // Typing and counting must not unfold text.
    QTest::keyClick(query, Qt::Key_Return);
    QTRY_VERIFY(hidden.block().isVisible());
    QVERIFY(first.next().isVisible());
    QTRY_VERIFY((fold = foldButton(f)) && fold->accessibleName().contains(QStringLiteral("折叠")));
    QCOMPARE(fold->parentWidget()->findChild<QLabel *>(QStringLiteral("NddMarkdownCodeLanguage"))->text(),
             QStringLiteral("cpp"));
    QCOMPARE(f.preview()->textCursor().selectedText(), QStringLiteral("needle"));
    QCOMPARE(doc->toPlainText(), text);
    QCOMPARE(f.dock->htmlSnapshotFor(f.editor, record.version), html);
    QCOMPARE(f.adapter.reads, reads);
    QCOMPARE(f.adapter.renders, renders);
}

void CodeBlockTest::foldedBlocksStayWithSnapshot()
{
    Fixture f(QStringLiteral("```python\n\nfirst\nsecond\n```"));
    auto *code = tools(f);
    auto *doc = f.preview()->document();
    const auto first = doc->find(QStringLiteral("first"));
    const auto hidden = doc->find(QStringLiteral("second"));
    f.preview()->setTextCursor(first);
    auto *contextMenu = openContextMenu(f);
    QVERIFY(contextMenu);
    auto *toggle = contextMenu->findChild<QAction *>(QStringLiteral("NddMarkdownToggleCodeFold"));
    QVERIFY(toggle);
    toggle->trigger();
    contextMenu->close();
    QVERIFY(first.block().isVisible());
    QVERIFY(!hidden.block().isVisible());
    f.dock->findChild<QAction *>(QStringLiteral("NddMarkdownCodeWrap"))->toggle();
    QVERIFY(!hidden.block().isVisible());

    f.controller->setRefreshMode(RefreshMode::Manual);
    f.add(QStringLiteral("```js\nother\nvisible\n```"));
    f.tabs->setCurrentIndex(1);
    f.refresh();
    QVERIFY(f.preview()->document()->find(QStringLiteral("visible")).block().isVisible());
    f.tabs->setCurrentIndex(0);
    QTRY_VERIFY(!code->records().isEmpty() && code->records().first().editor == f.editor);
    QVERIFY(!hidden.block().isVisible());
    QPointer<QToolButton> fold;
    QTRY_VERIFY((fold = foldButton(f)) && fold->accessibleName().contains(QStringLiteral("展开")));
    auto *menu = openContextMenu(f);
    QVERIFY(menu);
    auto *expand = menu->findChild<QAction *>(QStringLiteral("NddMarkdownToggleCodeFold"));
    QVERIFY(expand && expand->text().contains(QStringLiteral("展开")));
    expand->trigger();
    menu->close();
    QVERIFY(hidden.block().isVisible());
    menu = openContextMenu(f);
    QVERIFY(menu);
    QPointer<QAction> oldFold = menu->findChild<QAction *>(QStringLiteral("NddMarkdownToggleCodeFold"));
    QVERIFY(oldFold);
    oldFold->trigger();
    QVERIFY(!hidden.block().isVisible());
    f.editor->setPlainText(QStringLiteral("```cpp\nfirst\nrefreshed\n```"));
    f.refresh();
    if (oldFold)
        oldFold->trigger();
    QVERIFY(f.preview()->document()->find(QStringLiteral("refreshed")).block().isVisible());
    QTRY_VERIFY((fold = foldButton(f)) && fold->accessibleName().contains(QStringLiteral("折叠")));
}

void CodeBlockTest::emptyFenceLeavesTableMenuAccessible()
{
    Fixture f(QStringLiteral("```\n```\n\n| Name | Count |\n|---|---|\n| Row | 1 |"));
    QVERIFY(!tools(f)->records().isEmpty());
    f.preview()->setTextCursor(f.preview()->document()->find(QStringLiteral("Row")));
    QContextMenuEvent context(QContextMenuEvent::Keyboard, QPoint(), QPoint());
    QCoreApplication::sendEvent(f.preview()->viewport(), &context);
    auto *menu = f.preview()->findChild<QMenu *>(QStringLiteral("NddMarkdownAssetMenu"));
    QVERIFY(menu && menu->findChild<QAction *>(QStringLiteral("NddMarkdownViewTable")));
    menu->close();
}

void CodeBlockTest::codeBlockMarginsAndSafeHtmlTolerance()
{
    const QString source = QStringLiteral(
        "<https://example.org>\n\n"
        "<br>\n\n"
        "<!-- single line comment -->\n\n"
        "<details><summary>Info</summary></details>\n\n"
        "<!--\n```\nignored fence in comment\n```\n-->\n\n"
        "```cpp\nline1();\nline2();\nline3();\n```\n");
    Fixture f(source);
    auto *code = tools(f);
    QCOMPARE(code->records().size(), 1);
    QVERIFY(code->records().first().reliable);
    QCOMPARE(code->records().first().text,
             QStringLiteral("line1();\nline2();\nline3();\n"));

    QTextDocument *doc = f.preview()->document();
    const QTextBlock b1 = doc->findBlock(code->records().first().position);
    const QTextBlock b2 = b1.next();
    const QTextBlock b3 = b2.next();
    const QTextBlock b4 = b3.next();
    QVERIFY(b1.isValid() && b2.isValid() && b3.isValid() && b4.isValid());
    QCOMPARE(b1.blockFormat().bottomMargin(), 0.0);
    QCOMPARE(b2.blockFormat().topMargin(), 0.0);
    QCOMPARE(b2.blockFormat().bottomMargin(), 0.0);
    QCOMPARE(b3.blockFormat().topMargin(), 0.0);
    QCOMPARE(b3.blockFormat().bottomMargin(), 0.0);
    QVERIFY(b4.text().isEmpty());
    QVERIFY(b4.blockFormat().hasProperty(CodeBlockTools::TerminalPaddingProperty));
    QCOMPARE(b4.blockFormat().bottomMargin(), 8.0);
    QCOMPARE(b4.charFormat().fontPointSize(), 4.0);
    auto *wrap = f.dock->findChild<QAction *>(QStringLiteral("NddMarkdownCodeWrap"));
    wrap->toggle();
    QCOMPARE(b4.charFormat().fontPointSize(), 4.0);
    f.dock->setReadingFont(QFont(QStringLiteral("Arial"), 12), 1.5);
    QCOMPARE(b4.charFormat().fontPointSize(), 4.0);
    QCOMPARE(b3.charFormat().fontPointSize(), 18.0);

    const QString exported = CodeBlockTools::htmlForExport(doc);
    QVERIFY(!exported.contains(QStringLiteral("font-size:4pt")));
}

void CodeBlockTest::screenshots()
{
    const QString directory = qEnvironmentVariable("MARKDOWNVIEW_SCREENSHOT_DIR");
    if (!directory.isEmpty()) {
        Fixture visual(QStringLiteral("```python\ndef greet(name):\n    return f\"Hello, {name}!\"\n\nprint(greet(\"Markdown\"))\n```\n\n"
                                      "```json\n{\n  \"theme\": \"dark\",\n  \"copy\": true\n}\n```\n\n"
                                      "```bash\ngit status --short\n````\n"));
        visual.dock->findChild<QAction *>(QStringLiteral("NddMarkdownOutlineVisible"))->setChecked(false);
        visual.dock->findChild<QAction *>(QStringLiteral("NddMarkdownCodeLineNumbers"))->setChecked(true);
        visual.window.resizeDocks({visual.dock}, {540}, Qt::Horizontal);
        QTest::qWait(80);
        QVERIFY(QDir().mkpath(directory));
        QVERIFY(visual.window.grab().save(directory + QStringLiteral("/req007-code.png")));
        QVERIFY(visual.dock->grab().save(directory + QStringLiteral("/req007-code-inline.png")));
        QVERIFY(tools(visual)->copyBlock(0));
        QTest::qWait(20);
        QVERIFY(visual.window.grab().save(directory + QStringLiteral("/req007-code-copied.png")));
        visual.controller->setRefreshMode(RefreshMode::Manual);
        visual.editor->setPlainText(QStringLiteral("changed"));
        QVERIFY(tools(visual)->copyBlock(0));
        QCoreApplication::processEvents();
        QVERIFY(visual.window.grab().save(directory + QStringLiteral("/req007-code-stale.png")));
        QPalette dark = visual.dock->palette();
        dark.setColor(QPalette::Base, QColor(QStringLiteral("#171a21")));
        dark.setColor(QPalette::AlternateBase, QColor(QStringLiteral("#232832")));
        dark.setColor(QPalette::Text, QColor(QStringLiteral("#e2e6ef")));
        visual.dock->setPalette(dark);
        QTest::qWait(80);
        QVERIFY(visual.window.grab().save(directory + QStringLiteral("/req007-code-dark.png")));
    }
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTemporaryDir config;
    if (!config.isValid())
        return 2;
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, config.path());
    CodeBlockTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "code_block_test.moc"
