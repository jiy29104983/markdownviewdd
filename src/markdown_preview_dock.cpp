#include "markdown_preview_dock.h"

#include "diagnostics.h"
#include "heading_outline.h"
#include "preview_search.h"
#include "code_block_tools.h"
#include "reading_settings.h"
#include "saved_markdown_font.h"

#include <QAbstractSlider>
#include <QDialog>
#include <QPlainTextEdit>
#include <QActionGroup>
#include <QMenu>
#include <QSplitter>
#include <QSplitterHandle>
#include <QApplication>
#include <QDesktopServices>
#include <QClipboard>
#include "preview_ui.h"
#include <QMainWindow>
#include <QResizeEvent>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QFontInfo>
#include <QHBoxLayout>
#include <QImage>
#include <QImageReader>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QMessageBox>
#include <QMimeDatabase>
#include <QPalette>
#include <QPixmap>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QScopedValueRollback>
#include <QWheelEvent>
#include <QTextBrowser>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextEdit>
#include <QTextFrame>
#include <QTextFragment>
#include <QTextImageFormat>
#include <QTextTable>
#include <QtMath>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <utility>
#include <algorithm>
#include <iterator>

namespace {
constexpr int kLayoutSyncDelayMs = 32;
constexpr int kFeedbackAutoHideMs = 5000;
constexpr int kOutlineSaveDelayMs = 200;
constexpr qreal kDefaultDocumentMargin = 14.0;
constexpr int kReadingWidthViewportThreshold = 860;
constexpr qreal kMaxReadingWidth = 780.0;
constexpr auto kStyleRevision = "_markdownview_font_style_revision";
constexpr auto kDocumentRevision = "_markdownview_font_document_revision";
constexpr auto kHasImagesProperty = "_markdownview_has_images";
constexpr auto kImageViewportWidthProperty = "_markdownview_image_viewport_width";
constexpr int kCodeFormatProperty = QTextFormat::UserProperty + 2;

QString sansReadingFontFamily()
{
    const QStringList available = QFontDatabase().families();
#if defined(Q_OS_WIN)
    const QStringList candidates = {
        QStringLiteral("Microsoft YaHei UI"),
        QStringLiteral("Segoe UI"),
        QStringLiteral("Microsoft YaHei")
    };
#elif defined(Q_OS_MAC)
    const QStringList candidates = {
        QStringLiteral("PingFang SC"),
        QStringLiteral("Helvetica Neue")
    };
#else
    const QStringList candidates = {
        QStringLiteral("Noto Sans CJK SC"),
        QStringLiteral("Noto Sans"),
        QStringLiteral("DejaVu Sans")
    };
#endif
    for (const QString &candidate : candidates) {
        if (available.contains(candidate, Qt::CaseInsensitive)) {
            return candidate;
        }
    }
    return QFontInfo(QFontDatabase::systemFont(QFontDatabase::GeneralFont)).family();
}

QColor blendedColor(const QColor &a, const QColor &b, qreal aWeight)
{
    const qreal bWeight = 1.0 - aWeight;
    return QColor(
        qRound(a.red() * aWeight + b.red() * bWeight),
        qRound(a.green() * aWeight + b.green() * bWeight),
        qRound(a.blue() * aWeight + b.blue() * bWeight));
}

bool isCodeBlockFormat(const QTextBlockFormat &format)
{
    return format.hasProperty(QTextFormat::BlockCodeFence) ||
        format.hasProperty(QTextFormat::BlockCodeLanguage);
}

bool sameCodeRun(const QTextBlock &a, const QTextBlock &b)
{
    if (!a.isValid() || !b.isValid()) {
        return false;
    }
    const QTextBlockFormat fa = a.blockFormat();
    const QTextBlockFormat fb = b.blockFormat();
    if (!isCodeBlockFormat(fa) || !isCodeBlockFormat(fb)) {
        return false;
    }
    if (fb.hasProperty(CodeBlockTools::HeaderOriginalMargin) ||
        fa.hasProperty(CodeBlockTools::TerminalPaddingProperty)) {
        return false;
    }
    return fa.property(QTextFormat::BlockCodeLanguage) == fb.property(QTextFormat::BlockCodeLanguage) &&
        fa.property(QTextFormat::BlockCodeFence) == fb.property(QTextFormat::BlockCodeFence);
}

QSizeF imageNaturalSize(QTextDocument *document, const QTextImageFormat &format)
{
    if (!document || format.name().isEmpty()) {
        return QSizeF();
    }
    const QUrl raw(format.name());
    const QUrl resolved = raw.isRelative() ? document->baseUrl().resolved(raw) : raw;
    for (const QUrl &candidate : {resolved, raw}) {
        if (!candidate.isValid()) {
            continue;
        }
        const QVariant resource = document->resource(QTextDocument::ImageResource, candidate);
        if (resource.type() == QVariant::Image) {
            const QSize size = qvariant_cast<QImage>(resource).size();
            if (size.isValid() && !size.isEmpty()) {
                return QSizeF(size);
            }
        } else if (resource.type() == QVariant::Pixmap) {
            const QSize size = qvariant_cast<QPixmap>(resource).size();
            if (size.isValid() && !size.isEmpty()) {
                return QSizeF(size);
            }
        }
    }
    if (resolved.isLocalFile()) {
        const QSize size = QImageReader(resolved.toLocalFile()).size();
        if (size.isValid() && !size.isEmpty()) {
            return QSizeF(size);
        }
    }
    return QSizeF();
}

qreal headingRatio(int level)
{
    static const qreal ratios[] = {1.0, 2.0, 1.75, 1.50, 1.30, 1.15, 1.05};
    return level >= 1 && level <= 6 ? ratios[level] : 1.0;
}

double barRatio(const QScrollBar *bar)
{
    return bar && bar->maximum() > bar->minimum()
        ? static_cast<double>(bar->value() - bar->minimum()) /
            static_cast<double>(bar->maximum() - bar->minimum()) : 0.0;
}

void setBarRatio(QScrollBar *bar, double ratio)
{
    if (!bar || bar->maximum() <= bar->minimum()) {
        return;
    }
    bar->setValue(bar->minimum() + qRound(
        qBound(0.0, ratio, 1.0) *
        static_cast<double>(bar->maximum() - bar->minimum())));
}

void applyFrameStyle(QTextFrame *frame, const QPalette &palette)
{
    if (!frame) {
        return;
    }

    if (QTextTable *table = dynamic_cast<QTextTable *>(frame)) {
        QTextTableFormat format = table->format();
        format.setBorder(1.0);
        format.setBorderBrush(palette.brush(QPalette::Midlight));
        format.setCellPadding(6.0);
        format.setCellSpacing(0.0);
        table->setFormat(format);

        for (int row = 0; row < table->rows(); ++row) {
            for (int column = 0; column < table->columns(); ++column) {
                QTextTableCell cell = table->cellAt(row, column);
                QTextTableCellFormat cellFormat = cell.format().toTableCellFormat();
                cellFormat.setBackground(row == 0
                    ? palette.brush(QPalette::AlternateBase)
                    : palette.brush(QPalette::Base));
                cell.setFormat(cellFormat);
            }
        }
    }

    for (QTextFrame::iterator it = frame->begin(); !it.atEnd(); ++it) {
        if (QTextFrame *child = it.currentFrame()) {
            applyFrameStyle(child, palette);
        }
    }
}

QString decodeQtHtmlAttribute(QString value)
{
    // QTextDocument::toHtml() escapes these four characters in attributes.
    // Decode only that serialization, without HTML text whitespace folding;
    // ampersands must be last so a literal entity in a filename stays literal.
    return value.replace(QStringLiteral("&quot;"), QStringLiteral("\""))
        .replace(QStringLiteral("&gt;"), QStringLiteral(">"))
        .replace(QStringLiteral("&lt;"), QStringLiteral("<"))
        .replace(QStringLiteral("&amp;"), QStringLiteral("&"));
}

QByteArray portableHtmlSnapshot(const QTextDocument *document, const QObject *context)
{
    if (!document) {
        return QByteArray();
    }

    QString html = CodeBlockTools::htmlForExport(document);
    // Qt writes src first. Do not scan later attributes: alt/title text may
    // itself contain something resembling a src attribute.
    const QRegularExpression imageSourcePattern(
        QStringLiteral("(<img\\s+src\\s*=\\s*)(?:\"([^\"]*)\"|'([^']*)')"),
        QRegularExpression::CaseInsensitiveOption);
    QList<QPair<int, QPair<int, QString>>> replacements;
    QStringList missingResources;
    qint64 embeddedBytes = 0;

    QRegularExpressionMatchIterator matches = imageSourcePattern.globalMatch(html);
    while (matches.hasNext()) {
        const QRegularExpressionMatch match = matches.next();
        const int sourceCapture = match.capturedStart(2) >= 0 ? 2 : 3;
        const QString source = decodeQtHtmlAttribute(match.captured(sourceCapture));
        const QUrl sourceUrl(source);
        if (!sourceUrl.scheme().isEmpty() &&
            sourceUrl.scheme().compare(QStringLiteral("file"), Qt::CaseInsensitive) != 0) {
            continue;
        }

        QUrl resolvedUrl = sourceUrl.isRelative()
            ? document->baseUrl().resolved(sourceUrl)
            : sourceUrl;
        resolvedUrl.setFragment(QString());
        resolvedUrl.setQuery(QString());
        const QString localPath = resolvedUrl.toLocalFile();
        QFile imageFile(localPath);
        if (localPath.isEmpty() || !imageFile.open(QIODevice::ReadOnly)) {
            missingResources.append(source);
            continue;
        }

        const QByteArray imageBytes = imageFile.readAll();
        const QString mimeType = QMimeDatabase().mimeTypeForFile(
            localPath, QMimeDatabase::MatchContent).name();
        if (imageBytes.isEmpty() || !mimeType.startsWith(QStringLiteral("image/"))) {
            missingResources.append(source);
            continue;
        }

        const QString dataUrl = QStringLiteral("data:%1;base64,%2")
            .arg(mimeType, QString::fromLatin1(imageBytes.toBase64()));
        replacements.append(qMakePair(
            match.capturedStart(sourceCapture),
            qMakePair(match.capturedLength(sourceCapture), dataUrl)));
        embeddedBytes += imageBytes.size();
    }

    for (auto it = replacements.crbegin(); it != replacements.crend(); ++it) {
        html.replace(it->first, it->second.first, it->second.second);
    }

    if (!missingResources.isEmpty()) {
        missingResources.removeDuplicates();
        const QString comment = QStringLiteral(
            "\n<!-- markdownview-export: local images not embedded: %1 -->\n")
            .arg(missingResources.join(QStringLiteral(", "))
                .toHtmlEscaped()
                .replace(QStringLiteral("--"), QStringLiteral("&#45;&#45;")));
        const int bodyEnd = html.lastIndexOf(QStringLiteral("</body>"), -1,
                                             Qt::CaseInsensitive);
        html.insert(bodyEnd >= 0 ? bodyEnd : html.size(), comment);
        Diagnostics::write(context,
            QStringLiteral("HTML export kept %1 unavailable local image reference(s): %2")
                .arg(missingResources.size())
                .arg(missingResources.join(QStringLiteral(", "))));
    }
    Diagnostics::write(context,
        QStringLiteral("HTML export embedded %1 local image(s), source bytes=%2")
            .arg(replacements.size())
            .arg(embeddedBytes));
    return html.toUtf8();
}
}

