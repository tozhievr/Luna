# Host analysis frontend

The Luna language server analyses documents with this host frontend. Native Luna in `Sources/` remains the self-hosted compiler. The language server is built with Clang, CMake and libstdc++ because it needs the wider C++26/29 checker, LunaLint and the isolated worker process.

Modules follow the same file-based layout as Native Luna: `Host/Lexer/Types.cppm` is `Lexer.Types`, `Host/Sema.cppm` is `Sema`, and `Cppls/Nav.cppm` is `Nav`.

Build from the repository root:

```sh
python3 Tools/language_server.py build
```
