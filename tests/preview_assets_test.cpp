#include "preview_assets.h"
#include "document_style.h"
#include "preview_geometry.h"
#include "preview_theme.h"

#include <QClipboard>
#include <QContextMenuEvent>
#include <QDialog>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QScrollArea>
#include <QScrollBar>
#include <QTableView>
#include <QTextEdit>
#include <QTextTable>
#include <QToolButton>
#include <QtTest>

namespace {
QMenu *openMenu(QTextEdit &view, QContextMenuEvent::Reason reason, QPoint pos = {})
{
    QContextMenuEvent event(reason, pos, view.viewport()->mapToGlobal(pos));
    if (!PreviewAssets::handleContextMenu(&view, &event))
        return nullptr;
    for (auto *menu : view.findChildren<QMenu *>(QStringLiteral("NddMarkdownAssetMenu"))) {
        if (menu->isVisible())
            return menu;
    }
    return nullptr;
}

void prepareImage(QTextEdit &view, const QVariant &resource)
{
    view.setReadOnly(true);
    view.resize(360, 260);
    const QString name = QStringLiteral("memory:/image");
    view.document()->addResource(QTextDocument::ImageResource, QUrl(name), resource);
    PreviewAssets::rememberImage(view.document(), name, resource);
    QTextCursor cursor(view.document());
    QTextImageFormat image;
    image.setName(name);
    image.setWidth(120);
    image.setHeight(60);
    cursor.insertText(QStringLiteral("selection"));
    cursor.insertBlock();
    cursor.insertImage(image);
    view.show();
    QCoreApplication::processEvents();
}

QImage decorations(QTextEdit &view, QPoint point)
{
    QImage image(view.viewport()->size(), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    PreviewAssets::paint(painter, PreviewGeometry(&view, point), PreviewTheme(view.palette()));
    return image;
}

class ResourceCounter final : public QTextDocument
{
public:
    int requests = 0;
    QVariant loadResource(int, const QUrl &) override
    {
        ++requests;
        return {};
    }
};
}

class PreviewAssetsTest : public QObject
{
    Q_OBJECT
private slots:
    void imageZoomAndCopy_data();
    void imageZoomAndCopy();
    void imageHoverUsesOriginal();
    void missingResourceDoesNotReload();
    void tableHoverAndRefresh();
    void tableSnapshotAndTsv();
    void tableAfterScrolling();
    void oversizedTableKeepsSelectionMenu();
    void staleMenuAndOwnerDestruction();
    void ordinaryTextFallsThrough();
};

void PreviewAssetsTest::imageHoverUsesOriginal()
{
    QImage original(480, 240, QImage::Format_RGB32);
    original.fill(Qt::green);
    QTextEdit view;
    prepareImage(view, original);
    const PreviewTheme theme(view.palette());
    const auto revision = view.document()->revision();
    view.setTextCursor(view.document()->find(QStringLiteral("selection")));
    QTextCursor cursor(view.document());
    cursor.movePosition(QTextCursor::NextBlock);
    const auto point = view.cursorRect(cursor).topLeft() + QPoint(45, 32);
    const auto layer = decorations(view, point);
    QCOMPARE(layer.pixelColor(point).alpha(), 0);
    QVERIFY(!view.findChild<QFrame *>(QStringLiteral("NddMarkdownAssetTools")));
    PreviewAssets::updateHover(PreviewGeometry(&view, point), theme);
    QPointer<QFrame> tools = view.findChild<QFrame *>(QStringLiteral("NddMarkdownAssetTools"));
    QVERIFY(tools && tools->isVisible());
    QVERIFY(tools->geometry().top() >= view.cursorRect(cursor).top());
    auto *copy = tools->findChild<QToolButton *>(QStringLiteral("NddMarkdownAssetCopy"));
    auto *open = tools->findChild<QToolButton *>(QStringLiteral("NddMarkdownAssetOpen"));
    QVERIFY(copy && open);
    copy->click();
    QCOMPARE(QApplication::clipboard()->image().size(), original.size());
    open->click();
    QVERIFY(view.findChild<QDialog *>(QStringLiteral("NddMarkdownImageViewer")));
    QCOMPARE(view.textCursor().selectedText(), QStringLiteral("selection"));
    QCOMPARE(view.document()->revision(), revision);
    PreviewAssets::updateHover(PreviewGeometry(&view), theme);
    QVERIFY(tools->isHidden());
    PreviewAssets::removeTools(view.viewport());
    QVERIFY(!tools);
}

void PreviewAssetsTest::imageZoomAndCopy_data()
{
    QTest::addColumn<bool>("pixmap");
    QTest::newRow("image") << false;
    QTest::newRow("pixmap") << true;
}

void PreviewAssetsTest::imageZoomAndCopy()
{
    QFETCH(bool, pixmap);
    QImage original(1600, 800, QImage::Format_RGB32);
    original.fill(Qt::green);
    QTextEdit view;
    prepareImage(view, pixmap ? QVariant(QPixmap::fromImage(original)) : QVariant(original));
    const auto before = view.document()->toHtml();
    view.setTextCursor(view.document()->find(QStringLiteral("selection")));
    QTextCursor cursor(view.document());
    cursor.movePosition(QTextCursor::NextBlock);
    const QPoint point = view.cursorRect(cursor).topLeft() + QPoint(93, 25);
    auto *menu = openMenu(view, QContextMenuEvent::Mouse, point);
    QVERIFY(menu);
    auto *copy = menu->findChild<QAction *>(QStringLiteral("NddMarkdownCopyImage"));
    auto *open = menu->findChild<QAction *>(QStringLiteral("NddMarkdownViewImage"));
    QVERIFY(copy && open);
    copy->trigger();
    QCOMPARE(QApplication::clipboard()->image().size(), original.size());
    QCOMPARE(QApplication::clipboard()->image().pixelColor(0, 0), QColor(Qt::green));
    open->trigger();
    menu->close();

    auto *dialog = view.findChild<QDialog *>(QStringLiteral("NddMarkdownImageViewer"));
    QVERIFY(dialog && dialog->isWindow() && !dialog->isModal());
    auto *area = dialog->findChild<QScrollArea *>();
    auto *actual = dialog->findChild<QToolButton *>(QStringLiteral("NddMarkdownOriginalSize"));
    auto *fit = dialog->findChild<QToolButton *>(QStringLiteral("NddMarkdownFitImage"));
    auto *zoomIn = dialog->findChild<QToolButton *>(QStringLiteral("NddMarkdownZoomInImage"));
    auto *zoomOut = dialog->findChild<QToolButton *>(QStringLiteral("NddMarkdownZoomOutImage"));
    QVERIFY(area && actual && fit && zoomIn && zoomOut);
    QTRY_VERIFY(area->widget()->width() <= area->viewport()->width());
    actual->click();
    QCOMPARE(area->widget()->size(), original.size());
    zoomIn->click();
    QVERIFY(area->widget()->width() > original.width());
    zoomOut->click();
    QCOMPARE(area->widget()->size(), original.size());
    fit->click();
    dialog->resize(480, 360);
    QTRY_VERIFY(area->widget()->width() <= area->viewport()->width());
    QCOMPARE(view.textCursor().selectedText(), QStringLiteral("selection"));
    QCOMPARE(view.document()->toHtml(), before);
    QPointer<QDialog> guard(dialog);
    dialog->close();
    QTRY_VERIFY(!guard);
}

void PreviewAssetsTest::missingResourceDoesNotReload()
{
    ResourceCounter document;
    QTextEdit view;
    view.setDocument(&document);
    QTextCursor cursor(&document);
    QTextImageFormat missing;
    missing.setName(QStringLiteral("memory:/missing"));
    missing.setProperty(QTextFormat::ImageAltText, QStringLiteral("missing"));
    cursor.insertImage(missing);
    QImage image(12, 6, QImage::Format_RGB32);
    image.fill(Qt::red);
    PreviewAssets::rememberImage(&document, missing.name(), image);
    PreviewAssets::clearImages(&document);
    view.setTextCursor(cursor);
    view.show();
    DocumentStyle style;
    style.font = view.font();
    style.apply(&view, view.palette(), {});
    QCoreApplication::processEvents();
    const int requests = document.requests;
    const auto point = view.cursorRect(QTextCursor(&document)).topLeft() + QPoint(42, 20);
    const auto layer = decorations(view, point);
    QVERIFY(layer.pixelColor(point).alpha() > 0);
    PreviewAssets::updateHover(PreviewGeometry(&view, point), PreviewTheme(view.palette()));
    QVERIFY(!view.findChild<QFrame *>(QStringLiteral("NddMarkdownAssetTools")));
    auto *menu = openMenu(view, QContextMenuEvent::Keyboard);
    QVERIFY(menu && !menu->actions().last()->isEnabled());
    QVERIFY(!menu->findChild<QAction *>(QStringLiteral("NddMarkdownViewImage")));
    QCOMPARE(document.requests, requests);
}

void PreviewAssetsTest::tableHoverAndRefresh()
{
    QTextEdit view;
    view.resize(460, 380);
    view.setReadOnly(true);
    view.setMarkdown(QStringLiteral("Before\n\n| Name | Value |\n| ---- | ---- |\n| Example | 42 |\n| More | 12 |"));
    view.show();
    DocumentStyle style;
    style.font = view.font();
    style.apply(&view, view.palette(), {});
    QCoreApplication::processEvents();
    const PreviewTheme theme(view.palette());
    const auto cursor = view.document()->find(QStringLiteral("Example"));
    const auto point = view.cursorRect(cursor).center();
    const auto header = view.cursorRect(view.document()->find(QStringLiteral("Name")));
    const auto revision = view.document()->revision();
    const auto layer = decorations(view, point);
    QVERIFY(layer.pixelColor(point).alpha() > 0);
    QCOMPARE(layer.pixelColor(header.center()).alpha(), 0);
    QCOMPARE(layer.pixelColor(view.cursorRect(view.document()->find(QStringLiteral("More"))).center()).alpha(), 0);
    PreviewAssets::updateHover(PreviewGeometry(&view, point), theme);
    auto *tools = view.findChild<QFrame *>(QStringLiteral("NddMarkdownAssetTools"));
    QVERIFY(tools && tools->isVisible());
    QVERIFY(tools->geometry().bottom() < header.top());
    QVERIFY(tools->geometry().top() > view.cursorRect(view.document()->find(QStringLiteral("Before"))).bottom());
    PreviewAssets::updateHover(PreviewGeometry(&view, tools->geometry().center()), theme);
    QVERIFY(tools->isVisible());
    auto *copy = tools->findChild<QToolButton *>(QStringLiteral("NddMarkdownAssetCopy"));
    auto *open = tools->findChild<QToolButton *>(QStringLiteral("NddMarkdownAssetOpen"));
    QVERIFY(copy && open);
    copy->click();
    QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("Name\tValue\nExample\t42\nMore\t12"));
    open->click();
    QVERIFY(view.findChild<QDialog *>(QStringLiteral("NddMarkdownTableViewer")));
    QCOMPARE(view.document()->revision(), revision);
    view.setPlainText(QStringLiteral("replacement"));
    QVERIFY(tools->isHidden());
    QApplication::clipboard()->setText(QStringLiteral("untouched"));
    copy->click();
    QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("untouched"));
}