MarkdownPreviewDock::MarkdownPreviewDock(QWidget *parent)
    : QDockWidget(tr("预览"), parent),
      m_urlOpener([](const QUrl &url) {
          return QDesktopServices::openUrl(url);
      })
{
    const SavedMarkdownFont font = defaultMarkdownFont();
    m_bodyFont = QFont(font.family);
    m_bodyFont.setPointSizeF(font.pointSize);
    m_codeFontFamily = markdownCodeFontFamily(font.family);
    setObjectName(QStringLiteral("NddMarkdownPreviewDock"));
    setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
    setFeatures(QDockWidget::DockWidgetClosable |
                QDockWidget::DockWidgetMovable |
                QDockWidget::DockWidgetFloatable);

    auto *container = new QWidget(this);
    auto *layout = new QVBoxLayout(container);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto *toolbar = new QWidget(container);
    auto *toolbarLayout = new QHBoxLayout(toolbar);
    toolbarLayout->setContentsMargins(10, 4, 10, 4);

    m_wrapCode = ReadingSettings::codeVisualWrap();
    m_useSansFont = ReadingSettings::useSansFont();
    m_headingIndent = ReadingSettings::headingIndent();
    m_relaxedLineHeight = ReadingSettings::relaxedLineHeight();
    m_limitReadingWidth = ReadingSettings::limitReadingWidth();
    m_outlineWanted = ReadingSettings::outlineVisible();
    m_outlineOnRight = ReadingSettings::outlineOnRight();
    m_outlineWidth = ReadingSettings::outlineWidth();

    m_dockOwner = qobject_cast<QMainWindow *>(parent);
    auto *title = new QWidget(this);
    title->setObjectName(QStringLiteral("NddMarkdownTitleBar"));
    auto *titleLayout = new QHBoxLayout(title);
    titleLayout->setContentsMargins(10, 2, 4, 2);
    titleLayout->setSpacing(4);
    auto *caption = new QLabel(tr("预览"), title);
    QFont captionFont = caption->font();
    captionFont.setBold(true);
    caption->setFont(captionFont);
    caption->setAttribute(Qt::WA_TransparentForMouseEvents);
    titleLayout->addWidget(caption);
    m_documentLabel = new QLabel(title);
    m_documentLabel->setTextFormat(Qt::PlainText);
    m_documentLabel->setObjectName(QStringLiteral("NddMarkdownPreviewDocumentLabel"));
    m_documentLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    titleLayout->addWidget(m_documentLabel, 1);
    m_floatButton = new QToolButton(title);
    m_floatButton->setObjectName(QStringLiteral("NddMarkdownFloatButton"));
    titleLayout->addWidget(m_floatButton);
    auto *closeButton = new QToolButton(title);
    closeButton->setObjectName(QStringLiteral("NddMarkdownCloseButton"));
    PreviewUi::setup(closeButton, PreviewUi::Symbol::Close, tr("关闭预览"));
    titleLayout->addWidget(closeButton);
    setTitleBarWidget(title);
    connect(closeButton, &QToolButton::clicked, this, &QWidget::close);
    connect(m_floatButton, &QToolButton::clicked, this, [this]() {
        if (!m_dockOwner) return;
        preserveLayoutTarget();
        if (isFloating()) {
            m_dockOwner->addDockWidget(m_lastDockArea, this);
            setFloating(false);
        } else {
            setFloating(true);
        }
    });
    connect(this, &QDockWidget::dockLocationChanged, this, [this](Qt::DockWidgetArea area) {
        if (area == Qt::LeftDockWidgetArea || area == Qt::RightDockWidgetArea)
            m_lastDockArea = area;
    });
    connect(this, &QDockWidget::topLevelChanged, this, [this]() { updateChrome(); });

    auto *refreshGroup = new QWidget(toolbar);
    refreshGroup->setObjectName(QStringLiteral("NddMarkdownRefreshGroup"));
    auto *refreshLayout = new QHBoxLayout(refreshGroup);
    refreshLayout->setContentsMargins(1, 1, 1, 1);
    refreshLayout->setSpacing(0);
    m_refreshButton = new QToolButton(refreshGroup);
    m_refreshButton->setObjectName(QStringLiteral("NddMarkdownRefreshButton"));
    PreviewUi::setup(m_refreshButton, PreviewUi::Symbol::Refresh, tr("立即刷新当前文档"));
    refreshLayout->addWidget(m_refreshButton);
    m_modeButton = new QToolButton(refreshGroup);
    m_modeButton->setObjectName(QStringLiteral("NddMarkdownRefreshMode"));
    m_modeButton->setAccessibleName(tr("刷新模式"));
    m_modeButton->setToolTip(tr("选择当前窗口的刷新模式"));
    m_modeButton->setFocusPolicy(Qt::StrongFocus);
    m_modeButton->setMinimumSize(28, 28);
    m_modeButton->setPopupMode(QToolButton::InstantPopup);
    auto *modeMenu = new QMenu(m_modeButton);
    auto *modeGroup = new QActionGroup(modeMenu);
    m_autoMode = modeMenu->addAction(tr("自动刷新"));
    m_manualMode = modeMenu->addAction(tr("手动刷新"));
    m_autoMode->setObjectName(QStringLiteral("NddMarkdownAutomaticMode"));
    m_manualMode->setObjectName(QStringLiteral("NddMarkdownManualMode"));
    for (auto *action : {m_autoMode, m_manualMode}) {
        action->setCheckable(true);
        modeGroup->addAction(action);
    }
    connect(m_autoMode, &QAction::triggered, this, [this]() { emit refreshModeChanged(RefreshMode::Automatic); });
    connect(m_manualMode, &QAction::triggered, this, [this]() { emit refreshModeChanged(RefreshMode::Manual); });
    m_modeButton->setMenu(modeMenu);
    setRefreshMode(RefreshMode::Automatic);
    refreshLayout->addWidget(m_modeButton);
    toolbarLayout->addWidget(refreshGroup);
    toolbarLayout->setSpacing(4);
    toolbarLayout->addSpacing(8);

    m_syncButton = new QToolButton(toolbar);
    m_syncButton->setText(tr("同步滚动"));
    m_syncButton->setObjectName(QStringLiteral("NddMarkdownSyncButton"));
    PreviewUi::setup(m_syncButton, PreviewUi::Symbol::Sync, tr("同步滚动"));
    m_syncButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_syncButton->setCheckable(true);
    m_syncButton->setChecked(true);
    toolbarLayout->addWidget(m_syncButton);
    toolbarLayout->addStretch();

    m_layoutSyncTimer = new QTimer(this);
    m_layoutSyncTimer->setSingleShot(true);
    m_layoutSyncTimer->setInterval(kLayoutSyncDelayMs);

    m_themeStyleTimer = new QTimer(this);
    m_themeStyleTimer->setSingleShot(true);
    m_themeStyleTimer->setInterval(0);

    m_resizeStyleTimer = new QTimer(this);
    m_resizeStyleTimer->setSingleShot(true);
    m_resizeStyleTimer->setInterval(0);

    m_feedbackTimer = new QTimer(this);
    m_feedbackTimer->setSingleShot(true);
    m_feedbackTimer->setInterval(kFeedbackAutoHideMs);
    connect(m_feedbackTimer, &QTimer::timeout, this, [this]() {
        if (m_feedbackLabel) {
            m_feedbackLabel->hide();
        }
    });

    m_outlineSaveTimer = new QTimer(this);
    m_outlineSaveTimer->setSingleShot(true);
    m_outlineSaveTimer->setInterval(kOutlineSaveDelayMs);
    connect(m_outlineSaveTimer, &QTimer::timeout, this, [this]() {
        ReadingSettings::setOutlineWidth(m_outlineWidth);
    });

    m_browser = new QTextBrowser(container);
    m_browser->setObjectName(QStringLiteral("NddMarkdownPreviewBrowser"));
    m_browser->setOpenLinks(false);
    m_browser->setOpenExternalLinks(false);
    m_browser->setFrameShape(QFrame::NoFrame);
    m_browser->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    layout->addWidget(toolbar);
    m_search = new PreviewSearch(container);
    layout->addWidget(m_search);
    m_codeTools = new CodeBlockTools(container);
    m_outlineButton = new QToolButton(toolbar);
    PreviewUi::setup(m_outlineButton, PreviewUi::Symbol::Outline, tr("显示／隐藏标题大纲"));
    m_outlineButton->setObjectName(QStringLiteral("NddMarkdownOutlineButton"));
    m_outlineButton->setCheckable(true);
    m_outlineButton->setChecked(m_outlineWanted);
    toolbarLayout->addWidget(m_outlineButton);
    auto *searchButton = new QToolButton(toolbar);
    PreviewUi::setup(searchButton, PreviewUi::Symbol::Search, tr("在预览中查找（Ctrl+F）"));
    searchButton->setObjectName(QStringLiteral("NddMarkdownSearchOpen"));
    toolbarLayout->addWidget(searchButton);
    connect(searchButton, &QToolButton::clicked, m_search, &PreviewSearch::openSearch);
    connect(m_search, &PreviewSearch::navigateRequested,
            this, &MarkdownPreviewDock::navigatePreviewPosition);
    connect(m_search, &PreviewSearch::closed, this, [this]() {
        activeScrollArea()->setFocus(Qt::ShortcutFocusReason);
    });
    m_browser->installEventFilter(this);
    m_browser->viewport()->installEventFilter(this);
    auto *statusRow = new QWidget(container);
    auto *statusLayout = new QHBoxLayout(statusRow);
    statusRow->setFixedHeight(30);
    statusLayout->setContentsMargins(8, 4, 8, 4);
    m_statusLabel = new QLabel(tr("没有活动文档"), statusRow);
    m_savedStatusText = m_statusLabel->text();
    m_statusLabel->setObjectName(QStringLiteral("NddMarkdownPreviewStatusLabel"));
    m_statusLabel->setTextFormat(Qt::PlainText);
    m_statusLabel->setWordWrap(false);
    m_statusLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_statusLabel->setTextInteractionFlags(Qt::TextSelectableByMouse |
                                         Qt::TextSelectableByKeyboard);
    statusLayout->addWidget(m_statusLabel, 1);
    m_errorRow = new QWidget(container);
    m_errorRow->setObjectName(QStringLiteral("NddMarkdownErrorRow"));
    auto *errorLayout = new QHBoxLayout(m_errorRow);
    errorLayout->setContentsMargins(10, 2, 10, 2);
    m_errorLabel = new QLabel(m_errorRow);
    m_errorLabel->setWordWrap(true);
    m_errorLabel->setTextFormat(Qt::PlainText);
    errorLayout->addWidget(m_errorLabel, 1);
    auto *retryButton = new QToolButton(m_errorRow);
    retryButton->setObjectName(QStringLiteral("NddMarkdownRetryButton"));
    retryButton->setText(tr("重试"));
    retryButton->setFocusPolicy(Qt::StrongFocus);
    errorLayout->addWidget(retryButton);
    auto *detailsButton = new QToolButton(m_errorRow);
    detailsButton->setText(tr("详情"));
    detailsButton->setFocusPolicy(Qt::StrongFocus);
    detailsButton->setObjectName(QStringLiteral("NddMarkdownStatusDetails"));
    errorLayout->addWidget(detailsButton);
    m_errorRow->hide();
    layout->addWidget(m_errorRow);
    m_feedbackLabel = new QLabel(container);
    m_feedbackLabel->setObjectName(QStringLiteral("NddMarkdownLinkFeedback"));
    m_feedbackLabel->setTextFormat(Qt::PlainText);
    m_feedbackLabel->setWordWrap(false);
    m_feedbackLabel->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
    m_feedbackLabel->setMaximumWidth(260);
    m_feedbackLabel->setMargin(0);
    m_feedbackLabel->hide();

    m_splitter = new QSplitter(Qt::Horizontal, container);
    m_splitter->setObjectName(QStringLiteral("NddMarkdownOutlineSplitter"));
    m_splitter->setChildrenCollapsible(false);
    m_outline = new HeadingOutline(m_splitter);
    m_previewContainer = new QWidget(m_splitter);
    auto *previewLayout = new QVBoxLayout(m_previewContainer);
    previewLayout->setContentsMargins(0, 0, 0, 0);
    previewLayout->addWidget(m_browser);
    m_contentLayout = previewLayout;
    if (m_outlineOnRight) {
        m_splitter->addWidget(m_previewContainer);
        m_splitter->addWidget(m_outline);
        m_splitter->setStretchFactor(0, 1);
        m_splitter->setStretchFactor(1, 0);
        m_splitter->setSizes({400, m_outlineWidth});
    } else {
        m_splitter->addWidget(m_outline);
        m_splitter->addWidget(m_previewContainer);
        m_splitter->setStretchFactor(0, 0);
        m_splitter->setStretchFactor(1, 1);
        m_splitter->setSizes({m_outlineWidth, 400});
    }
    m_splitter->handle(1)->installEventFilter(this);
    layout->addWidget(m_splitter, 1);
    layout->addWidget(statusRow);
    statusLayout->addWidget(m_feedbackLabel);
    m_zoomButton = new QToolButton(statusRow);
    m_zoomButton->setObjectName(QStringLiteral("NddMarkdownZoomButton"));
    m_zoomButton->setMinimumSize(42, 22);
    m_zoomButton->setAutoRaise(true);
    m_zoomButton->setFocusPolicy(Qt::StrongFocus);
    m_zoomButton->setCursor(Qt::PointingHandCursor);
    statusLayout->addWidget(m_zoomButton);
    updateZoomIndicator();
    connect(m_zoomButton, &QToolButton::clicked, this, &MarkdownPreviewDock::resetNativeZoom);
    m_headingTimer = new QTimer(this);
    m_headingTimer->setSingleShot(true);
    m_headingTimer->setInterval(kLayoutSyncDelayMs);
    connect(m_headingTimer, &QTimer::timeout, this, &MarkdownPreviewDock::updateCurrentHeading);
    connect(m_outline, &HeadingOutline::headingActivated, this,
            &MarkdownPreviewDock::headingActivated);
    connect(m_splitter, &QSplitter::splitterMoved, this, [this]() {
        m_outlineWidth = m_outline->width();
        m_outlineSaveTimer->start();
        m_layoutSyncTimer->start();
        m_headingTimer->start();
    });
    auto *settings = new QToolButton(toolbar);
    PreviewUi::setup(settings, PreviewUi::Symbol::Settings, tr("预览设置"));
    settings->setObjectName(QStringLiteral("NddMarkdownOutlineSettings"));
    settings->setPopupMode(QToolButton::InstantPopup);
    auto *settingsMenu = new QMenu(settings);
    settingsMenu->addSection(tr("大纲"));
    auto *visible = settingsMenu->addAction(tr("显示大纲(&O)"));
    m_outlineVisibleAction = visible;
    visible->setObjectName(QStringLiteral("NddMarkdownOutlineVisible"));
    visible->setCheckable(true);
    visible->setChecked(m_outlineWanted);
    connect(m_outlineButton, &QToolButton::clicked, visible, &QAction::trigger);
    connect(visible, &QAction::toggled, this, [this](bool show) {
        preserveLayoutTarget();
        m_outlineWanted = show;
        {
            const QSignalBlocker blocker(m_outlineButton);
            m_outlineButton->setChecked(show);
        }
        if (!ReadingSettings::setOutlineVisible(show)) {
            setNavigationFeedback(tr("大纲显隐已应用，但无法保存偏好。"));
        }
        updateResponsiveLayout();
        if (show) explainCompactOutline();
        m_layoutSyncTimer->start();
    });
    auto *positionMenu = settingsMenu->addMenu(
        m_outlineOnRight ? tr("大纲位置：右侧(&P)") : tr("大纲位置：左侧(&P)"));
    m_outlinePositionMenu = positionMenu;
    positionMenu->setObjectName(QStringLiteral("NddMarkdownOutlinePosition"));
    auto *sideGroup = new QActionGroup(positionMenu);
    for (bool right : {false, true}) {
        auto *side = positionMenu->addAction(right ? tr("右侧(&R)") : tr("左侧(&L)"));
        side->setObjectName(right ? QStringLiteral("NddMarkdownOutlineRight") : QStringLiteral("NddMarkdownOutlineLeft"));
        side->setCheckable(true);
        side->setChecked(right == m_outlineOnRight);
        sideGroup->addAction(side);
        connect(side, &QAction::triggered, this, [this, right]() { setOutlineOnRight(right); });
    }
    settingsMenu->addSeparator();
    settingsMenu->addSection(tr("阅读"));

    auto addReadingOption = [this, settingsMenu](const QString &text, const QString &objectName,
                                                 const QString &tooltip, bool &target,
                                                 bool (*saver)(bool)) {
        auto *action = settingsMenu->addAction(text);
        action->setObjectName(objectName);
        action->setCheckable(true);
        action->setChecked(target);
        if (!tooltip.isEmpty()) {
            action->setToolTip(tooltip);
        }
        connect(action, &QAction::toggled, this, [this, &target, saver](bool enabled) {
            preserveLayoutTarget();
            target = enabled;
            const bool savedOk = saver(enabled);
            ++m_styleRevision;
            refreshDocumentStyle(m_previewEditor, m_previewContentVersion);
            m_layoutSyncTimer->start();
            if (!savedOk) {
                setNavigationFeedback(tr("阅读设置已应用，但无法保存偏好；重开后可能恢复默认。"));
            }
        });
        return action;
    };

    addReadingOption(tr("代码块自动换行"), QStringLiteral("NddMarkdownCodeWrap"),
                     tr("关闭后保持长行，按需使用预览水平滚动条"),
                     m_wrapCode, &ReadingSettings::setCodeVisualWrap);
    addReadingOption(tr("使用无衬线阅读字体"), QStringLiteral("NddMarkdownSansReadingFont"),
                     tr("使用更适合正文阅读的无衬线字体，代码仍保持等宽"),
                     m_useSansFont, &ReadingSettings::setUseSansFont);
    addReadingOption(tr("标题层级缩进"), QStringLiteral("NddMarkdownHeadingIndent"),
                     tr("按 H1～H6 层级递进缩进标题，关闭时与正文左对齐"),
                     m_headingIndent, &ReadingSettings::setHeadingIndent);
    addReadingOption(tr("舒适行距"), QStringLiteral("NddMarkdownRelaxedLineHeight"),
                     tr("适当拉开普通段落与引用行距以提升可读性"),
                     m_relaxedLineHeight, &ReadingSettings::setRelaxedLineHeight);
    addReadingOption(tr("限制阅读宽度"), QStringLiteral("NddMarkdownLimitReadingWidth"),
                     tr("在宽窗口中限制正文最大宽度并居中排版"),
                     m_limitReadingWidth, &ReadingSettings::setLimitReadingWidth);

    settingsMenu->addSeparator();
    m_exportAction = settingsMenu->addAction(tr("导出 HTML(&E)…"));
    m_exportAction->setObjectName(QStringLiteral("NddMarkdownDockExportHtml"));
    m_exportAction->setEnabled(false);
    connect(m_exportAction, &QAction::triggered, this, &MarkdownPreviewDock::exportRequested);

    auto *documentDetails = settingsMenu->addAction(tr("文档与状态详情"));
    connect(documentDetails, &QAction::triggered, detailsButton, &QToolButton::click);
    settings->setMenu(settingsMenu);
    toolbarLayout->addWidget(settings);
    setWidget(container);
    m_chromeWidgets = {title, toolbar, m_search, m_errorRow, statusRow};
    updateChrome();
    updateResponsiveLayout();

    connect(retryButton, &QToolButton::clicked,
            this, &MarkdownPreviewDock::refreshRequested);
    connect(detailsButton, &QToolButton::clicked, this, [this]() {
        const QString details = m_documentDetails + QStringLiteral("\n") + m_statusDetails;
        auto *dialog = new QDialog(this);
        dialog->setObjectName(QStringLiteral("NddMarkdownDetailsDialog"));
        dialog->setWindowTitle(tr("预览详情"));
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        auto *detailsLayout = new QVBoxLayout(dialog);
        auto *text = new QPlainTextEdit(dialog);
        text->setReadOnly(true);
        text->setPlainText(details);
        text->setAccessibleName(tr("文档与状态详情"));
        detailsLayout->addWidget(text);
        auto *actions = new QHBoxLayout;
        auto *copy = new QToolButton(dialog);
        copy->setObjectName(QStringLiteral("NddMarkdownCopyDetails"));
        copy->setText(tr("复制详情"));
        PreviewUi::setup(copy, PreviewUi::Symbol::Copy, tr("复制详情"));
        copy->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        actions->addWidget(copy);
        actions->addStretch();
        auto *close = new QToolButton(dialog);
        close->setText(tr("关闭"));
        PreviewUi::setup(close, PreviewUi::Symbol::Close, tr("关闭详情"));
        actions->addWidget(close);
        detailsLayout->addLayout(actions);
        dialog->resize(460, 260);
        connect(close, &QToolButton::clicked, dialog, &QDialog::accept);
        connect(copy, &QToolButton::clicked, dialog, [details, copy]() {
            QApplication::clipboard()->setText(details);
            copy->setToolTip(tr("已复制详情"));
            copy->setIcon(PreviewUi::icon(PreviewUi::Symbol::Success, copy));
        });
        dialog->open();
    });
    connect(m_refreshButton, &QToolButton::clicked,
            this, &MarkdownPreviewDock::refreshRequested);
    connect(m_syncButton, &QToolButton::toggled,
            this, &MarkdownPreviewDock::syncScrollingChanged);
    connect(m_browser, &QTextBrowser::anchorClicked,
            this, &MarkdownPreviewDock::openLink);
    connect(m_layoutSyncTimer, &QTimer::timeout, this, [this]() {
        if (!isVisible() || !m_syncButton) {
            return;
        }
        if (m_nativeTextEdit && m_nativeTextEdit->document() &&
            (m_nativeTextEdit->document()->property(kHasImagesProperty).toBool() ||
             m_limitReadingWidth)) {
            refreshDocumentStyle(m_previewEditor.data(), m_previewContentVersion);
        }
        m_search->updateHighlights();
        if (m_hasNavigationTarget) {
            restoreNavigationTarget();
            return;
        }
        if (m_hasPreservedScrollRatio) {
            restorePreservedScrollRatio();
            return;
        }
        if (!m_syncButton->isChecked()) {
            return;
        }
        if (m_nativeTextEdit && m_nativePreview && m_nativePreview->isVisible()) {
            m_nativeTextEdit->viewport()->update();
        }
        emit previewScrollRangeChanged();
    });
    connect(m_themeStyleTimer, &QTimer::timeout, this, [this]() {
        updateChrome();
        ++m_styleRevision;
        if (m_nativeTextEdit && m_previewEditor && m_previewContentVersion != 0) {
            refreshDocumentStyle(m_previewEditor.data(), m_previewContentVersion);
        }
        if (m_browser) {
            applyDocumentStyle(m_browser);
        }
        m_search->updateHighlights();
    });
    connect(m_resizeStyleTimer, &QTimer::timeout, this, [this]() {
        if (m_nativeTextEdit && m_previewEditor && m_previewContentVersion != 0) {
            refreshDocumentStyle(m_previewEditor.data(), m_previewContentVersion);
        }
        m_search->updateHighlights();
    });
    connect(this, &QDockWidget::visibilityChanged, this, [this](bool visible) {
        m_search->setActive(visible);
        if (!visible) {
            m_layoutSyncTimer->stop();
        }
    });
    QScrollBar *browserScrollBar = m_browser->verticalScrollBar();
    connect(browserScrollBar, &QAbstractSlider::actionTriggered, this,
            [this, browserScrollBar](int) {
        QTimer::singleShot(0, this, [this, browserScrollBar]() {
            emitPreviewScrollRatio(browserScrollBar);
        });
    });
}

