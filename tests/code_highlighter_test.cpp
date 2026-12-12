#include "code_highlighter.h"
#include "document_style.h"
#include "preview_theme.h"

#include <QTextBlock>
#include <QTextEdit>
#include <QtTest>

namespace {
void highlight(QTextDocument *document, const QColor &background = Qt::white, bool enabled = true)
{
    CodeHighlighter highlighter(background, enabled);
    for (auto block = document->begin(); block.isValid(); block = block.next())
        highlighter.apply(block);
}

QColor tokenColor(const QTextBlock &block, const QString &token)
{
    for (const auto &range : block.layout()->formats()) {
        if (block.text().midRef(range.start, range.length) == token)
            return range.format.foreground().color();
    }
    return {};
}
}

class CodeHighlighterTest : public QObject
{
    Q_OBJECT
private slots:
    void recognizedFences_data();
    void recognizedFences();
    void unknownAndInlineStayPlain();
    void commentsAndStringsStopAtFence();
    void themeAndTogglePreserveDocument();
    void documentStyleAppliesOnlyToPreview();
    void excessiveLinesAndRanges();
};

void CodeHighlighterTest::recognizedFences_data()
{
    QTest::addColumn<QString>("language");
    QTest::addColumn<QString>("line");
    QTest::addColumn<QString>("keyword");
    QTest::addColumn<QString>("literal");
    QTest::addColumn<QString>("comment");

    QTest::newRow("C++") << QStringLiteral("C++ title")
        << QStringLiteral("const char *s = \"\\\" // 小\"; // 🥕")
        << QStringLiteral("const") << QStringLiteral("\"\\\" // 小\"") << QStringLiteral("// 🥕");
    QTest::newRow("C") << QStringLiteral("c")
        << QStringLiteral("int n = 0x2a; /* test */")
        << QStringLiteral("int") << QStringLiteral("0x2a") << QStringLiteral("/* test */");
    QTest::newRow("JavaScript") << QStringLiteral("js")
        << QStringLiteral("let msg = `ok`; // note")
        << QStringLiteral("let") << QStringLiteral("`ok`") << QStringLiteral("// note");
    QTest::newRow("TypeScript") << QStringLiteral("typescript")
        << QStringLiteral("type State = 'ok'; // note")
        << QStringLiteral("type") << QStringLiteral("'ok'") << QStringLiteral("// note");
    QTest::newRow("Python") << QStringLiteral("py")
        << QStringLiteral("return True # ok")
        << QStringLiteral("return") << QStringLiteral("True") << QStringLiteral("# ok");
    QTest::newRow("SQL") << QStringLiteral("SQL")
        << QStringLiteral("Select COUNT(1) FROM logs -- ok")
        << QStringLiteral("Select") << QStringLiteral("1") << QStringLiteral("-- ok");
    QTest::newRow("shell") << QStringLiteral("bash")
        << QStringLiteral("echo 'name' # ok")
        << QStringLiteral("echo") << QStringLiteral("'name'") << QStringLiteral("# ok");
    QTest::newRow("JSON") << QStringLiteral("json")
        << QStringLiteral("{\"enabled\" : true}")
        << QStringLiteral("\"enabled\"") << QStringLiteral("true") << QString();
}

void CodeHighlighterTest::recognizedFences()
{
    QFETCH(QString, language);
    QFETCH(QString, line);
    QFETCH(QString, keyword);
    QFETCH(QString, literal);
    QFETCH(QString, comment);
    QTextDocument document;
    document.setMarkdown(QStringLiteral("~~~%1\n%2\n~~~").arg(language, line));
    highlight(&document);
    const auto block = document.begin();
    const QColor keywordColor = tokenColor(block, keyword);
    const QColor literalColor = tokenColor(block, literal);
    QVERIFY(keywordColor.isValid());
    QVERIFY(literalColor.isValid());
    QVERIFY(keywordColor != literalColor);
    if (!comment.isEmpty()) {
        const QColor commentColor = tokenColor(block, comment);
        QVERIFY(commentColor.isValid());
        QVERIFY(commentColor != keywordColor && commentColor != literalColor);
    }
}

void CodeHighlighterTest::unknownAndInlineStayPlain()
{
    QTextDocument document;
    document.setMarkdown(QStringLiteral(
        "`int n = 42;`\n\n~~~\nint a = 1;\n~~~\n~~~unsupported\nint b = 2;\n~~~\n\n    int c = 3;"));
    highlight(&document);
    for (auto block = document.begin(); block.isValid(); block = block.next())
        QVERIFY(block.layout()->formats().isEmpty());
}

