#include "preview_search.h"
#include "heading_outline.h"
#include "host_adapter.h"
#include "markdown_preview_dock.h"
#include "preview_controller.h"
#include "preview_theme.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QDir>
#include <QElapsedTimer>
#include <QInputMethodEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenu>
#include <QScrollBar>
#include <QShortcut>
#include <QTabWidget>
#include <QTextBlock>
#include <QTextEdit>
#include <QSettings>
#include <QTemporaryDir>
#include <QTextLayout>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtTest>
#include <memory>

namespace {
class SearchAdapter final : public HostAdapter
{
public:
    explicit SearchAdapter(QTabWidget *tabs) : tabs(tabs) {}
    struct Cache { QPointer<QWidget> window; QPointer<QTextEdit> preview; bool current = false; };
    QTabWidget *tabs;
    QHash<QWidget *, Cache> cache;
    int renders = 0;
    int navigations = 0;
    bool failRefresh = false;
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
        return {qobject_cast<QTextEdit *>(editor)->toPlainText(), QString(), true};
    }
    SourceNavigationResult navigateSource(QWidget *editor, int line, int offset,
        const std::function<bool()> &valid) override
    {
        if (!valid()) return {false, QStringLiteral("expired")};
        auto *edit = qobject_cast<QTextEdit *>(editor);
        const QTextBlock block = edit->document()->findBlockByNumber(line);
        if (!block.isValid() || edit->toPlainText().left(block.position()).toUcs4().size() != offset)
            return {false, QStringLiteral("wrong source position")};
        ++navigations;
        QTextCursor cursor(block);
        QScrollBar *bar = edit->verticalScrollBar();
        bar->setValue(bar->value() + edit->cursorRect(cursor).top());
        return {valid(), QString()};
    }
};

struct Fixture
{
    QMainWindow window;
    QTabWidget *tabs = new QTabWidget(&window);
    SearchAdapter adapter{tabs};
    std::unique_ptr<PreviewController> controller;
    MarkdownPreviewDock *dock = nullptr;
    HeadingOutline *outline = nullptr;
    QTextEdit *editor = nullptr;
    explicit Fixture(const QString &text = QStringLiteral("needle middle needle"))
    {
        window.setCentralWidget(tabs);
        editor = add(text);
        controller.reset(new PreviewController(&window, &adapter));
        dock = window.findChild<MarkdownPreviewDock *>();
        outline = dock->findChild<HeadingOutline *>();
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
    void activate(int index) { outline->headingActivated(outline->headings().at(index)); }
    QTextEdit *preview() { return adapter.cache.value(tabs->currentWidget()).preview; }
};
PreviewSearch *search(Fixture &f)
{
    auto *result = f.dock->findChild<PreviewSearch *>();
    result->openSearch();
    return result;
}
QLineEdit *query(PreviewSearch *s) { return s->findChild<QLineEdit *>(); }
void setQuery(PreviewSearch *s, const QString &text) { query(s)->setText(text); }
void next(PreviewSearch *s, bool previous = false)
{
    s->findChild<QToolButton *>(previous ? QStringLiteral("NddMarkdownSearchPrevious")
                                        : QStringLiteral("NddMarkdownSearchNext"))->click();
}
QString feedback(PreviewSearch *s)
{
    return s->findChild<QLabel *>(QStringLiteral("NddMarkdownSearchMessage"))->text();
}
QString longText(int count = 80)
{
    QString text;
    for (int i = 0; i < count; ++i)
        text += QStringLiteral("段落 %1 needle，中文和标点。正文内容。\n\n").arg(i);
    return text;
}
}

class PreviewSearchTest final : public QObject
{
    Q_OBJECT
private slots:
    void init();
    void matching_data();
    void matching();
    void blockAndFormatBoundaries();
    void wrapsAndDoesNotMoveSelection();
    void typingKeepsReadingPosition();
    void emptyAndMultilinePaste();
    void destroyWindowWithQueryMenuOpen();
    void keyboardScopesAndIme();
    void snapshotRefreshPreservesContext();
    void removedTargetFallsBack();
    void manualSnapshotNeverRenders();
    void tabsAndMissingSnapshots();
    void windowIsolationAndClose();
    void hiddenDockPausesAndResumes();
    void exportAndFormattingUnaffected();
    void contentMutationAndDestruction();
    void staleJobsCannotWin();
    void navigationArbitration();
    void queryAndDocumentChangeBetweenBatches();
    void formattingDuringSearch();
    void failureRejectsPartialDocument();
    void themeAndZoom();
    void themedMatchesAndNoResultFeedback();
    void foldedTailDoesNotDelayHighlights();
    void wideTableNavigation();
    void resizeUpdatesHighlights();
    void longDocument_data();
    void longDocument();
    void responsiveLayoutF3AndSelectionPrefill();
    void screenshots();

private:
    std::unique_ptr<QTemporaryDir> m_settingsDir;
};

