# Language server and VS Code

Luna LS is the language server for Luna sources and `SDK/Luna` modules. It comes from the earlier cpp-ls design and now ships inside this repository as `luna-ls` and `luna-ls-worker`.

The server speaks LSP on standard streams. The worker runs the host analysis frontend from `Host/` in a separate process, so a hang or crash in checking does not take the editor session down. Native Luna in `Sources/` remains the self-hosted compiler. The language server is built with Clang, CMake and libstdc++.

## Features

- Pull and push diagnostics
- Hover, go to definition, completion with auto-import, signature help
- Find references, prepare rename and rename
- Quick Fix (`Ctrl+.`) checked by re-analysis
- LunaLint from the nearest `.cppls.toml` or `lint.toml`
- UTF-8 and UTF-16 position encodings

Project settings live in `.luna-ls.toml`. An older `.cpp-ls.toml` is still read when the Luna file is absent.

```toml
[language]
standard = "c++29"

[server]
workers = "auto"
latencyProfile = "balanced"
```

## Build

Clang with C++26 modules, CMake 4.5, Ninja, LLD and libstdc++ 16:

```sh
python3 Tools/language_server.py build
python3 Tools/language_server.py test
```

Binaries land in `build/language-server/luna-ls` and `build/language-server/luna-ls-worker`. Keep the pair together.

## VS Code

```sh
python3 Tools/package_ide.py
code --install-extension build/luna-ls-$(tr -d '\n' < VERSION)-linux-x64.vsix
```

CI builds the same VSIX. The Linux release archive contains `luna-ls`, `luna-ls-worker` and the extension.

The extension looks for `SDK/Luna/std.ixx` in the workspace, then the bundled copy. Override with `luna.stdlibPaths` or `LUNA_STDLIB`. For a local build, set `luna.serverPath` and `luna.workerPath`, or leave them empty so the extension finds `build/language-server`.

| Setting | Default | Meaning |
|---|---|---|
| `luna.serverPath` / `luna.workerPath` | empty | Explicit server and worker paths |
| `luna.workers` | 0 | Worker count; 0 means automatic |
| `luna.analysisBudgetMs` | 10000 | Diagnostics budget; the worker is killed at 3× |
| `luna.navigationBudgetMs` | 2000 | Hover, definition, completion, signature help |
| `luna.workspaceBudgetMs` | 8000 | References and rename |
| `luna.stdlibPaths` | `[]` | Indexed library roots; rename does not edit them |
| `luna.language` | `auto` | Hover and rename language |

Commands: **Luna: Restart Language Server**, **Luna: Show Server Status**, **Luna: Show Output**, **Luna: Configure LunaLint (.cppls.toml)**.

## Checks without VS Code

```sh
python3 Tests/Integration/cppls_stdlib.py \
  build/language-server/luna-ls \
  build/language-server/luna-ls-worker \
  SDK/Luna
cd vscode && npm test
```

The stdlib session opens six modules, injects an unclosed comment into one buffer and checks that the server stays available. Large imports may report `analysis.limited` and keep lexical navigation. Use a full compiler check when you need complete semantics for a heavy file.
