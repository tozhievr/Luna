'use strict';
const assert = require('node:assert/strict');
const { fixes } = require('../quickFixes');
class Position {
  constructor(line, character) { Object.assign(this, {line, character}); }
  isEqual(p) { return this.line === p.line && this.character === p.character; }
}
class Range {
  constructor(a,b,c,d) {
    this.start = c === undefined ? a : new Position(a,b);
    this.end = c === undefined ? b : new Position(c,d);
    this.isSingleLine = this.start.line === this.end.line;
  }
  intersection() { return this; }
}
class WorkspaceEdit {
  replace(uri, range, text) { Object.assign(this, {range,text}); }
  insert(uri, pos, text) { this.replace(uri,new Range(pos,pos),text); }
  delete(uri, range) { this.replace(uri,range,''); }
}
const vscode = { Position,Range,WorkspaceEdit, CodeAction:class {},CodeActionKind:{QuickFix:1} };
function fix(text, target, code, lint=true) {
  const lines = text.split('\n');
  const positionAt = offset => {
    const pre = text.slice(0,offset).split('\n');
    return new Position(pre.length-1,pre.at(-1).length);
  };
  const offsetAt = pos => lines.slice(0,pos.line).reduce((n,l)=>n+l.length+1,0)+pos.character;
  const start = text.lastIndexOf(target);
  assert.ok(start >= 0);
  const range = new Range(positionAt(start),positionAt(start+target.length));
  const source = code.startsWith('LGT-') ? 'luna-ls' : 'luna-lint';
  const doc = {version:1,positionAt,offsetAt,
    getText:r=>r?text.slice(offsetAt(r.start),offsetAt(r.end)):text,
    lineAt:n=>({text:lines[n],range:new Range(n,0,n,lines[n].length)})};
  const actions = fixes(vscode,()=>true,()=>lint,()=> 'ru').provideCodeActions(doc,range,
    {diagnostics:[{code,range,source,message:'__luna_consteval_context'}]});
  if (!actions.length) return null;
  if (actions[0].command) return actions[0].command.command;
  const e=actions[0].edit;
  return text.slice(0,offsetAt(e.range.start))+e.text+text.slice(offsetAt(e.range.end));
}
assert.equal(fix('int f() {','{','style.brace-line'),'int f()\n{');
assert.equal(fix('  return 1; }','}','style.brace-line'),'  return 1;\n  }');
assert.equal(fix('#define TEST {','{','style.brace-line'),null);
assert.equal(fix('int Foo;', 'Foo','style.uppercase-id'),'luna.renameDiagnostic');
assert.equal(fix('int a;  ','  ','style.trailing-space'),'int a;');
assert.equal(fix('// abc def ghi','ghi','style.line-length'),'// abc def\n// ghi');
assert.equal(fix('int f(){return 42}', '}','LGT-00020001',false),'int f(){return 42;}');
assert.equal(fix('struct A {}','','LGT-00020001'),'struct A {};');
assert.equal(fix('std::println("x");','std::','LGT-00030013'),'import std;\nstd::println("x");');
assert.equal(fix('import std;\nstd::x','std::','LGT-00030013'),null);
assert.equal(fix('export module x;\nstd::x','std::','LGT-00030013'),'export module x;\nimport std;\nstd::x');
assert.equal(fix('  Mode m = Mode::ok;', 'm','LGT-00110001'),'  constexpr Mode m = Mode::ok;');
console.log('Quick fixes OK');