void PreviewSearchTest::matching_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<QString>("needle");
    QTest::addColumn<bool>("sensitive");
    QTest::addColumn<int>("count");
    QTest::newRow("Chinese") << QStringLiteral("中文，中文。中文！") << QStringLiteral("中文") << false << 3;
    QTest::newRow("punctuation") << QStringLiteral("中文，中文。中文！") << QStringLiteral("，") << false << 1;
    QTest::newRow("case-fold") << QStringLiteral("Needle NEEDLE needle") << QStringLiteral("needle") << false << 3;
    QTest::newRow("case-sensitive") << QStringLiteral("Needle NEEDLE needle") << QStringLiteral("needle") << true << 1;
    QTest::newRow("non-overlap") << QStringLiteral("aaaaa") << QStringLiteral("aa") << false << 2;
    QTest::newRow("emoji") << QString::fromUtf8("😀a😀") << QString::fromUtf8("😀") << false << 2;
    QTest::newRow("spaces-literal") << QStringLiteral("a b a  b") << QStringLiteral("a  b") << false << 1;
    QTest::newRow("no-result") << QStringLiteral("正文") << QStringLiteral("missing") << false << 0;
    QTest::newRow("KMP-prefix") << QStringLiteral("ababababac") << QStringLiteral("ababac") << false << 1;
    QTest::newRow("chunk-boundary") << (QString(4094, QLatin1Char('x')) + QStringLiteral("中文needle尾"))
        << QStringLiteral("中文needle") << false << 1;
}

void PreviewSearchTest::matching()
{
    QFETCH(QString, text); QFETCH(QString, needle); QFETCH(bool, sensitive); QFETCH(int, count);
    Fixture f(text);
    // Use exact plain text for literal-space and very long paragraph fixtures.
    f.preview()->setPlainText(text);
    f.dock->setSearchStatus(f.controller->previewStatus());
    auto *s = search(f);
    s->findChild<QToolButton *>(QStringLiteral("NddMarkdownSearchCase"))->setChecked(sensitive);
    setQuery(s, needle);
    QTRY_VERIFY(!s->isSearching());
    QCOMPARE(s->matchCount(), count);
    QCOMPARE(s->currentIndex(), count ? 0 : -1);
}

void PreviewSearchTest::blockAndFormatBoundaries()
{
    Fixture f(QStringLiteral("# needle\n\nnee**dl**e [needle](https://example.invalid)\n\n"
        "| col | col |\n|---|---|\n| needle | needle |\n\n```text\nneedle\n```\n\nnee\n\ndle"));
    auto *s = search(f);
    setQuery(s, QStringLiteral("needle"));
    QTRY_VERIFY(!s->isSearching());
    QCOMPARE(s->matchCount(), 6);
    setQuery(s, QStringLiteral("needleneedle"));
    QTRY_VERIFY(!s->isSearching());
    QCOMPARE(s->matchCount(), 0);
    setQuery(s, QStringLiteral("https://example.invalid"));
    QTRY_VERIFY(!s->isSearching());
    QCOMPARE(s->matchCount(), 0);
}

void PreviewSearchTest::wrapsAndDoesNotMoveSelection()
{
    Fixture f(longText(3));
    QMetaObject::invokeMethod(f.controller.get(), "setSyncScrolling", Q_ARG(bool, false));
    QTextCursor cursor = f.preview()->textCursor();
    cursor.setPosition(1); cursor.setPosition(4, QTextCursor::KeepAnchor);
    f.preview()->setTextCursor(cursor);
    auto *s = search(f);
    setQuery(s, QStringLiteral("needle"));
    QTRY_COMPARE(s->matchCount(), 3);
    QTRY_VERIFY(!s->isSearching());
    next(s, true);
    QCOMPARE(s->currentIndex(), 2);
    QVERIFY(feedback(s).contains(QStringLiteral("末尾")));
    next(s);
    QCOMPARE(s->currentIndex(), 0);
    QVERIFY(feedback(s).contains(QStringLiteral("开头")));
    QCOMPARE(f.preview()->textCursor().selectedText(), cursor.selectedText());
    QCOMPARE(f.adapter.navigations, 0);
}

void PreviewSearchTest::typingKeepsReadingPosition()
{
    Fixture f(longText());
    QMetaObject::invokeMethod(f.controller.get(), "setSyncScrolling", Q_ARG(bool, false));
    auto *s = search(f);
    QTest::qWait(100);
    auto *bar = f.preview()->verticalScrollBar();
    bar->setValue(bar->maximum() / 2);
    const int position = bar->value();
    setQuery(s, QStringLiteral("needle"));
    QTRY_VERIFY(!s->isSearching());
    QCOMPARE(s->matchCount(), 80);
    QCOMPARE(bar->value(), position);
    next(s);
    QTRY_VERIFY(bar->value() < position);
    QTextCursor target(f.preview()->document()); target.setPosition(s->currentPosition());
    QVERIFY(f.preview()->viewport()->rect().intersects(f.preview()->cursorRect(target)));
}

