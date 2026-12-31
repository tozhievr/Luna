'use strict';
// Loads extension.js against a fake `vscode`, captures how the server would be launched, then launches exactly
// that command and speaks LSP to it: initialize -> capabilities -> shutdown. No VS Code needed.
const Module = require('module');
const path = require('path');
const cp = require('child_process');

const captured = {};
const settings = {};
let watchers = 0;
let running = 0;
const noop = () => {};
const disposable = { dispose: noop };
const fakeVscode = {
  workspace: {
    workspaceFolders: [{ uri: { fsPath: path.resolve(__dirname, '..', '..') } }],
    getConfiguration: () => ({ get: (k, d) => (k in settings ? settings[k] : d) }),
    createFileSystemWatcher(pattern) {
      if (pattern !== '**/.luna-ls.toml' && pattern !== '**/.cpp-ls.toml') throw new Error('unexpected file watcher');
      ++watchers;
      return { dispose() { --watchers; } };
    },
    onDidSaveTextDocument: () => disposable,
    onDidChangeConfiguration: () => disposable,
  },
  window: {
    registerCustomEditorProvider: () => disposable,
    createOutputChannel: () => ({ appendLine: noop, show: noop, dispose: noop }),
    createStatusBarItem: () => ({ show: noop, hide: noop, dispose: noop }),
    showErrorMessage: async () => undefined,
    showWarningMessage: async () => undefined,
  },
  languages: { registerCodeActionsProvider: (_, provider) => { captured.provider = provider; return disposable; } },
  CodeActionKind: { QuickFix: 'quickfix' },
  CodeAction: class {},
  WorkspaceEdit: class { delete(uri, range) { this.range = range; } },
  commands: { registerCommand: (id, fn) => { captured[id] = fn; return disposable; }, executeCommand: noop },
  env: { language: 'ru' },
  StatusBarAlignment: { Right: 2 },
  ThemeColor: class {},
  Uri: {},
};
class FakeClient {
  constructor(id, name, serverOptions, clientOptions) { captured.serverOptions = serverOptions; captured.clientOptions = clientOptions; this.state = 2; }
  onDidChangeState() { return disposable; }
  async start() {
    if (++running !== 1) throw new Error('concurrent client start');
    await new Promise(resolve => setTimeout(resolve, 5));
  }
  async stop() {
    await new Promise(resolve => setTimeout(resolve, 5));
    --running;
  }
  async sendRequest() { return {}; }
}
const realLoad = Module._load;
Module._load = function (request, ...rest) {
  if (request === 'vscode') return fakeVscode;
  if (request === 'vscode-languageclient/node') return { LanguageClient: FakeClient, TransportKind: { stdio: 0 }, State: { Running: 2, Stopped: 1 } };
  return realLoad.call(this, request, ...rest);
};

const ext = require('../extension.js');

function frame(obj) {
  const body = Buffer.from(JSON.stringify(obj), 'utf8');
  return Buffer.concat([Buffer.from(`Content-Length: ${body.length}\r\n\r\n`), body]);
}