MarkdownPreviewDock::~MarkdownPreviewDock()
{
    disconnect(m_nativePreviewDestroyConnection);
    delete m_codeTools;
    m_codeTools = nullptr;
    delete m_search;
    m_search = nullptr;
    m_headingTimer->stop();
    if (m_feedbackTimer) {
        m_feedbackTimer->stop();
    }
    if (m_outlineSaveTimer) {
        m_outlineSaveTimer->stop();
    }
    disconnect(m_headingScrollConnection);
    m_layoutSyncTimer->stop();
    m_themeStyleTimer->stop();
    m_resizeStyleTimer->stop();
    disconnect(m_nativeScrollConnection);
    disconnect(m_nativeScrollRangeConnection);
    disconnect(m_nativeHorizontalActionConnection);
}

void MarkdownPreviewDock::setUrlOpener(UrlOpener opener)
{
    m_urlOpener = std::move(opener);
}

bool MarkdownPreviewDock::adoptNativePreview(QWidget *previewWindow,
                                             QTextEdit *textEdit,
                                             const QString &filePath,
                                             QWidget *editor,
                                             quint64 contentVersion,
                                             bool current)
{
    if (!previewWindow || !textEdit || !editor || !m_contentLayout || !widget()) {
        return false;
    }

    const double previousRatio = barRatio(textEdit->verticalScrollBar());
    textEdit->document()->setBaseUrl(baseUrlForFile(filePath));

    if (m_nativePreview && m_nativePreview != previewWindow) {
        m_contentLayout->removeWidget(m_nativePreview);
        m_nativePreview->hide();
    }

    if (m_nativePreview != previewWindow) {
        if (m_nativeTextEdit) {
            m_nativeTextEdit->viewport()->removeEventFilter(this);
            m_nativeTextEdit->verticalScrollBar()->removeEventFilter(this);
            m_nativeTextEdit->horizontalScrollBar()->removeEventFilter(this);
            m_nativeTextEdit->removeEventFilter(this);
        }
        previewWindow->hide();
        previewWindow->setParent(m_previewContainer, Qt::Widget);
        textEdit->setFrameShape(QFrame::NoFrame);
        textEdit->viewport()->setMouseTracking(true);
        if (auto *mainWindow = qobject_cast<QMainWindow *>(previewWindow)) {
            if (QWidget *central = mainWindow->centralWidget()) {
                if (QLayout *centralLayout = central->layout()) {
                    centralLayout->setContentsMargins(0, 0, 0, 0);
                    centralLayout->setSpacing(0);
                }
            }
        } else if (QLayout *previewLayout = previewWindow->layout()) {
            previewLayout->setContentsMargins(0, 0, 0, 0);
            previewLayout->setSpacing(0);
        }

        m_contentLayout->addWidget(previewWindow);
        m_nativePreview = previewWindow;
        m_nativeTextEdit = textEdit;
        m_nativeTextEdit->viewport()->installEventFilter(this);
        m_nativeTextEdit->verticalScrollBar()->installEventFilter(this);
        m_nativeTextEdit->horizontalScrollBar()->installEventFilter(this);
        m_nativeTextEdit->installEventFilter(this);
        connectNativeScrollBar(textEdit->verticalScrollBar());
        disconnect(m_nativePreviewDestroyConnection);
        m_nativePreviewDestroyConnection = connect(
            previewWindow, &QObject::destroyed,
            this, &MarkdownPreviewDock::handleNativePreviewDestroyed);
    }

    if (m_hasPreservedScrollRatio && m_preservedScrollEditor != editor) {
        m_preservedScrollEditor = nullptr;
        m_preservedScrollVersion = 0;
        m_hasPreservedScrollRatio = false;
    }
    if (m_previewEditor != editor || m_previewContentVersion != contentVersion) {
        releaseNavigationTarget();
        m_outline->clearSnapshot();
    }
    m_nativePreviewEditor = editor;
    m_currentFilePath = filePath;
    m_previewEditor = editor;
    m_previewContentVersion = contentVersion;
    m_previewIsCurrent = current;
    if (current && m_syncButton->isChecked()) {
        m_hasPreservedScrollRatio = false;
        m_preservedScrollEditor = nullptr;
        m_preservedScrollVersion = 0;
    }
    restyleNativePreview(previousRatio);
    m_browser->hide();
    previewWindow->show();
    Diagnostics::write(this, QStringLiteral("native MarkdownView embedded in dock"));
    return true;
}