void PreviewSearchTest::emptyAndMultilinePaste()
{
    Fixture f;
    auto *s = search(f);
    QApplication::clipboard()->setText(QStringLiteral("needle\r\nother"));
    QTest::keyClick(query(s), Qt::Key_V, Qt::ControlModifier);
    QCOMPARE(query(s)->text(), QStringLiteral("needle"));
    QVERIFY(feedback(s).contains(QStringLiteral("第一行")));
    QTRY_COMPARE(s->matchCount(), 2);
    setQuery(s, QString());
    QCOMPARE(s->matchCount(), 0);
    QVERIFY(f.preview()->extraSelections().isEmpty());
    QCOMPARE(s->findChild<QLabel *>(QStringLiteral("NddMarkdownSearchCount"))->text(), QStringLiteral("0/0"));
    setQuery(s, QStringLiteral("\nneedle"));
    QCOMPARE(query(s)->text(), QString());
    QVERIFY(feedback(s).contains(QStringLiteral("第一行")));
}

void PreviewSearchTest::destroyWindowWithQueryMenuOpen()
{
    auto fixture = std::make_unique<Fixture>();
    auto *edit = query(search(*fixture));
    // Unblock a regressed QMenu::exec() so the assertion fails without hanging.
    QTimer::singleShot(0, edit, [edit]() {
        if (auto *menu = edit->findChild<QMenu *>()) menu->close();
    });
    const QPoint pos = edit->rect().center();
    QContextMenuEvent event(QContextMenuEvent::Mouse, pos, edit->mapToGlobal(pos));
    QApplication::sendEvent(edit, &event);
    QPointer<QMenu> menu = edit->findChild<QMenu *>();
    QVERIFY(menu && menu->isVisible());
    fixture.reset();
    QVERIFY(menu.isNull());
}

void PreviewSearchTest::keyboardScopesAndIme()
{
    Fixture f;
    auto *s = f.dock->findChild<PreviewSearch *>();
    QShortcut hostFind(QKeySequence::Find, &f.window);
    int hostCalls = 0;
    connect(&hostFind, &QShortcut::activated, &f.window, [&]() { ++hostCalls; });
    f.window.activateWindow();
    f.editor->setFocus();
    QTest::qWait(30);
    QTest::keyClick(f.editor, Qt::Key_F, Qt::ControlModifier);
    QCOMPARE(hostCalls, 1);
    QVERIFY(!s->isOpen());
    f.preview()->setFocus();
    QTest::keyClick(f.preview(), Qt::Key_F, Qt::ControlModifier);
    QVERIFY(s->isOpen());
    QCOMPARE(QApplication::focusWidget(), query(s));
    QCOMPARE(hostCalls, 1);
    setQuery(s, QStringLiteral("needle"));
    QTRY_VERIFY(!s->isSearching());
    QTest::keyClick(query(s), Qt::Key_Return);
    QCOMPARE(s->currentIndex(), 1);
    f.preview()->setFocus();
    QTest::keyClick(f.preview(), Qt::Key_Return, Qt::ShiftModifier);
    QCOMPARE(s->currentIndex(), 0);
    query(s)->setFocus();
    QInputMethodEvent preedit(QStringLiteral("ni"), {});
    QApplication::sendEvent(query(s), &preedit);
    QTest::keyClick(query(s), Qt::Key_Return);
    QCOMPARE(s->currentIndex(), 0);
    QInputMethodEvent commit;
    QApplication::sendEvent(query(s), &commit);
    QTest::keyClick(query(s), Qt::Key_Escape);
    QVERIFY(!s->isOpen());
    QCOMPARE(QApplication::focusWidget(), f.preview());
    QVERIFY(query(s)->text().isEmpty());
    QVERIFY(f.preview()->extraSelections().isEmpty());
}

void PreviewSearchTest::snapshotRefreshPreservesContext()
{
    Fixture f(QStringLiteral("alpha needle unique first\n\nbeta needle unique second"));
    f.controller->setRefreshMode(RefreshMode::Manual);
    auto *s = search(f);
    setQuery(s, QStringLiteral("needle"));
    QTRY_VERIFY(!s->isSearching()); next(s);
    const int oldPosition = s->currentPosition();
    f.editor->setPlainText(QStringLiteral("new needle inserted\n\nalpha needle unique first\n\nbeta needle unique second"));
    f.refresh();
    QTRY_VERIFY(!s->isSearching());
    QCOMPARE(s->matchCount(), 3);
    QCOMPARE(s->currentIndex(), 2);
    QVERIFY(s->currentPosition() > oldPosition);
}

