'use strict';
const { randomBytes } = require('crypto');
const initial = 'schema = 1\nprofiles = ["correctness", "lowercase-32"]\n';
const rules = ['style.trailing-space','style.line-length','style.brace-line','style.id-length',
  'style.uppercase-id','life.expired-view','coro.lock-across-suspend','contract.observable-effect',
  'flow.unsequenced-write','project.odr-divergence','init.invalid-read'];
const fields = {
  profiles: ['correctness', 'lowercase-32'],
  'style.max_columns': [120, 100000], 'style.max_identifier': [32, 4096],
  'style.tab_width': [4, 64], 'style.brace_open': ['all', 'off'],
  'style.brace_close': ['own-line', 'off'], 'policy.fail_on': ['error','warning','note'],
  'policy.require_complete': [true,false], 'policy.allow_inline_suppression': [true,false],
};
for (const id of rules) fields['rules.' + id] = ['inherit','off','note','warning','error'];

function valid(key, v) {
  const range = fields[key];
  if (!Object.hasOwn(fields,key)) return false;
  if (key === 'profiles') return Array.isArray(v) && v.every(p => range.includes(p));
  if (typeof range[0] === 'number') return Number.isInteger(v) && v >= 1 && v <= range[1];
  return range.includes(v);
}

// Patch only a known scalar or profile list. Keep comments, order, BOM and EOLs.
function parse(text) {
  const lines = text.replace(/^\uFEFF/, '').split(/\r?\n/);
  const sections = new Map([['',0]]), entries = new Map();
  const values = { profiles: ['correctness'] };
  let section = '';
  for (let i = 0; i < lines.length; i++) {
    const line = lines[i];
    if (/^\s*(?:#|$)/.test(line)) continue;
    const header = line.match(/^\s*\[([^\[\]]+)\]\s*(?:#.*)?$/);
    if (header) {
      section = header[1].trim();
      if (sections.has(section)) throw Error(line);
      sections.set(section,i+1);
      continue;
    }
    if (/^\s*\[\[.*\]\]/.test(line)) { section = null; continue; }
    const m = line.match(/^(\s*("[\w.-]+"|'[\w.-]+'|[\w-]+)\s*=\s*)([^#]*?)(\s*(?:#.*)?)$/);
    if (!m || /"""|'''/.test(line)) throw Error(line);
    const k = (section === '' ? '' : section + '.') + m[2].replace(/["']/g,'');
    if (k !== 'schema' && !Object.hasOwn(fields,k)) continue;
    const value = JSON.parse(m[3].replace(/'/g,'"').replace(/,\s*\]$/,']'));
    if (entries.has(k) || (k === 'schema' ? value !== 1 : !valid(k,value))) throw Error(line);
    entries.set(k, { i, prefix: m[1], suffix: m[4] });
    values[k] = value;
  }
  return { entries, sections, lines, values };
}

function patch(text,key,value) {
  if (!valid(key,value)) throw Error('Invalid setting');
  const { entries,sections,lines } = parse(text);
  const item = entries.get(key);
  const reset = key.startsWith('rules.') && value === 'inherit';
  if (item) {
    lines[item.i] = reset ? item.suffix : item.prefix + JSON.stringify(value) + item.suffix;
  } else if (!reset) {
    const split = key.indexOf('.');
    const section = split < 0 ? '' : key.slice(0,split);
    const name = key.slice(split+1);
    const line = (section === 'rules' ? JSON.stringify(name) : name) + ' = ' + JSON.stringify(value);
    if (sections.has(section)) lines.splice(sections.get(section),0,line);
    else lines.push('[' + section + ']',line,'');
  }
  if (!entries.has('schema')) lines.unshift('schema = 1');
  return (text.startsWith('\uFEFF') ? '\uFEFF' : '') + lines.join(text.includes('\r\n') ? '\r\n' : '\n');
}

function provider(vscode,language) {
  return { resolveCustomTextEditor(doc,panel) {
    const web = panel.webview;
    web.options = { enableScripts:true, localResourceRoots:[] };
    const sync = () => {
      try { web.postMessage({ version:doc.version, values:parse(doc.getText()).values }); }
      catch { web.postMessage({ error:true }); }
    };
    const subscription = vscode.workspace.onDidChangeTextDocument(e => { if (e.document === doc) sync(); });
    panel.onDidDispose(() => subscription.dispose());
    web.onDidReceiveMessage(async m => {
      if (m?.type === 'source') return vscode.commands.executeCommand('vscode.openWith',doc.uri,'default');
      if (m?.type !== 'edit' || m.version !== doc.version) return sync();
      try {
        const before = doc.getText(), next = patch(before,m.key,m.value);
        if (before === next) return sync();
        const edit = new vscode.WorkspaceEdit();
        edit.replace(doc.uri,new vscode.Range(doc.positionAt(0),doc.positionAt(before.length)),next);
        if (!await vscode.workspace.applyEdit(edit)) sync();
      } catch { sync(); }
    });
    web.html = html(language() === 'ru');
  }};
}

function html(ru) {
  const nonce = randomBytes(16).toString('hex');
  const t = (r,e) => ru ? r : e;
  const labels = ru ? ['Длина строки','Длина идентификатора','Ширина табуляции','Открывающая скобка',
    'Закрывающая скобка','Порог ошибки','Требовать полный анализ','Подавление в коде'] :
    ['Line length','Identifier length','Tab width','Opening brace','Closing brace','Failure threshold',
      'Require complete analysis','Allow inline suppression'];
  return `<!doctype html><html lang="${ru?'ru':'en'}"><head>
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; style-src 'nonce-${nonce}'; script-src 'nonce-${nonce}'">
<style nonce="${nonce}">
body{font:var(--vscode-font-size) var(--vscode-font-family);color:var(--vscode-foreground);padding:22px;max-width:760px;margin:auto}
header,label{display:flex;align-items:center;justify-content:space-between;gap:12px}
h1{font-weight:500;font-size:23px} h2{font-weight:600;font-size:15px;margin:26px 0 6px}
label{padding:8px 5px;border-bottom:1px solid var(--vscode-panel-border);overflow-wrap:anywhere}
label:hover{background:var(--vscode-list-hoverBackground)}
small{color:var(--vscode-descriptionForeground)}button,input,select{font:inherit;padding:5px 9px;border:1px solid var(--vscode-input-border,transparent);color:var(--vscode-input-foreground);background:var(--vscode-input-background)}
select,input[type=number]{width:126px;box-sizing:border-box}input[type=checkbox]{accent-color:var(--vscode-focusBorder)}
button{cursor:pointer;background:var(--vscode-button-secondaryBackground);color:var(--vscode-button-secondaryForeground)}
:focus-visible{outline:1px solid var(--vscode-focusBorder)}fieldset{border:0;padding:0;margin:0;min-width:0}
#filter{width:100%;box-sizing:border-box;margin:8px 0} [hidden]{display:none}
@media(max-width:380px){label{flex-wrap:wrap}}
</style></head><body>
<header><h1>LunaLint</h1><button id="source">${t('Открыть TOML','Open TOML')}</button></header>
<small>.cppls.toml · ${t('Ctrl+S применит изменения','Save to apply changes')}</small>
<p id="error" role="alert" hidden>${t('Проверьте синтаксис и значения в TOML. Для многострочных значений используйте текстовый редактор.','Check TOML values and syntax. Edit multiline values in the text editor.')}</p>
<fieldset id="form" disabled></fieldset>
<script nonce="${nonce}">
const api = acquireVsCodeApi(), fields=${JSON.stringify(fields)}, labels=${JSON.stringify(labels)};
const form=document.getElementById('form'), controls=new Map();
let version, index=0;
document.getElementById('source').onclick=()=>api.postMessage({type:'source'});
function add(tag,text,parent=form){const node=document.createElement(tag);node.textContent=text;parent.append(node);return node;}
function title(text){add('h2',text)}
title('${t('Профили','Profiles')}');
for(const [key,options] of Object.entries(fields)){
  if(key==='style.max_columns') title('${t('Оформление','Style')}');
  if(key==='policy.fail_on') title('${t('Политика','Policy')}');
  if(key==='rules.style.trailing-space'){
    title('${t('Правила','Rules')}');
    const search=add('input','');search.type='search';search.id='filter';search.placeholder='${t('Поиск правил','Filter rules')}';
    search.oninput=()=>{for(const [id,c] of controls) if(id.startsWith('rules.')) c.parentElement.hidden=!id.includes(search.value.toLowerCase().trim())};
  }
  const profiles=key==='profiles';
  for(const id of profiles?options:[key]){
    const label=add('label',profiles?id:key.startsWith('rules.')?key.slice(6):labels[index++]);
    const type=profiles?'boolean':typeof options[0];
    const c=add(type==='string'?'select':'input','',label);
    if(type==='string') for(const opt of options) add('option',opt,c).value=opt;
    else if(type==='boolean') c.type='checkbox';
    else {c.type='number';c.min=1;c.max=options[1]}
    controls.set(id,c);
    c.onchange=()=>{
      if(!c.reportValidity())return;
      const value=profiles?options.filter(p=>controls.get(p).checked):type==='number'?c.valueAsNumber:type==='boolean'?c.checked:c.value;
      form.disabled=true;api.postMessage({type:'edit',key,value,version});
    };
  }
}
window.addEventListener('message',({data})=>{
  document.getElementById('error').hidden=!data.error;
  form.disabled=!!data.error;if(data.error)return;
  version=data.version;
  for(const [key,c] of controls){
    if(fields.profiles.includes(key)) c.checked=data.values.profiles.includes(key);
    else c[c.type==='checkbox'?'checked':'value']=data.values[key]??fields[key][0];
  }
});
api.postMessage({type:'ready'});
</script></body></html>`;
}
module.exports={provider,initial,parse,patch};