void MarkdownPreviewDock::invalidatePreview()
{
    m_codeTools->clearSnapshot();
    m_search->setSnapshot(nullptr, nullptr, 0);
    markPreviewStale();
    m_pressedLink = QUrl();
    m_previewEditor = nullptr;
    m_previewContentVersion = 0;
    releaseNavigationTarget();
    m_outline->clearSnapshot();
}

void MarkdownPreviewDock::markPreviewStale()
{
    cancelPreservedScroll();
    m_previewIsCurrent = false;
}

bool MarkdownPreviewDock::hasPreviewFor(QWidget *editor,
                                       quint64 contentVersion) const
{
    return m_previewIsCurrent && hasDisplayedPreviewFor(editor, contentVersion);
}

bool MarkdownPreviewDock::hasDisplayedPreviewFor(QWidget *editor,
                                                quint64 contentVersion) const
{
    return editor && m_previewEditor == editor &&
        m_previewContentVersion == contentVersion &&
        m_nativePreview && m_nativeTextEdit && !m_nativePreview->isHidden();
}

QByteArray MarkdownPreviewDock::htmlSnapshotFor(
    QWidget *editor, quint64 contentVersion) const
{
    if (!hasPreviewFor(editor, contentVersion)) {
        return QByteArray();
    }

    return portableHtmlSnapshot(m_nativeTextEdit->document(), this);
}

void MarkdownPreviewDock::handleNativePreviewDestroyed()
{
    disconnect(m_nativeScrollConnection);
    disconnect(m_nativeScrollRangeConnection);
    disconnect(m_nativeHorizontalActionConnection);
    m_nativePreview = nullptr;
    m_nativeTextEdit = nullptr;
    m_nativePreviewEditor = nullptr;
    updateHoverFeedback(QString());
    invalidatePreview();
    m_layoutSyncTimer->stop();
    m_browser->show();
    emit displayedPreviewDestroyed();
}

void MarkdownPreviewDock::showMessage(const QString &title,
                                      const QString &message)
{
    updateHoverFeedback(QString());
    invalidatePreview();
    if (m_nativePreview) {
        m_nativePreview->hide();
    }
    m_browser->show();
    m_currentFilePath.clear();
    m_browser->document()->setDefaultStyleSheet(loadStyleSheet());
    m_browser->setHtml(QStringLiteral("<h3>%1</h3><p>%2</p>")
                           .arg(title.toHtmlEscaped(), message.toHtmlEscaped()));
}

void MarkdownPreviewDock::setDocumentInfo(const QString &filePath,
                                          bool hasDocument)
{
    m_documentName = !hasDocument ? QString()
        : filePath.isEmpty() ? tr("未命名文档") : QFileInfo(filePath).fileName();
    m_documentDetails = filePath.isEmpty() ? m_documentName : filePath;
    m_documentLabel->setToolTip(m_documentDetails);
    setWindowTitle(m_documentName.isEmpty() ? tr("预览") : tr("预览 · %1").arg(m_documentName));
    updateResponsiveLayout();
    if (m_feedbackTimer) {
        m_feedbackTimer->stop();
    }
    m_feedbackLabel->hide();
}

void MarkdownPreviewDock::setRefreshStatus(const QString &status,
                                           const QString &details,
                                           bool failed,
                                           bool needsRefresh)
{
    m_refreshFailed = failed;
    m_refreshPending = needsRefresh;
    m_savedStatusText = failed ? tr("待刷新 · 请处理上方错误") : status;
    m_statusDetails = details;
    if (m_hoveredAnchor.isEmpty()) {
        m_statusLabel->setText(m_savedStatusText);
        m_statusLabel->setToolTip(details);
    }
    m_errorLabel->setText(status.section(QChar(0xff1a), 0, 0));
    m_errorRow->setVisible(failed);
    updateRefreshIndicator();
}

void MarkdownPreviewDock::setExportEnabled(bool enabled)
{
    if (m_exportAction) {
        m_exportAction->setEnabled(enabled);
    }
}

void MarkdownPreviewDock::setRefreshMode(RefreshMode mode)
{
    m_autoMode->setChecked(mode == RefreshMode::Automatic);
    m_manualMode->setChecked(mode == RefreshMode::Manual);
    m_modeButton->setText(mode == RefreshMode::Automatic ? tr("自动") : tr("手动"));
}

void MarkdownPreviewDock::updateRefreshIndicator()
{
    if (!m_refreshButton) {
        return;
    }
    const PreviewUi::BadgeState badge = m_refreshFailed
        ? PreviewUi::BadgeState::Error
        : (m_refreshPending ? PreviewUi::BadgeState::Pending : PreviewUi::BadgeState::None);
    const QString tip = m_refreshFailed
        ? tr("立即刷新当前文档（上次刷新失败）")
        : (m_refreshPending
            ? tr("立即刷新当前文档（当前内容待更新）")
            : tr("立即刷新当前文档"));
    m_refreshButton->setIcon(PreviewUi::icon(PreviewUi::Symbol::Refresh, m_refreshButton, badge));
    m_refreshButton->setToolTip(tip);
    m_refreshButton->setAccessibleName(tip);
}

void MarkdownPreviewDock::updateZoomIndicator()
{
    if (!m_zoomButton) {
        return;
    }
    const int percent = qMax(1, qRound(m_zoom * 100.0));
    m_zoomButton->setText(QStringLiteral("%1%").arg(percent));
    m_zoomButton->setToolTip(percent == 100
        ? tr("当前预览缩放 100%（使用 Ctrl+滚轮 或 Ctrl++/Ctrl+- 调整）")
        : tr("当前预览缩放 %1%（点击或按 Ctrl+0 恢复 100%）").arg(percent));
    m_zoomButton->setAccessibleName(tr("预览缩放 %1%").arg(percent));
    QPalette buttonPalette = palette();
    if (percent == 100) {
        QColor muted = buttonPalette.color(QPalette::WindowText);
        muted.setAlpha(160);
        buttonPalette.setColor(QPalette::ButtonText, muted);
        buttonPalette.setColor(QPalette::WindowText, muted);
    } else {
        const QColor accent = buttonPalette.color(QPalette::Highlight);
        buttonPalette.setColor(QPalette::ButtonText, accent);
        buttonPalette.setColor(QPalette::WindowText, accent);
    }
    m_zoomButton->setPalette(buttonPalette);
}

void MarkdownPreviewDock::updateHoverFeedback(const QString &anchor)
{
    if (m_hoveredAnchor == anchor) {
        return;
    }
    m_hoveredAnchor = anchor;
    if (!m_statusLabel) {
        return;
    }
    if (anchor.isEmpty()) {
        m_statusLabel->setText(m_savedStatusText);
        m_statusLabel->setToolTip(m_statusDetails);
        return;
    }
    const QUrl raw(anchor);
    QString display;
    if (raw.isRelative() && raw.authority().isEmpty() && raw.path().isEmpty() &&
        !raw.hasQuery() && !raw.fragment().isEmpty()) {
        display = tr("页内跳转：#%1").arg(raw.fragment());
    } else {
        const QUrl resolved = raw.isRelative()
            ? baseUrlForFile(m_currentFilePath).resolved(raw) : raw;
        display = resolved.toDisplayString();
    }
    m_statusLabel->setText(tr("链接：%1").arg(display));
    m_statusLabel->setToolTip(display);
}

void MarkdownPreviewDock::updateChrome()
{
    if (!m_floatButton || m_updatingChrome) return;
    const QScopedValueRollback<bool> updating(m_updatingChrome, true);
    PreviewUi::setup(m_floatButton, isFloating() ? PreviewUi::Symbol::Dock : PreviewUi::Symbol::Float,
        isFloating() ? tr("停靠回主窗口") : tr("浮动窗口"));
    m_floatButton->setEnabled(!m_dockOwner.isNull());
    if (!m_dockOwner) m_floatButton->setToolTip(tr("当前宿主没有可用的主窗口停靠区域"));
    const QString chromeStyle = QStringLiteral(
        "QToolButton { border: 1px solid transparent; border-radius: 4px; padding: 3px; }"
        "QToolButton:hover, QToolButton:pressed { background: palette(midlight); }"
        "QToolButton:checked { background: palette(alternate-base); border-color: palette(highlight); }"
        "QToolButton:focus { border-color: palette(highlight); }"
        "QToolButton#NddMarkdownOutlineSettings::menu-indicator { image: none; width: 0px; height: 0px; }"
        "QWidget#NddMarkdownRefreshGroup { border: 1px solid palette(mid); border-radius: 4px; }"
        "QWidget#NddMarkdownTitleBar { border-bottom: 1px solid palette(midlight); }");
    // Re-polish only chrome: touching the Dock stylesheet also re-polishes the
    // native QTextEdit and can reset its palette and reading position.
    for (auto *chrome : m_chromeWidgets) {
        chrome->setStyleSheet(QString());
        chrome->setPalette(palette());
        chrome->setStyleSheet(chromeStyle);
    }
    if (m_documentLabel) {
        QPalette docPalette = palette();
        QColor muted = docPalette.color(QPalette::WindowText);
        muted.setAlpha(175);
        docPalette.setColor(QPalette::WindowText, muted);
        m_documentLabel->setPalette(docPalette);
    }
    updateRefreshIndicator();
    updateZoomIndicator();
}

