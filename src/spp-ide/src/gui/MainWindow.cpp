/*
(C) 2026 github.com/fds-studio @ FDS
This program is licensed under AGPLv3 terms
SPDX-License-Identifier: AGPL-3.0-only
*/

#include "MainWindow.hpp"
#include "CodeEditor.hpp"

#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QFileDialog>
#include <QFontDatabase>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMetaObject>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QStatusBar>
#include <QTabWidget>
#include <QThread>
#include <QToolBar>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <string>
#include <vector>

namespace {

constexpr int kRolePath = Qt::UserRole;
constexpr int kRoleIsDir = Qt::UserRole + 1;
constexpr int kRoleLoaded = Qt::UserRole + 2;

template <typename Receiver, typename Slot>
QAction *addMenuAction(QMenu *menu, const QString &text, const QKeySequence &shortcut,
                       Receiver *receiver, Slot slot) {
    auto *action = new QAction(text, menu);
    if (!shortcut.isEmpty()) action->setShortcut(shortcut);
    QObject::connect(action, &QAction::triggered, receiver, slot);
    menu->addAction(action);
    return action;
}

class ToolchainDialog : public QDialog {
public:
    ToolchainDialog(const QString &sppc, const QString &spm, QWidget *parent = nullptr)
        : QDialog(parent) {
        setWindowTitle("S++ Toolchain Settings");
        resize(560, 180);

        auto *layout = new QVBoxLayout(this);
        auto *form = new QFormLayout();

        m_sppcEdit = new QLineEdit(sppc, this);
        auto *sppcBrowse = new QPushButton("Browse...", this);
        auto *sppcRow = new QHBoxLayout();
        sppcRow->addWidget(m_sppcEdit);
        sppcRow->addWidget(sppcBrowse);
        form->addRow("Compiler (sppc):", sppcRow);

        m_spmEdit = new QLineEdit(spm, this);
        auto *spmBrowse = new QPushButton("Browse...", this);
        auto *spmRow = new QHBoxLayout();
        spmRow->addWidget(m_spmEdit);
        spmRow->addWidget(spmBrowse);
        form->addRow("Package Manager (spm):", spmRow);

        layout->addLayout(form);

        auto *detectBtn = new QPushButton("Auto-Detect", this);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
        auto *bottomRow = new QHBoxLayout();
        bottomRow->addWidget(detectBtn);
        bottomRow->addStretch();
        bottomRow->addWidget(buttons);
        layout->addLayout(bottomRow);

        connect(sppcBrowse, &QPushButton::clicked, this, [this]() {
            QString chosen = QFileDialog::getOpenFileName(this, "Select sppc executable", m_sppcEdit->text());
            if (!chosen.isEmpty()) m_sppcEdit->setText(chosen);
        });
        connect(spmBrowse, &QPushButton::clicked, this, [this]() {
            QString chosen = QFileDialog::getOpenFileName(this, "Select spm executable", m_spmEdit->text());
            if (!chosen.isEmpty()) m_spmEdit->setText(chosen);
        });
        connect(detectBtn, &QPushButton::clicked, this, [this]() {
            char buf[SYS_PATH_MAX];
            if (sysFindTool("sppc", buf, sizeof(buf))) m_sppcEdit->setText(QString::fromUtf8(buf));
            if (sysFindTool("spm", buf, sizeof(buf))) m_spmEdit->setText(QString::fromUtf8(buf));
        });
        connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    }

    QString sppcPath() const { return m_sppcEdit->text().trimmed(); }
    QString spmPath() const { return m_spmEdit->text().trimmed(); }

private:
    QLineEdit *m_sppcEdit;
    QLineEdit *m_spmEdit;
};

struct OutputStreamCtx {
    MainWindow *window;
};

void onProcessOutputChunk(const char *chunk, size_t len, void *userData) {
    auto *ctx = static_cast<OutputStreamCtx *>(userData);
    QString text = QString::fromUtf8(chunk, static_cast<int>(len));
    QMetaObject::invokeMethod(ctx->window, [w = ctx->window, text]() {
        auto *console = w->findChild<QPlainTextEdit *>("outputConsole");
        if (console) {
            console->insertPlainText(text);
            console->ensureCursorVisible();
        }
    }, Qt::QueuedConnection);
}

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent),
      m_tabs(nullptr),
      m_projectTree(nullptr),
      m_outputConsole(nullptr),
      m_cursorLabel(nullptr),
      m_toolchainLabel(nullptr),
      m_actAllowForeign(nullptr),
      m_actCheck(nullptr),
      m_actBuild(nullptr),
      m_actRun(nullptr),
      m_actFormat(nullptr),
      m_actSpmInstall(nullptr),
      m_actSpmTest(nullptr),
      m_actStop(nullptr),
      m_workerThread(nullptr) {
    sysProcessHandleInit(&m_procHandle);
    setupUi();
    setupMenusAndToolbar();
    loadToolchainSettings();
    detectToolchainIfMissing();
    updateToolchainLabel();
}