void PreviewAssetsTest::tableSnapshotAndTsv()
{
    QTextEdit view;
    view.setReadOnly(true);
    view.setPalette(PreviewTheme::paletteFor(view.palette(), QStringLiteral("dark")));
    view.setMarkdown(QStringLiteral("| Name | Value |\n| ---- | ---- |\n| **中文** | 42 |\n| A | B |"));
    view.setTextCursor(view.document()->find(QStringLiteral("中文")));
    view.show();
    const QString html = view.document()->toHtml();
    auto *menu = openMenu(view, QContextMenuEvent::Keyboard);
    QVERIFY(menu);
    auto *copy = menu->findChild<QAction *>(QStringLiteral("NddMarkdownCopyTsv"));
    auto *open = menu->findChild<QAction *>(QStringLiteral("NddMarkdownViewTable"));
    QVERIFY(copy && open);
    copy->trigger();
    const QString expected = QStringLiteral("Name\tValue\n中文\t42\nA\tB");
    QCOMPARE(QApplication::clipboard()->text(), expected);
    open->trigger();
    menu->close();
    QCOMPARE(view.document()->toHtml(), html);
    QCOMPARE(view.textCursor().selectedText(), QStringLiteral("中文"));
    auto *dialog = view.findChild<QDialog *>(QStringLiteral("NddMarkdownTableViewer"));
    QVERIFY(dialog && !dialog->isModal());
    auto *table = dialog->findChild<QTableView *>();
    QVERIFY(table && table->editTriggers() == QAbstractItemView::NoEditTriggers);
    for (auto role : {QPalette::Text, QPalette::Base, QPalette::AlternateBase})
        QCOMPARE(table->palette().color(role), view.palette().color(role));
    view.setPlainText(QStringLiteral("New document"));
    QCOMPARE(table->model()->rowCount(), 2);
    QCOMPARE(table->model()->columnCount(), 2);
    QCOMPARE(table->model()->headerData(0, Qt::Horizontal).toString(), QStringLiteral("Name"));
    QCOMPARE(table->model()->index(0, 0).data().toString(), QStringLiteral("中文"));
    QApplication::clipboard()->clear();
    auto *copyAll = dialog->findChild<QToolButton *>(QStringLiteral("NddMarkdownCopyAllTsv"));
    QVERIFY(copyAll);
    copyAll->click();
    QCOMPARE(QApplication::clipboard()->text(), expected);
}

