#include "host_adapter.h"

#include <QAction>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QDynamicPropertyChangeEvent>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMetaObject>
#include <QPointer>
#include <QStatusBar>
#include <QTabWidget>
#include <QTextDocument>
#include <QTextEdit>
#include <QToolBar>
#include <QVariant>
#include <QWidget>

namespace {
constexpr auto kEditorTabsObjectName = "editTabWidget";
constexpr auto kFilePathProperty = "filePath";
constexpr auto kNativePreviewClassName = "MarkdownViewClass";
constexpr auto kNativeTextEditObjectName = "textEdit";
constexpr auto kNativePreviewProperty = "_markdownview_native_preview";
constexpr auto kNativePreviewCurrent = "_markdownview_preview_current";
constexpr auto kHostSnapshot = "_markdownview_host_snapshot";
constexpr auto kViewMarkdownSlot = "on_viewMarkdown";
constexpr auto kUpdateMarkdownSlot = "on_updataMarkdown";

class NotepadHostAdapter final : public HostAdapter
{
public:
    NotepadHostAdapter(QWidget *notepad, const SavedFontPaths &paths)
        : m_notepad(notepad), m_fontPaths(paths)
    {
    }

    SourceReadResult readSource(QWidget *editor) const override
    {
        return readAccessibleSource(editor);
    }

    qint64 sourceCharacterCount(QWidget *editor) const override
    {
        return readAccessibleCharacterCount(editor);
    }

    SourceNavigationResult navigateSource(QWidget *editor, int line, int offset,
        const std::function<bool()> &stillCurrent) override
    {
        return navigateAccessibleSource(editor, line, offset, stillCurrent);
    }

    SavedMarkdownFont savedMarkdownFont() const override
    {
        return readSavedMarkdownFont(m_fontPaths);
    }

    QWidget *currentEditor() const override
    {
        if (!m_notepad) {
            return nullptr;
        }
        QTabWidget *tabs = m_notepad->findChild<QTabWidget *>(
            QString::fromLatin1(kEditorTabsObjectName));
        QWidget *page = tabs ? tabs->currentWidget() : nullptr;
        return page && page->inherits("QsciScintilla") ? page : nullptr;
    }

    QMetaObject::Connection connectActiveEditorChanged(
        QObject *context, std::function<void()> callback) override
    {
        if (!m_notepad || !context || !callback) {
            return QMetaObject::Connection();
        }
        QTabWidget *tabs = m_notepad->findChild<QTabWidget *>(
            QString::fromLatin1(kEditorTabsObjectName));
        if (!tabs) {
            return QMetaObject::Connection();
        }
        return QObject::connect(
            tabs, &QTabWidget::currentChanged, context,
            [callback](int) { callback(); });
    }

    QString filePath(QWidget *editor) const override
    {
        return editor ? editor->property(kFilePathProperty).toString() : QString();
    }

    bool isFilePathChangeEvent(QEvent *event) const override
    {
        if (!event || event->type() != QEvent::DynamicPropertyChange) {
            return false;
        }
        auto *propertyEvent = static_cast<QDynamicPropertyChangeEvent *>(event);
        return propertyEvent->propertyName() == QByteArray(kFilePathProperty);
    }

    int sidebarActionIndex(QMenu *menu, QWidget *editor) const override
    {
        if (!menu || !editor || !m_notepad || menu->parentWidget() != editor ||
            editor->window() != m_notepad->window() ||
            !menu->menuAction()->associatedWidgets().isEmpty()) {
            return -1;
        }

        // Host actions are placement hints only. QScintilla's standard Copy
        // action also identifies the editor menu when translations change.
        const auto actions = menu->actions();
        const auto view = QCoreApplication::translate("ScintillaEditView", "Markdown View");
        const auto preview = QCoreApplication::translate("ScintillaEditView", "Markdown Preview");
        bool standardMenu = false;
        for (int i = 0; i < actions.size(); ++i) {
            const auto *action = actions.at(i);
            if (action->objectName() == QLatin1String("copy"))
                standardMenu = true;
            QString text = action->text();
            text.remove(QLatin1Char('&'));
            if (text == view || text == preview ||
                text.compare(QStringLiteral("Markdown View"), Qt::CaseInsensitive) == 0 ||
                text.compare(QStringLiteral("Markdown Preview"), Qt::CaseInsensitive) == 0 ||
                text.compare(QStringLiteral("预览 Markdown"), Qt::CaseInsensitive) == 0 ||
                text.compare(QStringLiteral("Markdown 预览"), Qt::CaseInsensitive) == 0 ||
                text.compare(QStringLiteral("Markdown"), Qt::CaseInsensitive) == 0) {
                return i + 1;
            }
        }
        return standardMenu ? actions.size() : -1;
    }