void CodeHighlighterTest::commentsAndStringsStopAtFence()
{
    QTextDocument document;
    document.setMarkdown(QStringLiteral(
        "~~~cpp\n/* int a;\nint b; */ int c;\n/* open\n~~~\n"
        "~~~cpp\nint d;\n~~~\n"
        "~~~python\ns = '''start\nend'''; return s\n~~~"));
    highlight(&document);
    const QColor comment = tokenColor(document.begin(), QStringLiteral("/* int a;"));
    QVERIFY(comment.isValid());
    const auto second = document.begin().next();
    QCOMPARE(tokenColor(second, QStringLiteral("int b; */")), comment);
    const auto keyword = tokenColor(second, QStringLiteral("int"));
    QVERIFY(keyword.isValid() && keyword != comment);
    QCOMPARE(tokenColor(document.find(QStringLiteral("int d;")).block(), QStringLiteral("int")), keyword);
    const auto first = document.find(QStringLiteral("start")).block();
    const auto string = tokenColor(first, QStringLiteral("'''start"));
    QVERIFY(string.isValid() && string != keyword);
    QCOMPARE(tokenColor(first.next(), QStringLiteral("end'''")), string);
    QCOMPARE(tokenColor(first.next(), QStringLiteral("return")), keyword);
}

void CodeHighlighterTest::themeAndTogglePreserveDocument()
{
    QTextEdit view;
    view.setReadOnly(true);
    view.setMarkdown(QStringLiteral("~~~cpp\nint count = 42;\n~~~"));
    auto *document = view.document();
    QTextBlock block = document->begin();
    QTextLayout::FormatRange external;
    external.start = 4;
    external.length = 5;
    external.format.setFontUnderline(true);
    block.layout()->setFormats({external});
    auto cursor = document->find(QStringLiteral("count"));
    view.setTextCursor(cursor);
    QTextEdit::ExtraSelection search;
    search.cursor = document->find(QStringLiteral("42"));
    search.format.setBackground(Qt::yellow);
    view.setExtraSelections({search});
    const auto revision = document->revision();
    const QString html = document->toHtml();
    const auto plain = document->toPlainText();
    QSignalSpy changes(document, &QTextDocument::contentsChanged);

    highlight(document);
    const auto ranges = block.layout()->formats();
    QCOMPARE(ranges.size(), 3);
    const auto keyword = tokenColor(block, QStringLiteral("int"));
    QVERIFY(keyword.isValid());
    highlight(document);
    QVERIFY(block.layout()->formats() == ranges);

    highlight(document, QColor(40, 44, 51));
    const auto dark = tokenColor(block, QStringLiteral("int"));
    QVERIFY(qGray(dark.rgb()) > qGray(keyword.rgb()));
    highlight(document, QColor(250, 243, 226));
    QCOMPARE(tokenColor(block, QStringLiteral("int")), keyword);
    QCOMPARE(view.textCursor().selectedText(), QStringLiteral("count"));
    QCOMPARE(view.extraSelections().size(), 1);
    QCOMPARE(view.extraSelections().first().cursor.selectedText(), QStringLiteral("42"));
    QCOMPARE(document->toHtml(), html);
    QCOMPARE(document->toPlainText(), plain);
    highlight(document, Qt::white, false);
    QCOMPARE(block.layout()->formats().size(), 1);
    QVERIFY(block.layout()->formats().first() == external);
    QCOMPARE(document->revision(), revision);
    QCOMPARE(changes.count(), 0);
}

void CodeHighlighterTest::documentStyleAppliesOnlyToPreview()
{
    QTextEdit view;
    view.setMarkdown(QStringLiteral("~~~cpp\nreturn 42;\n~~~"));
    DocumentStyle style;
    style.font = QFont(QStringLiteral("Sans Serif"), 12);
    style.codeFamily = QStringLiteral("Monospace");
    const auto light = PreviewTheme::paletteFor(view.palette(), QStringLiteral("light"));
    const auto dark = PreviewTheme::paletteFor(view.palette(), QStringLiteral("dark"));
    const auto color = [&view] {
        return tokenColor(view.document()->begin(), QStringLiteral("return"));
    };
    QVERIFY(style.apply(&view, light, {}));
    const QColor lightKeyword = color();
    QVERIFY(lightKeyword.isValid());
    const auto html = view.document()->toHtml();
    style.highlightCode = false;
    ++style.revision;
    QVERIFY(style.apply(&view, light, {}));
    QVERIFY(!color().isValid());
    QCOMPARE(view.document()->toHtml(), html);
    style.highlightCode = true;
    ++style.revision;
    QVERIFY(style.apply(&view, dark, {}));
    QVERIFY(color().isValid() && color() != lightKeyword);
    view.setMarkdown(QStringLiteral("return 42;"));
    QVERIFY(style.apply(&view, dark, {}));
    QVERIFY(!color().isValid());
}

void CodeHighlighterTest::excessiveLinesAndRanges()
{
    QTextDocument document;
    const QString longLine = QStringLiteral("return ") + QString(100000, QLatin1Char('0'));
    document.setMarkdown(QStringLiteral("~~~js\n%1\n%2\nreturn 2;\n~~~")
        .arg(longLine, QStringLiteral("0 ").repeated(1500)));
    highlight(&document);
    const auto first = document.begin();
    QVERIFY(first.layout()->formats().isEmpty());
    QCOMPARE(first.next().layout()->formats().size(), 256);
    QVERIFY(tokenColor(first.next().next(), QStringLiteral("return")).isValid());
}

QTEST_MAIN(CodeHighlighterTest)
#include "code_highlighter_test.moc"