MainWindow::~MainWindow() {
    if (m_workerThread) {
        sysStopProcess(&m_procHandle);
        m_workerThread->wait(3000);
    }
    sysProcessHandleDestroy(&m_procHandle);
}

void MainWindow::setupUi() {
    setWindowTitle("S++ IDE");
    resize(1280, 820);

    m_tabs = new QTabWidget(this);
    m_tabs->setTabsClosable(true);
    m_tabs->setMovable(true);
    setCentralWidget(m_tabs);
    connect(m_tabs, &QTabWidget::tabCloseRequested, this, &MainWindow::onCloseTab);
    connect(m_tabs, &QTabWidget::currentChanged, this, &MainWindow::onCurrentTabChanged);

    auto *treeDock = new QDockWidget("Explorer", this);
    treeDock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
    m_projectTree = new QTreeWidget(treeDock);
    m_projectTree->setHeaderHidden(true);
    m_projectTree->setContextMenuPolicy(Qt::CustomContextMenu);
    treeDock->setWidget(m_projectTree);
    addDockWidget(Qt::LeftDockWidgetArea, treeDock);

    connect(m_projectTree, &QTreeWidget::itemDoubleClicked, this, &MainWindow::onTreeItemDoubleClicked);
    connect(m_projectTree, &QTreeWidget::itemExpanded, this, &MainWindow::onTreeItemExpanded);
    connect(m_projectTree, &QTreeWidget::customContextMenuRequested, this, &MainWindow::onTreeContextMenu);

    auto *outDock = new QDockWidget("Output", this);
    outDock->setAllowedAreas(Qt::BottomDockWidgetArea);
    auto *outContainer = new QWidget(outDock);
    auto *outLayout = new QVBoxLayout(outContainer);
    outLayout->setContentsMargins(4, 4, 4, 4);

    m_outputConsole = new QPlainTextEdit(outContainer);
    m_outputConsole->setObjectName("outputConsole");
    m_outputConsole->setReadOnly(true);
    QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    mono.setPointSize(10);
    m_outputConsole->setFont(mono);

    auto *clearBtn = new QPushButton("Clear", outContainer);
    auto *outHeader = new QHBoxLayout();
    outHeader->addStretch();
    outHeader->addWidget(clearBtn);
    outLayout->addLayout(outHeader);
    outLayout->addWidget(m_outputConsole);
    outDock->setWidget(outContainer);
    addDockWidget(Qt::BottomDockWidgetArea, outDock);
    connect(clearBtn, &QPushButton::clicked, m_outputConsole, &QPlainTextEdit::clear);

    m_cursorLabel = new QLabel("Ln 1, Col 1", this);
    m_toolchainLabel = new QLabel(this);
    statusBar()->addPermanentWidget(m_toolchainLabel);
    statusBar()->addPermanentWidget(m_cursorLabel);
}

