#include "code_block_tools.h"
#include "document_style.h"
#include "preview_theme.h"
#include "preview_ui.h"

#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QFontDatabase>
#include <QFontInfo>
#include <QHBoxLayout>
#include <QMenu>
#include <QLabel>
#include <QPainter>
#include <QToolTip>
#include <QScrollBar>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextEdit>
#include <QTextFragment>
#include <QTextFrame>
#include <QTextImageFormat>
#include <QTextLayout>
#include <QTextTable>
#include <QTimer>
#include <QToolButton>
#include <algorithm>
#include <memory>

namespace {
constexpr int kMenuPageSize = 24;
constexpr int kRadius = 7;
constexpr int kTopPadding = 8;
constexpr int kHeaderRow = CodeBlockTools::HeaderHeight - kTopPadding;

QString languageOf(const CodeBlockRecord &record)
{
    return record.language.isEmpty() ? QObject::tr("文本") : record.language;
}

QString buttonText(QString value)
{
    // A language tag may contain a mnemonic marker.
    return value.replace(QLatin1Char('&'), QStringLiteral("&&"));
}

QTextBlock foldStart(QTextDocument *document, const CodeBlockRecord &record)
{
    if (!record.reliable || record.position < 0)
        return {};
    // Keep the first actual line even if the source begins with blank lines.
    QTextBlock first;
    for (auto block = document->findBlock(record.position);
         block.isValid() && block.position() < record.endPosition; block = block.next()) {
        if (block.text().trimmed().isEmpty())
            continue;
        if (first.isValid())
            return first.next();
        first = block;
    }
    return {};
}

void clearTableToolSpace(QTextFrame *frame)
{
    for (auto *child : frame->childFrames()) {
        if (auto *table = qobject_cast<QTextTable *>(child)) {
            auto format = table->format();
            if (format.topMargin() == DocumentStyle::TableToolHeight) {
                format.setTopMargin(0);
                table->setFormat(format);
            }
        }
        clearTableToolSpace(child);
    }
}
}

// One click-through layer for the visible cards. Keep painting independent of
// QTextDocument so repainting a selection never triggers layout or indexing.
class CodeBlockTools::Cards final : public QWidget
{
public:
    struct Number {
        int line;
        int top;
        int height;
    };
    struct Card {
        QRect bounds;
        QRegion nativeText;
        int gutter;
        QVector<Number> numbers;
    };

    explicit Cards(QWidget *viewport) : QWidget(viewport)
    {
        setObjectName(QStringLiteral("NddMarkdownCodeCards"));
        setAttribute(Qt::WA_TransparentForMouseEvents);
        lower();
        QFont digits = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        digits.setPixelSize(12);
        setFont(digits);
    }

    QVector<Card> visibleCards;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        const auto background = palette().brush(QPalette::AlternateBase);
        const auto border = palette().color(QPalette::Midlight);
        for (const auto &card : visibleCards) {
            const QRect &body = card.bounds;
            const int gutterRight = body.left() + card.gutter;
            painter.save();
            // Preserve the entire native text area, including selections,
            // highlights and soft wraps. Only fill the reserved whitespace.
            painter.setClipRegion(QRegion(body).subtracted(card.nativeText));
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(border);
            painter.setBrush(background);
            painter.drawRoundedRect(QRectF(body).adjusted(0.5, -kRadius, -0.5, -0.5), kRadius, kRadius);
            painter.restore();
            if (card.gutter) {
                painter.setPen(border);
                painter.drawLine(gutterRight, body.top(), gutterRight, body.bottom() - 1);
                painter.setPen(palette().color(QPalette::Mid));
                for (const auto &number : card.numbers) {
                    painter.drawText(QRect(body.left() + 3, number.top, card.gutter - 11, number.height),
                                     Qt::AlignRight | Qt::AlignVCenter, QString::number(number.line));
                }
            }
        }
    }
};

