/*
SPDX-FileCopyrightText: 2023 Jean-Baptiste Mardelle <jb@kdenlive.org>
This file is part of Kdenlive. See www.kdenlive.org.

SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#include "mediabrowser.h"
#include "bin.h"
#include "clipcreator.hpp"
#include "core.h"
#include "filefilter.h"
#include "kdenlivesettings.h"
#include "mainwindow.h"
#include "previewpanel.h"
#include "project/dialogs/slideshowclip.h"

#include <KActionCollection>
#include <KConfigGroup>
#include <KDirLister>
#include <KFileFilterCombo>
#include <KFilePlacesModel>
#include <KFilePreviewGenerator>
#include <KIconLoader>
#include <KLocalizedString>
#include <KRecentDirs>
#include <KSharedConfig>
#include <KUrlComboBox>
#include <KUrlCompletion>
#include <KUrlNavigator>
#include <QAction>
#include <QCheckBox>
#include <QDesktopServices>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMimeDatabase>
#include <QProcessEnvironment>
#include <QSplitter>
#include <QToolBar>
#include <QVBoxLayout>

MediaBrowser::MediaBrowser(QWidget *parent)
    : QScrollArea(parent)
{
    QString clipFolder = KRecentDirs::dir(QStringLiteral(":KdenliveClipFolder"));
    if (clipFolder.isEmpty() || !QFile::exists(clipFolder)) {
        clipFolder = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
        if (!QFile::exists(clipFolder)) {
            clipFolder = QDir::homePath();
        }
    }
    m_startUrl = QUrl::fromLocalFile(clipFolder);
}

void MediaBrowser::initializeView()
{
    QVBoxLayout *lay = new QVBoxLayout(this);
    lay->setSpacing(0);
    QToolBar *tb = new QToolBar(this);
    int size = style()->pixelMetric(QStyle::PM_SmallIconSize);
    QSize iconSize(size, size);
    tb->setIconSize(iconSize);
    KFilePlacesModel *places = new KFilePlacesModel(this);
    QAction *zoomIn = new QAction(QIcon::fromTheme("zoom-in"), i18n("Zoom In"));
    QAction *zoomOut = new QAction(QIcon::fromTheme("zoom-out"), i18n("Zoom Out"));
    QAction *importAction = new QAction(QIcon::fromTheme("document-open"), i18n("Import Selection"));
    connect(importAction, &QAction::triggered, this, [this]() { importSelection(); });
    QAction *importOnDoubleClick = new QAction(QIcon::fromTheme("document-open"), i18n("Import File on Double Click"));
    importOnDoubleClick->setCheckable(true);
    importOnDoubleClick->setChecked(KdenliveSettings::mediaDoubleClickImport());
    connect(importOnDoubleClick, &QAction::triggered, this, [](bool enabled) { KdenliveSettings::setMediaDoubleClickImport(enabled); });

    QAction *autoPlay = new QAction(QIcon::fromTheme("view-refresh"), i18nc("@action:checkbox enable automatic playback", "Autoplay"), this);
    autoPlay->setCheckable(true);
    autoPlay->setChecked(KdenliveSettings::mediaBrowserAutoPlay());
    connect(autoPlay, &QAction::triggered, this, [](bool enable) { KdenliveSettings::setMediaBrowserAutoPlay(enable); });
    // Create View
    m_op = new KDirOperator(m_startUrl, this);
    m_op->setSupportedSchemes({QStringLiteral("file")});
    m_op->dirLister()->setAutoUpdate(false);
    m_op->dirLister()->stop();
    // Ensure shortcuts are only active on this widget to avoid conflicts with app shortcuts
    QAction *trash = m_op->action(KDirOperator::Trash);
    QAction *up = m_op->action(KDirOperator::Up);
    QAction *back = m_op->action(KDirOperator::Back);
    QAction *forward = m_op->action(KDirOperator::Forward);
    m_inlinePreview = m_op->action(KDirOperator::ShowPreview);
    m_inlinePreview->setShortcut({});
    m_inlinePreview->setChecked(KdenliveSettings::mediaBrowserInlinePreview());
    connect(m_inlinePreview, &QAction::triggered, this, [](bool enable) { KdenliveSettings::setMediaBrowserInlinePreview(enable); });
    QAction *previewPanel = m_op->action(KDirOperator::ShowPreviewPanel);
    previewPanel->setEnabled(false);
    previewPanel->setShortcut({});
    QAction *preview = new QAction(QIcon::fromTheme(QStringLiteral("sidebar-expand-right")), i18n("Show Preview Panel"), this);
    preview->setCheckable(true);
    QAction *viewMenu = m_op->action(KDirOperator::ViewModeMenu);

    // Disable "Del" shortcut to move item to trash - too dangerous ??
    trash->setShortcut({});
    // Plug actions
    tb->addAction(up);
    tb->addAction(back);
    tb->addAction(forward);
    tb->addAction(zoomOut);
    tb->addAction(zoomIn);
    tb->addAction(m_inlinePreview);
    tb->addAction(preview);
    tb->addSeparator();
    tb->addAction(importAction);

    // Menu button with extra actions
    QToolButton *but = new QToolButton(this);
    QMenu *configMenu = new QMenu(this);
    configMenu->addAction(importOnDoubleClick);
    configMenu->addAction(autoPlay);
    configMenu->addAction(viewMenu);
    but->setIcon(QIcon::fromTheme(QStringLiteral("application-menu")));
    but->setMenu(configMenu);
    but->setPopupMode(QToolButton::InstantPopup);

    // Spacer
    QWidget *empty = new QWidget(this);
    empty->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    tb->addWidget(empty);
    tb->addWidget(but);

    connect(zoomIn, &QAction::triggered, this, [this]() {
        int iconZoom = m_op->iconSize();
        int newZoom = iconZoom * 1.5;
        m_op->setIconSize(qMin(512, newZoom));
    });
    connect(zoomOut, &QAction::triggered, this, [this]() {
        int iconZoom = m_op->iconSize() / 1.5;
        iconZoom = qMax(int(KIconLoader::SizeSmall), iconZoom);
        m_op->setIconSize(iconZoom);
    });
    KConfigGroup grp(KSharedConfig::openConfig(), "Media Browser");
    m_op->readConfig(grp);
    m_op->setViewMode(KFile::Default);
    m_op->setMode(KFile::ExistingOnly | KFile::Files | KFile::Directory);
    m_op->setIconSize(KdenliveSettings::mediaIconSize());
    m_filterCombo = new KFileFilterCombo(this);
    m_filenameEdit = new KUrlComboBox(KUrlComboBox::Files, true, this);
    m_locationEdit = new KUrlNavigator(places, QUrl(), this);
    connect(m_locationEdit, &KUrlNavigator::urlChanged, this, [this](const QUrl url) { m_op->setUrl(url, true); });
    connect(pCore.get(), &Core::disableFileWatchers, this, [this](bool disable) {
        if (!m_op || !isVisible()) {
            return;
        }
        if (disable) {
            if (m_op->dirLister()->autoUpdate()) {
                m_op->dirLister()->setAutoUpdate(false);
            }
            m_op->dirLister()->stop();
        } else {
            if (!m_op->dirLister()->autoUpdate()) {
                m_op->dirLister()->setAutoUpdate(true);
            }
        }
    });

    connect(m_op, &KDirOperator::urlEntered, this, &MediaBrowser::slotUrlEntered);
    connect(m_op, &KDirOperator::viewChanged, this, &MediaBrowser::connectView);
    connect(m_op, &KDirOperator::currentIconSizeChanged, this, [](int size) { KdenliveSettings::setMediaIconSize(size); });
    connect(m_op, &KDirOperator::fileHighlighted, this, [this](const KFileItem &) {
        KFileItemList files = m_op->selectedItems();
        if (files.isEmpty()) {
            m_filenameEdit->clear();
            m_previewPanel->disableImport();
            return;
        }
        const KFileItem item = files.constFirst();
        if (item.isDir()) {
            m_filenameEdit->clear();
        } else {
            const QString fileName = item.url().fileName();
            if (!fileName.isEmpty()) {
                m_filenameEdit->setUrl(QUrl(fileName));
            }
        }
        m_previewPanel->fileSelected(files);
    });
    connect(m_op, &KDirOperator::contextMenuAboutToShow, this, [importAction](const KFileItem &, QMenu *menu) {
        QList<QAction *> act = menu->actions();
        if (act.isEmpty()) {
            menu->addAction(importAction);
        } else if (!act.contains(importAction)) {
            menu->insertAction(act.first(), importAction);
        }
    });

    auto dialogFilter = FileFilter::Builder().defaultCategories().toKFilter();

    m_filterCombo->setFilters(dialogFilter, dialogFilter.first());
    m_op->setNameFilter(dialogFilter.first().toFilterString());

    // Setup mime filter combo
    m_filterCombo->setEditable(true);
    m_filterCombo->setSizeAdjustPolicy(QComboBox::AdjustToContentsOnFirstShow);
    connect(m_filterCombo, &KFileFilterCombo::filterChanged, this, [this]() { slotFilterChanged(); });
    m_filterDelayTimer.setSingleShot(true);
    m_filterDelayTimer.setInterval(300);
    connect(m_filterCombo, &QComboBox::editTextChanged, &m_filterDelayTimer, qOverload<>(&QTimer::start));
    connect(&m_filterDelayTimer, &QTimer::timeout, this, [this]() { slotFilterChanged(); });

    // Setup file name field
    m_filenameEdit->setSizeAdjustPolicy(QComboBox::AdjustToContentsOnFirstShow);
    connect(m_filenameEdit, &KUrlComboBox::editTextChanged, this, [this](const QString &text) { slotLocationChanged(text); });
    connect(m_filenameEdit, qOverload<const QString &>(&KUrlComboBox::returnPressed), this, [this](const QString &) {
        KFileItemList files = m_op->selectedItems();
        if (files.size() == 1 && files.first().isDir()) {
            m_op->setUrl(m_op->url().resolved(files.first().url()), true);
        } else {
            importSelection();
        }
    });
    KUrlCompletion *fileCompletionObj = new KUrlCompletion(KUrlCompletion::FileCompletion);
    fileCompletionObj->setDir(m_op->url());
    m_filenameEdit->setCompletionObject(fileCompletionObj);
    m_filenameEdit->setAutoDeleteCompletionObject(true);

    // Layout stuff
    // File name
    QHBoxLayout *hlay1 = new QHBoxLayout;
    hlay1->addWidget(new QLabel(i18n("Name:"), this));
    hlay1->addWidget(m_filenameEdit);
    // Mime filter
    QHBoxLayout *hlay2 = new QHBoxLayout;
    hlay2->addWidget(new QLabel(i18n("Filter:"), this));
    hlay2->addWidget(m_filterCombo);
    // Checkbox options
    QHBoxLayout *hlay3 = new QHBoxLayout;
    QCheckBox *b = new QCheckBox(i18n("Ignore subfolder structure"));
    b->setChecked(KdenliveSettings::ignoresubdirstructure());
    b->setToolTip(i18n("Do not create subfolders in Project Bin"));
    b->setWhatsThis(
        xi18nc("@info:whatsthis",
               "When enabled, Kdenlive will import all clips contained in the folder and its subfolders without creating the subfolders in Project Bin."));
    connect(b, &QCheckBox::toggled, this, [](bool enabled) { KdenliveSettings::setIgnoresubdirstructure(enabled); });

    QCheckBox *b2 = new QCheckBox(i18n("Import image sequence"));
    b2->setChecked(KdenliveSettings::autoimagesequence());
    connect(b2, &QCheckBox::toggled, this, [](bool enabled) { KdenliveSettings::setAutoimagesequence(enabled); });
    b2->setToolTip(i18n("Try to import an image sequence"));
    b2->setWhatsThis(
        xi18nc("@info:whatsthis", "When enabled, Kdenlive will look for other images with the same name pattern and import them as an image sequence."));
    hlay3->addWidget(b2);
    hlay3->addWidget(b);
    lay->addWidget(tb);
    lay->addWidget(m_locationEdit);

    // preview panel
    m_splitter = new QSplitter(this);
    m_splitter->addWidget(m_op);
    m_previewPanel = new PreviewPanel(this);
    connect(m_previewPanel, &PreviewPanel::importSelection, this, &MediaBrowser::importSelection);

    connect(preview, &QAction::triggered, this, [this](bool) {
        QList<int> sizes = m_splitter->sizes();
        if (sizes.count() > 1) {
            int totalWidth = sizes.at(0) + sizes.at(1);
            if (sizes.at(1) == 0 && KdenliveSettings::mediaManagerPanelWidth() > 0) {
                m_splitter->setSizes({KdenliveSettings::mediaManagerPanelWidth(), totalWidth - KdenliveSettings::mediaManagerPanelWidth()});
            } else {
                m_previewPanel->resetPlayer();
                m_splitter->setSizes({totalWidth, 0});
            }
        }
        const QString splitterState = QString::fromUtf8(m_splitter->saveState().toBase64());
        KdenliveSettings::setMediaManagerPanelLayout(splitterState);
    });

    connect(m_splitter, &QSplitter::splitterMoved, this, [this, preview](int pos, int index) {
        if (index == 1 && pos != KdenliveSettings::mediaManagerPanelWidth()) {
            int min = 0;
            int max = 0;
            m_splitter->getRange(1, &min, &max);
            if (pos < max) {
                preview->setChecked(true);
                KdenliveSettings::setMediaManagerPanelWidth(pos);
            } else {
                m_previewPanel->resetPlayer();
                preview->setChecked(false);
            }
            const QString splitterState = QString::fromUtf8(m_splitter->saveState().toBase64());
            KdenliveSettings::setMediaManagerPanelLayout(splitterState);
        }
    });

    m_splitter->addWidget(m_previewPanel);
    lay->addWidget(m_splitter);

    lay->addLayout(hlay1);
    lay->addLayout(hlay2);
    lay->addLayout(hlay3);
    for (QObject *child : children()) {
        if (child->isWidgetType()) {
            child->installEventFilter(this);
        }
    }
    const QByteArray state = QByteArray::fromBase64(KdenliveSettings::mediaManagerPanelLayout().toUtf8());
    m_splitter->restoreState(state);
    QList<int> sizes = m_splitter->sizes();
    if (sizes.count() > 1 && sizes.at(1) > 0) {
        preview->setChecked(true);
    }
    connectView();
    detectShortcutConflicts();
}

MediaBrowser::~MediaBrowser()
{
    if (m_op) {
        KConfigGroup grp(KSharedConfig::openConfig(), "Media Browser");
        m_op->writeConfig(grp);
    }
}

void MediaBrowser::connectView()
{
    connect(m_op->view(), &QAbstractItemView::doubleClicked, this, &MediaBrowser::slotViewDoubleClicked);
    m_op->view()->installEventFilter(this);

    // always enable thumbnails
    if (m_op->previewGenerator()) {
        QStringList enabledPlugs = m_op->previewGenerator()->enabledPlugins();
        bool modified = false;
        if (!enabledPlugs.contains(QStringLiteral("ffmpegthumbs"))) {
            enabledPlugs << QStringLiteral("ffmpegthumbs");
            modified = true;
        }
        if (!enabledPlugs.contains(QStringLiteral("mltpreview"))) {
            enabledPlugs << QStringLiteral("mltpreview");
            modified = true;
        }
        if (modified) {
            m_op->previewGenerator()->setEnabledPlugins(enabledPlugs);
        }
    }
    setFocusProxy(m_op->view());
    setFocusPolicy(Qt::ClickFocus);
}

void MediaBrowser::slotViewDoubleClicked()
{
    KFileItemList files = m_op->selectedItems();
    if (files.isEmpty() || files.first().isDir()) {
        return;
    }
    if (KdenliveSettings::mediaDoubleClickImport()) {
        importSelection();
        return;
    }
    openExternalFile(files.first().url());
}

void MediaBrowser::detectShortcutConflicts()
{
    if (!m_op) {
        return;
    }
    QList<QAction *> actions = m_op->allActions();
    QList<QKeySequence> shortcutsList;
    m_browserActions.clear();
    m_conflictingAppActions.clear();
    for (auto &a : actions) {
        /*if (a == m_op->action(KDirOperator::ShowPreviewPanel)) {
            // We unconditionally disable this
            a->setEnabled(false);
            continue;
        }*/
        QKeySequence sh = a->shortcut();
        if (!sh.isEmpty()) {
            shortcutsList << sh;
            m_browserActions << a;
            a->setEnabled(false);
        }
    }
    QList<QAction *> appActions = pCore->window()->actionCollection()->actions();
    for (auto &a : appActions) {
        QKeySequence sh = a->shortcut();
        if (!sh.isEmpty() && shortcutsList.contains(sh)) {
            m_conflictingAppActions << a;
        }
    }
}