void MainWindow::setupMenusAndToolbar() {
    QMenu *fileMenu = menuBar()->addMenu("&File");
    QAction *actNew = addMenuAction(fileMenu, "&New File", QKeySequence::New, this, &MainWindow::onNewFile);
    QAction *actOpen = addMenuAction(fileMenu, "&Open File...", QKeySequence::Open, this, &MainWindow::onOpenFile);
    QAction *actOpenDir = addMenuAction(fileMenu, "Open &Folder...", QKeySequence("Ctrl+Shift+O"), this, &MainWindow::onOpenFolder);
    fileMenu->addSeparator();
    QAction *actSave = addMenuAction(fileMenu, "&Save", QKeySequence::Save, this, &MainWindow::onSaveFile);
    addMenuAction(fileMenu, "Save &As...", QKeySequence::SaveAs, this, &MainWindow::onSaveFileAs);
    fileMenu->addSeparator();
    addMenuAction(fileMenu, "E&xit", QKeySequence::Quit, this, &QWidget::close);

    QMenu *buildMenu = menuBar()->addMenu("&Build");
    m_actCheck = addMenuAction(buildMenu, "&Check Syntax", QKeySequence("F7"), this, &MainWindow::onCheckCurrent);
    m_actBuild = addMenuAction(buildMenu, "&Build", QKeySequence("Ctrl+B"), this, &MainWindow::onBuildCurrent);
    m_actRun = addMenuAction(buildMenu, "&Run", QKeySequence("F5"), this, &MainWindow::onRunCurrent);
    m_actFormat = addMenuAction(buildMenu, "&Format File", QKeySequence("Ctrl+Shift+F"), this, &MainWindow::onFormatCurrent);
    buildMenu->addSeparator();
    m_actSpmInstall = addMenuAction(buildMenu, "SPM &Install", QKeySequence(), this, &MainWindow::onSpmInstall);
    m_actSpmTest = addMenuAction(buildMenu, "SPM &Test", QKeySequence(), this, &MainWindow::onSpmTest);
    buildMenu->addSeparator();
    m_actStop = addMenuAction(buildMenu, "S&top Process", QKeySequence(), this, &MainWindow::onStopProcess);
    m_actStop->setEnabled(false);

    m_actAllowForeign = buildMenu->addAction("Allow Foreign (--allow-foreign)");
    m_actAllowForeign->setCheckable(true);

    QMenu *toolsMenu = menuBar()->addMenu("&Tools");
    addMenuAction(toolsMenu, "&Toolchain Settings...", QKeySequence(), this, &MainWindow::onToolchainSettings);

    QToolBar *tb = addToolBar("Main");
    tb->setMovable(false);
    tb->addAction(actNew);
    tb->addAction(actOpen);
    tb->addAction(actOpenDir);
    tb->addAction(actSave);
    tb->addSeparator();
    tb->addAction(m_actCheck);
    tb->addAction(m_actBuild);
    tb->addAction(m_actRun);
    tb->addAction(m_actFormat);
    tb->addAction(m_actStop);
}

void MainWindow::loadToolchainSettings() {
    QSettings settings("FDS", "SppIDE");
    m_sppcPath = settings.value("toolchain/sppc").toString();
    m_spmPath = settings.value("toolchain/spm").toString();

    if (!m_sppcPath.isEmpty() && !sysIsExecutable(m_sppcPath.toUtf8().constData())) {
        m_sppcPath.clear();
    }
    if (!m_spmPath.isEmpty() && !sysIsExecutable(m_spmPath.toUtf8().constData())) {
        m_spmPath.clear();
    }
}

void MainWindow::detectToolchainIfMissing() {
    char buf[SYS_PATH_MAX];
    if (m_sppcPath.isEmpty() && sysFindTool("sppc", buf, sizeof(buf))) {
        m_sppcPath = QString::fromUtf8(buf);
    }
    if (m_spmPath.isEmpty() && sysFindTool("spm", buf, sizeof(buf))) {
        m_spmPath = QString::fromUtf8(buf);
    }
    if (m_sppcPath.isEmpty()) {
        appendOutput("warning: sppc compiler not found in default paths. configure it in Tools -> Toolchain Settings.\n");
    }
    if (m_spmPath.isEmpty()) {
        appendOutput("warning: spm package manager not found in default paths. configure it in Tools -> Toolchain Settings.\n");
    }
}

void MainWindow::updateToolchainLabel() {
    QString sppcState = m_sppcPath.isEmpty() ? "missing" : m_sppcPath;
    QString spmState = m_spmPath.isEmpty() ? "missing" : m_spmPath;
    m_toolchainLabel->setText(QString("sppc: %1 | spm: %2").arg(sppcState, spmState));
}

void MainWindow::onToolchainSettings() {
    ToolchainDialog dlg(m_sppcPath, m_spmPath, this);
    if (dlg.exec() != QDialog::Accepted) return;

    m_sppcPath = dlg.sppcPath();
    m_spmPath = dlg.spmPath();

    QSettings settings("FDS", "SppIDE");
    settings.setValue("toolchain/sppc", m_sppcPath);
    settings.setValue("toolchain/spm", m_spmPath);
    updateToolchainLabel();
}