class CodeBlockTools::Header final : public QWidget
{
public:
    Header(QWidget *viewport, int ordinal, const QString &language, int lines, int lineCount)
        : QWidget(viewport), foldableLines(lines)
    {
        setObjectName(QStringLiteral("NddMarkdownCodeHeader"));
        setProperty("codeBlockOrdinal", ordinal);
        // Leave the viewport's progress bar and search markers above the card.
        lower();
        auto *row = new QHBoxLayout(this);
        row->setContentsMargins(foldableLines ? 5 : 12, 0, 5, 1);
        row->setSpacing(5);
        auto makeButton = [this, row, ordinal](const QString &name) {
            auto *button = new QToolButton(this);
            button->setObjectName(name);
            button->setProperty("codeBlockOrdinal", ordinal);
            button->setFixedSize(24, 24);
            button->setAutoRaise(true);
            button->setIconSize(QSize(16, 16));
            button->setCursor(Qt::PointingHandCursor);
            button->setFocusPolicy(Qt::StrongFocus);
            row->addWidget(button);
            return button;
        };
        if (foldableLines)
            fold = makeButton(QStringLiteral("NddMarkdownCodeFoldButton"));
        label = new QLabel(this);
        label->setObjectName(QStringLiteral("NddMarkdownCodeLanguage"));
        label->setTextFormat(Qt::PlainText);
        label->setText(language);
        label->setToolTip(Qt::mightBeRichText(language) ? Qt::convertFromPlainText(language) : language);
        label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
        row->addWidget(label, 1);
        count = new QLabel(tr("%1 行").arg(lineCount), this);
        count->setObjectName(QStringLiteral("NddMarkdownCodeLineCount"));
        row->addWidget(count);
        copy = makeButton(QStringLiteral("NddMarkdownCopyCode"));
        copy->setAccessibleName(tr("复制代码块 %1 · %2").arg(ordinal + 1).arg(language));
    }

    void retire()
    {
        hide();
        setEnabled(false);
        deleteLater();
    }

    QLabel *label;
    QLabel *count;
    QToolButton *copy;
    QToolButton *fold = nullptr;
    const int foldableLines;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(palette().color(QPalette::Midlight));
        painter.setBrush(PreviewTheme::mix(palette().color(QPalette::Midlight),
                                           palette().color(QPalette::AlternateBase), 0.3));
        painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, kRadius), kRadius, kRadius);
        painter.drawLine(QPointF(0, height() - 0.5), QPointF(width(), height() - 0.5));
    }
};

CodeBlockTools::CodeBlockTools(QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("NddMarkdownCodeTools"));
    m_layoutTimer = new QTimer(this);
    m_layoutTimer->setSingleShot(true);
    connect(m_layoutTimer, &QTimer::timeout, this, &CodeBlockTools::updatePositions);
    m_feedbackTimer = new QTimer(this);
    m_feedbackTimer->setSingleShot(true);
    m_feedbackTimer->setInterval(2500);
    connect(m_feedbackTimer, &QTimer::timeout, this, [this]() {
        m_feedbackOrdinal = -1;
        updateHeaders();
    });
    setClipboardWriter({});
    hide();
}

CodeBlockTools::~CodeBlockTools()
{
    clearSnapshot();
}

void CodeBlockTools::setClipboardWriter(ClipboardWriter writer)
{
    m_writer = writer ? std::move(writer) : ClipboardWriter([](const QString &text) {
        auto *clipboard = QApplication::clipboard();
        if (!clipboard)
            return false;
        clipboard->setText(text, QClipboard::Clipboard);
        QString actual = clipboard->text(QClipboard::Clipboard);
        actual.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
        return actual == text;
    });
}

void CodeBlockTools::clearSnapshot()
{
    ++m_generation;
    m_feedbackTimer->stop();
    m_layoutTimer->stop();
    m_feedbackOrdinal = -1;
    for (const auto &header : m_headers)
        if (header)
            header->retire();
    m_headers.clear();
    if (m_cards) {
        m_cards->hide();
        m_cards->deleteLater();
        m_cards = nullptr;
    }
    if (m_menu)
        m_menu->close();
    m_menu = nullptr;
    for (const auto &connection : m_connections)
        disconnect(connection);
    m_connections.clear();
    if (m_edit) {
        m_edit->viewport()->removeEventFilter(this);
        m_edit->removeEventFilter(this);
    }
    m_edit = nullptr;
    m_document = nullptr;
    m_editor = nullptr;
    m_version = 0;
    m_records.clear();
    m_rendered.clear();
    m_empty.clear();
}