void PreviewAssetsTest::tableAfterScrolling()
{
    QTextEdit view;
    view.setReadOnly(true);
    view.resize(240, 160);
    QTextCursor cursor(view.document());
    cursor.insertText(QStringLiteral("line\n").repeated(20));
    auto *table = cursor.insertTable(2, 3);
    QTextTableFormat format;
    format.setWidth(800);
    table->setFormat(format);
    auto last = table->cellAt(1, 2).firstCursorPosition();
    last.insertText(QStringLiteral("last\tcell\nsecond"));
    view.setTextCursor(last);
    view.show();
    view.ensureCursorVisible();
    QTRY_VERIFY(view.horizontalScrollBar()->value() > 0 && view.verticalScrollBar()->value() > 0);
    const QPoint pos = view.cursorRect().center() - QPoint(3, 0);
    auto *menu = openMenu(view, QContextMenuEvent::Mouse, pos);
    QVERIFY(menu);
    auto *copy = menu->findChild<QAction *>(QStringLiteral("NddMarkdownCopyTsv"));
    QVERIFY(copy);
    copy->trigger();
    QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("\t\t\n\t\tlast cell second"));
}

void PreviewAssetsTest::oversizedTableKeepsSelectionMenu()
{
    QTextEdit view;
    view.setReadOnly(true);
    QTextCursor cursor(view.document());
    auto *table = cursor.insertTable(201, 100);
    view.setTextCursor(table->cellAt(0, 0).firstCursorPosition());
    auto *menu = openMenu(view, QContextMenuEvent::Keyboard);
    QVERIFY(menu && menu->actions().size() > 1);
    QVERIFY(!menu->actions().last()->isEnabled());
    QVERIFY(!menu->findChild<QAction *>(QStringLiteral("NddMarkdownCopyTsv")));
    QVERIFY(!menu->findChild<QAction *>(QStringLiteral("NddMarkdownViewTable")));
}