(async () => {
  await ext.activate({ extensionPath: path.resolve(__dirname, '..'), subscriptions: { push: noop } });
  await Promise.all([captured['luna.restart'](), captured['luna.restart']()]);
  if (watchers !== 2 || running !== 1) throw new Error('restart leaked resources');
  const so = captured.serverOptions;
  if (!so) throw new Error('server was not started (luna-ls not found; run `python3 Tools/language_server.py build`)');
  console.log('launch:', so.command, so.args.join(' '));
  if (!so.args.some((a) => a === '--lang=ru')) throw new Error('--lang=ru expected for a Russian UI');

  const child = cp.spawn(so.command, so.args, { cwd: so.options.cwd, stdio: ['pipe', 'pipe', 'inherit'] });
  let buf = Buffer.alloc(0);
  const waiters = new Map();
  child.stdout.on('data', (d) => {
    buf = Buffer.concat([buf, d]);
    for (;;) {
      const h = buf.indexOf('\r\n\r\n');
      if (h < 0) return;
      const len = Number(/Content-Length: (\d+)/i.exec(buf.subarray(0, h).toString())[1]);
      if (buf.length < h + 4 + len) return;
      const msg = JSON.parse(buf.subarray(h + 4, h + 4 + len).toString('utf8'));
      buf = buf.subarray(h + 4 + len);
      if (msg.id !== undefined && waiters.has(msg.id)) { waiters.get(msg.id)(msg); waiters.delete(msg.id); }
    }
  });
  const request = (id, method, params) => new Promise((resolve, reject) => {
    const t = setTimeout(() => reject(new Error(`timeout: ${method}`)), 20000);
    waiters.set(id, (m) => { clearTimeout(t); resolve(m); });
    child.stdin.write(frame({ jsonrpc: '2.0', id, method, params }));
  });

  const versioned = process.env.CPPLS_TEST_UTF16 === '1';
  const init = await request(1, 'initialize', { processId: null, rootUri: null, capabilities: {
    general: { positionEncodings: versioned ? ['utf-16'] : ['utf-8', 'utf-16'] },
    workspace: { workspaceEdit: { documentChanges: versioned } },
  } });
  const caps = init.result.capabilities;
  const need = ['hoverProvider', 'definitionProvider', 'completionProvider', 'codeActionProvider', 'signatureHelpProvider', 'referencesProvider', 'renameProvider'];
  const missing = need.filter((k) => !caps[k]);
  if (missing.length) throw new Error('missing capabilities: ' + missing.join(', '));
  if (!caps.renameProvider.prepareProvider) throw new Error('prepareProvider expected');
  console.log('capabilities ok, encoding:', caps.positionEncoding);
  child.stdin.write(frame({ jsonrpc: '2.0', method: 'initialized', params: {} }));
  const uri = 'file:///C:/project/example.cpp';
  child.stdin.write(frame({ jsonrpc: '2.0', method: 'textDocument/didOpen',
    params: { textDocument: { uri, version: 1, languageId: 'cpp', text: '// Я😀   \nint x;\n' } } }));
  const reply = await request(3, 'textDocument/diagnostic', { textDocument: { uri } });
  const d = reply.result.items.find(item => item.source === 'luna-lint' && item.code === 'style.trailing-space');
  const start = caps.positionEncoding === 'utf-8' ? 9 : 6;
  if (!d || d.range.start.character !== start || d.range.end.character !== start + 3) throw new Error('LunaLint range');
  const span = Object.assign(d.range, { isSingleLine: true, intersection: () => true });
  const doc = { uri, getText: () => '   ', lineAt: () => ({ range: { end: { isEqual: () => true } } }) };
  const fixes = captured.provider.provideCodeActions(doc, span, { diagnostics: [d] });
  if (fixes[0]?.edit.range !== span) throw new Error('LunaLint quickfix');
  child.stdin.write(frame({ jsonrpc: '2.0', method: 'textDocument/didChange',
    params: { textDocument: { uri, version: 2 }, contentChanges: [{ text: 'using T = unknown<foo,bar>;' }] } }));
  const ambiguous = await request(4, 'textDocument/diagnostic', { textDocument: { uri } });
  if (!ambiguous.result.items.some(item => item.message.includes("'unknown' как шаблон")))
    throw new Error('missing localized semantic checks');
  const provide = captured.clientOptions.middleware.provideCodeActions;
  const buffer = { version: 3 };
  const cases = [
    ['template<class T> requires (sizeof(T)==4) int f(T x){return 2;} int g(int* p){return f(p);}', '', '*'],
    ['int f(int x){return x;} int g(int n){return f(&n);}', '&', ''],
    ['struct A{}; struct B{}; int f(A a,B b){return 0;} int g(A x,B y){return f(y,  x);}', 'y,  x', 'x,  y'],
    ['struct A{int n;}; int f(A* a){return a.n;}', '.', '->'],
    ['struct A{int n;}; int f(A a){return a->n;}', '->', '.'],
    ['int f(int a){return a;} int g(int* p){return f(/* p */ p);}', '', '*'],
    ['int f(int* a){return *a;} int g(int p){return f(p);}', '', '&'],
    ['/* 😀 */ int f(int count){return coutn;}', 'coutn', 'count'],
    ['int f(int count){return coutn + missing;}', null, null],
    ['struct A{}; int f(A* a){return a.missing;}', null, null],
  ];
  for (const [text, old, replacement] of cases) {
    const version = ++buffer.version;
    child.stdin.write(frame({ jsonrpc: '2.0', method: 'textDocument/didChange',
      params: { textDocument: { uri, version }, contentChanges: [{ text }] } }));
    const range = { start: { line: 0, character: 0 },
      end: { line: 0, character: caps.positionEncoding === 'utf-8' ? Buffer.byteLength(text) : text.length } };
    const next = async () => (await request(10 + version, 'textDocument/codeAction',
      { textDocument: { uri }, range, context: { diagnostics: [], only: ['quickfix'] } })).result;
    const actions = await provide(buffer, range, {}, {}, next);
    if (old === null && actions.length === 0) continue;
    const workspace = actions[0]?.edit;
    const change = workspace?.documentChanges?.[0];
    if (versioned && (change?.textDocument.uri !== uri || change?.textDocument.version !== version))
      throw new Error('wrong text document version');
    const edit = versioned ? change.edits[0] : workspace?.changes[uri][0];
    const source = caps.positionEncoding === 'utf-8' ? Buffer.from(text) : text;
    if (actions.length !== 1 || actions[0].kind !== 'quickfix' || edit.newText !== replacement
        || source.slice(edit.range.start.character, edit.range.end.character).toString() !== old)
      throw new Error('semantic edit for ' + text + ' ' + JSON.stringify(actions));
  }
  const filtered = await request(79, 'textDocument/codeAction', { textDocument: { uri },
    range: span, context: { only: ['refactor'], diagnostics: [] } });
  if (filtered.result.length) throw new Error('unrequested actions');
  const late = await provide(buffer, {}, {}, {}, async () => { ++buffer.version; return [{}]; });
  if (late.length) throw new Error('stale action');
  await request(2, 'shutdown', null);
  child.stdin.write(frame({ jsonrpc: '2.0', method: 'exit' }));
  await ext.deactivate();
  if (watchers || running) throw new Error('client resources not disposed');
  console.log('SMOKE OK');
  process.exit(0);
})().catch((e) => { console.error('SMOKE FAILED:', e.message); process.exit(1); });
