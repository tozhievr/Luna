'use strict';
// VS Code client for Luna LS. The server is a stdio LSP front process that owns a pool of
// isolated analysis workers; this file only locates it, passes the settings, and wires up UI.

const vscode = require('vscode');
const fs = require('fs');
const path = require('path');
const { LanguageClient, TransportKind, State } = require('vscode-languageclient/node');

/** @type {LanguageClient | undefined} */
let client;
/** @type {vscode.StatusBarItem | undefined} */
let statusItem;
/** @type {vscode.OutputChannel} */
let output;
/** @type {vscode.ExtensionContext} */
let extensionContext;
let lifecycle = Promise.resolve();
const clientResources = [];
let deactivating = false;
let statusTimer;

const EXE = process.platform === 'win32' ? '.exe' : '';

function config() {
  return vscode.workspace.getConfiguration('luna');
}

function isFile(p) {
  try { return fs.statSync(p).isFile(); } catch { return false; }
}

function expand(p) {
  const folder = vscode.workspace.workspaceFolders?.[0]?.uri.fsPath ?? '';
  return p
    .replace(/\$\{workspaceFolder\}/g, folder)
    .replace(/\$\{env:([^}]+)\}/g, (_, n) => process.env[n] ?? '')
    .replace(/^~(?=$|[\\/])/, process.env.HOME || process.env.USERPROFILE || '~');
}

/** Candidate locations of an executable, most specific first. */
function candidates(name, configured) {
  const list = [];
  if (configured) list.push(expand(configured));
  list.push(path.join(extensionContext.extensionPath, 'bin', name + EXE));
  const home = process.env.LUNA_LS_HOME || process.env.CPPLS_HOME;
  if (home) list.push(path.join(home, name + EXE), path.join(home, 'bin', name + EXE));
  for (const f of vscode.workspace.workspaceFolders ?? []) {
    list.push(path.join(f.uri.fsPath, 'build', 'language-server', name + EXE));
  }
  for (const dir of (process.env.PATH ?? '').split(path.delimiter))
    if (dir) list.push(path.join(dir, name + EXE));
  return list;
}

function findExecutable(name, configured) {
  return candidates(name, configured).find(isFile);
}

function displayLanguage() {
  const choice = config().get('language', 'auto');
  if (choice === 'ru' || choice === 'en') return choice;
  return (vscode.env.language || 'en').toLowerCase().startsWith('ru') ? 'ru' : 'en';
}

function serverArguments(serverExe) {
  const c = config();
  const args = [];
  if (c.get('lint', true)) args.push('--lint');
  const configured = c.get('workerPath', '');
  const sibling = path.join(path.dirname(serverExe), 'luna-ls-worker' + EXE);
  const worker = configured ? expand(configured) : sibling;
  if (!isFile(worker)) throw new Error('luna-ls-worker not found: ' + worker);
  args.push(`--worker=${worker}`);
  const workers = c.get('workers', 0);
  if (workers > 0) args.push(`--workers=${workers}`);
  args.push(`--analysis-budget-ms=${c.get('analysisBudgetMs', 10000)}`);
  args.push(`--nav-budget-ms=${c.get('navigationBudgetMs', 2000)}`);
  args.push(`--workspace-budget-ms=${c.get('workspaceBudgetMs', 8000)}`);
  const stdlib = new Set((c.get('stdlibPaths', []) ?? []).map(expand).filter(Boolean));
  if (process.env.LUNA_STDLIB) stdlib.add(process.env.LUNA_STDLIB);
  if (process.env.LUNACPP_STDLIB) stdlib.add(process.env.LUNACPP_STDLIB);
  if (!stdlib.size) {
    for (const folder of vscode.workspace.workspaceFolders ?? []) {
      const root = folder.uri.fsPath;
      const local = [path.join(root, 'SDK', 'Luna'), path.join(root, 'stdlib'), root]
        .find(dir => isFile(path.join(dir, 'std.ixx')));
      if (local) {
        stdlib.add(local);
        break;
      }
    }
  }
  const bundled = path.join(extensionContext.extensionPath, 'bin', 'stdlib');
  if (!stdlib.size && isFile(path.join(bundled, 'std.ixx'))) stdlib.add(bundled);
  for (const dir of stdlib) args.push(`--stdlib-dir=${dir}`);
  if (displayLanguage() === 'ru') args.push('--lang=ru');
  return args;
}