void CodeBlockTools::setSnapshot(QTextEdit *edit, const QVector<CodeBlockRecord> &records,
                                 QWidget *editor, quint64 version)
{
    clearSnapshot();
    if (!edit || !editor || !version || records.isEmpty())
        return;
    for (const auto &record : records) {
        if (record.editor != editor || record.version != version)
            return;
    }
    m_edit = edit;
    m_document = edit->document();
    m_editor = editor;
    m_version = version;
    m_records = records;
    for (int i = 0; i < records.size(); ++i) {
        if (records.at(i).position >= 0)
            m_rendered.append(i);
        else if (records.at(i).reliable)
            m_empty.append(i);
    }
    markBlockBoundaries();
    if (!m_rendered.isEmpty())
        m_cards = new Cards(edit->viewport());
    edit->viewport()->installEventFilter(this);
    edit->installEventFilter(this);
    m_connections.append(connect(m_document, &QTextDocument::contentsChange, this,
        [this](int, int, int) { if (!m_formatting) clearSnapshot(); }));
    m_connections.append(connect(m_document, &QObject::destroyed, this, &CodeBlockTools::clearSnapshot));
    m_connections.append(connect(editor, &QObject::destroyed, this, &CodeBlockTools::clearSnapshot));
    m_connections.append(connect(edit, &QObject::destroyed, this, &CodeBlockTools::clearSnapshot));
    m_connections.append(connect(edit->verticalScrollBar(), &QScrollBar::valueChanged, this, [this]() {
        // Retire stale hit targets before the next coalesced layout update.
        for (const auto &header : m_headers)
            if (header)
                header->hide();
        schedulePositions();
    }));
    m_connections.append(connect(edit->horizontalScrollBar(), &QScrollBar::valueChanged,
                                 this, &CodeBlockTools::schedulePositions));
    m_connections.append(connect(m_document->documentLayout(), &QAbstractTextDocumentLayout::documentSizeChanged,
                                 this, &CodeBlockTools::schedulePositions));
    schedulePositions();
}

void CodeBlockTools::markBlockBoundaries()
{
    // Qt merges adjacent fences with the same language. The index knows their
    // exact boundaries, including the empty paragraph that ends each fence.
    QTextCursor formatting(m_document);
    formatting.beginEditBlock();
    for (int i : m_rendered) {
        const auto &record = m_records.at(i);
        const auto first = m_document->findBlock(record.position);
        const auto last = m_document->findBlock(record.endPosition - 1);
        if (!first.isValid())
            continue;
        auto start = first.blockFormat();
        start.setProperty(BlockStartProperty, true);
        start.setTopMargin(BlockMargin + HeaderHeight);
        // Qt ignores the first paragraph's top margin at the start of a document.
        if (record.position == 0) {
            auto *root = m_document->rootFrame();
            auto frame = root->frameFormat();
            frame.setTopMargin(m_document->documentMargin() + HeaderHeight);
            if (frame != root->frameFormat())
                root->setFrameFormat(frame);
        }
        if (start != first.blockFormat())
            QTextCursor(first).setBlockFormat(start);
        if (!last.isValid() || last == first || !last.text().isEmpty())
            continue;
        auto end = last.blockFormat();
        end.setTopMargin(0.0);
        end.setBottomMargin(BlockMargin);
        end.clearProperty(QTextFormat::LineHeight);
        end.clearProperty(QTextFormat::LineHeightType);
        end.setProperty(TerminalPaddingProperty, true);
        if (end != last.blockFormat())
            QTextCursor(last).setBlockFormat(end);
        auto padding = last.charFormat();
        if (!qFuzzyCompare(padding.fontPointSize(), 4.0)) {
            padding.setFontPointSize(4.0);
            QTextCursor(last).setBlockCharFormat(padding);
        }
    }
    formatting.endEditBlock();
}

QString CodeBlockTools::snapshotHint() const
{
    return m_showSnapshotNotice ? tr("复制当前预览内容") : tr("复制完整代码，保留缩进和换行");
}

void CodeBlockTools::setStatus(const PreviewStatus &status)
{
    if (m_editor && (status.activeEditor != m_editor || status.displayedEditor != m_editor ||
                     status.displayedVersion != m_version)) {
        clearSnapshot();
        return;
    }
    const bool showSnapshotNotice = status.mode == RefreshMode::Manual ||
        status.contentVersion != status.displayedVersion;
    if (m_showSnapshotNotice == showSnapshotNotice)
        return;
    m_showSnapshotNotice = showSnapshotNotice;
    updateHeaders();
}

void CodeBlockTools::setFormatting(bool formatting)
{
    m_formatting = formatting;
    if (!formatting)
        schedulePositions();
}