void MarkdownPreviewDock::resizeEvent(QResizeEvent *event)
{
    QDockWidget::resizeEvent(event);
    updateResponsiveLayout();
}

void MarkdownPreviewDock::updateResponsiveLayout()
{
    if (!m_outline) return;
    if (width() < 440) m_compactOutline = true;
    else if (width() >= 500) m_compactOutline = false;
    m_outline->setVisible(m_outlineWanted && !m_compactOutline);
    m_syncButton->setToolButtonStyle(width() < 380 ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon);
    m_documentLabel->setText(m_documentLabel->fontMetrics().elidedText(
        m_documentName, Qt::ElideRight, qMax(0, m_documentLabel->width())));
}

void MarkdownPreviewDock::setSyncScrolling(bool enabled)
{
    const QSignalBlocker blocker(m_syncButton);
    m_syncButton->setChecked(enabled);
    if (enabled) {
        m_preservedScrollEditor = nullptr;
        m_preservedScrollVersion = 0;
        m_hasPreservedScrollRatio = false;
    } else if (m_layoutSyncTimer) {
        m_layoutSyncTimer->stop();
    }
}

bool MarkdownPreviewDock::nativeScrollRatioFor(QWidget *editor,
                                               double *ratio) const
{
    if (!editor || !ratio || m_nativePreviewEditor != editor ||
        !m_nativePreview || !m_nativeTextEdit) {
        return false;
    }

    const QScrollBar *bar = m_nativeTextEdit->verticalScrollBar();
    if (!bar || bar->maximum() <= bar->minimum()) {
        return false;
    }

    *ratio = barRatio(bar);
    return true;
}

void MarkdownPreviewDock::preserveNativeScrollRatio(
    QWidget *editor, quint64 contentVersion, double ratio)
{
    if (m_hasNavigationTarget || !editor || m_nativePreviewEditor != editor || !m_nativeTextEdit ||
        !m_syncButton || (m_syncButton->isChecked() && m_previewIsCurrent) ||
        !qIsFinite(ratio)) {
        return;
    }

    m_preservedScrollEditor = editor;
    m_preservedScrollVersion = contentVersion;
    m_preservedScrollRatio = qBound(0.0, ratio, 1.0);
    m_preservedStyleGeneration = m_styleUpdateGeneration;
    m_preservedInteractionGeneration = m_scrollInteractionGeneration;
    m_hasPreservedScrollRatio = true;
    m_layoutSyncTimer->start();
}

void MarkdownPreviewDock::setReadingFont(const QFont &font, qreal zoom)
{
    const qreal points = font.pointSizeF() * zoom;
    if (font.family().isEmpty() || !qIsFinite(zoom) || zoom <= 0.0 ||
        !qIsFinite(points * 2.0) || points <= 0.0) {
        return;
    }
    if (m_bodyFont == font && m_zoom == zoom) {
        updateZoomIndicator();
        return;
    }
    m_bodyFont = font;
    m_codeFontFamily = markdownCodeFontFamily(font.family());
    m_zoom = zoom;
    updateZoomIndicator();
    ++m_styleRevision;
    refreshDocumentStyle(m_previewEditor.data(), m_previewContentVersion);
}

void MarkdownPreviewDock::refreshDocumentStyle(QWidget *editor,
                                               quint64 contentVersion)
{
    if (hasDisplayedPreviewFor(editor, contentVersion) && m_nativeTextEdit) {
        const bool keepPreserved = m_hasPreservedScrollRatio &&
            m_preservedScrollEditor == editor &&
            m_preservedScrollVersion == contentVersion &&
            m_preservedStyleGeneration == m_styleUpdateGeneration &&
            m_preservedInteractionGeneration == m_scrollInteractionGeneration;
        const double ratio = keepPreserved
            ? m_preservedScrollRatio
            : barRatio(m_nativeTextEdit->verticalScrollBar());
        restyleNativePreview(ratio);
    }
}

void MarkdownPreviewDock::restyleNativePreview(double ratio)
{
    if (!m_nativeTextEdit || !m_previewEditor || !m_previewContentVersion) {
        return;
    }
    m_codeTools->setFormatting(true);
    m_search->setFormatting(true);
    const bool changed = applyDocumentStyle(m_nativeTextEdit);
    m_search->setFormatting(false);
    m_codeTools->setFormatting(false);
    if (!changed) {
        return;
    }
    const quint64 styleGeneration = ++m_styleUpdateGeneration;
    m_hasPreservedScrollRatio = false;
    m_preservedScrollEditor = nullptr;
    m_preservedScrollVersion = 0;
    const quint64 interactionGeneration = m_scrollInteractionGeneration;
    const quint64 version = m_previewContentVersion;
    const QPointer<QWidget> editor = m_previewEditor;
    const QPointer<QTextEdit> textEdit = m_nativeTextEdit;
    // Old snapshots retain their own position even when the sync toggle is on.
    // A current synchronized snapshot remains driven by the editor's position.
    preserveNativeScrollRatio(editor.data(), version, ratio);
    QTimer::singleShot(0, this, [this, editor, textEdit, version,
                                 styleGeneration, interactionGeneration]() {
        if (textEdit != m_nativeTextEdit ||
            !hasDisplayedPreviewFor(editor.data(), version) ||
            styleGeneration != m_styleUpdateGeneration ||
            interactionGeneration != m_scrollInteractionGeneration) {
            return;
        }
        if (m_hasNavigationTarget) {
            restoreNavigationTarget();
        } else if (m_hasPreservedScrollRatio) {
            restorePreservedScrollRatio();
        } else if (m_previewIsCurrent && m_syncButton->isChecked()) {
            emit previewScrollRangeChanged();
        }
    });
}