function setStatus(text, tooltip, warn) {
  if (!statusItem) return;
  statusItem.text = text;
  statusItem.tooltip = tooltip;
  statusItem.backgroundColor = warn ? new vscode.ThemeColor('statusBarItem.warningBackground') : undefined;
  if (config().get('statusBar', true)) statusItem.show(); else statusItem.hide();
}

async function refreshStatus() {
  if (!client || client.state !== State.Running) return;
  try {
    const st = await client.sendRequest('cpp/status');
    const text = `$(symbol-namespace) Luna LS ${st.workersAlive ?? '?'}/${st.workers ?? '?'}`;
    const lines = [
      `workers: ${st.workersAlive ?? '?'} alive of ${st.workers ?? '?'}`,
      `indexed files: ${st.indexedFiles ?? '?'}`,
      `open documents: ${st.openDocuments ?? 0}`,
      `kills: ${st.workerKills ?? 0}, restarts: ${st.workerRestarts ?? 0}, analysis cache hits: ${st.analysisCacheHits ?? 0}`,
    ];
    setStatus(text, lines.join('\n'), (st.workerKills ?? 0) > 0);
  } catch (e) {
    setStatus('$(warning) Luna LS', String(e?.message ?? e), true);
  }
}

async function startClient() {
  if (deactivating || client) return;
  if (!config().get('enable', true)) {
    setStatus('$(circle-slash) Luna LS', 'Luna LS is disabled (luna.enable)', false);
    return;
  }
  try {
    const serverExe = findExecutable('luna-ls', config().get('serverPath', ''));
    if (!serverExe) {
      setStatus('$(error) Luna LS', 'luna-ls not found. Set luna.serverPath.', true);
      const pick = await vscode.window.showErrorMessage(
        'Luna LS: luna-ls executable was not found. Build it with `python3 Tools/language_server.py build` or set "luna.serverPath".',
        'Open Settings');
      if (pick === 'Open Settings') vscode.commands.executeCommand('workbench.action.openSettings', 'luna.serverPath');
      return;
    }
    const folder = vscode.workspace.workspaceFolders?.[0]?.uri.fsPath;
    const serverOptions = {
      command: serverExe,
      args: serverArguments(serverExe),
      transport: TransportKind.stdio,
      options: { cwd: folder ?? path.dirname(serverExe) },
    };
    const watchers = [
      vscode.workspace.createFileSystemWatcher('**/.luna-ls.toml'),
      vscode.workspace.createFileSystemWatcher('**/.cpp-ls.toml'),
    ];
    clientResources.push(...watchers);
    const clientOptions = {
      middleware: {
        async provideCodeActions(doc, range, context, token, next) {
          if (!config().get('semanticQuickFixes', true)) return [];
          const version = doc.version;
          const actions = await next(doc, range, context, token);
          return token.isCancellationRequested || doc.isClosed || doc.version !== version
            ? [] : actions;
        },
      },
      documentSelector: [
        { scheme: 'file', language: 'cpp' },
        { scheme: 'untitled', language: 'cpp' },
      ],
      synchronize: {
        fileEvents: watchers,
      },
      outputChannel: output,
      traceOutputChannel: output,
      markdown: { isTrusted: false },
    };
    client = new LanguageClient('luna-ls', 'Luna LS', serverOptions, clientOptions);
    clientResources.push(client.onDidChangeState((e) => {
      if (e.newState === State.Running) refreshStatus();
      else if (e.newState === State.Stopped) setStatus('$(circle-slash) Luna LS', 'stopped', true);
    }));
    setStatus('$(sync~spin) Luna LS', 'starting…', false);
    await client.start();
    output.appendLine(`[luna-ls] started: ${serverExe}`);
  } catch (e) {
    output.appendLine(`[luna-ls] failed to start: ${e?.stack ?? e}`);
    setStatus('$(error) Luna LS', `failed to start: ${e?.message ?? e}`, true);
    await stopClient();
  }
}