CodeBlockTools::Header *CodeBlockTools::createHeader(int ordinal)
{
    const auto &record = m_records.at(ordinal);
    const quint64 generation = m_generation;
    const auto start = foldStart(m_document, record);
    const auto last = m_document->findBlock(record.endPosition - 1);
    const int lines = start.isValid() ? last.blockNumber() - start.blockNumber() : 0;
    const int count = last.blockNumber() - m_document->findBlock(record.position).blockNumber()
                    + (last.blockFormat().hasProperty(TerminalPaddingProperty) ? 0 : 1);
    auto *header = new Header(m_edit->viewport(), ordinal, languageOf(record), lines, count);
    connect(header->copy, &QToolButton::clicked, this, [this, ordinal, generation]() {
        if (generation == m_generation)
            copyBlock(ordinal);
    });
    if (header->fold) {
        connect(header->fold, &QToolButton::clicked, this, [this, ordinal, generation]() {
            if (acceptsAction(generation)) {
                setFolded(ordinal, !isFolded(ordinal));
                emit foldChanged();
            }
        });
    }
    return header;
}

void CodeBlockTools::schedulePositions()
{
    if (m_edit && m_edit->isVisible() && !m_rendered.isEmpty() && !m_layoutTimer->isActive())
        m_layoutTimer->start(16);
}

void CodeBlockTools::updatePositions()
{
    if (!m_edit || !m_document || !m_editor || !m_cards || !m_edit->isVisible() || m_edit->document() != m_document)
        return;
    // Seek directly to the visible range. Walking every fence or asking for
    // cursor rectangles far below the viewport forces Qt to lay out long files.
    const auto *viewport = m_edit->viewport();
    const int first = m_edit->cursorForPosition(QPoint()).position();
    const int last = m_edit->cursorForPosition(QPoint(0, viewport->height() + HeaderHeight)).position();
    const auto *horizontal = m_edit->horizontalScrollBar();
    const int offset = m_edit->isRightToLeft() ? horizontal->maximum() - horizontal->value()
                                             : horizontal->value();
    const qreal scale = viewport->logicalDpiY() / qreal(QFontMetricsF(m_edit->font()).fontDpi());
    m_cards->visibleCards.clear();
    auto it = firstRenderedAtOrAfter(first);
    QHash<int, QPointer<Header>> previous;
    previous.swap(m_headers);
    for (; it != m_rendered.cend(); ++it) {
        const int ordinal = *it;
        const auto &record = m_records.at(ordinal);
        const int pos = record.position;
        if (pos > last)
            break;
        const auto block = m_document->findBlock(pos);
        if (!block.isValid() || !block.layout() || block.layout()->lineCount() == 0) {
            m_layoutTimer->start(50);
            break;
        }
        const int top = m_edit->cursorRect(QTextCursor(block)).top() - HeaderHeight;
        if (top >= viewport->height())
            break;
        // Use Qt's laid-out margins, including the paint device's DPI scaling.
        // Keep the buttons inside the viewport even when long lines scroll.
        const auto line = block.layout()->lineAt(0).rect();
        const qreal origin = m_document->documentLayout()->blockBoundingRect(block).left();
        const auto format = block.blockFormat();
        const int padding = qRound(format.rightMargin() * scale);
        const int gutter = qRound(format.intProperty(LineGutterProperty) * scale);
        const int left = qRound(origin + line.left()) - padding - gutter;
        // Non-wrapping paragraphs can all have different widths. The first
        // line alone cannot tell us where a longer line below will end.
        const bool wide = format.nonBreakableLines() && horizontal->maximum() > 0;
        const int right = wide ? viewport->width() + horizontal->maximum() - left
                               : qRound(origin + line.right()) + padding;
        const int bodyTop = top + kHeaderRow;
        int bottom = viewport->height() + kRadius;
        if (record.endPosition - 1 <= last) {
            const auto terminal = m_document->findBlock(record.endPosition - 1);
            if (terminal.isValid())
                bottom = m_edit->cursorRect(QTextCursor(terminal)).bottom() + 3;
        }
        if (bottom <= 0)
            continue;
        // Long fences can extend well beyond the coordinate range of Qt's
        // raster engine. Only draw the visible portion and its rounded ends.
        const int clippedTop = qMax(-kTopPadding, bodyTop);
        const int clippedLeft = qMax(-gutter - padding - kRadius, left - offset);
        const int clippedRight = qMin(viewport->width() + padding + kRadius, right - offset);
        Cards::Card card{{clippedLeft, clippedTop, clippedRight - clippedLeft, bottom - clippedTop},
                         {}, gutter, {}};
        if (!wide)
            card.nativeText = card.bounds.adjusted(padding + gutter, kTopPadding, -padding, -2);
        const bool showNumbers = gutter && left + gutter > offset;
        if (wide || showNumbers) {
            // Count source paragraphs, not wrapped lines. Seek directly into a
            // long block and stop at the first hidden line of a folded range.
            for (auto row = m_document->findBlock(qMax(first, pos));
                 row.isValid() && row.position() < record.endPosition && row.position() <= last &&
                 row.isVisible() && !row.blockFormat().hasProperty(TerminalPaddingProperty);
                 row = row.next()) {
                const auto rect = m_edit->cursorRect(QTextCursor(row));
                if (rect.top() >= viewport->height())
                    break;
                if (rect.bottom() < 0)
                    continue;
                if (wide && row.layout()->lineCount()) {
                    const qreal width = row.layout()->lineAt(0).rect().width();
                    card.nativeText += QRect(left + gutter + padding - offset, rect.top(),
                                             qCeil(width), rect.height());
                }
                if (showNumbers)
                    card.numbers.push_back({row.blockNumber() - block.blockNumber() + 1,
                                            rect.top(), rect.height()});
            }
        }
        m_cards->visibleCards.append(std::move(card));
        if (bodyTop <= 0)
            continue;
        auto header = previous.take(ordinal);
        if (!header)
            header = createHeader(ordinal);
        m_headers.insert(ordinal, header);
        const int headerLeft = wide ? qMax(0, left - offset) : left;
        const int headerRight = wide ? qMin(viewport->width(), right - offset)
                                     : qMin(right, viewport->width() - left);
        header->setGeometry(headerLeft, top, qMax(0, headerRight - headerLeft), kHeaderRow);
        header->show();
    }
    m_cards->setGeometry(viewport->rect());
    m_cards->setVisible(!m_cards->visibleCards.isEmpty());
    m_cards->update();
    for (const auto &header : previous)
        if (header)
            header->retire();
    updateHeaders();
}

