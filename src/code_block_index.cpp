#include "code_block_index.h"
#include "markdown_blocks.h"

#include <QHash>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextDocument>

namespace {
struct Candidate
{
    QString language;
    QString text;
    QString renderedText;
    QString fence;
};

QVector<Candidate> sourceBlocks(const QString &source)
{
    using MarkdownBlocks::Reader;
    static const QRegularExpression separator(QStringLiteral("[ \\t]+"));
    QVector<Candidate> result;
    QString pending;
    QString pendingDisplay;
    Reader reader(source);
    while (reader.next()) {
        if (reader.kind == Reader::FenceStart) {
            result.append({reader.text.section(separator, 0, 0), {}, {}, QString(reader.fence)});
        } else if (reader.kind == Reader::Indented || reader.kind == Reader::Fenced) {
            if (reader.kind == Reader::Indented && reader.first) {
                result.append(Candidate());
                pending.clear();
                pendingDisplay.clear();
            }
            if (reader.kind == Reader::Indented && reader.line.blank()) {
                reader.appendCode(pending, pendingDisplay);
                continue;
            }
            Candidate &block = result.last();
            if (reader.kind == Reader::Indented) {
                block.text += pending;
                block.renderedText += pendingDisplay;
                pending.clear();
                pendingDisplay.clear();
            }
            reader.appendCode(block.text, block.renderedText);
        }
    }
    return result;
}

// Adjacent blocks with the same fence and language have no explicit boundary
// in Qt. Only a complete ordered match can split such a run into smaller blocks.
struct Run
{
    QString language;
    QString fence;
    QString text;
    int position;
};

QVector<Run> renderedRuns(QTextDocument *document)
{
    QVector<Run> runs;
    for (auto block = document->begin(); block.isValid(); block = block.next()) {
        const auto format = block.blockFormat();
        if (!format.hasProperty(QTextFormat::BlockCodeLanguage) &&
            !format.hasProperty(QTextFormat::BlockCodeFence))
            continue;
        const QString language = format.property(QTextFormat::BlockCodeLanguage).toString();
        const QString fence = format.property(QTextFormat::BlockCodeFence).toString();
        if (runs.isEmpty() || runs.last().position + runs.last().text.size() != block.position() ||
            runs.last().language != language || runs.last().fence != fence)
            runs.append({language, fence, {}, block.position()});
        runs.last().text += block.text() + QLatin1Char('\n');
    }
    return runs;
}

bool mapInOrder(const QVector<Candidate> &candidates, const QVector<Run> &runs,
                QVector<CodeBlockRecord> &records)
{
    int cursor = 0;
    int offset = 0;
    for (const auto &candidate : candidates) {
        CodeBlockRecord record;
        record.language = candidate.language;
        record.text = candidate.text;
        record.reliable = true;
        // Empty fences produce no paragraphs and remain available from the menu.
        if (!candidate.renderedText.isEmpty()) {
            if (cursor == runs.size())
                return false;
            const Run &run = runs.at(cursor);
            const int length = candidate.renderedText.size();
            if (run.language != candidate.language || run.fence != candidate.fence ||
                run.text.midRef(offset, length) != candidate.renderedText ||
                offset + length >= run.text.size() || run.text.at(offset + length) != QLatin1Char('\n'))
                return false;
            record.position = run.position + offset;
            offset += length + 1; // Include Qt's terminal empty paragraph.
            record.endPosition = run.position + offset;
            if (offset == run.text.size()) {
                ++cursor;
                offset = 0;
            }
        }
        records.append(record);
    }
    return cursor == runs.size();
}

void mapIndependentRuns(const QVector<Candidate> &candidates, const QVector<Run> &runs,
                        QVector<CodeBlockRecord> &records)
{
    // After a mismatch, accept only entire runs unique on both sides. Identical
    // rendered whitespace can correspond to different source tabs and spaces.
    using Key = QPair<QPair<QString, QString>, QString>;
    QHash<Key, int> sourceIndex;
    QHash<Key, int> occurrences;
    for (int i = 0; i < candidates.size(); ++i) {
        const auto &candidate = candidates.at(i);
        if (candidate.renderedText.isEmpty())
            continue;
        const Key key{{candidate.language, candidate.fence}, candidate.renderedText + QLatin1Char('\n')};
        sourceIndex.insert(key, i);
        ++occurrences[key];
    }
    for (const auto &run : runs)
        ++occurrences[{{run.language, run.fence}, run.text}];
    records.clear();
    for (const auto &run : runs) {
        CodeBlockRecord record;
        record.position = run.position;
        record.endPosition = run.position + run.text.size();
        record.language = run.language;
        const Key key{{run.language, run.fence}, run.text};
        // An internal empty paragraph could be the boundary between two
        // adjacent blocks. Their concatenation is not an independent match.
        const int terminal = run.text.indexOf(QStringLiteral("\n\n"));
        if (terminal == run.text.size() - 2 && occurrences.value(key) == 2 && sourceIndex.contains(key)) {
            record.text = candidates.at(sourceIndex.value(key)).text;
            record.reliable = true;
        }
        records.append(record);
    }
}
}

QVector<CodeBlockRecord> indexCodeBlocks(QTextDocument *document, QWidget *editor,
                                       quint64 version, const QString *source)
{
    QVector<CodeBlockRecord> records;
    if (!document || !editor || !version)
        return records;
    const auto runs = renderedRuns(document);
    // Only empty fences can be copied without a rendered code paragraph.
    if (runs.isEmpty() && (!source || (!source->contains(QStringLiteral("```")) &&
                                      !source->contains(QStringLiteral("~~~"))))) {
        return records;
    }
    const auto candidates = source ? sourceBlocks(*source) : QVector<Candidate>();
    if (!mapInOrder(candidates, runs, records))
        mapIndependentRuns(candidates, runs, records);
    for (auto &record : records) {
        record.editor = editor;
        record.version = version;
        if (!record.reliable)
            record.error = source ? QObject::tr("代码块与当前预览不能可靠对应，复制不可用。")
                                  : QObject::tr("无法读取同版本源码，复制不可用。");
    }
    return records;
}