void PreviewAssetsTest::staleMenuAndOwnerDestruction()
{
    auto *view = new QTextEdit;
    view->setReadOnly(true);
    view->show();
    auto showTable = [view] {
        view->setMarkdown(QStringLiteral("| A | B |\n|---|---|\n| 1 | 2 |"));
        view->setTextCursor(view->document()->find(QStringLiteral("A")));
        return openMenu(*view, QContextMenuEvent::Keyboard);
    };
    auto *menu = showTable();
    QVERIFY(menu);
    QPointer<QAction> copy = menu->findChild<QAction *>(QStringLiteral("NddMarkdownCopyTsv"));
    QVERIFY(copy);
    QApplication::clipboard()->setText(QStringLiteral("untouched"));
    view->setPlainText(QStringLiteral("replacement"));
    if (copy)
        copy->trigger();
    QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("untouched"));
    QPointer<QMenu> guard = showTable();
    QVERIFY(guard);
    delete view;
    QVERIFY(!guard);
}

void PreviewAssetsTest::ordinaryTextFallsThrough()
{
    QTextEdit view;
    view.setPlainText(QStringLiteral("plain text"));
    view.show();
    QVERIFY(!openMenu(view, QContextMenuEvent::Keyboard));
    QVERIFY(!openMenu(view, QContextMenuEvent::Mouse, view.cursorRect().center()));
}

QTEST_MAIN(PreviewAssetsTest)
#include "preview_assets_test.moc"
