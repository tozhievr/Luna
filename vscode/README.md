# Luna Language Server for VS Code

Клиент **Luna LS** для модулей C++26/29: `hover`, `definition`, `completion` с авто-`import`, `signatureHelp`, `references`, `prepareRename`/`rename` и pull-диагностика. Анализ идёт в изолированных worker: зависший процесс убивается и перезапускается.

Полное описание: [Documentations/ru/language-server.md](../Documentations/ru/language-server.md) · [English](../Documentations/en/language-server.md).

## Установка

```sh
python3 Tools/language_server.py build
cd vscode
npm install
npm run package
code --install-extension luna-ls-1.0.0.vsix
```

Порядок поиска сервера: `luna.serverPath` → `bin/` расширения → `$LUNA_LS_HOME` → `<workspace>/build/language-server` → `PATH`.

Расширение ищет `std.ixx` в `SDK/Luna`, затем `stdlib`, затем корень рабочей области, затем встроенную копию. Параметры сервера хранятся в `.luna-ls.toml`.

## Проверка без VS Code

```sh
npm run check
npm test
```