void MainWindow::populateTreeDirectory(QTreeWidgetItem *parentItem, const QString &dirPath) {
    SysDirList list;
    char err[256];
    if (!sysListDir(dirPath.toUtf8().constData(), &list, err, sizeof(err))) {
        appendOutput(QString("error: cannot list '%1': %2\n").arg(dirPath, QString::fromUtf8(err)));
        return;
    }

    for (int i = 0; i < list.count; i++) {
        QString name = QString::fromUtf8(list.items[i].name);
        char childFull[SYS_PATH_MAX];
        sysJoinPath(dirPath.toUtf8().constData(), list.items[i].name, childFull, sizeof(childFull));
        QString fullStr = QString::fromUtf8(childFull);

        auto *item = new QTreeWidgetItem(parentItem);
        item->setText(0, list.items[i].isDir ? name + "/" : name);
        item->setData(0, kRolePath, fullStr);
        item->setData(0, kRoleIsDir, list.items[i].isDir);
        item->setData(0, kRoleLoaded, false);

        if (list.items[i].isDir) {
            item->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
        }
    }
    sysFreeDirList(&list);
}

void MainWindow::refreshProjectTree() {
    m_projectTree->clear();
    if (m_projectRoot.isEmpty()) return;

    auto *rootItem = new QTreeWidgetItem(m_projectTree);
    rootItem->setText(0, m_projectRoot);
    rootItem->setData(0, kRolePath, m_projectRoot);
    rootItem->setData(0, kRoleIsDir, true);
    rootItem->setData(0, kRoleLoaded, true);
    populateTreeDirectory(rootItem, m_projectRoot);
    rootItem->setExpanded(true);
}

void MainWindow::onTreeItemExpanded(QTreeWidgetItem *item) {
    if (!item->data(0, kRoleIsDir).toBool()) return;
    if (item->data(0, kRoleLoaded).toBool()) return;

    item->setData(0, kRoleLoaded, true);
    populateTreeDirectory(item, item->data(0, kRolePath).toString());
}

void MainWindow::onTreeItemDoubleClicked(QTreeWidgetItem *item, int) {
    if (!item || item->data(0, kRoleIsDir).toBool()) return;
    openFileInTab(item->data(0, kRolePath).toString());
}

void MainWindow::onTreeContextMenu(const QPoint &pos) {
    QTreeWidgetItem *item = m_projectTree->itemAt(pos);
    QString targetDir = m_projectRoot;
    QString targetPath;

    if (item) {
        targetPath = item->data(0, kRolePath).toString();
        if (item->data(0, kRoleIsDir).toBool()) {
            targetDir = targetPath;
        } else {
            char parentBuf[SYS_PATH_MAX];
            sysParentDir(targetPath.toUtf8().constData(), parentBuf, sizeof(parentBuf));
            targetDir = QString::fromUtf8(parentBuf);
        }
    }
    if (targetDir.isEmpty()) return;

    QMenu menu(this);
    QAction *actNewFile = menu.addAction("New File...");
    QAction *actNewDir = menu.addAction("New Folder...");
    QAction *actDelete = item ? menu.addAction("Delete") : nullptr;
    menu.addSeparator();
    QAction *actRefresh = menu.addAction("Refresh");

    QAction *chosen = menu.exec(m_projectTree->viewport()->mapToGlobal(pos));
    if (!chosen) return;

    if (chosen == actRefresh) {
        refreshProjectTree();
    } else if (chosen == actNewFile) {
        bool ok = false;
        QString name = QInputDialog::getText(this, "New File", "File name:", QLineEdit::Normal, "untitled.spp", &ok);
        if (!ok || name.trimmed().isEmpty()) return;
        char full[SYS_PATH_MAX], err[256];
        sysJoinPath(targetDir.toUtf8().constData(), name.trimmed().toUtf8().constData(), full, sizeof(full));
        if (!sysWriteFile(full, "", 0, err, sizeof(err))) {
            QMessageBox::critical(this, "Error", QString::fromUtf8(err));
            return;
        }
        refreshProjectTree();
        openFileInTab(QString::fromUtf8(full));
    } else if (chosen == actNewDir) {
        bool ok = false;
        QString name = QInputDialog::getText(this, "New Folder", "Folder name:", QLineEdit::Normal, "", &ok);
        if (!ok || name.trimmed().isEmpty()) return;
        char full[SYS_PATH_MAX], err[256];
        sysJoinPath(targetDir.toUtf8().constData(), name.trimmed().toUtf8().constData(), full, sizeof(full));
        if (!sysMakeDir(full, err, sizeof(err))) {
            QMessageBox::critical(this, "Error", QString::fromUtf8(err));
            return;
        }
        refreshProjectTree();
    } else if (actDelete && chosen == actDelete) {
        if (QMessageBox::question(this, "Delete", QString("Delete '%1'?").arg(targetPath)) != QMessageBox::Yes) {
            return;
        }
        char err[256];
        if (!sysRemovePath(targetPath.toUtf8().constData(), err, sizeof(err))) {
            QMessageBox::critical(this, "Delete Failed", QString::fromUtf8(err));
            return;
        }
        refreshProjectTree();
    }
}

