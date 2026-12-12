#include "document_style.h"
#include "preview_geometry.h"
#include "preview_theme.h"
#include "prose_decorations.h"

#include <QAbstractTextDocumentLayout>
#include <QPainter>
#include <QTextBlock>
#include <QtTest>

namespace {
void prepare(QTextEdit &view, const QString &markdown, const QString &preset = QStringLiteral("light"))
{
    view.resize(540, 620);
    view.setReadOnly(true);
    view.setMarkdown(markdown);
    view.show();
    DocumentStyle style;
    style.font = view.font();
    style.font.setPointSize(11);
    style.codeFamily = QStringLiteral("monospace");
    style.apply(&view, PreviewTheme::paletteFor(view.palette(), preset), {});
    QCoreApplication::processEvents();
}

QImage overlay(QTextEdit &view)
{
    QImage layer(view.viewport()->size(), QImage::Format_ARGB32_Premultiplied);
    layer.fill(Qt::transparent);
    QPainter painter(&layer);
    ProseDecorations::paint(painter, PreviewGeometry(&view), PreviewTheme(view.palette()));
    return layer;
}

int paintedPixels(const QImage &layer, const QRect &area, const QColor &ink = {})
{
    const QRect visible = area.intersected(layer.rect());
    int count = 0;
    for (int y = visible.top(); y <= visible.bottom(); ++y)
        for (int x = visible.left(); x <= visible.right(); ++x) {
            const auto color = layer.pixelColor(x, y);
            if (ink.isValid() ? color == ink : color.alpha() > 0)
                ++count;
        }
    return count;
}

QRect textRect(QTextEdit &view, QTextCursor range)
{
    const QRect end = view.cursorRect(range);
    range.setPosition(range.selectionStart());
    return view.cursorRect(range).united(end);
}
}

class ProseDecorationsTest : public QObject
{
    Q_OBJECT
private slots:
    void alertStyles_data()
    {
        QTest::addColumn<QString>("preset");
        QTest::newRow("light") << QStringLiteral("light");
        QTest::newRow("dark") << QStringLiteral("dark");
        QTest::newRow("warm") << QStringLiteral("warm");
    }

    void alertStyles()
    {
        QFETCH(QString, preset);
        QTextEdit view;
        const QStringList tags = {QStringLiteral("[!NOTE]"), QStringLiteral("[!TIP]"),
            QStringLiteral("[!IMPORTANT]"), QStringLiteral("[!WARNING]"), QStringLiteral("[!CAUTION]")};
        QString markdown;
        for (const auto &tag : tags)
            markdown += QStringLiteral("> %1\n> Text\n\n").arg(tag);
        prepare(view, markdown, preset);
        auto *doc = view.document();
        const auto html = doc->toHtml();
        const int revision = doc->revision();
        const QImage layer = overlay(view);
        QSet<QRgb> colors;
        for (const auto &tag : tags) {
            const auto range = doc->find(tag);
            QCOMPARE(range.selectedText(), tag);
            QVERIFY(html.contains(tag));
            const auto ink = range.charFormat().foreground().color();
            colors.insert(ink.rgb());
            const QRect rect = textRect(view, range);
            QVERIFY(paintedPixels(layer, QRect(0, rect.top(), rect.left(), rect.height()), ink));
            QVERIFY(paintedPixels(layer, rect.adjusted(1, 1, -1, -1)));
        }
        QCOMPARE(colors.size(), tags.size());
        QCOMPARE(doc->revision(), revision);
        QCOMPARE(doc->toHtml(), html);
    }

    void selectionsRevealOriginalText()
    {
        QTextEdit view;
        prepare(view, QStringLiteral("> [!NOTE]\n> Read `value`.\n"));
        const auto tag = view.document()->find(QStringLiteral("[!NOTE]"));
        const auto code = view.document()->find(QStringLiteral("value"));
        const auto tagArea = textRect(view, tag).adjusted(1, 2, -1, -2);
        const auto codeArea = textRect(view, code);
        const auto normal = overlay(view);
        QVERIFY(paintedPixels(normal, tagArea));
        QVERIFY(paintedPixels(normal, codeArea));
        view.setTextCursor(code);
        QTextEdit::ExtraSelection match;
        match.cursor = tag;
        match.format.setBackground(Qt::yellow);
        view.setExtraSelections({match});
        const auto selected = overlay(view);
        QCOMPARE(paintedPixels(selected, tagArea), 0);
        QCOMPARE(paintedPixels(selected, codeArea.adjusted(0, 1, 0, -1)), 0);
        QCOMPARE(view.textCursor().selectedText(), QStringLiteral("value"));
        QCOMPARE(view.extraSelections().first().cursor.selectedText(), QStringLiteral("[!NOTE]"));
    }