void MediaBrowser::importSelection()
{
    KFileItemList files = m_op->selectedItems();
    if (KdenliveSettings::autoimagesequence() && files.size() == 1) {
        QMimeDatabase db;
        QUrl url = files.first().url();
        QMimeType type = db.mimeTypeForUrl(url);

        QDomElement prod;
        qDebug() << "=== GOT DROPPED MIME: " << type.name();
        if (type.name().startsWith(QLatin1String("image/")) && !type.name().contains(QLatin1String("image/gif"))) {
            Timecode tc = pCore->timecode();
            QScopedPointer<SlideshowClip> dia(new SlideshowClip(tc, url.toLocalFile(), nullptr, this));
            if (dia->exec() == QDialog::Accepted) {
                QString parentFolder = "-1";
                std::unordered_map<QString, QString> properties;
                properties[QStringLiteral("ttl")] = QString::number(tc.getFrameCount(dia->clipDuration()));
                properties[QStringLiteral("loop")] = QString::number(static_cast<int>(dia->loop()));
                properties[QStringLiteral("crop")] = QString::number(static_cast<int>(dia->crop()));
                properties[QStringLiteral("fade")] = QString::number(static_cast<int>(dia->fade()));
                properties[QStringLiteral("luma_duration")] = QString::number(tc.getFrameCount(dia->lumaDuration()));
                properties[QStringLiteral("luma_file")] = dia->lumaFile();
                properties[QStringLiteral("softness")] = QString::number(dia->softness());
                properties[QStringLiteral("animation")] = dia->animation();
                properties[QStringLiteral("low-pass")] = QString::number(dia->lowPass());
                int duration = tc.getFrameCount(dia->clipDuration()) * dia->imageCount();
                ClipCreator::createSlideshowClip(dia->selectedPath(), duration, dia->clipName(), parentFolder, properties, pCore->projectItemModel());
            }
            return;
        }
    }
    QList<QUrl> urls;
    for (auto &f : files) {
        urls << f.url();
    }
    pCore->activeBin()->droppedUrls(urls);
}