bool MarkdownPreviewDock::applyDocumentStyle(QTextEdit *textEdit)
{
    if (!textEdit || !textEdit->document()) {
        return false;
    }
    QFont bodyFont = m_bodyFont;
    if (m_useSansFont) {
        bodyFont.setFamily(sansReadingFontFamily());
    }
    bodyFont.setPointSizeF(m_bodyFont.pointSizeF() * m_zoom);
    textEdit->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    const QPalette colors = palette();
    const QString nativeCodeFamily = QFontDatabase::systemFont(QFontDatabase::FixedFont).family();
    QTextDocument *document = textEdit->document();
    // QTextDocument::clear can retain the root frame's display-only margin.
    // Remove it when a newly imported first block has no attached header.
    auto rootFormat = document->rootFrame()->frameFormat();
    if (rootFormat.hasProperty(CodeBlockTools::RootOriginalMargin) &&
        !document->begin().blockFormat().hasProperty(CodeBlockTools::HeaderOriginalMargin)) {
        rootFormat.setTopMargin(kDefaultDocumentMargin);
        rootFormat.clearProperty(CodeBlockTools::RootOriginalMargin);
        document->rootFrame()->setFrameFormat(rootFormat);
    }
    if (!qFuzzyCompare(document->documentMargin(), kDefaultDocumentMargin)) {
        const bool hadRootHeader = rootFormat.hasProperty(CodeBlockTools::RootOriginalMargin);
        document->setDocumentMargin(kDefaultDocumentMargin);
        rootFormat = document->rootFrame()->frameFormat();
        if (hadRootHeader) {
            rootFormat.setProperty(CodeBlockTools::RootOriginalMargin, kDefaultDocumentMargin);
            rootFormat.setTopMargin(kDefaultDocumentMargin + CodeBlockTools::HeaderHeight);
            document->rootFrame()->setFrameFormat(rootFormat);
        }
    }
    const int viewportWidth = textEdit->isVisible() ? textEdit->viewport()->width() : 0;
    qreal horizontalMargin = kDefaultDocumentMargin;
    if (m_limitReadingWidth && viewportWidth > kReadingWidthViewportThreshold) {
        horizontalMargin = qMax<qreal>(kDefaultDocumentMargin,
            static_cast<qreal>(qFloor((static_cast<qreal>(viewportWidth) - kMaxReadingWidth) / 2.0)));
    }
    const bool hasImages = document->property(kHasImagesProperty).toBool();
    const bool rootHorizontalMatch = qFuzzyCompare(rootFormat.leftMargin(), horizontalMargin) &&
        qFuzzyCompare(rootFormat.rightMargin(), horizontalMargin);
    const bool imageWidthMatch = !hasImages ||
        document->property(kImageViewportWidthProperty).toInt() == viewportWidth;
    if (textEdit->palette() == colors &&
        textEdit->font().pointSizeF() == bodyFont.pointSizeF() &&
        textEdit->font().family() == bodyFont.family() &&
        document->defaultFont() == bodyFont &&
        rootHorizontalMatch &&
        imageWidthMatch &&
        document->property(kStyleRevision).toULongLong() == m_styleRevision &&
        document->property(kDocumentRevision).toInt() == document->revision()) {
        return false;
    }
    if (textEdit->palette() != colors) {
        textEdit->setPalette(colors);
    }

    // Batch formatting so QTextDocument does not lay out the entire document
    // after each fragment. Preserve the user's cursor/selection and all semantic
    // properties; use absolute sizes, never multiply previously styled values.
    QTextCursor edit(document);
    edit.beginEditBlock();
    // QTextEdit's native zoom starts from QWidget::font(), not the document
    // default. Keep both at the displayed size, including after a zoom reset.
    if (textEdit->font().pointSizeF() != bodyFont.pointSizeF() ||
        textEdit->font().family() != bodyFont.family()) {
        textEdit->setFont(bodyFont);
    }
    document->setDefaultFont(bodyFont);
    document->setDefaultStyleSheet(loadStyleSheet());
    if (!rootHorizontalMatch) {
        rootFormat = document->rootFrame()->frameFormat();
        rootFormat.setLeftMargin(horizontalMargin);
        rootFormat.setRightMargin(horizontalMargin);
        document->rootFrame()->setFrameFormat(rootFormat);
    }
    bool foundImage = false;
    const QColor quoteBackground = blendedColor(
        colors.color(QPalette::AlternateBase), colors.color(QPalette::Base), 0.55);
    const QColor quoteForeground = blendedColor(
        colors.color(QPalette::Text), colors.color(QPalette::Base), 0.80);
    for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
        QTextBlockFormat blockFormat = block.blockFormat();
        const int headingLevel = blockFormat.headingLevel();
        const int quoteLevel = blockFormat.property(QTextFormat::BlockQuoteLevel).toInt();
        const bool codeBlock = isCodeBlockFormat(blockFormat);
        const qreal points = bodyFont.pointSizeF() * headingRatio(headingLevel);
        if (headingLevel > 0) {
            blockFormat.setTopMargin(headingLevel == 1 ? 16.0 : (headingLevel == 2 ? 14.0 : 11.0));
            blockFormat.setBottomMargin(6.0);
        }
        if (quoteLevel > 0) {
            blockFormat.setLeftMargin(14.0 * quoteLevel);
            blockFormat.setTopMargin(4.0);
            blockFormat.setBottomMargin(4.0);
            blockFormat.setBackground(QBrush(quoteBackground));
        }
        if (headingLevel > 0) {
            // Recompute from semantic levels, so refresh/theme/zoom never
            // accumulate indentation. Keep the surrounding quote's margin.
            blockFormat.setLeftMargin(14.0 * qMax(0, quoteLevel) +
                (m_headingIndent ? 12.0 * (headingLevel - 1) * m_zoom : 0.0));
        }
        if (codeBlock) {
            const QTextBlock prev = block.previous();
            const QTextBlock next = block.next();
            const bool start = !sameCodeRun(prev, block);
            const bool end = !sameCodeRun(block, next);
            const bool terminal = blockFormat.hasProperty(CodeBlockTools::TerminalPaddingProperty) ||
                (end && !start && block.text().isEmpty());
            blockFormat.setNonBreakableLines(!m_wrapCode);
            blockFormat.setBackground(colors.brush(QPalette::AlternateBase));
            blockFormat.setLeftMargin(10.0);
            blockFormat.setRightMargin(10.0);
            if (start) {
                const bool hasHeader = blockFormat.hasProperty(CodeBlockTools::HeaderOriginalMargin);
                if (hasHeader) {
                    blockFormat.setProperty(CodeBlockTools::HeaderOriginalMargin, 6.0);
                }
                blockFormat.setTopMargin(6.0 + (hasHeader ? CodeBlockTools::HeaderHeight : 0.0));
            } else {
                blockFormat.setTopMargin(0.0);
            }
            blockFormat.setBottomMargin(end ? 6.0 : 0.0);
            if (terminal) {
                blockFormat.clearProperty(QTextFormat::LineHeight);
                blockFormat.clearProperty(QTextFormat::LineHeightType);
                blockFormat.setProperty(CodeBlockTools::TerminalPaddingProperty, true);
            } else if (blockFormat.hasProperty(CodeBlockTools::TerminalPaddingProperty) ||
                       blockFormat.lineHeightType() != QTextBlockFormat::SingleHeight) {
                blockFormat.clearProperty(CodeBlockTools::TerminalPaddingProperty);
                blockFormat.clearProperty(QTextFormat::LineHeight);
                blockFormat.clearProperty(QTextFormat::LineHeightType);
            }
        } else if (headingLevel == 0) {
            if (m_relaxedLineHeight) {
                blockFormat.setLineHeight(140.0, QTextBlockFormat::ProportionalHeight);
            } else if (blockFormat.lineHeightType() != QTextBlockFormat::SingleHeight) {
                blockFormat.clearProperty(QTextFormat::LineHeight);
                blockFormat.clearProperty(QTextFormat::LineHeightType);
            }
        } else if (blockFormat.lineHeightType() != QTextBlockFormat::SingleHeight) {
            blockFormat.clearProperty(QTextFormat::LineHeight);
            blockFormat.clearProperty(QTextFormat::LineHeightType);
        }
        QTextCursor blockCursor(block);
        if (block.blockFormat() != blockFormat) {
            blockCursor.setBlockFormat(blockFormat);
        }
        if (codeBlock && blockFormat.hasProperty(CodeBlockTools::TerminalPaddingProperty)) {
            QTextCharFormat termChar = block.charFormat();
            if (!qFuzzyCompare(termChar.fontPointSize(), 4.0)) {
                termChar.setFontPointSize(4.0);
                blockCursor.setBlockCharFormat(termChar);
            }
        } else if (!blockFormat.hasProperty(CodeBlockTools::TerminalPaddingProperty) &&
                   block.text().isEmpty() &&
                   qFuzzyCompare(block.charFormat().fontPointSize(), 4.0)) {
            QTextCharFormat restoredChar = block.charFormat();
            restoredChar.clearProperty(QTextFormat::FontPointSize);
            blockCursor.setBlockCharFormat(restoredChar);
        }
        auto styledFormat = [&](QTextCharFormat format) {
            // Qt 5.15.2 imports code with setFont(systemFont(FixedFont)); on
            // Windows that QFont can have fixedPitch()==false. Its explicit
            // font properties still distinguish it from ordinary Markdown text.
            // Remember that distinction before normalizing the font family.
            const bool code = codeBlock || (format.hasProperty(kCodeFormatProperty)
                ? format.boolProperty(kCodeFormatProperty)
                : format.fontFixedPitch() ||
                    (format.hasProperty(QTextFormat::FontFixedPitch) &&
                     format.hasProperty(QTextFormat::FontStyleHint) &&
                     (format.fontFamily() == nativeCodeFamily ||
                      format.fontFamilies().toStringList().contains(nativeCodeFamily))));
            format.setProperty(kCodeFormatProperty, code);
            format.setFontFamily(code ? m_codeFontFamily : bodyFont.family());
            // setFont() can also store FontFamilies/StyleName. They must not
            // override our selected family or Markdown's bold/italic semantics.
            format.clearProperty(QTextFormat::FontFamilies);
            format.clearProperty(QTextFormat::FontStyleName);
            format.clearProperty(QTextFormat::FontSizeAdjustment);
            format.clearProperty(QTextFormat::FontPixelSize);
            format.setFontPointSize(points);
            format.setForeground(quoteLevel > 0 && !code
                ? QBrush(quoteForeground) : colors.brush(QPalette::Text));
            if (headingLevel > 0) {
                format.setFontWeight(QFont::Bold);
            }
            if (code) {
                format.setFontFixedPitch(true);
                format.setBackground(colors.brush(QPalette::AlternateBase));
            }
            if (format.isAnchor()) {
                format.setForeground(colors.brush(QPalette::Link));
                format.setFontUnderline(true);
            }
            return format;
        };
        const QTextCharFormat blockChars = styledFormat(block.charFormat());
        if (block.charFormat() != blockChars) {
            blockCursor.setBlockCharFormat(blockChars);
        }
        struct FragmentStyle {
            int position;
            int length;
            QTextCharFormat format;
        };
        QVector<FragmentStyle> fragmentStyles;
        for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid()) {
                continue;
            }
            if (fragment.charFormat().isImageFormat()) {
                foundImage = true;
                QTextImageFormat imageFormat = fragment.charFormat().toImageFormat();
                if (!imageFormat.hasProperty(CodeBlockTools::ImageOriginalWidthProperty)) {
                    imageFormat.setProperty(CodeBlockTools::ImageOriginalWidthProperty,
                        imageFormat.hasProperty(QTextFormat::ImageWidth) ? imageFormat.width() : 0.0);
                    imageFormat.setProperty(CodeBlockTools::ImageOriginalHeightProperty,
                        imageFormat.hasProperty(QTextFormat::ImageHeight) ? imageFormat.height() : 0.0);
                }
                const qreal origW = imageFormat.property(CodeBlockTools::ImageOriginalWidthProperty).toDouble();
                const qreal origH = imageFormat.property(CodeBlockTools::ImageOriginalHeightProperty).toDouble();
                const QSizeF natural = imageNaturalSize(document, imageFormat);
                const qreal baseW = origW > 0.0 ? origW : natural.width();
                const qreal baseH = origH > 0.0 ? origH
                    : (natural.width() > 0.0 && origW > 0.0
                        ? natural.height() * (origW / natural.width()) : natural.height());
                const qreal availWidth = viewportWidth >= 200
                    ? qMax(120.0, static_cast<qreal>(viewportWidth) - 2.0 * horizontalMargin - 16.0 -
                                      blockFormat.leftMargin() - blockFormat.rightMargin())
                    : 0.0;
                if (availWidth > 0.0 && baseW > availWidth && baseH > 0.0) {
                    imageFormat.setWidth(availWidth);
                    imageFormat.setHeight(qRound(baseH * (availWidth / baseW)));
                } else {
                    if (origW > 0.0) {
                        imageFormat.setWidth(origW);
                    } else {
                        imageFormat.clearProperty(QTextFormat::ImageWidth);
                    }
                    if (origH > 0.0) {
                        imageFormat.setHeight(origH);
                    } else {
                        imageFormat.clearProperty(QTextFormat::ImageHeight);
                    }
                }
                if (imageFormat != fragment.charFormat()) {
                    fragmentStyles.append({fragment.position(), fragment.length(), imageFormat});
                }
                continue;
            }
            const QTextCharFormat format = styledFormat(fragment.charFormat());
            if (format != fragment.charFormat()) {
                fragmentStyles.append({fragment.position(), fragment.length(), format});
            }
        }
        // Setting a format can merge adjacent fragments and invalidate the
        // iterator. Character positions remain stable during formatting.
        for (const FragmentStyle &style : fragmentStyles) {
            QTextCursor cursor(document);
            cursor.setPosition(style.position);
            cursor.setPosition(style.position + style.length, QTextCursor::KeepAnchor);
            cursor.setCharFormat(style.format);
        }
    }
    applyFrameStyle(document->rootFrame(), colors);
    edit.endEditBlock();
    document->setProperty(kStyleRevision, QVariant::fromValue(m_styleRevision));
    document->setProperty(kDocumentRevision, document->revision());
    document->setProperty(kHasImagesProperty, foundImage);
    document->setProperty(kImageViewportWidthProperty, viewportWidth);
    textEdit->viewport()->update();
    return true;
}

bool MarkdownPreviewDock::adjustNativeZoom(int steps)
{
    if (!m_nativeTextEdit || !m_nativeTextEdit->isReadOnly() || steps == 0) {
        return false;
    }
    const double ratio = barRatio(m_nativeTextEdit->verticalScrollBar());
    if (steps > 0) {
        m_nativeTextEdit->zoomIn(steps);
    } else {
        m_nativeTextEdit->zoomOut(-steps);
    }
    const qreal points = m_nativeTextEdit->document()->defaultFont().pointSizeF();
    const qreal zoom = points / m_bodyFont.pointSizeF();
    if (qIsFinite(zoom) && zoom > 0.0 && qIsFinite(points * 2.0) && m_zoom != zoom) {
        m_zoom = zoom;
        updateZoomIndicator();
        ++m_styleRevision;
        emit nativeZoomChanged(zoom);
        restyleNativePreview(ratio);
        return true;
    }
    return false;
}

void MarkdownPreviewDock::resetNativeZoom()
{
    if (m_zoom != 1.0) {
        const double ratio = m_nativeTextEdit ? barRatio(m_nativeTextEdit->verticalScrollBar()) : 0.0;
        m_zoom = 1.0;
        updateZoomIndicator();
        ++m_styleRevision;
        if (m_nativeTextEdit) {
            restyleNativePreview(ratio);
        }
    }
    emit zoomResetRequested();
}

bool MarkdownPreviewDock::handleNativeWheel(QObject *watched, QEvent *event)
{
    if (!m_nativeTextEdit || watched != m_nativeTextEdit->viewport() ||
        event->type() != QEvent::Wheel || !m_nativeTextEdit->isReadOnly()) {
        return false;
    }
    auto *wheel = static_cast<QWheelEvent *>(event);
    if (!(wheel->modifiers() & Qt::ControlModifier)) {
        return false;
    }
    const QPointer<QTextEdit> textEdit = m_nativeTextEdit;
    const QPointer<QWidget> editor = m_previewEditor;
    const quint64 version = m_previewContentVersion;
    const quint64 styleRevision = m_styleRevision;
    const double ratio = barRatio(textEdit->verticalScrollBar());
    // Deliver this very event once to QTextEdit. Its native implementation owns
    // angle/pixel deltas, fractional steps and limits. Read the document default
    // font afterwards, which also works for empty and heading-only documents.
    {
        QScopedValueRollback<bool> handling(m_handlingNativeWheel, true);
        QCoreApplication::sendEvent(watched, event);
    }
    if (!textEdit || textEdit != m_nativeTextEdit || editor != m_previewEditor ||
        version != m_previewContentVersion || styleRevision != m_styleRevision) {
        return true;
    }
    const qreal points = textEdit->document()->defaultFont().pointSizeF();
    const qreal zoom = points / m_bodyFont.pointSizeF();
    if (qIsFinite(zoom) && zoom > 0.0 && qIsFinite(points * 2.0) && m_zoom != zoom) {
        m_zoom = zoom;
        updateZoomIndicator();
        ++m_styleRevision;
        emit nativeZoomChanged(zoom);
        restyleNativePreview(ratio);
    }
    return true;
}

void MarkdownPreviewDock::changeEvent(QEvent *event)
{
    QDockWidget::changeEvent(event);
    if (!m_updatingChrome && m_themeStyleTimer && event && (event->type() == QEvent::PaletteChange ||
                  event->type() == QEvent::ApplicationPaletteChange ||
                  event->type() == QEvent::StyleChange)) {
        m_themeStyleTimer->start();
    }
}

void MarkdownPreviewDock::scrollToRatio(double ratio)
{
    if (m_hasNavigationTarget) {
        return;
    }
    QAbstractScrollArea *area = activeScrollArea();
    setBarRatio(area ? area->verticalScrollBar() : nullptr, ratio);
}

double MarkdownPreviewDock::scrollRatio() const
{
    return barRatio(activeScrollArea()->verticalScrollBar());
}