    void ordinaryAndNestedQuotes()
    {
        QTextEdit view;
        prepare(view, QStringLiteral("> First\n>\n> > Nested\n>\n> Last\n\nPlain\n"));
        const auto layer = overlay(view);
        auto *doc = view.document();
        const auto first = view.cursorRect(doc->find(QStringLiteral("First")));
        const auto nested = view.cursorRect(doc->find(QStringLiteral("Nested")));
        const auto last = view.cursorRect(doc->find(QStringLiteral("Last")));
        const int left = qRound(doc->documentLayout()->blockBoundingRect(doc->begin()).left());
        const QRect outer(left, first.center().y(), 5, last.center().y() - first.center().y());
        for (int y = outer.top(); y <= outer.bottom(); ++y)
            QVERIFY(paintedPixels(layer, QRect(left, y, 5, 1)));
        QVERIFY(paintedPixels(layer, QRect(left + 9, nested.top(), 15, nested.height())));
        QCOMPARE(paintedPixels(layer, QRect(left + 9, first.top(), 15, first.height())), 0);
        QCOMPARE(paintedPixels(layer, QRect(left + 9, last.top(), 15, last.height())), 0);
    }

    void taskAndRuleMarkers()
    {
        QTextEdit view;
        prepare(view, QStringLiteral("- [x] Done\n- [ ] Open\n\n---\n\nParagraph\n"));
        const PreviewTheme theme(view.palette());
        const auto layer = overlay(view);
        const auto done = textRect(view, view.document()->find(QStringLiteral("Done")));
        const auto open = textRect(view, view.document()->find(QStringLiteral("Open")));
        QVERIFY(paintedPixels(layer, QRect(0, done.top(), done.left(), done.height()), theme.accent));
        QVERIFY(paintedPixels(layer, QRect(0, open.top(), open.left(), open.height())));
        QCOMPARE(paintedPixels(layer, done), 0);
        QCOMPARE(paintedPixels(layer, open), 0);
        const auto rule = view.document()->begin().next().next();
        QVERIFY(rule.blockFormat().hasProperty(QTextFormat::BlockTrailingHorizontalRulerWidth));
        const auto bounds = view.document()->documentLayout()->blockBoundingRect(rule).toRect();
        QVERIFY(paintedPixels(layer, bounds, theme.border) > bounds.width() / 2);
        QCOMPARE(paintedPixels(layer, QRect(0, bounds.bottom() + 2, layer.width(), 140)), 0);
    }

    void skipLiteralTagsAndFences()
    {
        QTextEdit view;
        prepare(view, QStringLiteral("[!NOTE] body\n\n> [!TIP]suffix\n\n"
            "> `[!WARNING]` body\n\n> [!UNKNOWN] body\n\n```txt\n[!CAUTION]\n```\n"));
        const auto layer = overlay(view);
        for (const auto &word : {QStringLiteral("NOTE"), QStringLiteral("TIP"), QStringLiteral("WARNING"),
                                 QStringLiteral("UNKNOWN"), QStringLiteral("CAUTION")}) {
            const auto range = view.document()->find(word);
            QVERIFY(!range.isNull());
            QCOMPARE(paintedPixels(layer, textRect(view, range).adjusted(2, 3, -2, -3)), 0);
        }
    }

    void tableEndsBeforeNextParagraph()
    {
        QTextEdit view;
        prepare(view, QStringLiteral("| Column |\n| --- |\n| `cell` |\n\nAfter `table`.\n"));
        const auto cell = view.document()->find(QStringLiteral("cell"));
        const auto after = view.document()->find(QStringLiteral("table"));
        QVERIFY(cell.currentTable());
        QVERIFY(!after.isNull() && !after.currentTable());
        const auto layer = overlay(view);
        QCOMPARE(paintedPixels(layer, textRect(view, cell)), 0);
        QVERIFY(paintedPixels(layer, textRect(view, after)));
    }

    void wrappedInlineCodeScrollsWithTheDocument()
    {
        QTextEdit view;
        prepare(view, QStringLiteral("Before\n\n`") + QStringLiteral("word ").repeated(600) +
                      QStringLiteral("end`\n\nAfter"));
        view.resize(320, 160);
        QCoreApplication::processEvents();
        auto *bar = view.verticalScrollBar();
        bar->setValue(bar->maximum() / 2);
        QVERIFY(bar->value() > 0);
        const auto layer = overlay(view);
        QVERIFY(paintedPixels(layer, layer.rect()));
        view.selectAll();
        QCOMPARE(paintedPixels(overlay(view), layer.rect()), 0);
    }
};

QTEST_MAIN(ProseDecorationsTest)
#include "prose_decorations_test.moc"
