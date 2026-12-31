'use strict';
// Copies the built server and worker into ./bin so they ship inside the .vsix.
// Usage: node scripts/stage.js [build-bin-dir]

const fs = require('fs');
const path = require('path');

const exe = process.platform === 'win32' ? '.exe' : '';
const repo = path.resolve(__dirname, '..', '..');
const defaultDir = path.join(repo, 'build', 'language-server');
const from = path.resolve(process.argv[2] ?? defaultDir);
const to = path.resolve(__dirname, '..', 'bin');

fs.mkdirSync(to, { recursive: true });
for (const name of ['luna-ls', 'luna-ls-worker']) {
  const src = path.join(from, name + exe);
  if (!fs.existsSync(src)) {
    console.error(`missing ${src} — build it first: python3 Tools/language_server.py build`);
    process.exit(1);
  }
  fs.copyFileSync(src, path.join(to, name + exe));
  console.log(`staged ${name}${exe}`);
}
fs.cpSync(path.join(repo, 'SDK', 'Luna'), path.join(to, 'stdlib'), { recursive: true });