void PreviewSearchTest::removedTargetFallsBack()
{
    Fixture f(QStringLiteral("alpha needle unique first\n\nbeta needle unique second"));
    f.controller->setRefreshMode(RefreshMode::Manual);
    auto *s = search(f); setQuery(s, QStringLiteral("needle"));
    QTRY_VERIFY(!s->isSearching()); next(s);
    f.editor->setPlainText(QStringLiteral("different needle\n\nother needle")); f.refresh();
    QTRY_VERIFY(!s->isSearching());
    QCOMPARE(s->matchCount(), 2); QCOMPARE(s->currentIndex(), 0);
}

void PreviewSearchTest::manualSnapshotNeverRenders()
{
    Fixture f;
    f.controller->setRefreshMode(RefreshMode::Manual);
    auto *s = search(f); setQuery(s, QStringLiteral("needle"));
    QTRY_VERIFY(!s->isSearching());
    const int renders = f.adapter.renders;
    f.editor->setPlainText(QStringLiteral("new source without old query"));
    QTest::qWait(100);
    QCOMPARE(s->matchCount(), 2);
    QVERIFY(feedback(s).contains(QStringLiteral("待刷新")));
    next(s);
    QCOMPARE(f.adapter.navigations, 0);
    QCOMPARE(f.adapter.renders, renders);
    f.refresh();
    QTRY_VERIFY(!s->isSearching());
    QCOMPARE(s->matchCount(), 0);
    QVERIFY(!feedback(s).contains(QStringLiteral("待刷新")));
}

void PreviewSearchTest::tabsAndMissingSnapshots()
{
    Fixture f;
    f.controller->setRefreshMode(RefreshMode::Manual);
    auto *s = search(f); setQuery(s, QStringLiteral("needle"));
    QTRY_VERIFY(!s->isSearching());
    auto *other = f.add(QStringLiteral("needle only once"));
    const int renders = f.adapter.renders;
    f.tabs->setCurrentWidget(other);
    QTRY_COMPARE(s->matchCount(), 0);
    QVERIFY(feedback(s).contains(QStringLiteral("没有可搜索")));
    QCOMPARE(query(s)->text(), QStringLiteral("needle"));
    QCOMPARE(f.adapter.renders, renders);
    f.refresh(); QTRY_VERIFY(!s->isSearching()); QCOMPARE(s->matchCount(), 1);
    f.tabs->setCurrentWidget(f.editor);
    QTRY_COMPARE(s->matchCount(), 2);
    QVERIFY(!s->isSearching());
    f.dock->showMessage(QStringLiteral("needle"), QStringLiteral("needle error"));
    QCOMPARE(s->matchCount(), 0);
}

void PreviewSearchTest::windowIsolationAndClose()
{
    Fixture first, second;
    auto *a = search(first); auto *b = search(second);
    setQuery(a, QStringLiteral("needle")); setQuery(b, QStringLiteral("middle"));
    QTRY_VERIFY(!a->isSearching() && !b->isSearching());
    QCOMPARE(a->matchCount(), 2); QCOMPARE(b->matchCount(), 1);
    a->findChild<QToolButton *>(QStringLiteral("NddMarkdownSearchCase"))->setChecked(true);
    a->closeSearch();
    QVERIFY(!a->findChild<QToolButton *>(QStringLiteral("NddMarkdownSearchCase"))->isChecked());
    QCOMPARE(query(b)->text(), QStringLiteral("middle"));
    QCOMPARE(b->matchCount(), 1);
    a->openSearch(); QCOMPARE(query(a)->text(), QString());
}

void PreviewSearchTest::hiddenDockPausesAndResumes()
{
    Fixture f;
    f.controller->setRefreshMode(RefreshMode::Manual);
    auto *s = search(f); setQuery(s, QStringLiteral("needle"));
    f.dock->hide();
    QVERIFY(!s->isSearching());
    QTest::qWait(100); QCOMPARE(s->matchCount(), 0);
    QCOMPARE(query(s)->text(), QStringLiteral("needle"));
    f.editor->setPlainText(QStringLiteral("new content"));
    f.dock->show();
    QTRY_COMPARE(s->matchCount(), 2);
    QVERIFY(feedback(s).contains(QStringLiteral("待刷新")));
    f.refresh(); QTRY_VERIFY(!s->isSearching()); QCOMPARE(s->matchCount(), 0);
}

