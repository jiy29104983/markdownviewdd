#include "markdown_preview_dock.h"
#include "heading_outline.h"
#include "diagnostics.h"
#include "preview_search.h"
#include "preview_ui.h"
#include "preview_theme.h"
#include "code_block_tools.h"
#include <QClipboard>
#include <QMenu>
#include <QSplitter>
#include <QTextTable>
#include <QMainWindow>
#include <QToolButton>
#include <QLineEdit>
#include <QAction>

#include <QCoreApplication>
#include <QColor>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QImage>
#include <QLabel>
#include <QMouseEvent>
#include <QPointer>
#include <QPalette>
#include <QScrollBar>
#include <QSettings>
#include <QTextBrowser>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextEdit>
#include <QTextFragment>
#include <QTextFrame>
#include <QTextImageFormat>
#include <QTemporaryDir>
#include <QVBoxLayout>
#include <QWidget>
#include <QtTest>

#include <memory>

namespace {
QWidget *createNativePreview()
{
    auto *preview = new QWidget;
    auto *layout = new QVBoxLayout(preview);
    auto *textEdit = new QTextEdit(preview);
    textEdit->setObjectName(QStringLiteral("textEdit"));
    textEdit->setReadOnly(true);
    layout->addWidget(textEdit);
    return preview;
}
}

class MarkdownPreviewDockLifecycleTest final : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void redesignedChromeRetainsState();
    void nativeReadingThemesAndCompactLayout();
    void focusAndNarrowOutlineStayInLayout();
    void codeHeadersFollowReadingSettings();
    void multilineHighlightUsesIndexedBoundaries();
    void currentPreviewDestructionRestoresFallback();
    void hiddenPreviewDestructionKeepsCurrentPreview();
    void dockDestructionDisconnectsAllPreviewCallbacks();
    void editorDestructionDeleteLaterIsSafe();
    void nativePreviewActivatesAllowedLinks();
    void nativePreviewOpensExternalFragments_data();
    void nativePreviewOpensExternalFragments();
    void nativePreviewScrollsToAnchors();
    void decoratedHeadingLinksFollowSnapshot();
    void readingProgressAndSearchMarkers();
    void nativePreviewRejectsUnsupportedSchemes();
    void nativePreviewSelectionDoesNotOpenLink();
    void htmlSnapshotEmbedsLocalImagesWithoutChangingPreview();
    void htmlSnapshotLimitsAndReusesImages();
    void htmlSnapshotHonorsImageScopeAndCapturedDocument();
    void diagnosticsExcludeLinkAndImageDetails();
    void htmlSnapshotPreservesImageFileNames_data();
    void htmlSnapshotPreservesImageFileNames();
    void htmlSnapshotEscapesMissingImageComments_data();
    void htmlSnapshotEscapesMissingImageComments();
    void documentStyleSafelyMergesAdjacentFragments();
    void documentStyleRefreshesForThemeWithoutChangingPosition();
    void userScrollCancelsOldReadingPosition();
    void oversizedLocalImageScalesToViewportAndExportsOriginal();
    void scrollbarDoesNotToggleReadingLayout_data();
    void scrollbarDoesNotToggleReadingLayout();
    void linkHoverShowsTargetAndUpdatesCursor();
    void zoomControlsAndKeyboardShortcuts();
    void readingPreferencesAndTypographyOptions();

private:
    std::unique_ptr<QTemporaryDir> m_settingsDir;
};

void MarkdownPreviewDockLifecycleTest::init()
{
    m_settingsDir.reset(new QTemporaryDir);
    QVERIFY(m_settingsDir->isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir->path());
}

void MarkdownPreviewDockLifecycleTest::redesignedChromeRetainsState()
{
    PreviewUi::IconEngine icon(PreviewUi::Symbol::Float);
    const QPixmap scaled = icon.scaledPixmap(QSize(16, 16), QIcon::Normal, QIcon::Off, 2.0);
    QCOMPARE(scaled.size(), QSize(32, 32));
    QCOMPARE(scaled.devicePixelRatio(), 2.0);
    QMainWindow owner;
    owner.resize(900, 700);
    auto *dock = new MarkdownPreviewDock(&owner);
    owner.addDockWidget(Qt::LeftDockWidgetArea, dock);
    owner.show();
    QWidget editor;
    auto *native = createNativePreview();
    auto *text = native->findChild<QTextEdit *>();
    text->setMarkdown(QStringLiteral("# Preview\n\nneedle\n\n") + QStringLiteral("paragraph\n\n").repeated(150));
    QVERIFY(dock->adoptNativePreview(native, text, QStringLiteral("/docs/demo.md"), &editor, 1));
    dock->setDocumentInfo(QStringLiteral("/docs/demo.md"));
    dock->setRefreshStatus(QStringLiteral("已更新"), QString());
    dock->setSyncScrolling(false);
    dock->setRefreshMode(RefreshMode::Manual);
    auto *search = dock->findChild<PreviewSearch *>();
    search->setSnapshot(text, &editor, 1);
    search->openSearch();
    auto *query = search->findChild<QLineEdit *>();
    query->setText(QStringLiteral("needle"));
    QTRY_COMPARE(search->matchCount(), 1);
    dock->scrollToRatio(0.45);
    const double readingRatio = dock->scrollRatio();
    const QByteArray html = dock->htmlSnapshotFor(&editor, 1);
    QSignalSpy refresh(dock, &MarkdownPreviewDock::refreshRequested);
    auto *toggle = dock->findChild<QToolButton *>(QStringLiteral("NddMarkdownFloatButton"));
    auto *close = dock->findChild<QToolButton *>(QStringLiteral("NddMarkdownCloseButton"));
    QVERIFY(toggle && close && dock->titleBarWidget());
    const QString screenshotDir = qEnvironmentVariable("MARKDOWNVIEW_SCREENSHOT_DIR");
    auto capture = [dock, screenshotDir](const QString &name) {
        QCoreApplication::processEvents();
        if (!screenshotDir.isEmpty()) {
            QDir().mkpath(screenshotDir);
            return dock->grab().save(QDir(screenshotDir).filePath(name + QStringLiteral(".png")));
        }
        return true;
    };
    QVERIFY(capture(QStringLiteral("ui-docked-search")));
    for (auto area : {Qt::LeftDockWidgetArea, Qt::RightDockWidgetArea}) {
        owner.addDockWidget(area, dock);
        toggle->click();
        QVERIFY(dock->isFloating());
        QVERIFY(toggle->isVisible());
        QCOMPARE(toggle->toolTip(), QStringLiteral("停靠回主窗口"));
        QVERIFY(capture(QStringLiteral("ui-floating")));
        toggle->click();
        QVERIFY(!dock->isFloating());
        QCOMPARE(owner.dockWidgetArea(dock), area);
        QTest::qWait(80);
        QVERIFY(qAbs(dock->scrollRatio() - readingRatio) < 0.03);
        QCOMPARE(query->text(), QStringLiteral("needle"));
        QVERIFY(dock->findChild<QAction *>(QStringLiteral("NddMarkdownManualMode"))->isChecked());
        QCOMPARE(dock->htmlSnapshotFor(&editor, 1), html);
        QCOMPARE(refresh.count(), 0);
    }
    QVERIFY(capture(QStringLiteral("ui-returned")));
    dock->setFloating(true); // Simulate a change outside the explicit button.
    QCOMPARE(toggle->toolTip(), QStringLiteral("停靠回主窗口"));
    dock->resize(300, 550);
    QCoreApplication::processEvents();
    QVERIFY(dock->findChild<HeadingOutline *>()->isHidden());
    for (auto *button : dock->findChildren<QToolButton *>()) {
        if (button->isVisible() && !qobject_cast<QLineEdit *>(button->parentWidget())) {
            QVERIFY2(button->width() >= 24, qPrintable(button->objectName()));
        }
    }
    QVERIFY(capture(QStringLiteral("ui-narrow")));
    dock->resize(650, 550);
    QTRY_VERIFY(!dock->findChild<HeadingOutline *>()->isHidden());
    auto *visible = dock->findChild<QAction *>(QStringLiteral("NddMarkdownOutlineVisible"));
    visible->setChecked(false);
    dock->resize(300, 550);
    dock->resize(650, 550);
    QVERIFY(dock->findChild<HeadingOutline *>()->isHidden());
    dock->setRefreshStatus(QStringLiteral("刷新失败 · 正在显示旧快照：测试原因"), QStringLiteral("测试详情"), true);
    QVERIFY(capture(QStringLiteral("ui-error")));
    QPalette dark = QApplication::palette();
    dark.setColor(QPalette::Window, QColor(35, 38, 42));
    dark.setColor(QPalette::Base, QColor(25, 28, 32));
    dark.setColor(QPalette::WindowText, QColor(225, 228, 232));
    dark.setColor(QPalette::ButtonText, QColor(225, 228, 232));
    dark.setColor(QPalette::Button, QColor(35, 38, 42));
    dark.setColor(QPalette::Text, QColor(225, 228, 232));
    const QPalette original = QApplication::palette();
    QApplication::setPalette(dark);
    QTest::qWait(80);
    QCOMPARE(toggle->palette().color(QPalette::WindowText), dark.color(QPalette::WindowText));
    QVERIFY(capture(QStringLiteral("ui-dark")));
    QApplication::setPalette(original);
    close->click();
    QVERIFY(dock->isHidden());
    dock->show();
    toggle->click();
    QVERIFY(!dock->isFloating());
    QWidget fallback;
    auto *fallbackDock = new MarkdownPreviewDock(&fallback);
    fallbackDock->setFloating(true);
    QVERIFY(!fallbackDock->findChild<QToolButton *>(QStringLiteral("NddMarkdownFloatButton"))->isEnabled());
    QPointer<MarkdownPreviewDock> guarded;
    {
        QMainWindow temporaryOwner;
        guarded = new MarkdownPreviewDock(&temporaryOwner);
        temporaryOwner.addDockWidget(Qt::RightDockWidgetArea, guarded);
        guarded->setFloating(true);
    }
    QVERIFY(guarded.isNull());
}