void MainWindow::onNewFile() {
    auto *editor = new CodeEditor(this);
    int idx = m_tabs->addTab(editor, "untitled.spp");
    m_tabs->setCurrentIndex(idx);

    connect(editor->document(), &QTextDocument::modificationChanged, this, [this, editor](bool mod) {
        int i = m_tabs->indexOf(editor);
        if (i < 0) return;
        QString title = editor->filePath().isEmpty()
            ? QString("untitled.spp")
            : editor->filePath().section('/', -1).section('\\', -1);
        m_tabs->setTabText(i, mod ? title + "*" : title);
    });
    connect(editor, &QPlainTextEdit::cursorPositionChanged, this, &MainWindow::onCursorMoved);
}

bool MainWindow::openFileInTab(const QString &filePath) {
    for (int i = 0; i < m_tabs->count(); i++) {
        auto *ed = qobject_cast<CodeEditor *>(m_tabs->widget(i));
        if (ed && ed->filePath() == filePath) {
            m_tabs->setCurrentIndex(i);
            return true;
        }
    }

    size_t len = 0;
    char err[256];
    char *content = sysReadFile(filePath.toUtf8().constData(), &len, err, sizeof(err));
    if (!content) {
        QMessageBox::critical(this, "Open Failed", QString::fromUtf8(err));
        return false;
    }

    auto *editor = new CodeEditor(this);
    editor->setFilePath(filePath);
    editor->setPlainText(QString::fromUtf8(content, static_cast<int>(len)));
    free(content);
    editor->document()->setModified(false);

    QString label = filePath.section('/', -1).section('\\', -1);
    int idx = m_tabs->addTab(editor, label);
    m_tabs->setCurrentIndex(idx);

    connect(editor->document(), &QTextDocument::modificationChanged, this, [this, editor](bool mod) {
        int i = m_tabs->indexOf(editor);
        if (i < 0) return;
        QString title = editor->filePath().isEmpty()
            ? QString("untitled.spp")
            : editor->filePath().section('/', -1).section('\\', -1);
        m_tabs->setTabText(i, mod ? title + "*" : title);
    });
    connect(editor, &QPlainTextEdit::cursorPositionChanged, this, &MainWindow::onCursorMoved);
    onCursorMoved();
    return true;
}

void MainWindow::onOpenFile() {
    QString startDir = m_projectRoot.isEmpty() ? QString() : m_projectRoot;
    QString path = QFileDialog::getOpenFileName(this, "Open File", startDir, "S++ Files (*.spp *.se *.toml);;All Files (*)");
    if (!path.isEmpty()) {
        openFileInTab(path);
    }
}

void MainWindow::onOpenFolder() {
    QString dir = QFileDialog::getExistingDirectory(this, "Open Project Folder", m_projectRoot);
    if (!dir.isEmpty()) {
        m_projectRoot = dir;
        refreshProjectTree();
    }
}