void CodeBlockTools::updateHeaders()
{
    if (m_headers.isEmpty())
        return;
    const PreviewTheme theme(palette());
    const QString style = theme.buttonStyle() + QStringLiteral(
        "QLabel { color: %1; } QLabel#NddMarkdownCodeLanguage { color: %2; }"
        "QToolButton { padding: 0; } QToolButton:enabled:hover { background: %3; }")
            .arg(theme.muted.name(), theme.text.name(), theme.active.name());
    QFont captionFont = font();
    if (captionFont.pointSizeF() > 0)
        captionFont.setPointSizeF(qMax(8.0, captionFont.pointSizeF() - 1));
    const int height = QFontMetrics(captionFont).height();
    if (height > kHeaderRow - 4)
        captionFont.setPixelSize(qMax(1, QFontInfo(captionFont).pixelSize() * (kHeaderRow - 4) / height));
    QFont languageFont = captionFont;
    languageFont.setWeight(QFont::DemiBold);
    for (auto it = m_headers.cbegin(); it != m_headers.cend(); ++it) {
        auto *header = it.value().data();
        if (!header)
            continue;
        const int ordinal = it.key();
        const auto &record = m_records.at(ordinal);
        if (header->styleSheet() != style) {
            header->setStyleSheet(style);
            header->ensurePolished();
        }
        // Re-polishing a Qt 5 style sheet restores the previous palette.
        // Install the selected theme afterwards, including custom-painted roles.
        header->setPalette(palette());
        header->label->setFont(languageFont);
        header->count->setFont(captionFont);
        const bool folded = header->fold && isFolded(ordinal);
        header->count->setVisible(!folded && header->width() >= 280);
        if (header->fold) {
            const auto language = languageOf(record);
            header->label->setText(folded ? language + tr("  ·  已折叠 %1 行").arg(header->foldableLines)
                                          : language);
            const QString action = folded ? tr("展开此代码块") : tr("折叠此代码块");
            header->fold->setToolTip(action);
            header->fold->setAccessibleName(tr("%1 · %2").arg(action, header->label->text()));
            const auto arrow = folded ? PreviewUi::Symbol::ExpandCode : PreviewUi::Symbol::Next;
            header->fold->setIcon(PreviewUi::icon(arrow, header->fold));
        }
        const bool feedback = m_feedbackOrdinal == ordinal;
        auto *copy = header->copy;
        copy->setEnabled(record.reliable);
        const auto symbol = !feedback ? PreviewUi::Symbol::Copy :
            m_copySucceeded ? PreviewUi::Symbol::Success : PreviewUi::Symbol::Error;
        copy->setIcon(PreviewUi::icon(symbol, copy));
        const QString ink = feedback ? QStringLiteral("QToolButton { color: %1; }")
            .arg((m_copySucceeded ? theme.success : theme.error).name()) : QString();
        if (copy->styleSheet() != ink)
            copy->setStyleSheet(ink);
        const auto hint = feedback ? m_feedbackText : record.reliable ? snapshotHint() : record.error;
        copy->setToolTip(hint);
        copy->setAccessibleDescription(hint);
    }
}