void MarkdownPreviewDockLifecycleTest::currentPreviewDestructionRestoresFallback()
{
    MarkdownPreviewDock dock;
    QWidget *preview = createNativePreview();
    QWidget editor;
    QVERIFY(dock.adoptNativePreview(preview, preview->findChild<QTextEdit *>(),
                                    QStringLiteral("document.md"),
                                    &editor, 1));

    QTextBrowser *browser = dock.findChild<QTextBrowser *>(
        QStringLiteral("NddMarkdownPreviewBrowser"));
    QVERIFY(browser);
    QVERIFY(browser->isHidden());

    delete preview;

    QVERIFY(!browser->isHidden());
}

void MarkdownPreviewDockLifecycleTest::hiddenPreviewDestructionKeepsCurrentPreview()
{
    MarkdownPreviewDock dock;
    QWidget *firstPreview = createNativePreview();
    QWidget *secondPreview = createNativePreview();
    QWidget firstEditor;
    QWidget secondEditor;
    QVERIFY(dock.adoptNativePreview(firstPreview, firstPreview->findChild<QTextEdit *>(),
                                    QStringLiteral("first.md"),
                                    &firstEditor, 1));
    QVERIFY(dock.adoptNativePreview(secondPreview, secondPreview->findChild<QTextEdit *>(),
                                    QStringLiteral("second.md"),
                                    &secondEditor, 2));

    QTextBrowser *browser = dock.findChild<QTextBrowser *>(
        QStringLiteral("NddMarkdownPreviewBrowser"));
    QVERIFY(browser);
    QVERIFY(firstPreview->isHidden());
    QVERIFY(!secondPreview->isHidden());

    delete firstPreview;

    QVERIFY(!secondPreview->isHidden());
    QVERIFY(browser->isHidden());
}

void MarkdownPreviewDockLifecycleTest::dockDestructionDisconnectsAllPreviewCallbacks()
{
    auto *dock = new MarkdownPreviewDock;
    QPointer<QWidget> firstPreview = createNativePreview();
    QPointer<QWidget> secondPreview = createNativePreview();
    QWidget firstEditor;
    QWidget secondEditor;
    QVERIFY(dock->adoptNativePreview(firstPreview, firstPreview->findChild<QTextEdit *>(),
                                     QStringLiteral("first.md"),
                                     &firstEditor, 1));
    QVERIFY(dock->adoptNativePreview(secondPreview, secondPreview->findChild<QTextEdit *>(),
                                     QStringLiteral("second.md"),
                                     &secondEditor, 2));

    delete dock;

    QVERIFY(firstPreview.isNull());
    QVERIFY(secondPreview.isNull());
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}

void MarkdownPreviewDockLifecycleTest::editorDestructionDeleteLaterIsSafe()
{
    auto *editorOwner = new QObject;
    auto *dock = new MarkdownPreviewDock;
    QPointer<QWidget> preview = createNativePreview();
    QWidget editor;
    QVERIFY(dock->adoptNativePreview(preview, preview->findChild<QTextEdit *>(),
                                     QStringLiteral("document.md"),
                                     &editor, 1));
    connect(editorOwner, &QObject::destroyed, preview.data(), &QObject::deleteLater);

    delete editorOwner;
    delete dock;
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);

    QVERIFY(preview.isNull());
}

void MarkdownPreviewDockLifecycleTest::nativePreviewActivatesAllowedLinks()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QDir root(directory.path());
    MarkdownPreviewDock dock;
    QWidget *preview = createNativePreview();
    QWidget editor;
    QTextEdit *textEdit = preview->findChild<QTextEdit *>(QStringLiteral("textEdit"));
    QVERIFY(textEdit);
    textEdit->setHtml(QStringLiteral(
        "<p><a href=\"https://example.com/path\">External</a></p>"
        "<p><a href=\"guide/next.md\">Relative</a></p>"));
    QVERIFY(dock.adoptNativePreview(
        preview, textEdit, root.filePath(QStringLiteral("current.md")), &editor, 1));
    dock.resize(600, 400);
    dock.show();
    QTest::qWait(1);

    QList<QUrl> openedUrls;
    dock.setUrlOpener([&openedUrls](const QUrl &url) {
        openedUrls.append(url);
        return true;
    });

    QTextCursor external = textEdit->document()->find(QStringLiteral("External"));
    QVERIFY(!external.isNull());
    // find() leaves the cursor just past the link. Click inside the text so
    // font metrics and platform hit-testing cannot place the click outside it.
    external.setPosition(external.selectionStart() + 1);
    QTRY_COMPARE(textEdit->anchorAt(textEdit->cursorRect(external).center()),
                 QStringLiteral("https://example.com/path"));
    QTest::mouseClick(textEdit->viewport(), Qt::LeftButton, Qt::NoModifier,
                      textEdit->cursorRect(external).center());
    QCOMPARE(openedUrls.size(), 1);
    QCOMPARE(openedUrls.constFirst(), QUrl(QStringLiteral("https://example.com/path")));

    QVERIFY(QMetaObject::invokeMethod(
        &dock, "openLink", Qt::DirectConnection,
        Q_ARG(QUrl, QUrl(QStringLiteral("guide/next.md")))));
    QCOMPARE(openedUrls.size(), 2);
    QCOMPARE(openedUrls.constLast(),
             QUrl::fromLocalFile(root.filePath(QStringLiteral("guide/next.md"))));
}

void MarkdownPreviewDockLifecycleTest::nativePreviewOpensExternalFragments_data()
{
    QTest::addColumn<QUrl>("url");
    QTest::newRow("https-root") << QUrl(QStringLiteral("https://example.com#target"));
    QTest::newRow("http-root") << QUrl(QStringLiteral("http://example.com#target"));
    QTest::newRow("root-query") << QUrl(QStringLiteral("https://example.com?mode=1#target"));
}

void MarkdownPreviewDockLifecycleTest::nativePreviewOpensExternalFragments()
{
    QFETCH(QUrl, url);
    MarkdownPreviewDock dock;
    QWidget *preview = createNativePreview();
    QWidget editor;
    QTextEdit *textEdit = preview->findChild<QTextEdit *>(QStringLiteral("textEdit"));
    QVERIFY(textEdit);
    textEdit->setMarkdown(QStringLiteral("[External](%1)").arg(url.toString()));
    QVERIFY(dock.adoptNativePreview(
        preview, textEdit, QDir::temp().filePath(QStringLiteral("current.md")), &editor, 1));
    dock.resize(600, 400);
    dock.show();
    QTest::qWait(1);

    QList<QUrl> openedUrls;
    dock.setUrlOpener([&openedUrls](const QUrl &opened) {
        openedUrls.append(opened);
        return true;
    });
    QTextCursor link = textEdit->document()->find(QStringLiteral("External"));
    QVERIFY(!link.isNull());
    link.setPosition(link.selectionStart() + 1);
    QTRY_COMPARE(QUrl(textEdit->anchorAt(textEdit->cursorRect(link).center())), url);
    QTest::mouseClick(textEdit->viewport(), Qt::LeftButton, Qt::NoModifier,
                     textEdit->cursorRect(link).center());
    QCOMPARE(openedUrls, QList<QUrl>{url});
}