async function stopClient() {
  const c = client;
  client = undefined;
  for (const resource of clientResources.splice(0)) resource.dispose();
  if (c) {
    try { await c.stop(3000); } catch (e) { output.appendLine(`[luna-ls] stop: ${e?.message ?? e}`); }
  }
}

function restart() {
  lifecycle = lifecycle.then(stopClient).then(startClient);
  return lifecycle;
}

async function showStatus() {
  if (!client || client.state !== State.Running) {
    vscode.window.showWarningMessage('Luna LS is not running.');
    return;
  }
  try {
    const st = await client.sendRequest('cpp/status');
    output.appendLine('[luna-ls] status: ' + JSON.stringify(st, null, 2));
    output.show(true);
    refreshStatus();
  } catch (e) {
    vscode.window.showErrorMessage(`Luna LS status failed: ${e?.message ?? e}`);
  }
}

async function openConfig() {
  const folder = vscode.workspace.workspaceFolders?.[0];
  if (!folder) { vscode.window.showWarningMessage('Open a folder first.'); return; }
  const uri = vscode.Uri.joinPath(folder.uri, '.cppls.toml');
  try {
    await vscode.workspace.fs.stat(uri);
  } catch (e) {
    if (e.code !== 'FileNotFound') throw e;
    const edit = new vscode.WorkspaceEdit();
    edit.createFile(uri, { overwrite: false, contents: Buffer.from(require('./lintEditor').initial) });
    if (!await vscode.workspace.applyEdit(edit)) return;
  }
  await vscode.commands.executeCommand('vscode.openWith', uri, 'luna.lintEditor');
}

function activate(context) {
  extensionContext = context;
  output = vscode.window.createOutputChannel('Luna LS');
  statusItem = vscode.window.createStatusBarItem(vscode.StatusBarAlignment.Right, 90);
  statusItem.command = 'luna.showStatus';
  context.subscriptions.push(
    output,
    statusItem,
    vscode.window.registerCustomEditorProvider('luna.lintEditor',
      require('./lintEditor').provider(vscode, displayLanguage), { supportsMultipleEditorsPerDocument: true }),
    vscode.workspace.onDidSaveTextDocument(doc => {
      if (/(?:^|\/)(?:\.cppls|lint)\.toml$/.test(doc.uri.path) && client) return restart();
    }),
    vscode.languages.registerCodeActionsProvider(['cpp'],
      require('./quickFixes').fixes(vscode, () => config().get('enable', true),
        () => config().get('lint', true), displayLanguage),
      { providedCodeActionKinds: [vscode.CodeActionKind.QuickFix] }),
    vscode.commands.registerCommand('luna.renameDiagnostic',
      (...args) => require('./quickFixes').rename(vscode, ...args)),
    vscode.commands.registerCommand('luna.restart', restart),
    vscode.commands.registerCommand('luna.showStatus', showStatus),
    vscode.commands.registerCommand('luna.showOutput', () => output.show(true)),
    vscode.commands.registerCommand('luna.openConfig', openConfig),
    vscode.workspace.onDidChangeConfiguration(async (e) => {
      if (!e.affectsConfiguration('luna')) return;
      if (e.affectsConfiguration('luna.statusBar')) refreshStatus();
      const needsRestart = ['enable', 'serverPath', 'workerPath', 'workers', 'analysisBudgetMs', 'navigationBudgetMs',
        'workspaceBudgetMs', 'stdlibPaths', 'language', 'lint'].some((k) => e.affectsConfiguration(`luna.${k}`));
      if (needsRestart) await restart();
    }),
  );
  statusTimer = setInterval(refreshStatus, 15000);
  context.subscriptions.push({ dispose: () => clearInterval(statusTimer) });
  deactivating = false;
  lifecycle = lifecycle.then(startClient);
  return lifecycle;
}

async function deactivate() {
  deactivating = true;
  clearInterval(statusTimer);
  await lifecycle;
  await stopClient();
}

module.exports = { activate, deactivate };