const QUrl MediaBrowser::url() const
{
    if (!m_op) {
        return m_startUrl;
    }
    return m_op->url();
}

void MediaBrowser::showEvent(QShowEvent *event)
{
    if (!m_op) {
        initializeView();
    } else {
        // Refresh since jobs are aborted on hide
        m_op->dirLister()->updateDirectory(m_op->url());
    }
    if (KdenliveSettings::mediaBrowserInlinePreview()) {
        m_inlinePreview->setChecked(true);
    }
    if (!pCore->fileWatcherStopped() && !m_op->dirLister()->autoUpdate()) {
        m_op->dirLister()->setAutoUpdate(true);
    }
    QWidget::showEvent(event);
}

void MediaBrowser::hideEvent(QHideEvent *event)
{
    if (m_op) {
        if (KdenliveSettings::mediaBrowserInlinePreview()) {
            m_inlinePreview->setChecked(false);
        }
        if (m_op->dirLister()->autoUpdate()) {
            m_op->dirLister()->setAutoUpdate(false);
        }
        m_op->dirLister()->stop();
    }
    QWidget::hideEvent(event);
}

bool MediaBrowser::eventFilter(QObject *watched, QEvent *event)
{
    // To avoid shortcut conflicts between the media browser and main app, we dis/enable actions when we gain/lose focus
    if (event->type() == QEvent::FocusIn) {
        if (m_op) {
            disableAppShortcuts();
        }
    } else if (event->type() == QEvent::FocusOut) {
        if (m_op) {
            enableAppShortcuts();
        }
    }
    const bool res = QWidget::eventFilter(watched, event);
    QKeyEvent *keyEvent = dynamic_cast<QKeyEvent *>(event);
    if (!keyEvent) {
        return res;
    }

    const auto type = event->type();
    const auto key = keyEvent->key();

    if (m_op && watched == m_op && type == QEvent::KeyPress && (key == Qt::Key_Return || key == Qt::Key_Enter)) {
        // ignore return events from the KDirOperator
        importSelection();
        event->accept();
        return true;
    }
    return res;
}