void MarkdownPreviewDockLifecycleTest::nativePreviewScrollsToAnchors()
{
    MarkdownPreviewDock dock;
    QWidget *preview = createNativePreview();
    QWidget editor;
    QTextEdit *textEdit = preview->findChild<QTextEdit *>(QStringLiteral("textEdit"));
    QVERIFY(textEdit);
    QString html = QStringLiteral("<p><a href=\"#target\">Jump</a></p>");
    for (int i = 0; i < 80; ++i) {
        html += QStringLiteral("<p>line %1</p>").arg(i);
    }
    html += QStringLiteral("<a name=\"target\"></a><h2>Target</h2>");
    textEdit->setHtml(html);
    QVERIFY(dock.adoptNativePreview(
        preview, textEdit, QDir::temp().filePath(QStringLiteral("current.md")), &editor, 1));
    dock.resize(500, 250);
    dock.show();
    QTest::qWait(1);
    textEdit->verticalScrollBar()->setValue(0);

    QVERIFY(QMetaObject::invokeMethod(
        &dock, "openLink", Qt::DirectConnection,
        Q_ARG(QUrl, QUrl(QStringLiteral("#target")))));
    QVERIFY(textEdit->verticalScrollBar()->value() > 0);
}

void MarkdownPreviewDockLifecycleTest::decoratedHeadingLinksFollowSnapshot()
{
    MarkdownPreviewDock dock;
    QWidget editor;
    auto *preview = createNativePreview();
    auto *view = preview->findChild<QTextEdit *>();
    const QString filler = QStringLiteral("body\n\n").repeated(45);
    view->setMarkdown(QStringLiteral("# 示例 Qt!\n\n") + filler +
                      QStringLiteral("## 示例 Qt!\n\n") + filler);
    dock.resize(680, 420);
    dock.show();
    QVERIFY(dock.adoptNativePreview(preview, view, QStringLiteral("headings.md"), &editor, 1));
    const auto headings = renderedHeadings(view->document(), &editor, 1);
    QCOMPARE(headings.size(), 2);
    dock.setHeadingSnapshot(headings, &editor, 1);
    auto *button = view->findChild<QToolButton *>(QStringLiteral("NddMarkdownCopyHeadingLink"));
    QVERIFY(button);
    auto *bar = view->verticalScrollBar();
    QTRY_VERIFY(bar->maximum() > 0);
    const auto hover = [&] (int index) {
        QTextCursor cursor(view->document());
        cursor.setPosition(headings[index].blockPosition);
        const auto point = view->cursorRect(cursor).center() + QPoint(8, 0);
        QMouseEvent move(QEvent::MouseMove, point, Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(view->viewport(), &move);
    };
    hover(0);
    QTRY_VERIFY(button->isVisible());
    const auto original = dock.htmlSnapshotFor(&editor, 1);
    button->click();
    QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("#示例-qt"));
    QVERIFY(QMetaObject::invokeMethod(&dock, "openLink", Qt::DirectConnection,
        Q_ARG(QUrl, QUrl(QStringLiteral("#示例-qt-1")))));
    QVERIFY(bar->value() > 0);
    hover(1);
    QTRY_VERIFY(button->toolTip().contains(QStringLiteral("#示例-qt-1")));
    button->click();
    QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("#示例-qt-1"));
    QCOMPARE(dock.htmlSnapshotFor(&editor, 1), original);
    dock.invalidatePreview();
    QVERIFY(!button->isVisible());
}

void MarkdownPreviewDockLifecycleTest::readingProgressAndSearchMarkers()
{
    MarkdownPreviewDock dock;
    QWidget editor;
    auto *preview = createNativePreview();
    auto *view = preview->findChild<QTextEdit *>();
    view->setPlainText(QStringLiteral("needle\nbody\n").repeated(140));
    dock.resize(670, 460);
    dock.show();
    QVERIFY(dock.adoptNativePreview(preview, view, QStringLiteral("long.md"), &editor, 1));
    auto *layer = view->findChild<QWidget *>(QStringLiteral("NddMarkdownDecorations"));
    QVERIFY(layer && layer->testAttribute(Qt::WA_TransparentForMouseEvents));
    auto *bar = view->verticalScrollBar();
    QTRY_VERIFY(bar->maximum() > 0);
    bar->setValue(bar->maximum() / 2);
    QTRY_COMPARE(layer->geometry(), view->viewport()->rect());
    const PreviewTheme theme(view->palette());
    auto strip = [&] {
        auto image = view->viewport()->grab().toImage();
        return image.pixelColor(image.width() / 4, 1);
    };
    QTRY_COMPARE(strip(), theme.accent);
    auto *stats = dock.findChild<QAction *>(QStringLiteral("NddMarkdownReadingStatsEnabled"));
    QVERIFY(stats);
    stats->setChecked(false);
    QTRY_VERIFY(strip() != theme.accent);
    auto *search = dock.findChild<PreviewSearch *>();
    search->setSnapshot(view, &editor, 1);
    search->openSearch();
    auto *query = search->findChild<QLineEdit *>(QStringLiteral("NddMarkdownSearchQuery"));
    query->setText(QStringLiteral("needle"));
    QTRY_COMPARE(search->matchCount(), 140);
    auto markers = [&] {
        const auto image = view->viewport()->grab().toImage();
        int count = 0;
        for (int y = 0; y < image.height(); ++y)
            count += image.pixelColor(image.width() - 2, y) == theme.warning;
        return count;
    };
    QTRY_VERIFY(markers() > 10);
    search->closeSearch();
    QTRY_COMPARE(markers(), 0);
}

void MarkdownPreviewDockLifecycleTest::nativePreviewRejectsUnsupportedSchemes()
{
    MarkdownPreviewDock dock;
    int openCount = 0;
    dock.setUrlOpener([&openCount](const QUrl &) {
        ++openCount;
        return false;
    });

    QVERIFY(QMetaObject::invokeMethod(
        &dock, "openLink", Qt::DirectConnection,
        Q_ARG(QUrl, QUrl(QStringLiteral("https://example.com/failure")))));
    QCOMPARE(openCount, 1);
    QLabel *label = dock.findChild<QLabel *>(QStringLiteral("NddMarkdownLinkFeedback"));
    QVERIFY(label);
    QVERIFY(label->text().contains(QStringLiteral("系统未能打开")));

    QVERIFY(QMetaObject::invokeMethod(
        &dock, "openLink", Qt::DirectConnection,
        Q_ARG(QUrl, QUrl(QStringLiteral("javascript:alert(1)")))));
    QCOMPARE(openCount, 1);
    QVERIFY(label->text().contains(QStringLiteral("不支持协议")));
}