void PreviewSearchTest::exportAndFormattingUnaffected()
{
    Fixture f(QStringLiteral("# needle\n\n**needle** and `needle`"));
    const QString html = f.preview()->document()->toHtml();
    const auto status = f.controller->previewStatus();
    const QByteArray exported = f.dock->htmlSnapshotFor(status.activeEditor, status.displayedVersion);
    QTextEdit::ExtraSelection external;
    external.cursor = QTextCursor(f.preview()->document());
    external.cursor.setPosition(0); external.cursor.setPosition(1, QTextCursor::KeepAnchor);
    external.format.setUnderlineStyle(QTextCharFormat::WaveUnderline);
    f.preview()->setExtraSelections({external});
    auto *s = search(f); setQuery(s, QStringLiteral("needle"));
    QTRY_VERIFY(!s->isSearching());
    QCOMPARE(f.preview()->extraSelections().size(), 4);
    QCOMPARE(f.preview()->document()->toHtml(), html);
    QCOMPARE(f.dock->htmlSnapshotFor(status.activeEditor, status.displayedVersion), exported);
    s->closeSearch();
    QCOMPARE(f.preview()->extraSelections().size(), 1);
    QCOMPARE(f.preview()->extraSelections().first().format, external.format);
    QCOMPARE(f.preview()->document()->toHtml(), html);
}

void PreviewSearchTest::contentMutationAndDestruction()
{
    auto fixture = std::unique_ptr<Fixture>(new Fixture(longText()));
    auto *s = search(*fixture); setQuery(s, QStringLiteral("needle"));
    fixture->preview()->setPlainText(QStringLiteral("changed without accepted snapshot"));
    QTest::qWait(100);
    QCOMPARE(s->matchCount(), 0);
    fixture->refresh(); QTRY_VERIFY(!s->isSearching());
    QCOMPARE(s->matchCount(), 80);
    fixture->preview()->setDocument(new QTextDocument(fixture->preview()));
    QTest::qWait(100); QCOMPARE(s->matchCount(), 0);
    fixture->refresh();
    setQuery(s, QStringLiteral("new query"));
    QPointer<PreviewSearch> guarded = s;
    fixture.reset();
    QTest::qWait(100);
    QVERIFY(guarded.isNull());
}

void PreviewSearchTest::staleJobsCannotWin()
{
    Fixture f(longText(1000));
    auto *s = search(f);
    setQuery(s, QStringLiteral("needle"));
    setQuery(s, QStringLiteral("missing"));
    QTRY_VERIFY(!s->isSearching());
    QCOMPARE(s->matchCount(), 0);
    setQuery(s, QStringLiteral("needle"));
    QTest::qWait(80);
    s->closeSearch();
    QTest::qWait(150); QCOMPARE(s->matchCount(), 0);
    QVERIFY(f.preview()->extraSelections().isEmpty());
}

void PreviewSearchTest::queryAndDocumentChangeBetweenBatches()
{
    QWidget editor, secondEditor;
    QTextEdit view;
    view.setPlainText(QStringLiteral("needle ").repeated(200000));
    PreviewSearch s;
    s.setSnapshot(&view, &editor, 1);
    s.openSearch();
    setQuery(&s, QStringLiteral("needle"));
    QTRY_VERIFY(s.matchCount() > 0);
    QVERIFY(s.isSearching());
    setQuery(&s, QStringLiteral("absent"));
    s.setSnapshot(&view, &secondEditor, 2);
    QTRY_VERIFY_WITH_TIMEOUT(!s.isSearching(), 10000);
    QCOMPARE(s.matchCount(), 0);
    setQuery(&s, QStringLiteral("needle"));
    QTRY_VERIFY(s.matchCount() > 0);
    view.setPlainText(QStringLiteral("replacement"));
    s.setSnapshot(&view, &secondEditor, 3);
    QTRY_VERIFY(!s.isSearching());
    QCOMPARE(s.matchCount(), 0);
    QTest::qWait(100);
    QCOMPARE(s.matchCount(), 0);
}

void PreviewSearchTest::formattingDuringSearch()
{
    Fixture f(longText(500));
    auto *s = search(f);
    setQuery(s, QStringLiteral("needle"));
    QFont font; font.setPointSizeF(15);
    f.dock->setReadingFont(font, 1.2);
    QTRY_VERIFY(!s->isSearching());
    QCOMPARE(s->matchCount(), 500);
    QVERIFY(!f.preview()->extraSelections().isEmpty());
    QVERIFY(f.preview()->extraSelections().size() <= 256);
}

void PreviewSearchTest::failureRejectsPartialDocument()
{
    Fixture f;
    f.controller->setRefreshMode(RefreshMode::Manual);
    auto *s = search(f);
    setQuery(s, QStringLiteral("needle"));
    QTRY_COMPARE(s->matchCount(), 2);
    f.adapter.failRefresh = true;
    f.editor->setPlainText(QStringLiteral("needle partial update"));
    f.refresh();
    QTest::qWait(100);
    QCOMPARE(s->matchCount(), 0);
    QVERIFY(feedback(s).contains(QStringLiteral("没有可搜索")));
}