bool MarkdownPreviewDock::saveHtmlSnapshot(QWidget *dialogParent,
                                           const QByteArray &html,
                                           const QString &sourceFilePath)
{
    if (html.isEmpty()) {
        return false;
    }

    const QFileInfo sourceInfo(sourceFilePath);
    const QString suggestedName = sourceInfo.completeBaseName().isEmpty()
        ? QStringLiteral("preview.html")
        : sourceInfo.completeBaseName() + QStringLiteral(".html");
    const QString initialPath = sourceInfo.absoluteDir().exists()
        ? sourceInfo.absoluteDir().filePath(suggestedName)
        : suggestedName;

    const QString targetPath = QFileDialog::getSaveFileName(
        dialogParent, tr("导出 Markdown 预览"), initialPath,
        tr("HTML 文件 (*.html *.htm)"));
    if (targetPath.isEmpty()) {
        return false;
    }

    QString errorMessage;
    if (!writeHtmlSnapshot(html, targetPath, &errorMessage)) {
        QMessageBox::warning(dialogParent, tr("导出失败"), errorMessage);
        return false;
    }

    return true;
}

bool MarkdownPreviewDock::writeHtmlSnapshot(const QByteArray &html,
                                            const QString &targetPath,
                                            QString *errorMessage)
{
    if (html.isEmpty() || targetPath.isEmpty()) {
        if (errorMessage) {
            *errorMessage = tr("没有可写入的 HTML 快照或目标路径。");
        }
        return false;
    }

    QSaveFile output(targetPath);
    if (!output.open(QIODevice::WriteOnly | QIODevice::Text)) {
        if (errorMessage) {
            *errorMessage = tr("无法写入文件：%1").arg(targetPath);
        }
        return false;
    }

    const qint64 expectedSize = static_cast<qint64>(html.size());
    if (output.write(html) != expectedSize) {
        output.cancelWriting();
        if (errorMessage) {
            *errorMessage = tr("写入文件时发生错误：%1").arg(targetPath);
        }
        return false;
    }
    if (!output.commit()) {
        if (errorMessage) {
            *errorMessage = tr("提交导出文件时发生错误：%1").arg(targetPath);
        }
        return false;
    }

    return true;
}

QAbstractScrollArea *MarkdownPreviewDock::activeScrollArea() const
{
    return m_nativeTextEdit && m_nativePreview && m_nativePreview->isVisible()
        ? static_cast<QAbstractScrollArea *>(m_nativeTextEdit.data())
        : static_cast<QAbstractScrollArea *>(m_browser);
}

void MarkdownPreviewDock::connectNativeScrollBar(QScrollBar *scrollBar)
{
    disconnect(m_headingScrollConnection);
    disconnect(m_nativeScrollConnection);
    disconnect(m_nativeScrollRangeConnection);
    disconnect(m_nativeHorizontalActionConnection);
    m_layoutSyncTimer->stop();

    if (!scrollBar) {
        return;
    }

    if (m_nativeTextEdit) {
        m_nativeHorizontalActionConnection = connect(
            m_nativeTextEdit->horizontalScrollBar(), &QAbstractSlider::actionTriggered,
            this, [this](int) { cancelPreservedScroll(); });
    }

    m_headingScrollConnection = connect(scrollBar, &QAbstractSlider::valueChanged,
        this, [this]() { m_headingTimer->start(); });
    m_nativeScrollConnection = connect(
        scrollBar, &QAbstractSlider::actionTriggered, this,
        [this, scrollBar](int) {
            cancelPreservedScroll();
            const QPointer<QScrollBar> guardedScrollBar(scrollBar);
            const QPointer<QWidget> editor = m_previewEditor;
            const quint64 version = m_previewContentVersion;
            const quint64 interaction = m_scrollInteractionGeneration;
            // actionTriggered precedes value propagation. Capture the intended
            // slider position now; a queued source/layout update must not turn
            // this user action into a read of an older programmatic value.
            const int range = scrollBar->maximum() - scrollBar->minimum();
            const double ratio = range > 0
                ? double(scrollBar->sliderPosition() - scrollBar->minimum()) / range : 0.0;
            QTimer::singleShot(0, this, [this, guardedScrollBar, editor, version,
                                         interaction, ratio]() {
                if (!guardedScrollBar || interaction != m_scrollInteractionGeneration ||
                    !hasDisplayedPreviewFor(editor, version)) {
                    return;
                }
                scrollToRatio(ratio);
                emitPreviewScrollRatio(guardedScrollBar.data());
            });
        });

    // QTextDocumentLayout lays out large documents incrementally.  QTextEdit
    // adjusts its scrollbar range while that work advances, so reapply the
    // editor ratio after each coalesced range update.
    m_nativeScrollRangeConnection = connect(
        scrollBar, &QAbstractSlider::rangeChanged, this,
        [this](int, int) {
            if (isVisible() && m_syncButton &&
                (m_syncButton->isChecked() || m_hasPreservedScrollRatio || m_hasNavigationTarget)) {
                m_layoutSyncTimer->start();
            }
        });
}

void MarkdownPreviewDock::restorePreservedScrollRatio()
{
    if (!m_hasPreservedScrollRatio || !m_nativeTextEdit || !m_nativePreview ||
        !m_nativePreview->isVisible() ||
        m_nativePreviewEditor != m_preservedScrollEditor ||
        m_previewEditor != m_preservedScrollEditor ||
        m_previewContentVersion != m_preservedScrollVersion ||
        m_preservedStyleGeneration != m_styleUpdateGeneration ||
        m_preservedInteractionGeneration != m_scrollInteractionGeneration) {
        return;
    }

    setBarRatio(m_nativeTextEdit->verticalScrollBar(), m_preservedScrollRatio);
}

void MarkdownPreviewDock::cancelPreservedScroll()
{
    releaseNavigationTarget();
    ++m_scrollInteractionGeneration;
    m_preservedScrollEditor = nullptr;
    m_preservedScrollVersion = 0;
    m_hasPreservedScrollRatio = false;
    if (m_layoutSyncTimer && m_syncButton && !m_syncButton->isChecked()) {
        m_layoutSyncTimer->stop();
    }
}

void MarkdownPreviewDock::emitPreviewScrollRatio(QScrollBar *scrollBar)
{
    QAbstractScrollArea *area = activeScrollArea();
    if (!m_syncButton || !m_syncButton->isChecked() ||
        !area || !scrollBar || area->verticalScrollBar() != scrollBar ||
        scrollBar->maximum() <= scrollBar->minimum()) {
        return;
    }

    emit previewScrollRatioChanged(barRatio(scrollBar));
}

void MarkdownPreviewDock::openLink(const QUrl &url)
{
    if (url.isRelative() && url.authority().isEmpty() && url.path().isEmpty() &&
        !url.hasQuery() && !url.fragment().isEmpty()) {
        if (m_nativeTextEdit && m_nativePreview && m_nativePreview->isVisible()) {
            if (!scrollNativeToAnchor(url.fragment())) {
                showLinkFailure(url, tr("页内锚点不存在"));
            }
        } else {
            m_browser->scrollToAnchor(url.fragment());
        }
        return;
    }

    QUrl resolved = url;
    if (resolved.isRelative()) {
        resolved = baseUrlForFile(m_currentFilePath).resolved(resolved);
    }

    const QString scheme = resolved.scheme().toLower();
    if (scheme == QStringLiteral("http") ||
        scheme == QStringLiteral("https") ||
        scheme == QStringLiteral("mailto") ||
        scheme == QStringLiteral("file")) {
        if (!m_urlOpener || !m_urlOpener(resolved)) {
            showLinkFailure(resolved, tr("系统未能打开此链接"));
        }
        return;
    }

    showLinkFailure(resolved, tr("不支持协议 %1").arg(scheme));
}

bool MarkdownPreviewDock::eventFilter(QObject *watched, QEvent *event)
{
    if (m_search && m_search->handleKey(
            watched == m_browser || watched == m_browser->viewport() ? m_search : watched, event)) {
        return true;
    }
    if (event && m_splitter && watched == m_splitter->handle(1) &&
        event->type() == QEvent::MouseButtonPress) {
        preserveLayoutTarget();
    }
    if (event && m_nativeTextEdit && watched == m_nativeTextEdit->viewport() &&
        event->type() == QEvent::Resize) {
        if (m_nativeTextEdit->document() &&
            (m_nativeTextEdit->document()->property(kHasImagesProperty).toBool() ||
             m_limitReadingWidth) &&
            m_resizeStyleTimer) {
            m_resizeStyleTimer->start();
        }
        m_layoutSyncTimer->start();
        m_headingTimer->start();
    }
    if (m_handlingNativeWheel) {
        return QDockWidget::eventFilter(watched, event);
    }
    if (!m_updatingChrome && m_themeStyleTimer && event && (event->type() == QEvent::PaletteChange ||
                  event->type() == QEvent::ApplicationPaletteChange ||
                  event->type() == QEvent::StyleChange)) {
        m_themeStyleTimer->start();
    }
    if (event && m_nativeTextEdit &&
        (watched == m_nativeTextEdit || watched == m_nativeTextEdit->viewport() ||
         watched == m_nativeTextEdit->verticalScrollBar() ||
         watched == m_nativeTextEdit->horizontalScrollBar()) &&
        (event->type() == QEvent::MouseButtonPress ||
         event->type() == QEvent::Wheel || event->type() == QEvent::KeyPress)) {
        cancelPreservedScroll();
    }
    if (event && m_nativeTextEdit &&
        (watched == m_nativeTextEdit || watched == m_nativeTextEdit->viewport()) &&
        event->type() == QEvent::KeyPress) {
        auto *keyEvent = static_cast<QKeyEvent *>(event);
        if ((keyEvent->modifiers() & Qt::ControlModifier) &&
            !(keyEvent->modifiers() & Qt::AltModifier)) {
            if (keyEvent->key() == Qt::Key_Plus || keyEvent->key() == Qt::Key_Equal) {
                adjustNativeZoom(1);
                return true;
            }
            if (keyEvent->key() == Qt::Key_Minus) {
                adjustNativeZoom(-1);
                return true;
            }
            if (keyEvent->key() == Qt::Key_0) {
                resetNativeZoom();
                return true;
            }
        }
    }
    if (event && handleNativeWheel(watched, event)) {
        return true;
    }
    if (!m_nativeTextEdit || watched != m_nativeTextEdit->viewport()) {
        return QDockWidget::eventFilter(watched, event);
    }

    if (event->type() == QEvent::Leave) {
        m_nativeTextEdit->viewport()->unsetCursor();
        updateHoverFeedback(QString());
    } else if (event->type() == QEvent::MouseMove) {
        auto *mouseEvent = static_cast<QMouseEvent *>(event);
        if (mouseEvent->buttons() == Qt::NoButton) {
            const QString anchor = m_nativeTextEdit->anchorAt(mouseEvent->pos());
            m_nativeTextEdit->viewport()->setCursor(
                anchor.isEmpty() ? Qt::IBeamCursor : Qt::PointingHandCursor);
            updateHoverFeedback(anchor);
        }
    } else if (event->type() == QEvent::MouseButtonPress) {
        auto *mouseEvent = static_cast<QMouseEvent *>(event);
        m_pressedLink = QUrl();
        if (mouseEvent->button() == Qt::LeftButton &&
            mouseEvent->modifiers() == Qt::NoModifier) {
            m_pressedLink = QUrl(m_nativeTextEdit->anchorAt(mouseEvent->pos()));
            m_linkPressPosition = mouseEvent->pos();
        }
    } else if (event->type() == QEvent::MouseButtonRelease) {
        auto *mouseEvent = static_cast<QMouseEvent *>(event);
        const QUrl releasedLink(m_nativeTextEdit->anchorAt(mouseEvent->pos()));
        const QTextCursor cursor = m_nativeTextEdit->textCursor();
        const bool isClick = mouseEvent->button() == Qt::LeftButton &&
            mouseEvent->modifiers() == Qt::NoModifier &&
            !m_pressedLink.isEmpty() && releasedLink == m_pressedLink &&
            (mouseEvent->pos() - m_linkPressPosition).manhattanLength() <
                QApplication::startDragDistance() &&
            !cursor.hasSelection();
        const QUrl activatedLink = m_pressedLink;
        m_pressedLink = QUrl();
        if (isClick) {
            openLink(activatedLink);
            return true;
        }
    }

    return QDockWidget::eventFilter(watched, event);
}