QVector<int>::const_iterator CodeBlockTools::firstRenderedAtOrAfter(int position) const
{
    // Empty fences have no position. The remaining records are in display order.
    return std::upper_bound(m_rendered.cbegin(), m_rendered.cend(), position,
        [this](int pos, int i) { return pos < m_records.at(i).endPosition; });
}

int CodeBlockTools::blockAt(int position) const
{
    const auto it = firstRenderedAtOrAfter(position);
    return it != m_rendered.cend() && m_records.at(*it).position <= position ? *it : -1;
}

bool CodeBlockTools::acceptsAction(quint64 generation)
{
    if (generation != m_generation || !m_edit || !m_editor || !m_document ||
        m_edit->document() != m_document)
        return false;
    // The current editor may have changed before Qt delivers the queued tab
    // notification. The host callback can itself replace the snapshot.
    const QPointer<CodeBlockTools> guard(this);
    const auto validator = m_validator;
    const bool accepted = !validator || validator(m_editor, m_version);
    if (!guard || generation != m_generation)
        return false;
    if (!accepted)
        clearSnapshot();
    return accepted;
}

bool CodeBlockTools::isFolded(int ordinal) const
{
    const auto &record = m_records.at(ordinal);
    if (!record.reliable || record.position < 0)
        return false;
    // The terminal padding stays visible. Its predecessor is the last code line.
    const auto last = m_document->findBlock(record.endPosition - 1).previous();
    return last.isValid() && !last.isVisible();
}

void CodeBlockTools::setFolded(int ordinal, bool folded)
{
    const auto &record = m_records.at(ordinal);
    const auto start = foldStart(m_document, record);
    if (!start.isValid())
        return;
    for (auto block = start; block.isValid() && block.position() < record.endPosition - 1;
         block = block.next()) {
        block.setVisible(!folded);
        block.setLineCount(folded ? 0 : 1);
    }
    m_document->markContentsDirty(record.position, record.endPosition - record.position);
    updateHeaders();
    schedulePositions();
}

void CodeBlockTools::revealPosition(int position)
{
    const int ordinal = blockAt(position);
    if (ordinal >= 0 && !m_document->findBlock(position).isVisible())
        setFolded(ordinal, false);
}

void CodeBlockTools::addBlockActions(QMenu *menu, int ordinal)
{
    const quint64 generation = m_generation;
    const auto &record = m_records.at(ordinal);
    if (!foldStart(m_document, record).isValid())
        return;
    const bool fold = !isFolded(ordinal);
    auto *toggle = menu->addAction(fold ? tr("折叠此代码块") : tr("展开此代码块"));
    toggle->setObjectName(QStringLiteral("NddMarkdownToggleCodeFold"));
    connect(toggle, &QAction::triggered, this, [this, ordinal, generation, fold]() {
        if (acceptsAction(generation)) {
            setFolded(ordinal, fold);
            emit foldChanged();
        }
    });
}

void CodeBlockTools::addCopyAction(QMenu *menu, int ordinal)
{
    const auto &record = m_records.at(ordinal);
    const QString language = buttonText(languageOf(record));
    auto *action = menu->addAction(record.position < 0
        ? tr("复制空代码块 %1 · %2").arg(ordinal + 1).arg(language)
        : tr("复制完整代码块 · %1").arg(language));
    action->setEnabled(record.reliable);
    action->setToolTip(record.reliable ? snapshotHint() : record.error);
    connect(action, &QAction::triggered, this, [this, ordinal, generation = m_generation]() {
        if (generation == m_generation)
            copyBlock(ordinal);
    });
}