void PreviewSearchTest::navigationArbitration()
{
    Fixture f(QStringLiteral("# heading\n\n") + longText());
    auto *s = search(f); setQuery(s, QStringLiteral("needle"));
    QTRY_VERIFY(!s->isSearching());
    f.activate(0);
    const int sourceNavigations = f.adapter.navigations;
    next(s, true);
    const int position = f.preview()->verticalScrollBar()->value();
    QVERIFY(position > 0);
    f.window.resize(1000, 620);
    QTest::qWait(150);
    QCOMPARE(f.adapter.navigations, sourceNavigations);
    QVERIFY(f.dock->hasNavigationTarget());
    f.preview()->verticalScrollBar()->triggerAction(QAbstractSlider::SliderToMinimum);
    QTRY_VERIFY(!f.dock->hasNavigationTarget());
}

void PreviewSearchTest::wideTableNavigation()
{
    QString markdown = QStringLiteral("|") + QStringLiteral(" longcolumnname |").repeated(60);
    markdown += QStringLiteral("\n|") + QStringLiteral(" --- |").repeated(60);
    markdown += QStringLiteral("\n|") + QStringLiteral(" longcolumnvalue |").repeated(59);
    markdown += QStringLiteral(" needle |\n");
    Fixture f(markdown);
    QVERIFY(QMetaObject::invokeMethod(f.controller.get(), "setSyncScrolling", Q_ARG(bool, false)));
    auto *view = f.preview();
    auto *s = search(f);
    setQuery(s, QStringLiteral("needle"));
    QTRY_VERIFY(!s->isSearching());
    QCOMPARE(s->matchCount(), 1);
    QTRY_VERIFY(view->horizontalScrollBar()->maximum() > view->viewport()->width());
    QTextCursor selection(view->document());
    selection.setPosition(1);
    selection.setPosition(4, QTextCursor::KeepAnchor);
    view->setTextCursor(selection);
    const QString html = view->document()->toHtml();
    const int renders = f.adapter.renders;
    next(s);
    QTextCursor target(view->document());
    target.setPosition(s->currentPosition());
    QTRY_VERIFY(view->viewport()->rect().contains(view->cursorRect(target).center()));
    QTextCursor endTarget(target);
    endTarget.movePosition(QTextCursor::NextCharacter, QTextCursor::MoveAnchor, 6);
    QVERIFY(view->viewport()->rect().contains(view->cursorRect(endTarget).center()));
    f.window.resize(1000, 620);
    QTest::qWait(150);
    QVERIFY(view->viewport()->rect().contains(view->cursorRect(target).center()));
    QVERIFY(view->viewport()->rect().contains(view->cursorRect(endTarget).center()));
    QCOMPARE(view->textCursor(), selection);
    QCOMPARE(view->document()->toHtml(), html);
    QCOMPARE(f.adapter.renders, renders);
    QCOMPARE(f.adapter.navigations, 0);
    view->horizontalScrollBar()->triggerAction(QAbstractSlider::SliderToMinimum);
    QVERIFY(!f.dock->hasNavigationTarget());
    f.window.resize(1050, 640);
    QTest::qWait(100);
    QCOMPARE(view->horizontalScrollBar()->value(), 0);
}

void PreviewSearchTest::resizeUpdatesHighlights()
{
    Fixture f(QStringLiteral("needle\n\n").repeated(100));
    QVERIFY(QMetaObject::invokeMethod(f.controller.get(), "setSyncScrolling", Q_ARG(bool, false)));
    f.window.resize(1100, 350);
    auto *view = f.preview();
    auto *s = search(f);
    setQuery(s, QStringLiteral("needle"));
    QTRY_VERIFY(!s->isSearching());
    QTRY_VERIFY(!view->extraSelections().isEmpty());
    const int before = view->extraSelections().size();
    const int height = view->viewport()->height();
    const int renders = f.adapter.renders;
    QCOMPARE(view->verticalScrollBar()->value(), 0);
    f.window.resize(1100, 1000);
    QTRY_VERIFY(view->viewport()->height() > height * 2);
    QTRY_VERIFY(view->extraSelections().size() > before * 2);
    QCOMPARE(view->verticalScrollBar()->value(), 0);
    QCOMPARE(s->matchCount(), 100);
    QCOMPARE(f.adapter.renders, renders);
}

void PreviewSearchTest::themeAndZoom()
{
    Fixture f;
    auto *s = search(f); setQuery(s, QStringLiteral("needle"));
    QTRY_VERIFY(!s->isSearching());
    QPalette dark = f.preview()->palette();
    dark.setColor(QPalette::Base, QColor(25, 25, 25));
    dark.setColor(QPalette::Text, Qt::white);
    dark.setColor(QPalette::Highlight, QColor(80, 140, 220));
    dark.setColor(QPalette::HighlightedText, Qt::black);
    f.preview()->setPalette(dark);
    s->updateHighlights();
    QCOMPARE(f.preview()->extraSelections().last().format.background().color(), dark.color(QPalette::Highlight));
    QFont font; font.setPointSizeF(14);
    f.dock->setReadingFont(font, 1.25);
    QTRY_VERIFY(!s->isSearching());
    QCOMPARE(s->matchCount(), 2);
}