bool MainWindow::saveEditor(CodeEditor *editor, bool forceDialog) {
    if (!editor) return false;
    QString targetPath = editor->filePath();
    if (targetPath.isEmpty() || forceDialog) {
        QString startDir = !targetPath.isEmpty() ? targetPath : m_projectRoot;
        targetPath = QFileDialog::getSaveFileName(this, "Save File", startDir, "S++ Files (*.spp *.se *.toml);;All Files (*)");
        if (targetPath.isEmpty()) return false;
    }

    QByteArray utf8 = editor->toPlainText().toUtf8();
    char err[256];
    if (!sysWriteFile(targetPath.toUtf8().constData(), utf8.constData(), static_cast<size_t>(utf8.size()), err, sizeof(err))) {
        QMessageBox::critical(this, "Save Failed", QString::fromUtf8(err));
        return false;
    }

    editor->setFilePath(targetPath);
    editor->document()->setModified(false);
    int idx = m_tabs->indexOf(editor);
    if (idx >= 0) {
        m_tabs->setTabText(idx, targetPath.section('/', -1).section('\\', -1));
    }
    if (!m_projectRoot.isEmpty()) refreshProjectTree();
    return true;
}

void MainWindow::onSaveFile() {
    saveEditor(currentEditor(), false);
}

void MainWindow::onSaveFileAs() {
    saveEditor(currentEditor(), true);
}