void MarkdownPreviewDockLifecycleTest::nativePreviewSelectionDoesNotOpenLink()
{
    MarkdownPreviewDock dock;
    QWidget *preview = createNativePreview();
    QWidget editor;
    QTextEdit *textEdit = preview->findChild<QTextEdit *>(QStringLiteral("textEdit"));
    QVERIFY(textEdit);
    textEdit->setHtml(QStringLiteral(
        "<p><a href=\"https://example.com\">Selectable link text</a></p>"));
    QVERIFY(dock.adoptNativePreview(
        preview, textEdit, QDir::temp().filePath(QStringLiteral("current.md")), &editor, 1));
    dock.resize(600, 300);
    dock.show();
    QTest::qWait(1);

    int openCount = 0;
    dock.setUrlOpener([&openCount](const QUrl &) {
        ++openCount;
        return true;
    });
    QTextCursor link = textEdit->document()->find(QStringLiteral("Selectable"));
    QVERIFY(!link.isNull());
    link.setPosition(link.selectionStart() + 1);
    QTRY_COMPARE(textEdit->anchorAt(textEdit->cursorRect(link).center()),
                 QStringLiteral("https://example.com"));
    const QPoint start = textEdit->cursorRect(link).center();
    const QPoint end = start + QPoint(80, 0);
    QTest::mousePress(textEdit->viewport(), Qt::LeftButton, Qt::NoModifier, start);
    // Supply held-button state explicitly: offscreen QTest::mouseMove does
    // not synthesize a drag with the left button held down.
    QMouseEvent move(QEvent::MouseMove, end, Qt::NoButton,
                     Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(textEdit->viewport(), &move);
    QTest::mouseRelease(textEdit->viewport(), Qt::LeftButton, Qt::NoModifier, end);

    QCOMPARE(openCount, 0);
    QVERIFY(textEdit->textCursor().hasSelection());
}

void MarkdownPreviewDockLifecycleTest::htmlSnapshotEmbedsLocalImagesWithoutChangingPreview()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QDir root(directory.path());
    QVERIFY(root.mkpath(QStringLiteral("图片 目录")));
    const QString markdownPath = root.filePath(QStringLiteral("文档.md"));
    const QString imagePath = root.filePath(QStringLiteral("图片 目录/示例.png"));
    QImage image(2, 2, QImage::Format_ARGB32);
    image.fill(Qt::red);
    QVERIFY(image.save(imagePath, "PNG"));

    MarkdownPreviewDock dock;
    QWidget *preview = createNativePreview();
    QWidget editor;
    QTextEdit *textEdit = preview->findChild<QTextEdit *>(QStringLiteral("textEdit"));
    QVERIFY(textEdit);
    QVERIFY(dock.adoptNativePreview(preview, textEdit, markdownPath, &editor, 1));
    textEdit->setHtml(QStringLiteral(
        "<p><img src=\"图片 目录/示例.png\"></p>"
        "<p><img src=\"missing.png\"></p>"
        "<p><img src=\"https://example.com/remote.png\"></p>"
        "<p><a href=\"附件/report.pdf\">attachment</a></p>"));
    const QString previewHtml = textEdit->document()->toHtml();

    const QByteArray snapshot = dock.htmlSnapshotFor(&editor, 1);
    QVERIFY(snapshot.contains("data:image/png;base64,"));
    QVERIFY(snapshot.contains("https://example.com/remote.png"));
    QVERIFY(snapshot.contains("missing.png"));
    QVERIFY(snapshot.contains("markdownview-export: local images not embedded"));
    QVERIFY(snapshot.contains("report.pdf"));
    QCOMPARE(textEdit->document()->toHtml(), previewHtml);

    QVERIFY(root.mkpath(QStringLiteral("其他目录")));
    const QString targetPath = root.filePath(QStringLiteral("其他目录/导出.html"));
    QString errorMessage;
    QVERIFY(MarkdownPreviewDock::writeHtmlSnapshot(
        snapshot, targetPath, &errorMessage));
    QVERIFY(errorMessage.isEmpty());
    QFile exported(targetPath);
    QVERIFY(exported.open(QIODevice::ReadOnly));
    QVERIFY(exported.readAll().contains("data:image/png;base64,"));
}

void MarkdownPreviewDockLifecycleTest::htmlSnapshotLimitsAndReusesImages()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QImage image(2, 2, QImage::Format_ARGB32);
    image.fill(Qt::green);
    const QString path = directory.filePath(QStringLiteral("image.png"));
    QVERIFY(image.save(path, "PNG"));
    const qint64 bytes = QFileInfo(path).size();
    const HtmlSnapshot snapshot{
        QStringLiteral("<body><img src=\"image.png\"><img src=\"./image.png?x=1#part\">"
                       "<img src=\"image.png\"></body>"),
        QUrl::fromLocalFile(directory.path() + '/'), {}};

    ImageExportOptions options;
    options.maxImageBytes = bytes - 1;
    const auto oversized = snapshot.encode(this, options);
    QCOMPARE(oversized.filesRead, 0);
    QCOMPARE(oversized.embedded, 0);
    QVERIFY(oversized.html.contains("image.png?x=1#part"));

    options.maxImageBytes = bytes;
    options.maxTotalBytes = bytes * 2;
    const auto limited = snapshot.encode(this, options);
    QCOMPARE(limited.filesRead, 1);
    QCOMPARE(limited.embedded, 2);
    QCOMPARE(limited.html.count("data:image/png;base64,"), 2);
    QCOMPARE(limited.skipped, 1);
    QVERIFY(limited.html.contains("<img src=\"image.png\">"));
    QVERIFY(limited.html.contains("local images not embedded: image.png"));
    QVERIFY(limited.html.endsWith("</body>"));

    QFile fake(directory.filePath(QStringLiteral("fake.png")));
    QVERIFY(fake.open(QIODevice::WriteOnly));
    fake.write("ordinary text");
    fake.close();
    const HtmlSnapshot invalid{QStringLiteral("<img src=\"fake.png\">"), snapshot.baseUrl, {}};
    const auto nonImage = invalid.encode(this);
    QCOMPARE(nonImage.embedded, 0);
    QCOMPARE(nonImage.filesRead, 0);
    QCOMPARE(nonImage.skipped, 1);
}

void MarkdownPreviewDockLifecycleTest::htmlSnapshotHonorsImageScopeAndCapturedDocument()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QDir root(directory.path());
    QVERIFY(root.mkpath(QStringLiteral("docs/images")));
    QImage image(3, 2, QImage::Format_RGB32);
    image.fill(Qt::red);
    QVERIFY(image.save(root.filePath(QStringLiteral("outside.png"))));
    QVERIFY(image.save(root.filePath(QStringLiteral("docs/images/inside.png"))));
    QWidget editor;
    MarkdownPreviewDock dock;
    auto *window = createNativePreview();
    auto *view = window->findChild<QTextEdit *>();
    const QString path = root.filePath(QStringLiteral("docs/current.md"));
    view->setHtml(QStringLiteral("<img src=\"images/inside.png\"><img src=\"../outside.png\">"
                                 "<img src=\"https://example.org/pic.png\">"
                                 "<img src=\"//example.org/network.png\">"));
    QVERIFY(dock.adoptNativePreview(window, view, path, &editor, 1));
    const HtmlSnapshot snapshot = dock.captureHtml(&editor, 1);
    view->setPlainText(QStringLiteral("Different document"));
    dock.invalidatePreview();
    QCOMPARE(snapshot.sourceFilePath, path);
    const auto local = snapshot.encode(this);
    QCOMPARE(local.embedded, 1);
    QCOMPARE(local.skipped, 1);
    QVERIFY(local.html.contains("../outside.png"));
    QVERIFY(!local.html.contains("Different document"));

    const auto all = snapshot.encode(this, {ImageScope::AllLocal});
    QCOMPARE(all.embedded, 2);
    QCOMPARE(all.skipped, 0);
    QVERIFY(all.html.contains("https://example.org/pic.png"));
    QVERIFY(all.html.contains("//example.org/network.png"));
    const auto references = snapshot.encode(this, {ImageScope::ReferencesOnly});
    QCOMPARE(references.filesRead, 0);
    QCOMPARE(references.html, snapshot.html.toUtf8());
}

void MarkdownPreviewDockLifecycleTest::diagnosticsExcludeLinkAndImageDetails()
{
    MarkdownPreviewDock dock;
    dock.setUrlOpener([](const QUrl &) { return false; });
    const QUrl url(QStringLiteral("https://private.example/secret-doc?private-query#private-fragment"));
    QVERIFY(QMetaObject::invokeMethod(&dock, "openLink", Q_ARG(QUrl, url)));
    auto *feedback = dock.findChild<QLabel *>(QStringLiteral("NddMarkdownLinkFeedback"));
    QCOMPARE(feedback->toolTip(), url.toDisplayString());

    const HtmlSnapshot snapshot{QStringLiteral("<img src=\"private-image.png\">"),
                                QUrl::fromLocalFile(m_settingsDir->path() + '/'), {}};
    QVERIFY(snapshot.encode(&dock).html.contains("private-image.png"));
    QFile log(Diagnostics::logFilePath());
    QVERIFY(log.open(QIODevice::ReadOnly));
    const QByteArray content = log.readAll();
    QVERIFY(content.contains("link open failed, scheme=https"));
    QVERIFY(content.contains("skipped=1"));
    for (const char *detail : {"private.example", "secret-doc", "private-query",
                               "private-fragment", "private-image.png"}) {
        QVERIFY(!content.contains(detail));
    }
}

void MarkdownPreviewDockLifecycleTest::htmlSnapshotPreservesImageFileNames_data()
{
    QTest::addColumn<QString>("fileName");
    QTest::addColumn<QString>("altText");
    QTest::addColumn<bool>("parseMarkdown");
    QTest::newRow("apostrophe") << QStringLiteral("it's.png") << QStringLiteral("image") << true;
    QTest::newRow("repeated-spaces") << QStringLiteral("two  spaces.png") << QStringLiteral("image") << true;
    QTest::newRow("ampersand") << QStringLiteral("one & two.png") << QStringLiteral("image") << true;
    QTest::newRow("literal-entity") << QStringLiteral("literal&quot;.png") << QStringLiteral("image") << false;
    QTest::newRow("src-in-alt") << QStringLiteral("real.png") << QStringLiteral("src='decoy.png'") << true;
}