void MediaBrowser::disableAppShortcuts()
{
    for (auto &a : m_conflictingAppActions) {
        if (a) {
            a->setEnabled(false);
        }
    }
    for (auto &a : m_browserActions) {
        if (a) {
            a->setEnabled(true);
        }
    }
}

void MediaBrowser::enableAppShortcuts()
{
    for (auto &a : m_browserActions) {
        if (a) {
            a->setEnabled(false);
        }
    }
    for (auto &a : m_conflictingAppActions) {
        if (a) {
            a->setEnabled(true);
        }
    }
}

void MediaBrowser::slotUrlEntered(const QUrl &url)
{
    QSignalBlocker bk(m_locationEdit);
    m_locationEdit->setLocationUrl(url);
    QSignalBlocker bk2(m_filenameEdit);
    KUrlCompletion *completion = dynamic_cast<KUrlCompletion *>(m_filenameEdit->completionObject());
    if (completion) {
        completion->setDir(url);
    }
}

void MediaBrowser::setUrl(const QUrl url)
{
    if (!url.isValid() || !QFile::exists(url.toLocalFile())) {
        // Don't allow setting an invalid start folder
        return;
    }
    if (!m_op) {
        m_startUrl = url;
        return;
    }
    m_op->setUrl(url, true);
    m_op->setIconSize(KdenliveSettings::mediaIconSize());
}

