/*
(C) 2026 github.com/fds-studio @ FDS
This program is licensed under AGPLv3 terms
SPDX-License-Identifier: AGPL-3.0-only
*/

#ifndef MAIN_WINDOW_HPP
#define MAIN_WINDOW_HPP

#include "sys/sys_core.h"

#include <QMainWindow>
#include <QStringList>

class CodeEditor;
class QAction;
class QLabel;
class QPlainTextEdit;
class QTabWidget;
class QThread;
class QTreeWidget;
class QTreeWidgetItem;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent *event) override;

private slots:
    void onNewFile();
    void onOpenFile();
    void onOpenFolder();
    void onSaveFile();
    void onSaveFileAs();
    void onCloseTab(int index);
    void onCurrentTabChanged(int index);
    void onCursorMoved();

    void onTreeItemDoubleClicked(QTreeWidgetItem *item, int column);
    void onTreeItemExpanded(QTreeWidgetItem *item);
    void onTreeContextMenu(const QPoint &pos);

    void onCheckCurrent();
    void onBuildCurrent();
    void onRunCurrent();
    void onFormatCurrent();
    void onSpmInstall();
    void onSpmTest();
    void onStopProcess();
    void onToolchainSettings();

private:
    void setupUi();
    void setupMenusAndToolbar();
    void loadToolchainSettings();
    void detectToolchainIfMissing();
    void updateToolchainLabel();

    void populateTreeDirectory(QTreeWidgetItem *parentItem, const QString &dirPath);
    void refreshProjectTree();
    bool openFileInTab(const QString &filePath);
    bool saveEditor(CodeEditor *editor, bool forceDialog);
    bool maybeSaveAll();
    CodeEditor *currentEditor() const;
    QString activeWorkingDir() const;
    bool hasSpmManifest(const QString &dirPath) const;

    void appendOutput(const QString &text);
    void runToolCommand(const QStringList &args, const QString &workDir,
                        const QStringList &followUpArgs = QStringList(),
                        bool reloadCurrentAfter = false);
    void setBusy(bool busy);

    QTabWidget *m_tabs;
    QTreeWidget *m_projectTree;
    QPlainTextEdit *m_outputConsole;
    QLabel *m_cursorLabel;
    QLabel *m_toolchainLabel;

    QAction *m_actAllowForeign;
    QAction *m_actCheck;
    QAction *m_actBuild;
    QAction *m_actRun;
    QAction *m_actFormat;
    QAction *m_actSpmInstall;
    QAction *m_actSpmTest;
    QAction *m_actStop;

    QString m_projectRoot;
    QString m_sppcPath;
    QString m_spmPath;

    SysProcessHandle m_procHandle;
    QThread *m_workerThread;
};

#endif