void MarkdownPreviewDockLifecycleTest::htmlSnapshotPreservesImageFileNames()
{
    QFETCH(QString, fileName);
    QFETCH(QString, altText);
    QFETCH(bool, parseMarkdown);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QDir root(directory.path());
    QImage image(2, 2, QImage::Format_ARGB32);
    image.fill(Qt::red);
    QVERIFY(image.save(root.filePath(fileName), "PNG"));
    QFile imageFile(root.filePath(fileName));
    QVERIFY(imageFile.open(QIODevice::ReadOnly));
    const QByteArray expectedDataUrl = "data:image/png;base64," + imageFile.readAll().toBase64();

    MarkdownPreviewDock dock;
    QWidget *preview = createNativePreview();
    QWidget editor;
    QTextEdit *textEdit = preview->findChild<QTextEdit *>(QStringLiteral("textEdit"));
    QVERIFY(textEdit);
    if (parseMarkdown) {
        textEdit->setMarkdown(QStringLiteral("![%1](<%2>)").arg(altText, fileName));
    } else {
        // Exercise a literal entity at the document serialization boundary,
        // independently of the Markdown parser's own entity decoding.
        textEdit->textCursor().insertImage(fileName);
    }
    QVERIFY(dock.adoptNativePreview(
        preview, textEdit, root.filePath(QStringLiteral("current.md")), &editor, 1));
    const QString previewHtml = textEdit->document()->toHtml();
    const QByteArray snapshot = dock.htmlSnapshotFor(&editor, 1);
    QVERIFY(snapshot.contains(expectedDataUrl));
    QVERIFY(!snapshot.contains("local images not embedded"));
    QCOMPARE(textEdit->document()->toHtml(), previewHtml);
}

void MarkdownPreviewDockLifecycleTest::htmlSnapshotEscapesMissingImageComments_data()
{
    QTest::addColumn<int>("hyphens");
    QTest::newRow("two-hyphens") << 2;
    QTest::newRow("three-hyphens") << 3;
    QTest::newRow("five-hyphens") << 5;
}

void MarkdownPreviewDockLifecycleTest::htmlSnapshotEscapesMissingImageComments()
{
    QFETCH(int, hyphens);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    MarkdownPreviewDock dock;
    QWidget *preview = createNativePreview();
    QWidget editor;
    QTextEdit *textEdit = preview->findChild<QTextEdit *>(QStringLiteral("textEdit"));
    QVERIFY(textEdit);
    textEdit->setMarkdown(QStringLiteral("![image](%1><script>alert(1)</script>)")
                              .arg(QString(hyphens, QLatin1Char('-'))));
    QVERIFY(dock.adoptNativePreview(preview, textEdit,
        QDir(directory.path()).filePath(QStringLiteral("current.md")), &editor, 1));
    const QString previewHtml = textEdit->document()->toHtml();
    const QByteArray snapshot = dock.htmlSnapshotFor(&editor, 1);
    const QByteArray marker = "<!-- markdownview-export: local images not embedded: ";
    const int commentStart = snapshot.indexOf(marker);
    QVERIFY(commentStart >= 0);
    QCOMPARE(snapshot.count("-->"), 1);
    QVERIFY(!snapshot.contains("<script>"));
    const int textStart = commentStart + marker.size();
    const QByteArray commentText = snapshot.mid(textStart, snapshot.indexOf("-->") - textStart);
    QVERIFY(!commentText.contains("--"));
    QVERIFY(!commentText.contains('<'));
    QVERIFY(!commentText.contains('>'));
    QVERIFY(commentText.contains("alert(1)"));
    QCOMPARE(textEdit->document()->toHtml(), previewHtml);
}

void MarkdownPreviewDockLifecycleTest::documentStyleSafelyMergesAdjacentFragments()
{
    MarkdownPreviewDock dock;
    QWidget *preview = createNativePreview();
    QWidget editor;
    auto *textEdit = preview->findChild<QTextEdit *>();
    QVERIFY(textEdit);
    QTextCursor cursor(textEdit->document());
    QString expected;
    for (int i = 0; i < 64; ++i) {
        QTextCharFormat format;
        format.setFontFamily(QStringLiteral("serif"));
        format.setFontPointSize(i % 2 ? 18.0 : 11.0);
        const QString part = QStringLiteral("part%1 ").arg(i);
        cursor.insertText(part, format);
        expected += part;
    }
    cursor.setPosition(2);
    cursor.setPosition(12, QTextCursor::KeepAnchor);
    textEdit->setTextCursor(cursor);
    const QString selected = cursor.selectedText();
    QVERIFY(dock.adoptNativePreview(preview, textEdit,
        QDir::temp().filePath(QStringLiteral("current.md")), &editor, 1));
    QCOMPARE(textEdit->toPlainText(), expected);
    QCOMPARE(textEdit->textCursor().selectedText(), selected);
    int fragments = 0;
    const QTextBlock block = textEdit->document()->begin();
    for (auto it = block.begin(); !it.atEnd(); ++it) {
        const QTextFragment fragment = it.fragment();
        if (fragment.isValid()) {
            ++fragments;
            QCOMPARE(fragment.charFormat().fontPointSize(),
                     textEdit->document()->defaultFont().pointSizeF());
        }
    }
    QCOMPARE(fragments, 1);
    QFont font = textEdit->font();
    font.setPointSizeF(16.0);
    dock.setReadingFont(font, 1.0);
    QCOMPARE(textEdit->toPlainText(), expected);
    QCOMPARE(textEdit->textCursor().selectedText(), selected);
}

void MarkdownPreviewDockLifecycleTest::documentStyleRefreshesForThemeWithoutChangingPosition()
{
    MarkdownPreviewDock dock;
    QWidget *preview = createNativePreview();
    QWidget editor;
    QTextEdit *textEdit = preview->findChild<QTextEdit *>(QStringLiteral("textEdit"));
    QVERIFY(textEdit);
    textEdit->setMarkdown(QStringLiteral(
        "# Heading\n\n> Quote\n\n`inline` and [link](https://example.com)\n\n"
        "```cpp\nint value = 1;\n```\n\n| A | B |\n| - | - |\n| 1 | 2 |") +
        QStringLiteral("\n\nA paragraph for scrolling.").repeated(100));
    QVERIFY(dock.adoptNativePreview(
        preview, textEdit, QDir::temp().filePath(QStringLiteral("current.md")), &editor, 9));
    dock.resize(600, 260);
    dock.show();
    QTest::qWait(100);
    QVERIFY(textEdit->verticalScrollBar()->maximum() > 0);
    textEdit->verticalScrollBar()->setValue(
        qRound(textEdit->verticalScrollBar()->maximum() * 0.6));

    QTextBlock heading = textEdit->document()->begin();
    QVERIFY(heading.begin().fragment().charFormat().fontWeight() >= QFont::DemiBold);
    QTextCursor linkCursor = textEdit->document()->find(QStringLiteral("link"));
    QVERIFY(!linkCursor.isNull());
    QVERIFY(linkCursor.charFormat().isAnchor());

    QPalette dark = dock.palette();
    dark.setColor(QPalette::Base, QColor(QStringLiteral("#202124")));
    dark.setColor(QPalette::Text, QColor(QStringLiteral("#f1f3f4")));
    dark.setColor(QPalette::AlternateBase, QColor(QStringLiteral("#303134")));
    dark.setColor(QPalette::Link, QColor(QStringLiteral("#8ab4f8")));
    dock.setPalette(dark);
    QCoreApplication::processEvents();
    QTest::qWait(1);

    QCOMPARE(textEdit->palette().color(QPalette::Base), dark.color(QPalette::Base));
    linkCursor = textEdit->document()->find(QStringLiteral("link"));
    QCOMPARE(linkCursor.charFormat().foreground().color(),
             dark.color(QPalette::Link));
    QTRY_VERIFY_WITH_TIMEOUT(qAbs(dock.scrollRatio() - 0.6) < 0.01, 1000);
}