    PreviewResult ensurePreview(QWidget *editor) override
    {
        return ensurePreview(editor, true);
    }

    PreviewResult ensureDirectPreview(QWidget *editor) override
    {
        return ensurePreview(editor, false);
    }

    bool refreshPreview(QWidget *editor, PreviewResult &preview) override
    {
        QElapsedTimer elapsed;
        elapsed.start();
        const QPointer<QTextEdit> view(preview.textEdit);
        if (!editor || !view) {
            preview.error = QStringLiteral("编辑器或预览视图已失效。");
            return false;
        }
        if (view->property(kHostSnapshot).toBool()) {
            auto *native = hostWindow(editor);
            auto *source = native ? previewTextEdit(native) : nullptr;
            if (!updateHost(editor, source, preview.error) || !view)
                return false;
            copyDocument(source, view);
        } else if (preview.window == view) {
            preview.source = readSource(editor);
            if (!preview.source.available || !view) {
                preview.error = preview.source.error;
                return false;
            }
            view->setMarkdown(preview.source.text);
        } else if (!updateHost(editor, view, preview.error)) {
            return false;
        }
        preview.durationMs = elapsed.elapsed();
        return true;
    }

    bool previewIsCurrent(QWidget *editor) const override
    {
        return editor && editor->property(kNativePreviewCurrent).toBool();
    }

    void setPreviewCurrent(QWidget *editor, bool current) override
    {
        if (editor) {
            editor->setProperty(kNativePreviewCurrent, current);
        }
    }

    bool releasePreview(QWidget *editor, QString *error) override
    {
        if (!editor) {
            if (error) {
                *error = QStringLiteral("没有可淘汰的编辑器");
            }
            return false;
        }

        QWidget *preview = nativePreview(editor);
        editor->setProperty(kNativePreviewCurrent, false);
        editor->setProperty(kNativePreviewProperty, QVariant());
        if (!preview) {
            return true;
        }

        QObject::disconnect(editor, &QObject::destroyed,
                            preview, &QObject::deleteLater);
        preview->hide();
        preview->deleteLater();
        return true;
    }

private:
    PreviewResult ensurePreview(QWidget *editor, bool allowFallback)
    {
        PreviewResult result;
        if (!editor) {
            result.error = QStringLiteral("没有活动编辑器");
            return result;
        }

        const QPointer<QWidget> cached = nativePreview(editor);
        if (cached) {
            auto *view = previewTextEdit(cached);
            const bool snapshot = view && view->property(kHostSnapshot).toBool();
            const bool direct = cached == view && !snapshot;
            if (direct || (allowFallback && (!snapshot || hostWindow(editor)))) {
                result.window = cached;
                result.textEdit = view;
                return result;
            }
        }

        QElapsedTimer elapsed;
        elapsed.start();
        const QPointer<QWidget> guard(editor);
        result.source = readSource(editor);
        if (!guard) {
            result.error = QStringLiteral("编辑器已关闭");
            return result;
        }
        if (result.source.available) {
            result.window = result.textEdit = createView(editor);
            result.textEdit->setMarkdown(result.source.text);
        } else if (!allowFallback) {
            result.error = QStringLiteral("无法直接读取超大文档，已取消预览。");
            return result;
        } else if (auto *native = hostWindow(editor)) {
            // Never reparent an existing host window. Keep an independent
            // document so styling, folding and cache eviction are local.
            auto *source = previewTextEdit(native);
            if (!updateHost(editor, source, result.error) || !guard)
                return result;
            result.window = result.textEdit = createView(editor);
            result.textEdit->setProperty(kHostSnapshot, true);
            copyDocument(source, result.textEdit);
        } else {
            if (!QMetaObject::invokeMethod(editor, kViewMarkdownSlot, Qt::DirectConnection) || !guard) {
                result.error = QStringLiteral("宿主未响应 on_viewMarkdown");
                return result;
            }
            result.window = hostWindow(editor);
            if (!result.window) {
                result.error = QStringLiteral("宿主未创建 MarkdownView");
                return result;
            }
            result.textEdit = previewTextEdit(result.window);
            if (!result.textEdit) {
                result.error = QStringLiteral("宿主 MarkdownView 缺少 textEdit");
                return result;
            }
            preparePreviewWindow(result.window);
        }
        if (cached)
            releasePreview(editor, nullptr);
        result.durationMs = elapsed.elapsed();
        result.rendered = true;
        editor->setProperty(kNativePreviewProperty,
                            QVariant::fromValue(static_cast<QObject *>(result.window)));
        installOwnershipHooks(editor, result.window);
        return result;
    }