void MainWindow::onCloseTab(int index) {
    auto *editor = qobject_cast<CodeEditor *>(m_tabs->widget(index));
    if (!editor) return;

    if (editor->document()->isModified()) {
        auto btn = QMessageBox::question(
            this, "Unsaved Changes",
            "Save changes before closing?",
            QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
        if (btn == QMessageBox::Cancel) return;
        if (btn == QMessageBox::Save && !saveEditor(editor, false)) return;
    }

    m_tabs->removeTab(index);
    editor->deleteLater();
}

void MainWindow::onCurrentTabChanged(int) {
    onCursorMoved();
}

void MainWindow::onCursorMoved() {
    CodeEditor *ed = currentEditor();
    if (!ed) {
        m_cursorLabel->setText("Ln -, Col -");
        return;
    }
    QTextCursor c = ed->textCursor();
    m_cursorLabel->setText(QString("Ln %1, Col %2").arg(c.blockNumber() + 1).arg(c.positionInBlock() + 1));
}

bool MainWindow::maybeSaveAll() {
    for (int i = 0; i < m_tabs->count(); i++) {
        auto *ed = qobject_cast<CodeEditor *>(m_tabs->widget(i));
        if (ed && ed->document()->isModified()) {
            m_tabs->setCurrentIndex(i);
            auto btn = QMessageBox::question(
                this, "Unsaved Changes",
                QString("Save changes to %1?").arg(m_tabs->tabText(i)),
                QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
            if (btn == QMessageBox::Cancel) return false;
            if (btn == QMessageBox::Save && !saveEditor(ed, false)) return false;
        }
    }
    return true;
}

void MainWindow::closeEvent(QCloseEvent *event) {
    if (!maybeSaveAll()) {
        event->ignore();
        return;
    }
    if (m_workerThread) {
        sysStopProcess(&m_procHandle);
        m_workerThread->wait(3000);
    }
    event->accept();
}

CodeEditor *MainWindow::currentEditor() const {
    return qobject_cast<CodeEditor *>(m_tabs->currentWidget());
}

QString MainWindow::activeWorkingDir() const {
    if (!m_projectRoot.isEmpty()) return m_projectRoot;
    CodeEditor *ed = currentEditor();
    if (ed && !ed->filePath().isEmpty()) {
        char dirBuf[SYS_PATH_MAX];
        sysParentDir(ed->filePath().toUtf8().constData(), dirBuf, sizeof(dirBuf));
        return QString::fromUtf8(dirBuf);
    }
    return QString();
}

bool MainWindow::hasSpmManifest(const QString &dirPath) const {
    if (dirPath.isEmpty()) return false;
    char full[SYS_PATH_MAX];
    sysJoinPath(dirPath.toUtf8().constData(), "spm.config.toml", full, sizeof(full));
    return sysPathExists(full);
}

void MainWindow::appendOutput(const QString &text) {
    m_outputConsole->insertPlainText(text);
    m_outputConsole->ensureCursorVisible();
}

void MainWindow::setBusy(bool busy) {
    m_actCheck->setEnabled(!busy);
    m_actBuild->setEnabled(!busy);
    m_actRun->setEnabled(!busy);
    m_actFormat->setEnabled(!busy);
    m_actSpmInstall->setEnabled(!busy);
    m_actSpmTest->setEnabled(!busy);
    m_actStop->setEnabled(busy);
}

void MainWindow::runToolCommand(const QStringList &args, const QString &workDir,
                                const QStringList &followUpArgs, bool reloadCurrentAfter) {
    if (m_workerThread) {
        QMessageBox::information(this, "Busy", "A task is already running.");
        return;
    }

    m_outputConsole->clear();
    appendOutput(QString("> %1\n").arg(args.join(' ')));
    setBusy(true);

    QString currentPath = currentEditor() ? currentEditor()->filePath() : QString();

    m_workerThread = QThread::create([this, args, workDir, followUpArgs, reloadCurrentAfter, currentPath]() {
        std::vector<std::string> storage;
        std::vector<const char *> argv;
        storage.reserve(static_cast<size_t>(args.size()));
        for (const QString &a : args) storage.push_back(a.toUtf8().toStdString());
        for (const std::string &s : storage) argv.push_back(s.c_str());
        argv.push_back(nullptr);

        std::string cwd = workDir.toUtf8().toStdString();
        OutputStreamCtx ctx{this};
        int exitCode = 0;
        char err[256] = {0};

        bool ok = sysRunProcess(argv.data(), cwd.empty() ? nullptr : cwd.c_str(),
                                onProcessOutputChunk, &ctx, &m_procHandle, &exitCode, err, sizeof(err));

        if (!ok) {
            QString msg = QString("error: %1\n").arg(QString::fromUtf8(err));
            QMetaObject::invokeMethod(this, [this, msg]() { appendOutput(msg); }, Qt::QueuedConnection);
            return;
        }

        if (exitCode == 0 && !followUpArgs.isEmpty()) {
            QMetaObject::invokeMethod(this, [this, followUpArgs]() {
                appendOutput(QString("\n> %1\n").arg(followUpArgs.join(' ')));
            }, Qt::QueuedConnection);

            std::vector<std::string> fStorage;
            std::vector<const char *> fArgv;
            fStorage.reserve(static_cast<size_t>(followUpArgs.size()));
            for (const QString &a : followUpArgs) fStorage.push_back(a.toUtf8().toStdString());
            for (const std::string &s : fStorage) fArgv.push_back(s.c_str());
            fArgv.push_back(nullptr);

            int fExit = 0;
            bool fOk = sysRunProcess(fArgv.data(), cwd.empty() ? nullptr : cwd.c_str(),
                                     onProcessOutputChunk, &ctx, &m_procHandle, &fExit, err, sizeof(err));
            if (!fOk) {
                QString msg = QString("error: %1\n").arg(QString::fromUtf8(err));
                QMetaObject::invokeMethod(this, [this, msg]() { appendOutput(msg); }, Qt::QueuedConnection);
            } else {
                QString msg = QString("\n[process exited with code %1]\n").arg(fExit);
                QMetaObject::invokeMethod(this, [this, msg]() { appendOutput(msg); }, Qt::QueuedConnection);
            }
        } else {
            QString msg = QString("\n[finished with exit code %1]\n").arg(exitCode);
            QMetaObject::invokeMethod(this, [this, msg, reloadCurrentAfter, exitCode, currentPath]() {
                appendOutput(msg);
                if (reloadCurrentAfter && exitCode == 0 && !currentPath.isEmpty()) {
                    for (int i = 0; i < m_tabs->count(); i++) {
                        auto *ed = qobject_cast<CodeEditor *>(m_tabs->widget(i));
                        if (ed && ed->filePath() == currentPath) {
                            char rErr[256];
                            size_t rLen = 0;
                            char *reloaded = sysReadFile(currentPath.toUtf8().constData(), &rLen, rErr, sizeof(rErr));
                            if (reloaded) {
                                ed->setPlainText(QString::fromUtf8(reloaded, static_cast<int>(rLen)));
                                ed->document()->setModified(false);
                                free(reloaded);
                            }
                            break;
                        }
                    }
                }
            }, Qt::QueuedConnection);
        }
    });

    connect(m_workerThread, &QThread::finished, this, [this]() {
        m_workerThread->deleteLater();
        m_workerThread = nullptr;
        setBusy(false);
    });
    m_workerThread->start();
}

void MainWindow::onCheckCurrent() {
    if (m_sppcPath.isEmpty()) {
        onToolchainSettings();
        if (m_sppcPath.isEmpty()) return;
    }
    CodeEditor *ed = currentEditor();
    if (!ed || !saveEditor(ed, false)) return;

    QStringList args{m_sppcPath, ed->filePath(), "--check"};
    if (m_actAllowForeign->isChecked()) args << "--allow-foreign";
    runToolCommand(args, activeWorkingDir());
}

void MainWindow::onBuildCurrent() {
    QString workDir = activeWorkingDir();
    if (hasSpmManifest(workDir) && !m_spmPath.isEmpty()) {
        if (!maybeSaveAll()) return;
        QStringList args{m_spmPath, "build"};
        if (m_actAllowForeign->isChecked()) args << "--allow-foreign";
        runToolCommand(args, workDir);
        return;
    }

    if (m_sppcPath.isEmpty()) {
        onToolchainSettings();
        if (m_sppcPath.isEmpty()) return;
    }
    CodeEditor *ed = currentEditor();
    if (!ed || !saveEditor(ed, false)) return;

    char stem[256], outBin[SYS_PATH_MAX];
    sysFileStem(ed->filePath().toUtf8().constData(), stem, sizeof(stem));
#ifdef _WIN32
    char exeName[280];
    snprintf(exeName, sizeof(exeName), "%s.exe", stem);
    sysJoinPath(workDir.toUtf8().constData(), exeName, outBin, sizeof(outBin));
#else
    sysJoinPath(workDir.toUtf8().constData(), stem, outBin, sizeof(outBin));
#endif

    QStringList args{m_sppcPath, ed->filePath(), "-o", QString::fromUtf8(outBin)};
    if (m_actAllowForeign->isChecked()) args << "--allow-foreign";
    runToolCommand(args, workDir);
}

void MainWindow::onRunCurrent() {
    QString workDir = activeWorkingDir();
    if (hasSpmManifest(workDir) && !m_spmPath.isEmpty()) {
        if (!maybeSaveAll()) return;
        QStringList args{m_spmPath, "run"};
        if (m_actAllowForeign->isChecked()) args << "--allow-foreign";
        runToolCommand(args, workDir);
        return;
    }

    if (m_sppcPath.isEmpty()) {
        onToolchainSettings();
        if (m_sppcPath.isEmpty()) return;
    }
    CodeEditor *ed = currentEditor();
    if (!ed || !saveEditor(ed, false)) return;

    char stem[256], outBin[SYS_PATH_MAX];
    sysFileStem(ed->filePath().toUtf8().constData(), stem, sizeof(stem));
#ifdef _WIN32
    char exeName[280];
    snprintf(exeName, sizeof(exeName), "%s.exe", stem);
    sysJoinPath(workDir.toUtf8().constData(), exeName, outBin, sizeof(outBin));
#else
    sysJoinPath(workDir.toUtf8().constData(), stem, outBin, sizeof(outBin));
#endif

    QString binStr = QString::fromUtf8(outBin);
    QStringList buildArgs{m_sppcPath, ed->filePath(), "-o", binStr};
    if (m_actAllowForeign->isChecked()) buildArgs << "--allow-foreign";
    runToolCommand(buildArgs, workDir, QStringList{binStr});
}

void MainWindow::onFormatCurrent() {
    if (m_sppcPath.isEmpty()) {
        onToolchainSettings();
        if (m_sppcPath.isEmpty()) return;
    }
    CodeEditor *ed = currentEditor();
    if (!ed || !saveEditor(ed, false)) return;

    QStringList args{m_sppcPath, "fmt", ed->filePath()};
    runToolCommand(args, activeWorkingDir(), QStringList(), true);
}

void MainWindow::onSpmInstall() {
    if (m_spmPath.isEmpty()) {
        onToolchainSettings();
        if (m_spmPath.isEmpty()) return;
    }
    runToolCommand(QStringList{m_spmPath, "install"}, activeWorkingDir());
}

void MainWindow::onSpmTest() {
    if (m_spmPath.isEmpty()) {
        onToolchainSettings();
        if (m_spmPath.isEmpty()) return;
    }
    QStringList args{m_spmPath, "test"};
    if (m_actAllowForeign->isChecked()) args << "--allow-foreign";
    runToolCommand(args, activeWorkingDir());
}

void MainWindow::onStopProcess() {
    if (sysStopProcess(&m_procHandle)) {
        appendOutput("\n[stop signal sent]\n");
    }
}