void MarkdownPreviewDockLifecycleTest::userScrollCancelsOldReadingPosition()
{
    MarkdownPreviewDock dock;
    QWidget editor;
    QWidget *preview = createNativePreview();
    QTextEdit *textEdit = preview->findChild<QTextEdit *>();
    textEdit->setMarkdown(QStringLiteral("Paragraph\n\n").repeated(300));
    QVERIFY(dock.adoptNativePreview(preview, textEdit, QStringLiteral("a.md"), &editor, 1));
    dock.resize(600, 400);
    dock.show();
    dock.setSyncScrolling(false);
    QTest::qWait(100);
    QScrollBar *bar = textEdit->verticalScrollBar();
    QVERIFY(bar->maximum() > 0);
    dock.preserveNativeScrollRatio(&editor, 1, 0.3);
    QTRY_VERIFY_WITH_TIMEOUT(qAbs(dock.scrollRatio() - 0.3) < 0.01, 1000);

    bar->setPageStep(bar->maximum() / 3);
    bar->triggerAction(QAbstractSlider::SliderPageStepAdd);
    QVERIFY(dock.scrollRatio() > 0.5);
    dock.resize(600, 650);
    QTest::qWait(150);
    QVERIFY2(dock.scrollRatio() > 0.5,
             "A layout change must not restore the obsolete 30% position after user scrolling");
}

void MarkdownPreviewDockLifecycleTest::oversizedLocalImageScalesToViewportAndExportsOriginal()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QDir root(directory.path());
    const QString mdPath = root.filePath(QStringLiteral("doc.md"));
    const QString imgPath = root.filePath(QStringLiteral("wide.png"));
    QImage big(1600, 800, QImage::Format_ARGB32);
    big.fill(Qt::blue);
    QVERIFY(big.save(imgPath, "PNG"));

    QMainWindow owner;
    owner.resize(900, 600);
    auto *dock = new MarkdownPreviewDock(&owner);
    owner.addDockWidget(Qt::RightDockWidgetArea, dock);
    dock->findChild<QAction *>(QStringLiteral("NddMarkdownOutlineVisible"))->setChecked(false);
    owner.resizeDocks({dock}, {420}, Qt::Horizontal);
    owner.show();

    QWidget editor;
    auto *preview = createNativePreview();
    auto *textEdit = preview->findChild<QTextEdit *>();
    textEdit->setMarkdown(QStringLiteral("![wide](wide.png)"));
    QVERIFY(dock->adoptNativePreview(preview, textEdit, mdPath, &editor, 1));
    QCoreApplication::processEvents();

    QTextBlock block = textEdit->document()->begin();
    QVERIFY(block.isValid());
    QTextImageFormat fmt;
    for (auto it = block.begin(); !it.atEnd(); ++it) {
        if (it.fragment().charFormat().isImageFormat()) {
            fmt = it.fragment().charFormat().toImageFormat();
            break;
        }
    }
    QVERIFY(fmt.isValid());
    QVERIFY(fmt.width() > 0 && fmt.width() <= textEdit->viewport()->width());
    QVERIFY(qAbs(fmt.width() / fmt.height() - 2.0) < 0.05);

    const QByteArray html = dock->htmlSnapshotFor(&editor, 1);
    QVERIFY(html.contains("data:image/png;base64,"));
    QVERIFY(!html.contains(QByteArray("width=\"") + QByteArray::number(qRound(fmt.width()))));
}

void MarkdownPreviewDockLifecycleTest::scrollbarDoesNotToggleReadingLayout_data()
{
    QTest::addColumn<bool>("image");
    QTest::newRow("reading-width-threshold") << false;
    QTest::newRow("fitted-image") << true;
}

void MarkdownPreviewDockLifecycleTest::scrollbarDoesNotToggleReadingLayout()
{
    QFETCH(bool, image);
    MarkdownPreviewDock dock;
    QWidget editor;
    auto *preview = createNativePreview();
    auto *view = preview->findChild<QTextEdit *>();
    auto *doc = view->document();
    // One pixel above the reading-width threshold crosses it with any
    // non-overlay scrollbar. Exercise image fitting separately below it.
    view->setFixedSize(image ? 540 : 861, 800);
    if (image) {
        view->setMarkdown(QStringLiteral("![image](qrc:/wide.png)"));
        QImage wide(1200, 600, QImage::Format_RGB32);
        wide.fill(Qt::blue);
        doc->addResource(QTextDocument::ImageResource, QUrl(QStringLiteral("qrc:/wide.png")), wide);
    } else {
        view->setMarkdown(QStringLiteral("Paragraph\n\n").repeated(8));
    }
    QVERIFY(dock.adoptNativePreview(preview, view, QStringLiteral("layout.md"), &editor, 1));
    dock.show();
    QTRY_VERIFY(view->isVisible() && !view->verticalScrollBar()->isVisible());
    dock.refreshDocumentStyle(&editor, 1);
    auto layoutWidth = [doc, image]() {
        return image ? doc->begin().begin().fragment().charFormat().toImageFormat().width()
                     : doc->rootFrame()->frameFormat().leftMargin();
    };
    const qreal initial = layoutWidth();
    QVERIFY(image ? (initial > 0 && initial < view->width()) : initial > 14.0);

    // Force the two scrollbar states without relying on line breaking, font
    // metrics or a particular scrollbar thickness to hit an unstable height.
    view->setFixedHeight(80);
    QTRY_VERIFY(view->verticalScrollBar()->isVisible());
    dock.refreshDocumentStyle(&editor, 1);
    QCOMPARE(layoutWidth(), initial);
    QTRY_VERIFY(!view->horizontalScrollBar()->isVisible());
}