bool MarkdownPreviewDock::scrollNativeToAnchor(const QString &anchor)
{
    if (!m_nativeTextEdit || anchor.isEmpty()) {
        return false;
    }

    for (QTextBlock block = m_nativeTextEdit->document()->begin();
         block.isValid(); block = block.next()) {
        int anchorPosition = -1;
        if (block.charFormat().anchorNames().contains(anchor)) {
            anchorPosition = block.position();
        }
        for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (anchorPosition < 0 && fragment.isValid() &&
                fragment.charFormat().anchorNames().contains(anchor)) {
                anchorPosition = fragment.position();
            }
        }
        if (anchorPosition < 0) {
            continue;
        }

        QTextCursor cursor(m_nativeTextEdit->document());
        cursor.setPosition(anchorPosition);
        QScrollBar *bar = m_nativeTextEdit->verticalScrollBar();
        if (bar) {
            const int target = bar->value() +
                m_nativeTextEdit->cursorRect(cursor).top();
            bar->setValue(qBound(bar->minimum(), target, bar->maximum()));
        }
        return true;
    }
    return false;
}

void MarkdownPreviewDock::showLinkFailure(const QUrl &url,
                                          const QString &reason)
{
    Diagnostics::write(this,
        QStringLiteral("link open rejected or failed: %1 (%2)")
            .arg(url.toDisplayString(), reason));
    if (m_feedbackLabel) {
        m_feedbackLabel->setText(tr("链接未打开：%1").arg(reason));
        m_feedbackLabel->setToolTip(url.toDisplayString());
        m_feedbackLabel->show();
        if (m_feedbackTimer) {
            m_feedbackTimer->start();
        }
    }
}

QString MarkdownPreviewDock::loadStyleSheet() const
{
    QFile css(QStringLiteral(":/markdownview/markdown.css"));
    if (!css.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return QString();
    }
    QString style = QString::fromUtf8(css.readAll());
    const QPalette colors = m_browser->palette();
    style.replace(QStringLiteral("@text@"), colors.color(QPalette::Text).name());
    style.replace(QStringLiteral("@base@"), colors.color(QPalette::Base).name());
    style.replace(QStringLiteral("@alternate-base@"),
                  colors.color(QPalette::AlternateBase).name());
    style.replace(QStringLiteral("@mid@"), colors.color(QPalette::Mid).name());
    style.replace(QStringLiteral("@midlight@"),
                  colors.color(QPalette::Midlight).name());
    style.replace(QStringLiteral("@link@"), colors.color(QPalette::Link).name());
    return style;
}

QUrl MarkdownPreviewDock::baseUrlForFile(const QString &filePath) const
{
    if (filePath.isEmpty()) {
        return QUrl();
    }

    const QFileInfo info(filePath);
    QString directory = info.absolutePath();
    if (!directory.endsWith(QDir::separator())) {
        directory += QDir::separator();
    }
    return QUrl::fromLocalFile(directory);
}

void MarkdownPreviewDock::setHeadingSnapshot(const QVector<HeadingRecord> &headings,
                                             QWidget *editor, quint64 version)
{
    if (!hasDisplayedPreviewFor(editor, version)) {
        return;
    }
    releaseNavigationTarget();
    m_outline->setSnapshot(headings, editor, version);
    m_headingTimer->start();
}

void MarkdownPreviewDock::setOutlineStatus(const PreviewStatus &status)
{
    m_outline->setFreshness(status.activeEditor &&
        status.activeEditor == status.displayedEditor && status.displayedVersion != 0 &&
        status.contentVersion != status.displayedVersion);
}

bool MarkdownPreviewDock::navigateHeading(const HeadingRecord &heading)
{
    if (!hasDisplayedPreviewFor(heading.editor, heading.version)) {
        return false;
    }
    bool found = false;
    for (const HeadingRecord &item : m_outline->headings()) {
        if (item.blockPosition == heading.blockPosition && item.editor == heading.editor &&
            item.version == heading.version && item.text == heading.text && item.level == heading.level) {
            found = true;
            break;
        }
    }
    if (!found) {
        return false;
    }
    return navigatePreviewPosition(heading.editor, heading.version, heading.blockPosition);
}

bool MarkdownPreviewDock::navigatePreviewPosition(QWidget *editor, quint64 version, int position, int length)
{
    if (!hasDisplayedPreviewFor(editor, version) || position < 0 ||
        position >= m_nativeTextEdit->document()->characterCount() - 1 || length < 0 ||
        length > m_nativeTextEdit->document()->characterCount() - 1 - position) {
        return false;
    }
    cancelPreservedScroll();
    m_navigationTarget.editor = editor;
    m_navigationTarget.version = version;
    m_navigationTarget.blockPosition = position;
    m_navigationLength = length;
    m_hasNavigationTarget = true;
    restoreNavigationTarget();
    m_layoutSyncTimer->start();
    return true;
}

void MarkdownPreviewDock::setCodeCopyValidator(std::function<bool(QWidget *, quint64)> validator)
{
    m_codeTools->setSnapshotValidator(std::move(validator));
}

void MarkdownPreviewDock::setCodeSnapshot(const QVector<CodeBlockRecord> &records,
                                          QWidget *editor, quint64 version)
{
    if (hasDisplayedPreviewFor(editor, version)) {
        m_search->setFormatting(true);
        m_codeTools->setSnapshot(m_nativeTextEdit, records, editor, version);
        // Header spacing is a known formatting-only change, not new Markdown.
        m_nativeTextEdit->document()->setProperty(kDocumentRevision, m_nativeTextEdit->document()->revision());
        m_search->setFormatting(false);
    }
    else
        m_codeTools->clearSnapshot();
}

void MarkdownPreviewDock::setSearchStatus(const PreviewStatus &status)
{
    m_codeTools->setStatus(status);
    if (status.activeEditor == status.displayedEditor &&
        hasDisplayedPreviewFor(status.displayedEditor, status.displayedVersion)) {
        m_search->setSnapshot(m_nativeTextEdit, status.displayedEditor, status.displayedVersion);
    } else {
        m_codeTools->clearSnapshot();
        m_search->setSnapshot(nullptr, nullptr, 0);
    }
    m_search->setStatus(status);
}

void MarkdownPreviewDock::releaseNavigationTarget()
{
    const bool hadTarget = m_hasNavigationTarget;
    m_hasNavigationTarget = false;
    m_navigationTarget = HeadingRecord();
    m_navigationLength = 0;
    if (hadTarget) {
        emit navigationTargetReleased();
    }
}

void MarkdownPreviewDock::restoreNavigationTarget()
{
    if (!m_hasNavigationTarget ||
        !hasDisplayedPreviewFor(m_navigationTarget.editor, m_navigationTarget.version)) {
        return;
    }
    QTextDocument *document = m_nativeTextEdit->document();
    if (m_navigationTarget.blockPosition < 0 ||
        m_navigationTarget.blockPosition >= document->characterCount()) {
        releaseNavigationTarget();
        return;
    }
    QTextCursor cursor(document);
    cursor.setPosition(m_navigationTarget.blockPosition);
    QScrollBar *bar = m_nativeTextEdit->verticalScrollBar();
    const int target = bar->value() + m_nativeTextEdit->cursorRect(cursor).top();
    bar->setValue(qBound(bar->minimum(), target, bar->maximum()));
    // Wide tables can place a search result outside the horizontal viewport.
    // Move only as far as needed and never replace the user's text selection.
    QRect targetRect = m_nativeTextEdit->cursorRect(cursor);
    if (m_navigationLength > 0 &&
        m_navigationLength <= document->characterCount() - 1 - cursor.position()) {
        cursor.setPosition(cursor.position() + m_navigationLength);
        targetRect = targetRect.united(m_nativeTextEdit->cursorRect(cursor));
    }
    const QRect viewportRect = m_nativeTextEdit->viewport()->rect();
    QScrollBar *horizontal = m_nativeTextEdit->horizontalScrollBar();
    if (targetRect.width() > viewportRect.width() || targetRect.left() < viewportRect.left()) {
        horizontal->setValue(horizontal->value() + targetRect.left() - viewportRect.left());
    } else if (targetRect.right() > viewportRect.right()) {
        horizontal->setValue(horizontal->value() + targetRect.right() - viewportRect.right());
    }
    m_headingTimer->start();
}

void MarkdownPreviewDock::updateCurrentHeading()
{
    if (!m_nativeTextEdit || !hasDisplayedPreviewFor(m_previewEditor, m_previewContentVersion)) {
        return;
    }
    QScrollBar *bar = m_nativeTextEdit->verticalScrollBar();
    int position = m_nativeTextEdit->cursorForPosition(QPoint(0, 0)).position();
    if (bar->maximum() > bar->minimum() && bar->value() == bar->maximum()) {
        position = m_nativeTextEdit->document()->characterCount() - 1;
    } else if (!m_outline->headings().isEmpty()) {
        // cursorForPosition() chooses the nearest block in a top margin. Do not
        // mark a heading which has not yet crossed the viewport top.
        const auto &records = m_outline->headings();
        auto next = std::upper_bound(records.cbegin(), records.cend(), position,
            [](int value, const HeadingRecord &record) { return value < record.blockPosition; });
        if (next != records.cbegin()) {
            const HeadingRecord &heading = *std::prev(next);
            QTextCursor cursor(m_nativeTextEdit->document());
            cursor.setPosition(heading.blockPosition);
            if (m_nativeTextEdit->cursorRect(cursor).top() > 0) {
                position = heading.blockPosition - 1;
            }
        }
    }
    m_outline->setCurrentBlock(position);
}

void MarkdownPreviewDock::preserveLayoutTarget()
{
    if (m_hasNavigationTarget || !hasDisplayedPreviewFor(m_previewEditor, m_previewContentVersion)) {
        return;
    }
    cancelPreservedScroll();
    m_navigationTarget.editor = m_previewEditor;
    m_navigationTarget.version = m_previewContentVersion;
    m_navigationTarget.blockPosition = m_nativeTextEdit->cursorForPosition(QPoint(0, 0)).position();
    m_hasNavigationTarget = true;
}

void MarkdownPreviewDock::setOutlineOnRight(bool right)
{
    if (m_outlineOnRight == right) {
        return;
    }
    preserveLayoutTarget();
    m_outlineOnRight = right;
    if (!ReadingSettings::setOutlineOnRight(right)) {
        setNavigationFeedback(tr("大纲位置已切换，但无法保存偏好。"));
    }
    m_outlinePositionMenu->setTitle(right ? tr("大纲位置：右侧(&P)") : tr("大纲位置：左侧(&P)"));
    m_splitter->insertWidget(right ? 1 : 0, m_outline);
    m_splitter->setStretchFactor(right ? 0 : 1, 1);
    m_splitter->setStretchFactor(right ? 1 : 0, 0);
    const int previewWidth = qMax(100, m_splitter->width() - m_outlineWidth);
    m_splitter->setSizes(right ? QList<int>{previewWidth, m_outlineWidth}
                              : QList<int>{m_outlineWidth, previewWidth});
    m_splitter->handle(1)->installEventFilter(this);
    m_layoutSyncTimer->start();
}

void MarkdownPreviewDock::setNavigationFeedback(const QString &message)
{
    m_feedbackLabel->setText(message);
    m_feedbackLabel->setToolTip(message);
    m_feedbackLabel->setVisible(!message.isEmpty());
    if (m_feedbackTimer) {
        if (message.isEmpty()) {
            m_feedbackTimer->stop();
        } else {
            m_feedbackTimer->start();
        }
    }
}

void MarkdownPreviewDock::openSearch()
{
    m_search->openSearch();
}

void MarkdownPreviewDock::explainCompactOutline()
{
    if (m_outlineWanted && m_compactOutline) {
        setNavigationFeedback(tr("面板较窄，大纲暂时隐藏；请加宽预览面板以显示大纲。"));
    }
}