    static QWidget *hostWindow(QWidget *editor)
    {
        return editor->findChild<QWidget *>(QString::fromLatin1(kNativePreviewClassName),
                                             Qt::FindDirectChildrenOnly);
    }

    static QTextEdit *createView(QWidget *editor)
    {
        auto *view = new QTextEdit(editor);
        view->setReadOnly(true);
        view->setObjectName(QString::fromLatin1(kNativeTextEditObjectName));
        return view;
    }

    static bool updateHost(QWidget *editor, QPointer<QTextEdit> view, QString &error)
    {
        if (!view) {
            error = QStringLiteral("宿主 MarkdownView 缺少 textEdit");
            return false;
        }
        const QPointer<QTextDocument> document = view->document();
        const int revision = document->revision();
        if (!QMetaObject::invokeMethod(editor, kUpdateMarkdownSlot, Qt::DirectConnection)) {
            error = QStringLiteral("宿主未响应 on_updataMarkdown");
            return false;
        }
        // A successful slot invocation can still leave an old preview intact.
        if (!view || (view->document() == document && document->revision() == revision)) {
            error = QStringLiteral("宿主未更新 Markdown 预览。");
            return false;
        }
        return true;
    }

    static void copyDocument(QTextEdit *source, QTextEdit *target)
    {
        const QPointer<QTextDocument> previous = target->document();
        auto *snapshot = source->document()->clone(target);
        // The dock resolves relative URLs against the editor's file path.
        snapshot->setBaseUrl(previous->baseUrl());
        target->setDocument(snapshot);
        if (previous && previous->parent() == target)
            previous->deleteLater();
    }

    static QWidget *nativePreview(QWidget *editor)
    {
        return qobject_cast<QWidget *>(editor->property(kNativePreviewProperty).value<QObject *>());
    }

    static QTextEdit *previewTextEdit(QWidget *window)
    {
        if (auto *view = qobject_cast<QTextEdit *>(window)) {
            return view;
        }
        return window->findChild<QTextEdit *>(QString::fromLatin1(kNativeTextEditObjectName));
    }

    static void installOwnershipHooks(QWidget *editor, QWidget *preview)
    {
        QObject::connect(preview, &QObject::destroyed, editor, [editor](QObject *oldPreview) {
            // A replacement can already be attached when deleteLater runs.
            if (editor->property(kNativePreviewProperty).value<QObject *>() == oldPreview) {
                editor->setProperty(kNativePreviewProperty, QVariant());
            }
        });
        QObject::connect(editor, &QObject::destroyed, preview, &QObject::deleteLater);
    }

    static void preparePreviewWindow(QWidget *preview)
    {
        QMainWindow *window = qobject_cast<QMainWindow *>(preview);
        if (!window) {
            return;
        }
        if (QMenuBar *menu = window->findChild<QMenuBar *>(
                QStringLiteral("menuBar"))) {
            menu->hide();
        }
        if (QStatusBar *status = window->findChild<QStatusBar *>(
                QStringLiteral("statusBar"))) {
            status->hide();
        }
        const QList<QToolBar *> toolBars = window->findChildren<QToolBar *>();
        for (QToolBar *toolBar : toolBars) {
            toolBar->hide();
        }
    }

    QPointer<QWidget> m_notepad;
    SavedFontPaths m_fontPaths;
};
}

HostAdapter *createNotepadHostAdapter(QWidget *notepad, const SavedFontPaths &paths)
{
    return new NotepadHostAdapter(notepad, paths);
}