void CodeBlockTools::addEmptyBlocks(QMenu *menu, int from, int to)
{
    const quint64 generation = m_generation;
    // Limit each level and defer child menus until the user opens them.
    int stride = 1;
    while ((to - from - 1) / stride >= kMenuPageSize)
        stride *= kMenuPageSize;
    for (int i = from; i < to; i += stride) {
        if (stride > 1) {
            const int end = qMin(i + stride, to);
            const int first = m_empty.at(i) + 1;
            const int last = m_empty.at(end - 1) + 1;
            auto *group = menu->addMenu(tr("代码块 %1 – %2").arg(first).arg(last));
            connect(group, &QMenu::aboutToShow, this, [this, group, i, end, generation]() {
                if (generation == m_generation && group->isEmpty())
                    addEmptyBlocks(group, i, end);
            });
            continue;
        }
        addCopyAction(menu, m_empty.at(i));
    }
}

QString CodeBlockTools::htmlForExport(const QTextDocument *document)
{
    auto rootFormat = document->rootFrame()->frameFormat();
    const qreal docMargin = document->documentMargin();
    bool decorated = !qFuzzyCompare(rootFormat.leftMargin(), docMargin) ||
        !qFuzzyCompare(rootFormat.rightMargin(), docMargin) ||
        document->property(DocumentStyle::HasImages).toBool() ||
        !document->rootFrame()->childFrames().isEmpty();
    if (!decorated) {
        for (auto block = document->begin(); block.isValid(); block = block.next()) {
            const auto bf = block.blockFormat();
            if (bf.hasProperty(BlockStartProperty) || bf.hasProperty(TerminalPaddingProperty) ||
                bf.hasProperty(LineGutterProperty) ||
                (bf.headingLevel() && bf.rightMargin() == DocumentStyle::HeadingToolWidth)) {
                decorated = true;
                break;
            }
        }
    }
    if (!decorated)
        return document->toHtml("UTF-8");
    std::unique_ptr<QTextDocument> clean(document->clone());
    auto root = clean->rootFrame()->frameFormat();
    if (clean->begin().blockFormat().hasProperty(BlockStartProperty))
        root.setTopMargin(docMargin);
    root.setLeftMargin(docMargin);
    root.setRightMargin(docMargin);
    clean->rootFrame()->setFrameFormat(root);
    QTextCursor edit(clean.get());
    edit.beginEditBlock();
    clearTableToolSpace(clean->rootFrame());
    for (auto block = clean->begin(); block.isValid(); block = block.next()) {
        auto format = block.blockFormat();
        if (format.headingLevel() && format.rightMargin() == DocumentStyle::HeadingToolWidth)
            format.setRightMargin(0);
        if (format.hasProperty(LineGutterProperty)) {
            format.setLeftMargin(format.leftMargin() - format.intProperty(LineGutterProperty));
            format.clearProperty(LineGutterProperty);
        }
        if (format.hasProperty(BlockStartProperty)) {
            format.clearProperty(BlockStartProperty);
            format.setTopMargin(BlockMargin);
        }
        if (format.hasProperty(TerminalPaddingProperty)) {
            format.clearProperty(TerminalPaddingProperty);
            format.clearProperty(QTextFormat::LineHeight);
            format.clearProperty(QTextFormat::LineHeightType);
            auto endChar = block.charFormat();
            endChar.clearProperty(QTextFormat::FontPointSize);
            endChar.clearProperty(QTextFormat::FontPixelSize);
            QTextCursor(block).setBlockCharFormat(endChar);
        }
        if (format != block.blockFormat())
            QTextCursor(block).setBlockFormat(format);

        struct ImageRestore {
            int position;
            int length;
            QTextImageFormat format;
        };
        QVector<ImageRestore> images;
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid() || !fragment.charFormat().isImageFormat())
                continue;
            QTextImageFormat img = fragment.charFormat().toImageFormat();
            if (!img.hasProperty(ImageOriginalWidthProperty) &&
                !img.hasProperty(ImageOriginalHeightProperty))
                continue;
            const double origW = img.property(ImageOriginalWidthProperty).toDouble();
            const double origH = img.property(ImageOriginalHeightProperty).toDouble();
            img.clearProperty(ImageOriginalWidthProperty);
            img.clearProperty(ImageOriginalHeightProperty);
            if (origW > 0.0)
                img.setWidth(origW);
            else
                img.clearProperty(QTextFormat::ImageWidth);
            if (origH > 0.0)
                img.setHeight(origH);
            else
                img.clearProperty(QTextFormat::ImageHeight);
            images.append({fragment.position(), fragment.length(), img});
        }
        for (const ImageRestore &restore : images) {
            QTextCursor imgCursor(clean.get());
            imgCursor.setPosition(restore.position);
            imgCursor.setPosition(restore.position + restore.length, QTextCursor::KeepAnchor);
            imgCursor.setCharFormat(restore.format);
        }
    }
    edit.endEditBlock();
    return clean->toHtml("UTF-8");
}

