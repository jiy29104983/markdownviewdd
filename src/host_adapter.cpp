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
constexpr auto kContextActionBridge = "_markdownview_sidebar_bridge";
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

    bool isEditorContextMenu(QMenu *menu, QWidget *editor) const override
    {
        QWidget *menuParent = menu ? menu->parentWidget() : nullptr;
        return editor && m_notepad && menuParent == editor &&
            editor->window() == m_notepad->window();
    }

    bool isMarkdownContextAction(QAction *action) const override
    {
        if (!action || action->property(kContextActionBridge).toBool()) {
            return false;
        }
        QString text = action->text();
        text.remove(QLatin1Char('&'));
        const QString translated = QCoreApplication::translate("ScintillaEditView", "Markdown View");
        return text == translated || text.compare(QStringLiteral("Markdown View"), Qt::CaseInsensitive) == 0 ||
            text.compare(QStringLiteral("Markdown Preview"), Qt::CaseInsensitive) == 0 ||
            text.compare(QStringLiteral("预览 Markdown"), Qt::CaseInsensitive) == 0 ||
            text.compare(QStringLiteral("Markdown"), Qt::CaseInsensitive) == 0;
    }

    bool bridgeMarkdownContextAction(QAction *action,
                                     QWidget *editor) override
    {
        if (!action || !editor) {
            return false;
        }
        action->setProperty(kContextActionBridge, true);
        return QObject::disconnect(action, SIGNAL(triggered(bool)), editor, nullptr);
    }

    PreviewResult ensurePreview(QWidget *editor) override
    {
        PreviewResult result;
        if (!editor) {
            result.error = QStringLiteral("没有活动编辑器");
            return result;
        }

        result.window = nativePreview(editor);
        if (result.window) {
            result.textEdit = previewTextEdit(result.window);
            return result;
        }

        // Calling on_viewMarkdown installs a typed textChanged -> editor
        // connection. Qt cannot remove just that connection by slot name.
        // Use the same Qt renderer directly when the source is available.
        QElapsedTimer elapsed;
        elapsed.start();
        const QPointer<QWidget> guard(editor);
        result.source = readSource(editor);
        if (!guard) {
            result.error = QStringLiteral("编辑器已关闭");
            return result;
        }
        if (result.source.available) {
            auto *view = new QTextEdit(editor);
            view->setReadOnly(true);
            view->setObjectName(QString::fromLatin1(kNativeTextEditObjectName));
            view->setMarkdown(result.source.text);
            result.window = view;
            result.textEdit = view;
        } else {
            if (!QMetaObject::invokeMethod(editor, kViewMarkdownSlot, Qt::DirectConnection) || !guard) {
                result.error = QStringLiteral("宿主未响应 on_viewMarkdown");
                return result;
            }
            result.window = editor->findChild<QWidget *>(QString::fromLatin1(kNativePreviewClassName));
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
        result.durationMs = elapsed.elapsed();
        result.rendered = true;
        editor->setProperty(kNativePreviewProperty,
                            QVariant::fromValue(static_cast<QObject *>(result.window)));
        installOwnershipHooks(editor, result.window);
        return result;
    }

    bool refreshPreview(QWidget *editor, PreviewResult &preview) override
    {
        QElapsedTimer elapsed;
        elapsed.start();
        if (preview.window == preview.textEdit) {
            const QPointer<QTextEdit> view(preview.textEdit);
            preview.source = readSource(editor);
            if (!preview.source.available || !view) {
                preview.error = preview.source.error;
                return false;
            }
            view->setMarkdown(preview.source.text);
        } else if (!QMetaObject::invokeMethod(editor, kUpdateMarkdownSlot, Qt::DirectConnection)) {
            preview.error = QStringLiteral("宿主未响应 on_updataMarkdown");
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