void MarkdownPreviewDockLifecycleTest::linkHoverShowsTargetAndUpdatesCursor()
{
    MarkdownPreviewDock dock;
    QWidget *preview = createNativePreview();
    QWidget editor;
    QTextEdit *textEdit = preview->findChild<QTextEdit *>(QStringLiteral("textEdit"));
    QVERIFY(textEdit);
    textEdit->setHtml(QStringLiteral("<p><a href=\"https://example.com/hover\">HoverLink</a> plain</p>"));
    QVERIFY(dock.adoptNativePreview(
        preview, textEdit, QDir::temp().filePath(QStringLiteral("current.md")), &editor, 1));
    dock.setRefreshStatus(QStringLiteral("已更新"), QString());
    dock.resize(600, 300);
    dock.show();
    QTest::qWait(1);

    QTextCursor link = textEdit->document()->find(QStringLiteral("HoverLink"));
    QVERIFY(!link.isNull());
    link.setPosition(link.selectionStart() + 2);
    const QPoint linkPos = textEdit->cursorRect(link).center();
    QTRY_COMPARE(textEdit->anchorAt(linkPos), QStringLiteral("https://example.com/hover"));

    QMouseEvent over(QEvent::MouseMove, linkPos, Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(textEdit->viewport(), &over);
    QCOMPARE(textEdit->viewport()->cursor().shape(), Qt::PointingHandCursor);
    auto *statusLabel = dock.findChild<QLabel *>(QStringLiteral("NddMarkdownPreviewStatusLabel"));
    QVERIFY(statusLabel->text().contains(QStringLiteral("https://example.com/hover")));

    QEvent leave(QEvent::Leave);
    QCoreApplication::sendEvent(textEdit->viewport(), &leave);
    QCOMPARE(statusLabel->text(), QStringLiteral("已更新"));
    auto *focus = dock.findChild<QAction *>(QStringLiteral("NddMarkdownFocusMode"));
    QVERIFY(focus);
    focus->trigger();
    QTRY_VERIFY(!statusLabel->isVisible());
    const auto viewportSize = textEdit->viewport()->size();
    QCoreApplication::sendEvent(textEdit->viewport(), &over);
    QCOMPARE(textEdit->viewport()->cursor().shape(), Qt::PointingHandCursor);
    QVERIFY(!statusLabel->isVisible());
    QCOMPARE(textEdit->viewport()->size(), viewportSize);
}

void MarkdownPreviewDockLifecycleTest::zoomControlsAndKeyboardShortcuts()
{
    MarkdownPreviewDock dock;
    QWidget *preview = createNativePreview();
    QWidget editor;
    QTextEdit *textEdit = preview->findChild<QTextEdit *>();
    textEdit->setMarkdown(QStringLiteral("# Heading\n\nBody text"));
    QVERIFY(dock.adoptNativePreview(preview, textEdit, QStringLiteral("zoom.md"), &editor, 1));
    dock.resize(500, 400);
    dock.show();
    QCoreApplication::processEvents();

    auto *zoomButton = dock.findChild<QToolButton *>(QStringLiteral("NddMarkdownZoomButton"));
    QVERIFY(zoomButton);
    QCOMPARE(zoomButton->text(), QStringLiteral("100%"));
    const qreal basePoints = textEdit->document()->defaultFont().pointSizeF();

    QTest::keyClick(textEdit, Qt::Key_Equal, Qt::ControlModifier);
    QVERIFY(textEdit->document()->defaultFont().pointSizeF() > basePoints);
    QVERIFY(zoomButton->text() != QStringLiteral("100%"));

    QTest::keyClick(textEdit, Qt::Key_Minus, Qt::ControlModifier);
    QCOMPARE(textEdit->document()->defaultFont().pointSizeF(), basePoints);
    QCOMPARE(zoomButton->text(), QStringLiteral("100%"));

    QTest::keyClick(textEdit, Qt::Key_Plus, Qt::ControlModifier);
    QVERIFY(textEdit->document()->defaultFont().pointSizeF() > basePoints);
    zoomButton->click();
    QCOMPARE(textEdit->document()->defaultFont().pointSizeF(), basePoints);
    QCOMPARE(zoomButton->text(), QStringLiteral("100%"));
}

void MarkdownPreviewDockLifecycleTest::readingPreferencesAndTypographyOptions()
{
    MarkdownPreviewDock dock;
    dock.findChild<QAction *>(QStringLiteral("NddMarkdownOutlineVisible"))->setChecked(false);
    QWidget *preview = createNativePreview();
    QWidget editor;
    QTextEdit *textEdit = preview->findChild<QTextEdit *>();
    textEdit->setMarkdown(QStringLiteral("Paragraph line.\n\n> Quoted line."));
    QVERIFY(dock.adoptNativePreview(preview, textEdit, QStringLiteral("prefs.md"), &editor, 1));
    dock.resize(1100, 600);
    dock.show();
    QCoreApplication::processEvents();

    QVERIFY(textEdit->document()->rootFrame()->frameFormat().leftMargin() > 20.0);
    dock.findChild<QAction *>(QStringLiteral("NddMarkdownLimitReadingWidth"))->setChecked(false);
    QCoreApplication::processEvents();
    QCOMPARE(textEdit->document()->rootFrame()->frameFormat().leftMargin(), 14.0);

    auto *relaxed = dock.findChild<QAction *>(QStringLiteral("NddMarkdownRelaxedLineHeight"));
    QVERIFY(relaxed->isChecked());
    QCOMPARE(textEdit->document()->begin().blockFormat().lineHeightType(),
             int(QTextBlockFormat::ProportionalHeight));
    relaxed->setChecked(false);
    QCoreApplication::processEvents();
    QCOMPARE(textEdit->document()->begin().blockFormat().lineHeightType(),
             int(QTextBlockFormat::SingleHeight));

    auto *sans = dock.findChild<QAction *>(QStringLiteral("NddMarkdownSansReadingFont"));
    QVERIFY(!sans->isChecked());
    sans->setChecked(true);
    QCoreApplication::processEvents();
    QVERIFY(!textEdit->document()->defaultFont().family().isEmpty());
}

void MarkdownPreviewDockLifecycleTest::nativeReadingThemesAndCompactLayout()
{
    MarkdownPreviewDock dock;
    MarkdownPreviewDock other;
    QWidget editor;
    auto *preview = createNativePreview();
    auto *view = preview->findChild<QTextEdit *>();
    view->setMarkdown(QStringLiteral("# 甲\n\n乙 😀\n\n~~~python\nreturn 40\n~~~\n\n"
                                     "| 表 | 字 |\n| --- | ---: |\n| 右 | 12 |\n| 末 | 30 |"));
    const QString plain = view->toPlainText();
    dock.resize(870, 600);
    dock.show();
    QVERIFY(dock.adoptNativePreview(preview, view, QStringLiteral("sample.md"), &editor, 5));
    QSignalSpy refresh(&dock, &MarkdownPreviewDock::refreshRequested);
    auto *doc = view->document();
    auto *stats = dock.findChild<QLabel *>(QStringLiteral("NddMarkdownReadingStats"));
    QVERIFY(stats && stats->isVisible());
    QCOMPARE(doc->property(DocumentStyle::ReadingCount).toInt(), 11);
    QVERIFY(stats->text().contains(QStringLiteral("11 字")));
    auto *toolbar = dock.titleBarWidget();
    QVERIFY(toolbar->findChild<QToolButton *>(QStringLiteral("NddMarkdownSyncButton")));
    QVERIFY(toolbar->findChild<QToolButton *>(QStringLiteral("NddMarkdownRefreshButton")));
    QVERIFY(toolbar->findChild<QToolButton *>(QStringLiteral("NddMarkdownOutlineSettings")));
    auto *table = doc->find(QStringLiteral("表")).currentTable();
    QVERIFY(table);
    QVERIFY(table->format().borderCollapse());
    QCOMPARE(table->format().border(), 1.0);
    QCOMPARE(table->cellAt(0, 0).format().toTableCellFormat().leftPadding(), 12.0);
    QVERIFY(table->cellAt(0, 0).format().background() != table->cellAt(1, 0).format().background());
    QVERIFY(table->cellAt(1, 0).format().background() != table->cellAt(2, 0).format().background());
    const auto align = table->cellAt(1, 1).firstCursorPosition().blockFormat().alignment();
    QVERIFY(align.testFlag(Qt::AlignRight));
    auto selection = doc->find(QStringLiteral("return"));
    view->setTextCursor(selection);
    auto lowContrast = dock.palette();
    lowContrast.setColor(QPalette::Base, Qt::white);
    lowContrast.setColor(QPalette::Highlight, Qt::yellow);
    lowContrast.setColor(QPalette::Link, Qt::yellow);
    const PreviewTheme corrected(lowContrast);
    QVERIFY(corrected.accent != Qt::yellow && corrected.link != Qt::yellow);
    const auto sameHost = dock.palette();
    const auto body = doc->find(QStringLiteral("乙")).block();
    QCOMPARE(body.blockFormat().lineHeight(), 150.0);
    auto action = [&dock](const char *name) { return dock.findChild<QAction *>(QLatin1String(name)); };
    action("NddMarkdownTheme_dark")->trigger();
    QTRY_COMPARE(view->palette().color(QPalette::Base), QColor(0x1e2127));
    QCOMPARE(dock.palette(), sameHost);
    QVERIFY(dock.htmlSnapshotFor(&editor, 5).contains("#1e2127"));
    auto *sync = toolbar->findChild<QToolButton *>(QStringLiteral("NddMarkdownSyncButton"));
    QCOMPARE(sync->palette().color(QPalette::Highlight), view->palette().color(QPalette::Highlight));
    auto *icon = toolbar->findChild<QToolButton *>(QStringLiteral("NddMarkdownRefreshButton"));
    QTRY_VERIFY(icon->palette().color(QPalette::WindowText).lightness() > 160);
    QVERIFY(other.findChild<QAction *>(QStringLiteral("NddMarkdownTheme_host"))->isChecked());
    action("NddMarkdownTheme_light")->trigger();
    QTRY_COMPARE(view->palette().color(QPalette::Base), QColor(Qt::white));
    action("NddMarkdownTheme_warm")->trigger();
    QTRY_COMPARE(view->palette().color(QPalette::Base), QColor(0xfffaf0));
    action("NddMarkdownCompactLayout")->setChecked(true);
    action("NddMarkdownReadingStatsEnabled")->setChecked(false);
    QVERIFY(!stats->isVisible());
    QCOMPARE(body.blockFormat().lineHeight(), 125.0);
    QCOMPARE(table->cellAt(0, 0).format().toTableCellFormat().leftPadding(), 7.0);
    QCOMPARE(table->cellAt(1, 1).firstCursorPosition().blockFormat().alignment(), align);
    QCOMPARE(view->textCursor().selectedText(), selection.selectedText());
    QCOMPARE(view->toPlainText(), plain);
    QVERIFY(dock.hasPreviewFor(&editor, 5));
    QCOMPARE(refresh.count(), 0);

    MarkdownPreviewDock reopened;
    QVERIFY(reopened.findChild<QAction *>(QStringLiteral("NddMarkdownTheme_warm"))->isChecked());
    QVERIFY(reopened.findChild<QAction *>(QStringLiteral("NddMarkdownCompactLayout"))->isChecked());
    QVERIFY(!reopened.findChild<QAction *>(QStringLiteral("NddMarkdownReadingStatsEnabled"))->isChecked());
}

void MarkdownPreviewDockLifecycleTest::focusAndNarrowOutlineStayInLayout()
{
    MarkdownPreviewDock dock;
    QWidget editor;
    auto *preview = createNativePreview();
    auto *view = preview->findChild<QTextEdit *>();
    view->setMarkdown(QStringLiteral("# Heading\n\n") + QStringLiteral("Reading.\n\n").repeated(60));
    dock.resize(850, 600);
    dock.show();
    QVERIFY(dock.adoptNativePreview(preview, view, QStringLiteral("focus.md"), &editor, 7));
    dock.setSyncScrolling(false);
    auto *focus = dock.findChild<QAction *>(QStringLiteral("NddMarkdownFocusMode"));
    auto *outline = dock.findChild<HeadingOutline *>();
    auto *splitter = dock.findChild<QSplitter *>();
    auto *toggle = dock.findChild<QToolButton *>(QStringLiteral("NddMarkdownOutlineButton"));
    auto *status = dock.findChild<QWidget *>(QStringLiteral("NddMarkdownStatusRow"));
    auto *mode = dock.findChild<QToolButton *>(QStringLiteral("NddMarkdownRefreshMode"));
    auto *progress = dock.findChild<QLabel *>(QStringLiteral("NddMarkdownReadingProgress"));
    QVERIFY(focus && outline && splitter && toggle && status && mode && progress);
    QTRY_VERIFY(progress->isVisible());
    dock.scrollToRatio(0.5);
    QTRY_COMPARE(progress->text(), QStringLiteral("进度 50%"));
    dock.scrollToRatio(0);
    const int before = view->width();
    toggle->setFocus();
    focus->trigger();
    QTRY_VERIFY(!outline->isVisible() && !status->isVisible() && view->width() > before);
    QCOMPARE(dock.focusWidget(), view);
    QVERIFY(dock.outlineVisibleAction()->isChecked());
    QVERIFY(mode->menu()->menuAction()->isVisible());
    dock.setRefreshStatus(QStringLiteral("待刷新"), QString(), false, true);
    QVERIFY(status->isVisible());
    dock.setRefreshStatus(QStringLiteral("已更新"), QString());
    QVERIFY(!status->isVisible());
    QTest::keyClick(view, Qt::Key_Escape);
    QVERIFY(!focus->isChecked());
    QVERIFY(status->isVisible() && outline->isVisible());
    QTest::qWait(80);
    QCOMPARE(view->verticalScrollBar()->value(), 0);
    // A wide title font must not impose the expanded toolbar's minimum width.
    QFont wideTitle = dock.titleBarWidget()->font();
    wideTitle.setPixelSize(24);
    dock.titleBarWidget()->setFont(wideTitle);
    QCoreApplication::processEvents();
    dock.resize(310, 620);
    QTRY_VERIFY(dock.width() < 355);
    QVERIFY(!mode->isVisible() && mode->menu()->menuAction()->isVisible());
    QVERIFY(outline->isHidden() && !toggle->isChecked());
    toggle->click();
    QTRY_VERIFY(outline->isVisible() && view->isVisible());
    QCOMPARE(splitter->orientation(), Qt::Vertical);
    QVERIFY(outline->geometry().bottom() < splitter->widget(1)->geometry().top());
    QVERIFY(dock.outlineVisibleAction()->isChecked());
    dock.resize(800, 600);
    QTRY_COMPARE(splitter->orientation(), Qt::Horizontal);
    QVERIFY(outline->isVisible());
    QVERIFY(mode->isVisible());
    dock.outlineVisibleAction()->setChecked(false);
    dock.resize(310, 620);
    toggle->click();
    QVERIFY(outline->isVisible());
    dock.resize(830, 650);
    QTRY_VERIFY(!outline->isVisible());
    QVERIFY(!dock.outlineVisibleAction()->isChecked());
}

void MarkdownPreviewDockLifecycleTest::codeHeadersFollowReadingSettings()
{
    MarkdownPreviewDock dock;
    QWidget editor;
    auto *preview = createNativePreview();
    auto *view = preview->findChild<QTextEdit *>();
    const QString code = QStringLiteral("def hello(x):\n\treturn 1\n");
    const QString source = QStringLiteral("~~~python\n%1~~~\n").arg(code);
    view->setMarkdown(source);
    dock.resize(740, 540);
    dock.show();
    QVERIFY(dock.adoptNativePreview(preview, view, QStringLiteral("test.md"), &editor, 1));
    const auto blocks = indexCodeBlocks(view->document(), &editor, 1, &source);
    QVERIFY(blocks.size() == 1 && blocks.first().reliable);
    dock.setCodeSnapshot(blocks, &editor, 1);
    auto *tools = dock.findChild<CodeBlockTools *>();
    QVERIFY(tools);
    auto *numbers = dock.findChild<QAction *>(QStringLiteral("NddMarkdownCodeLineNumbers"));
    QVERIFY(numbers && !numbers->isChecked());
    numbers->setChecked(true);
    QTRY_VERIFY(view->document()->begin().blockFormat().intProperty(CodeBlockTools::LineGutterProperty) > 0);
    const auto html = dock.htmlSnapshotFor(&editor, 1);
    const auto text = view->toPlainText();
    QPointer<QWidget> header;
    QTRY_VERIFY((header = view->viewport()->findChild<QWidget *>(QStringLiteral("NddMarkdownCodeHeader"))) &&
                header->isVisible());
    auto *label = header->findChild<QLabel *>(QStringLiteral("NddMarkdownCodeLanguage"));
    QVERIFY(label && label->text() == QStringLiteral("python"));
    auto *copy = header->findChild<QToolButton *>(QStringLiteral("NddMarkdownCopyCode"));
    QVERIFY(copy && copy->isVisible());
    copy->click();
    QCOMPARE(QApplication::clipboard()->text().replace(QStringLiteral("\r\n"), QStringLiteral("\n")), code);
    QCOMPARE(dock.htmlSnapshotFor(&editor, 1), html);
    auto *doc = view->document();
    const auto firstLine = doc->begin();
    const auto action = [&dock](const char *name) { return dock.findChild<QAction *>(QLatin1String(name)); };
    for (const auto preset : {"NddMarkdownTheme_dark", "NddMarkdownTheme_warm"}) {
        action(preset)->trigger();
        action("NddMarkdownCompactLayout")->toggle();
        action("NddMarkdownFocusMode")->trigger();
        QTRY_VERIFY(header && header->isVisible());
        QTRY_COMPARE(header->palette().color(QPalette::AlternateBase),
                     view->palette().color(QPalette::AlternateBase));
        QCOMPARE(doc->rootFrame()->frameFormat().topMargin(),
                 doc->documentMargin() + CodeBlockTools::HeaderHeight);
        // Focus mode resizes the viewport. Compare with the actual first line
        // after Qt has recalculated the reading margins.
        QTRY_VERIFY(header->geometry().left() < view->cursorRect(QTextCursor(firstLine)).left());
        QTRY_VERIFY(header->geometry().width() > qRound(firstLine.layout()->lineAt(0).width()));
        QTRY_VERIFY(header->geometry().bottom() + 1 < view->cursorRect(QTextCursor(firstLine)).top());
        QVERIFY(!firstLine.layout()->formats().isEmpty());
        QCOMPARE(view->toPlainText(), text);
        QVERIFY(dock.hasPreviewFor(&editor, 1));
    }
}

void MarkdownPreviewDockLifecycleTest::multilineHighlightUsesIndexedBoundaries()
{
    MarkdownPreviewDock dock;
    QWidget editor;
    auto *preview = createNativePreview();
    auto *view = preview->findChild<QTextEdit *>();
    const QString source = QStringLiteral("~~~cpp\n/* open\n\ninside */\n/* unfinished\n~~~\n"
                                          "~~~cpp\nint count;\n~~~\n");
    view->setMarkdown(source);
    dock.show();
    QVERIFY(dock.adoptNativePreview(preview, view, QStringLiteral("test.md"), &editor, 1));
    auto *doc = view->document();
    const auto blocks = indexCodeBlocks(doc, &editor, 1, &source);
    QCOMPARE(blocks.size(), 2);
    dock.setCodeSnapshot(blocks, &editor, 1);
    const auto check = [](QTextDocument *document) {
        const auto comment = document->begin().layout()->formats();
        const auto continuation = document->find(QStringLiteral("inside")).block().layout()->formats();
        QVERIFY(!comment.isEmpty() && !continuation.isEmpty());
        QCOMPARE(continuation.first().format.foreground(), comment.first().format.foreground());
        QCOMPARE(continuation.first().length, 9);
    };
    check(doc);
    const auto next = doc->find(QStringLiteral("int count")).block().layout()->formats();
    QVERIFY(!next.isEmpty());
    QCOMPARE(next.first().length, 3);
    dock.findChild<QAction *>(QStringLiteral("NddMarkdownCodeWrap"))->toggle();
    check(doc);
    QCOMPARE(doc->find(QStringLiteral("int count")).block().layout()->formats().value(0).length, 3);
}

QTEST_MAIN(MarkdownPreviewDockLifecycleTest)

#include "markdown_preview_dock_lifecycle_test.moc"