void PreviewSearchTest::themedMatchesAndNoResultFeedback()
{
    QWidget editor;
    QTextEdit view;
    view.setMarkdown(QStringLiteral("**Needle** and needle"));
    view.show();
    PreviewSearch bar;
    bar.resize(820, 80);
    bar.setSnapshot(&view, &editor, 1);
    bar.openSearch();
    auto *toggle = bar.findChild<QToolButton *>(QStringLiteral("NddMarkdownSearchCase"));
    auto *count = bar.findChild<QLabel *>(QStringLiteral("NddMarkdownSearchCount"));
    QVERIFY(toggle && count);
    QCOMPARE(toggle->text(), QStringLiteral("Aa"));
    QCOMPARE(toggle->accessibleName(), QStringLiteral("区分大小写"));
    QVERIFY(toggle->isCheckable());
    setQuery(&bar, QStringLiteral("NEEDLE"));
    QTRY_VERIFY(!bar.isSearching());
    QCOMPARE(bar.matchCount(), 2);
    QVERIFY(query(&bar)->geometry().left() > bar.width() / 3);
    const auto html = view.document()->toHtml();
    for (const auto &preset : {QStringLiteral("light"), QStringLiteral("dark"), QStringLiteral("warm")}) {
        const auto colors = PreviewTheme::paletteFor(QApplication::palette(), preset);
        const PreviewTheme theme(colors);
        bar.setTheme(colors);
        view.setPalette(colors);
        bar.updateHighlights();
        const auto selections = view.extraSelections();
        QCOMPARE(selections.size(), 2);
        QCOMPARE(selections.first().format.background().color(), theme.match);
        QCOMPARE(selections.last().format.background().color(), theme.currentMatch);
        QCOMPARE(selections.first().format.foreground().color(), theme.matchText);
        QCOMPARE(selections.last().format.foreground().color(), theme.currentMatchText);
        QCOMPARE(bar.currentIndex(), 0);
        QVERIFY(!bar.isSearching());
        QCOMPARE(view.document()->toHtml(), html);
    }
    toggle->click();
    QTRY_VERIFY(!bar.isSearching());
    QCOMPARE(count->text(), QStringLiteral("无结果"));
    QCOMPARE(count->foregroundRole(), QPalette::BrightText);
    QVERIFY(view.extraSelections().isEmpty());
    query(&bar)->clear();
    QCOMPARE(count->foregroundRole(), QPalette::WindowText);
    QCOMPARE(count->text(), QStringLiteral("0/0"));
}

void PreviewSearchTest::foldedTailDoesNotDelayHighlights()
{
    QWidget editor;
    QTextEdit view;
    view.setPlainText(QStringLiteral("needle\nneedle hidden\nneedle visible\nneedle hidden"));
    auto *document = view.document();
    for (const int index : {1, 3}) {
        QTextBlock block = document->findBlockByNumber(index);
        block.setVisible(false);
        block.setLineCount(0);
    }
    document->markContentsDirty(0, document->characterCount());
    view.show();
    PreviewSearch bar;
    bar.setSnapshot(&view, &editor, 1);
    bar.openSearch();
    setQuery(&bar, QStringLiteral("needle"));
    QTRY_VERIFY(!bar.isSearching());
    QCOMPARE(bar.matchCount(), 4);
    QTRY_VERIFY(!view.extraSelections().isEmpty());
    QVERIFY(!feedback(&bar).contains(QStringLiteral("排版中")));
    QVERIFY(!document->lastBlock().isVisible());
    QVERIFY(!document->findBlockByNumber(1).isVisible());
    QCOMPARE(view.verticalScrollBar()->value(), 0);
}

void PreviewSearchTest::longDocument_data()
{
    QTest::addColumn<int>("bytes");
    QTest::newRow("100KiB") << 100 * 1024;
    QTest::newRow("1MiB") << 1024 * 1024;
    QTest::newRow("5MiB") << 5 * 1024 * 1024;
}