void MediaBrowser::slotFilterChanged()
{
    m_filterDelayTimer.stop();
    KFileFilter filter = m_filterCombo->currentFilter();
    m_op->clearFilter();
    if (!filter.mimePatterns().isEmpty()) {
        QStringList types = filter.mimePatterns();
        types.prepend(QStringLiteral("inode/directory"));
        m_op->setMimeFilter(types);
    } else {
        m_op->setNameFilter(filter.toFilterString());
    }
    m_op->updateDir();
}

void MediaBrowser::slotLocationChanged(const QString &text)
{
    m_filenameEdit->lineEdit()->setModified(true);
    if (text.isEmpty() && m_op->view()) {
        m_op->view()->clearSelection();
    }

    if (!m_filenameEdit->lineEdit()->text().isEmpty()) {
        QUrl u = m_op->url().adjusted(QUrl::RemoveFilename);
        QUrl partial_url;
        partial_url.setPath(text);
        const QUrl finalUrl = u.resolved(partial_url);
        qDebug() << ":::: GOT FINAL URL: " << finalUrl << "\n_____________________";
        ;
        // const QList<QUrl> urlList(tokenize(text));
        m_op->setCurrentItem(finalUrl);
    }
}

void MediaBrowser::openExternalFile(const QUrl &url)
{
    if (pCore->packageType() == KdenlivePackageType::AppImage) {
        qDebug() << "::::: LAUNCHING APPIMAGE BROWSER.........";
        QProcess process;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        qDebug() << "::: GOT ENV: " << env.value("LD_LIBRARY_PATH") << ", PATH: " << env.value("PATH") << "\n\nXDG:\n" << env.value("XDG_DATA_DIRS");
        QStringList libPath = env.value(QStringLiteral("LD_LIBRARY_PATH")).split(QLatin1Char(':'), Qt::SkipEmptyParts);
        QStringList updatedLDPath;
        for (auto &s : libPath) {
            if (!s.startsWith(QStringLiteral("/tmp/.mount_"))) {
                updatedLDPath << s;
            }
        }
        if (updatedLDPath.isEmpty()) {
            env.remove(QStringLiteral("LD_LIBRARY_PATH"));
        } else {
            env.insert(QStringLiteral("LD_LIBRARY_PATH"), updatedLDPath.join(QLatin1Char(':')));
        }
        // Path
        libPath = env.value(QStringLiteral("PATH")).split(QLatin1Char(':'), Qt::SkipEmptyParts);
        updatedLDPath.clear();
        for (auto &s : libPath) {
            if (!s.startsWith(QStringLiteral("/tmp/.mount_"))) {
                updatedLDPath << s;
            }
        }
        if (updatedLDPath.isEmpty()) {
            env.remove(QStringLiteral("PATH"));
        } else {
            env.insert(QStringLiteral("PATH"), updatedLDPath.join(QLatin1Char(':')));
        }
        // XDG
        libPath = env.value(QStringLiteral("XDG_DATA_DIRS")).split(QLatin1Char(':'), Qt::SkipEmptyParts);
        updatedLDPath.clear();
        for (auto &s : libPath) {
            if (!s.startsWith(QStringLiteral("/tmp/.mount_"))) {
                updatedLDPath << s;
            }
        }
        if (updatedLDPath.isEmpty()) {
            env.remove(QStringLiteral("XDG_DATA_DIRS"));
        } else {
            env.insert(QStringLiteral("XDG_DATA_DIRS"), updatedLDPath.join(QLatin1Char(':')));
        }
        env.remove(QStringLiteral("QT_QPA_PLATFORM"));
        process.setProcessEnvironment(env);
        QString openPath = QStandardPaths::findExecutable(QStringLiteral("xdg-open"));
        process.setProgram(openPath.isEmpty() ? QStringLiteral("xdg-open") : openPath);
        process.setArguments({url.toLocalFile()});
        process.startDetached();
    } else {
        QDesktopServices::openUrl(url);
    }
}

void MediaBrowser::back()
{
    m_op->back();
}

void MediaBrowser::forward()
{
    m_op->forward();
}