bool CodeBlockTools::copyBlock(int ordinal)
{
    const quint64 generation = m_generation;
    if (ordinal < 0 || ordinal >= m_records.size() || !m_records.at(ordinal).reliable ||
        !acceptsAction(generation))
        return false;
    const auto record = m_records.at(ordinal);
    const QPointer<CodeBlockTools> guard(this);
    const auto writer = m_writer;
    const bool copied = writer(record.text);
    if (!guard || generation != m_generation)
        return copied;
    const QString feedback = copied
        ? (m_showSnapshotNotice ? tr("已复制当前预览内容") : tr("已复制完整代码块"))
        : tr("复制失败：剪贴板未接受代码内容。");
    m_feedbackOrdinal = ordinal;
    m_feedbackText = feedback;
    m_copySucceeded = copied;
    updateHeaders();
    auto header = m_headers.value(ordinal);
    if (header && header->isVisible()) {
        if (!copied || m_showSnapshotNotice)
            QToolTip::showText(header->copy->mapToGlobal(QPoint(0, header->copy->height())), feedback, header->copy);
    } else if (m_edit) {
        QToolTip::showText(m_edit->mapToGlobal(QPoint(12, 12)), feedback, m_edit);
    }
    m_feedbackTimer->start();
    return copied;
}

bool CodeBlockTools::eventFilter(QObject *watched, QEvent *event)
{
    if (m_edit && watched == m_edit && event->type() == QEvent::Hide) {
        m_layoutTimer->stop();
        for (const auto &header : m_headers)
            if (header)
                header->hide();
    }
    if (m_edit && (watched == m_edit || watched == m_edit->viewport()) &&
        (event->type() == QEvent::Resize || event->type() == QEvent::Show ||
         event->type() == QEvent::PaletteChange || event->type() == QEvent::FontChange))
        schedulePositions();
    if (m_edit && (watched == m_edit || watched == m_edit->viewport()) &&
        event->type() == QEvent::ContextMenu) {
        auto *context = static_cast<QContextMenuEvent *>(event);
        const auto cursor = context->reason() == QContextMenuEvent::Keyboard
            ? m_edit->textCursor()
            : m_edit->cursorForPosition(m_edit->viewport()->mapFromGlobal(context->globalPos()));
        const int position = cursor.position();
        const int ordinal = blockAt(position);
        // Empty fences have no hit target. Leave table and image actions to
        // the preview's own context menu even when the file has empty fences.
        if (ordinal < 0 && (m_empty.isEmpty() || cursor.currentTable() ||
            m_document->characterAt(position) == QChar::ObjectReplacementCharacter ||
            (position > 0 && m_document->characterAt(position - 1) == QChar::ObjectReplacementCharacter)))
            return false;
        // Parent the menu to this control; queued actions carry a generation,
        // so document replacement while the menu is open cannot copy a new block.
        auto *menu = m_edit->createStandardContextMenu();
        menu->setParent(this, menu->windowFlags());
        m_menu = menu;
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->addSeparator();
        if (ordinal >= 0) {
            addBlockActions(menu, ordinal);
            addCopyAction(menu, ordinal);
        }
        addEmptyBlocks(menu, 0, m_empty.size());
        menu->popup(context->reason() == QContextMenuEvent::Keyboard
            ? m_edit->viewport()->mapToGlobal(m_edit->cursorRect().bottomLeft()) : context->globalPos());
        return true;
    }
    return QWidget::eventFilter(watched, event);
}