void PreviewSearchTest::longDocument()
{
    QFETCH(int, bytes);
    QWidget editor;
    QTextEdit view;
    view.resize(640, 480);
    const int repeats = bytes / 64;
    const QString line = QStringLiteral("needle ").repeated(8) + QStringLiteral("padding\n");
    QCOMPARE(line.size(), 64);
    view.setPlainText(line.repeated(repeats));
    view.show();
    PreviewSearch s;
    s.setSnapshot(&view, &editor, 1); s.openSearch();
    int ticks = 0;
    qint64 longestGap = 0;
    QElapsedTimer gap;
    gap.start();
    QTimer heartbeat;
    connect(&heartbeat, &QTimer::timeout, &s, [&]() {
        ++ticks;
        longestGap = qMax(longestGap, gap.nsecsElapsed());
        gap.restart();
    });
    heartbeat.start(2);
    setQuery(&s, QStringLiteral("needle"));
    QTRY_VERIFY_WITH_TIMEOUT(!s.isSearching(), 30000);
    QTRY_VERIFY_WITH_TIMEOUT(view.document()->lastBlock().layout()->lineCount() > 0, 30000);
    QTRY_VERIFY(!view.extraSelections().isEmpty());
    QTest::qWait(50);
    QCOMPARE(s.matchCount(), repeats * 8);
    QVERIFY(ticks > 1);
    QVERIFY(view.extraSelections().size() <= 256);
    QVERIFY(feedback(&s).contains(QStringLiteral("完整计数")));
    // Search on an already displayed snapshot is measured separately from Qt's
    // initial document layout. Include a no-hit query to isolate highlight cost.
    for (const QString &pattern : {QStringLiteral("absent"), QStringLiteral("needle")}) {
        longestGap = 0;
        gap.restart();
        setQuery(&s, pattern);
        QTRY_VERIFY_WITH_TIMEOUT(!s.isSearching(), 30000);
        QTest::qWait(5);
        QCOMPARE(s.matchCount(), pattern == QStringLiteral("needle") ? repeats * 8 : 0);
        QVERIFY2(longestGap < 250000000, "Searching a displayed snapshot blocked input for >=250ms");
    }
}

void PreviewSearchTest::screenshots()
{
    const QString directory = qEnvironmentVariable("MARKDOWNVIEW_SCREENSHOT_DIR");
    if (!directory.isEmpty()) {
        Fixture f(longText(500));
        auto *s = search(f);
        setQuery(s, QStringLiteral("段落"));
        QTRY_VERIFY(!s->isSearching());
        QCOMPARE(s->matchCount(), 500);
        QDir().mkpath(directory);
        QTest::qWait(100);
        QVERIFY(f.window.grab().save(QDir(directory).filePath(QStringLiteral("req004-search.png"))));
        f.controller->setRefreshMode(RefreshMode::Manual);
        f.editor->append(QStringLiteral("new source"));
        QTest::qWait(100);
        QVERIFY(f.window.grab().save(QDir(directory).filePath(QStringLiteral("req004-search-stale.png"))));
    }
}

void PreviewSearchTest::init()
{
    m_settingsDir.reset(new QTemporaryDir);
    QVERIFY(m_settingsDir->isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir->path());
}

void PreviewSearchTest::responsiveLayoutF3AndSelectionPrefill()
{
    Fixture f(QStringLiteral("alpha target omega target end\n\n") + longText(40));
    auto *s = f.dock->findChild<PreviewSearch *>();
    QVERIFY(s);

    f.window.activateWindow();
    f.preview()->setFocus();
    QTextCursor cursor = f.preview()->document()->find(QStringLiteral("target"));
    QVERIFY(!cursor.isNull());
    f.preview()->setTextCursor(cursor);

    s->openSearch();
    QVERIFY(s->isOpen());
    QCOMPARE(query(s)->text(), QStringLiteral("target"));
    QVERIFY(query(s)->isClearButtonEnabled());
    QTRY_COMPARE(s->matchCount(), 2);
    QCOMPARE(s->currentIndex(), 0);

    QTest::keyClick(query(s), Qt::Key_F3);
    QCOMPARE(s->currentIndex(), 1);
    QTest::keyClick(f.preview(), Qt::Key_F3, Qt::ShiftModifier);
    QCOMPARE(s->currentIndex(), 0);

    setQuery(s, QStringLiteral("needle"));
    QTRY_VERIFY(!s->isSearching());
    QVERIFY(s->matchCount() >= 40);
    QVERIFY(!f.preview()->extraSelections().isEmpty());

    f.dock->outlineVisibleAction()->setChecked(false);
    f.dock->setFloating(true);
    f.dock->resize(620, 480);
    QCoreApplication::processEvents();
    QVERIFY(s->width() >= 460);
    auto *nextBtn = s->findChild<QToolButton *>(QStringLiteral("NddMarkdownSearchNext"));
    auto *caseBtn = s->findChild<QToolButton *>(QStringLiteral("NddMarkdownSearchCase"));
    QVERIFY(nextBtn);
    QVERIFY(caseBtn);
    QVERIFY(qAbs(nextBtn->geometry().center().y() - query(s)->geometry().center().y()) <= 4);

    f.dock->resize(360, 480);
    QCoreApplication::processEvents();
    QVERIFY(s->width() < 380);
    QVERIFY(nextBtn->geometry().top() >= query(s)->geometry().bottom());
    QVERIFY(s->rect().contains(nextBtn->geometry()));
    f.dock->resize(620, 480);
    QTRY_VERIFY(qAbs(nextBtn->geometry().center().y() - query(s)->geometry().center().y()) <= 4);
    QCOMPARE(query(s)->text(), QStringLiteral("needle"));
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setAttribute(Qt::AA_Use96Dpi, true);
    PreviewSearchTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "preview_search_test.moc"
