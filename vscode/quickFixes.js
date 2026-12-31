'use strict';

// A fix must still match the current buffer. In particular, never treat a
// diagnostic from an imported file as an edit in the active document.
function fixes(vscode, enabled, lint, language) {
  return {
    provideCodeActions(doc, range, context) {
      if (!enabled()) return [];
      const actions = [];
      const t = (ru, en) => language() === 'ru' ? ru : en;
      const newline = doc.eol === 2 ? '\r\n' : '\n';
      let offeredStd = false;
      for (const diagnostic of context.diagnostics) {
        const span = diagnostic.range;
        if (!span.intersection(range)) continue;
        const code = diagnostic.code?.value ?? diagnostic.code;
        const line = doc.lineAt(span.start.line);
        const action = (title, edit) => {
          const fix = new vscode.CodeAction(title, vscode.CodeActionKind.QuickFix);
          fix.diagnostics = [diagnostic];
          if (edit) {
            fix.edit = new vscode.WorkspaceEdit();
            edit(fix.edit);
          }
          actions.push(fix);
          return fix;
        };

        if (diagnostic.source === 'luna-lint' && lint() && span.isSingleLine) {
          const text = doc.getText(span);
          if (code === 'style.trailing-space' && line.range.end.isEqual(span.end)
              && /^[ \t]+$/.test(text)) {
            action(t('Удалить хвостовые пробелы', 'Remove trailing whitespace'),
              e => e.delete(doc.uri, span)).isPreferred = true;
          }
          if (code === 'style.brace-line' && (text === '{' || text === '}')) {
            const before = line.text.slice(0, span.start.character);
            const prev = span.start.line && doc.lineAt(span.start.line - 1).text;
            if (!before.trim() || /^\s*#/.test(before) || /\\\s*$/.test(prev)) continue;
            const indent = before.match(/^[ \t]*/)[0];
            const start = new vscode.Position(span.start.line, before.trimEnd().length);
            action(t('Перенести скобку на отдельную строку', 'Move brace to its own line'),
              e => e.replace(doc.uri, new vscode.Range(start, span.start), newline + indent));
          }
          if ((code === 'style.uppercase-id' || code === 'style.id-length')
              && /^[a-zA-Z_]\w*$/.test(text)) {
            const title = t('Переименовать символ во всех ссылках…', 'Rename symbol across references…');
            action(title).command = { command: 'luna.renameDiagnostic', title,
              arguments: [doc.uri, doc.version, span, text] };
          }
          if (code === 'style.line-length' && /^\s*\/\/ /.test(line.text)
              && !/lint:|\\\s*$/.test(line.text)) {
            const prefix = line.text.match(/^\s*\/\/ +/)[0];
            const limit = span.start.character || Math.floor(line.text.length / 2);
            const split = line.text.lastIndexOf(' ', limit);
            if (split > prefix.length && split + 1 < line.text.length) {
              const cut = new vscode.Range(span.start.line, split, span.start.line, split + 1);
              action(t('Разбить длинный комментарий', 'Wrap long comment'),
                e => e.replace(doc.uri, cut, newline + prefix));
            }
          }
          continue;
        }
        if (diagnostic.source !== 'luna-ls') continue;
        if (code === 'LGT-00110001' && diagnostic.message?.includes('__luna_consteval_context')
            && span.isSingleLine && /^[A-Za-z_]\w*$/.test(doc.getText(span))) {
          const prefix = line.text.slice(0, span.start.character);
          const suffix = line.text.slice(span.end.character);
          if (/^\s*(?:[A-Za-z_]\w*::)*[A-Za-z_]\w*\s+$/.test(prefix)
              && !/\b(?:static|volatile|extern|constexpr|constinit)\b/.test(prefix)
              && /^\s*(?:=|\{)[^;]*;\s*(?:\/\/.*)?$/.test(suffix)) {
            const pos = new vscode.Position(span.start.line, prefix.search(/\S/));
            action(t('Объявить объект constexpr', 'Declare object constexpr'),
              e => e.insert(doc.uri, pos, 'constexpr '));
          }
        }
        if (!offeredStd && (code === 'LGT-00030013' || code === 'LGT-00030001')
            && /^std::/.test(line.text.slice(span.start.character))) {
          const source = doc.getText();
          if (/^\s*(?:export\s+)?import\s+std\s*;/m.test(source)) continue;
          const named = /^[ \t]*(?:export\s+)?module\s+[\w.]+(?::[\w.]+)?\s*;[ \t]*(?:\/\/[^\r\n]*)?\r?$/m.exec(source);
          if (!named && /^\s*(?:export\s+)?module\b/m.test(source)) continue;
          const pos = named ? doc.positionAt(named.index + named[0].trimEnd().length) : new vscode.Position(0, 0);
          if (named && pos.line >= span.start.line) continue;
          action(t('Импортировать std', 'Import std'), e =>
            e.insert(doc.uri, pos, named ? newline + 'import std;' : 'import std;' + newline));
          offeredStd = true;
        }
        if (code === 'LGT-00020001' || code === 'LGT-00020007') {
          const offset = doc.offsetAt(span.start);
          const source = doc.getText();
          const left = source.slice(0, offset).trimEnd();
          const right = source.slice(offset);
          const tail = left.slice(left.lastIndexOf('\n')+1);
          if (!/[#]|\/\/|\/\*/.test(tail) && (
            (/^}/.test(right) && /(?:^|[;{])\s*return\s+[^;{}]+$/.test(tail)) ||
            (!right.trim() && /^(?:\s*)(?:struct|class|enum(?:\s+class)?)\s+\w+\s*\{[^{}]*\}$/.test(tail)))) {
            action(t('Добавить точку с запятой', 'Insert missing semicolon'),
              e => e.insert(doc.uri, doc.positionAt(left.length), ';'));
          }
        }
      }
      return actions;
    },
  };
}

async function rename(vscode, uri, version, span, text) {
  const editor = vscode.window.activeTextEditor;
  if (!editor || editor.document.uri.toString() !== uri.toString()
      || editor.document.version !== version || editor.document.getText(span) !== text) return;
  editor.selection = new vscode.Selection(span.start, span.end);
  await vscode.commands.executeCommand('editor.action.rename');
}

module.exports = { fixes, rename };
