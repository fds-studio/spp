/*
(C) 2026 github.com/fds-studio @ FDS
This program is licensed under AGPLv3 terms
SPDX-License-Identifier: AGPL-3.0-only
*/

const vscode = require("vscode");
const { execFile } = require("child_process");
const path = require("path");

let diagnosticCollection;

function parseDiagnostics(output, targetUri, fallbackFile) {
  const diagnostics = [];
  const lines = output.split(/\r?\n/);

  for (let i = 0; i < lines.length; i++) {
    const line = lines[i];

    const warnMatch = line.match(/^warning:\s+(.*)\s+at\s+(.+):(\d+):(\d+)$/);
    if (warnMatch) {
      const msg = warnMatch[1];
      const lineNum = Math.max(0, parseInt(warnMatch[3], 10) - 1);
      const colNum = Math.max(0, parseInt(warnMatch[4], 10) - 1);
      const range = new vscode.Range(lineNum, colNum, lineNum, colNum + 1);
      diagnostics.push(new vscode.Diagnostic(range, msg, vscode.DiagnosticSeverity.Warning));
      continue;
    }

    const errMatch = line.match(/^error:\s+(.*)$/);
    if (errMatch && i + 1 < lines.length) {
      const locMatch = lines[i + 1].match(/^\s*-->\s+(.+):(\d+):(\d+)$/);
      if (locMatch) {
        const msg = errMatch[1];
        const errFile = path.basename(locMatch[1]);
        if (errFile === path.basename(fallbackFile)) {
          const lineNum = Math.max(0, parseInt(locMatch[2], 10) - 1);
          const colNum = Math.max(0, parseInt(locMatch[3], 10) - 1);
          const range = new vscode.Range(lineNum, colNum, lineNum, colNum + 1);
          diagnostics.push(new vscode.Diagnostic(range, msg, vscode.DiagnosticSeverity.Error));
        }
      }
    }
  }

  diagnosticCollection.set(targetUri, diagnostics);
}

function runCheck(document) {
  if (!document || (document.languageId !== "spp" && document.languageId !== "se")) {
    return;
  }
  const filePath = document.uri.fsPath;
  const workspaceFolder = vscode.workspace.getWorkspaceFolder(document.uri);
  const cwd = workspaceFolder ? workspaceFolder.uri.fsPath : path.dirname(filePath);

  execFile("sppc", [filePath, "--check", "--allow-foreign"], { cwd }, (err, stdout, stderr) => {
    const combined = `${stdout || ""}\n${stderr || ""}`;
    parseDiagnostics(combined, document.uri, filePath);
  });
}

function getOrCreateTerminal() {
  const existing = vscode.window.terminals.find((t) => t.name === "S++");
  return existing || vscode.window.createTerminal("S++");
}

function activate(context) {
  diagnosticCollection = vscode.languages.createDiagnosticCollection("splusplus");
  context.subscriptions.push(diagnosticCollection);

  context.subscriptions.push(
    vscode.workspace.onDidSaveTextDocument((doc) => runCheck(doc))
  );
  context.subscriptions.push(
    vscode.workspace.onDidOpenTextDocument((doc) => runCheck(doc))
  );

  context.subscriptions.push(
    vscode.languages.registerDocumentFormattingEditProvider("spp", {
      provideDocumentFormattingEdits(document) {
        return new Promise((resolve) => {
          document.save().then(() => {
            execFile("sppc", ["fmt", document.uri.fsPath], () => {
              resolve([]);
            });
          });
        });
      }
    })
  );

  context.subscriptions.push(
    vscode.commands.registerCommand("splusplus.runFile", () => {
      const editor = vscode.window.activeTextEditor;
      if (!editor) return;
      editor.document.save().then(() => {
        const filePath = editor.document.uri.fsPath;
        const term = getOrCreateTerminal();
        term.show();
        term.sendText(`sppc "${filePath}" -o /tmp/spp_vscode_run --allow-foreign && /tmp/spp_vscode_run`);
      });
    })
  );

  context.subscriptions.push(
    vscode.commands.registerCommand("splusplus.checkFile", () => {
      const editor = vscode.window.activeTextEditor;
      if (!editor) return;
      editor.document.save().then(() => runCheck(editor.document));
    })
  );

  context.subscriptions.push(
    vscode.commands.registerCommand("splusplus.formatFile", () => {
      const editor = vscode.window.activeTextEditor;
      if (!editor) return;
      editor.document.save().then(() => {
        execFile("sppc", ["fmt", editor.document.uri.fsPath]);
      });
    })
  );

  context.subscriptions.push(
    vscode.commands.registerCommand("splusplus.spmBuild", () => {
      const term = getOrCreateTerminal();
      term.show();
      term.sendText("spm build --allow-foreign");
    })
  );

  context.subscriptions.push(
    vscode.commands.registerCommand("splusplus.spmRun", () => {
      const term = getOrCreateTerminal();
      term.show();
      term.sendText("spm run entry --allow-foreign");
    })
  );

  context.subscriptions.push(
    vscode.commands.registerCommand("splusplus.spmTest", () => {
      const term = getOrCreateTerminal();
      term.show();
      term.sendText("spm test tests/ --allow-foreign");
    })
  );
}

function deactivate() {
  if (diagnosticCollection) {
    diagnosticCollection.dispose();
  }
}

module.exports = { activate, deactivate };