/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Core.Session;
export import Bridge.TranslationUnit;
export import Bridge.ImportIndex;
export import Codegen.Elf;
export import Codegen.Vela;

export namespace luna
{
    struct Emitter
    {
        bridge::TranslationUnit unit;
        bridge::ImportIndex index;
        skarn::Function function;
        skarn::LowerDriver driver;
        skarn::ElfObject object;
        skarn::VelaProgram program;
        unsigned values[16384];
        unsigned size = 0;

        bool started = false;

        // Retain the code and relocation lists across module passes.
        // Only the root may resolve symbols and publish a Vela image.
        template <class Sink>
        auto Emit(Session& session, Sink& diagnostics, bool vela, Text appId, bool dependency = false) -> int
        {
            size = 0;
            unit.body.cursor.expression.ids.bind(values);
            unit.body.cursor.expression.storage.tags.visibility = session.analyzer.expressions.store.visibility;
            skarn::Writer writer{};
            writer.bytes.bind(session.output);
            auto status = skarn::Error::Ok;
            bool first = true;
            unit.dependency = dependency;
            unit.body.cursor.expression.semantics = &session.analyzer.expressions.store;
            unit.templates.unsupportedRecord = false;
            unit.templates.unsupportedType = false;
            for (unsigned i = 0; i < RecordTypes::capacity; ++i)
            {
                unit.templates.demanded[i] = false;
                unit.templates.emitted[i] = started && i < program.symbols.count && program.symbols.items[i].address;
            }
            unit.imports = slice<const parse::Column>{};
            unit.indexed = false;
            if (vela && session.retained.symbols)
            {
                auto& storage = unit.body.cursor.expression.storage;
                unsigned previous = index.signatures;
                unit.indexed = index.Extend(session, storage, program.symbols.count);
                if (unit.indexed)
                {
                    for (unsigned i = previous; i < index.signatures; ++i)
                        program.symbols.items[i].name = storage.tags.signatures[i].name;
                }
            }
            if (session.retained.symbols && !unit.indexed)
            {
                // Materialize token columns only on the full lowering path.
                for (unsigned i = 0; i < session.originCount; ++i)
                {
                    auto& column = session.positions[i];
                    column.next_begin = session.origins[i].position;
                    if (i)
                    {
                        column.token = session.tokens[i - 1].kind;
                        column.previous_end = session.origins[i - 1].position + session.tokens[i - 1].length;
                    }
                }
                // The boundary column serves as the final imported token
                // and as the starting position of the current syntax tree.
                unsigned last = session.originCount - 1;
                auto& boundary = session.positions[session.originCount];
                boundary.token = session.tokens[last].kind;
                boundary.previous_end = session.origins[last].position + session.tokens[last].length;
                unit.imports.bind(session.positions);
                unit.imports = unit.imports.sub(0, session.originCount
                    + session.analyzer.syntax.syntax.forest.columns.size());
            }
            auto& tags = unit.body.cursor.expression.storage.tags;
            tags.slots.Begin(started ? program.symbols.count : 0, unit.indexed ? tags.count : 0);
            unit.interfaceEnd = session.fileCount ? session.modules[session.fileCount - 1].begin : 0;
            if (vela && !started)
            {
                program.Begin(object.code, writer);
                started = true;
            }
            // Reuse one function arena for all definitions. Only symbol
            // locations and already encoded instructions survive each pass.
            do
            {
                status = unit.Lower(session.analyzer.syntax, function, vela, first);
                first = false;
                if (status != skarn::Error::Ok || unit.exhausted) break;
                if (vela)
                {
                    status = program.symbols.Bind(function, unit.prototype, unit.body.cursor.expression.storage.tags);
                    if (status != skarn::Error::Ok) break;
                    if (unit.prototype) continue;
                }
                status = driver.Prepare(function, skarn::Tier::T1);
                if (status != skarn::Error::Ok) break;
                status = vela ? program.Append(object.code, function, driver)
                              : object.Write(function, driver, writer);
            }
            while (vela && status == skarn::Error::Ok
                   && (unit.methods.index < unit.methods.count
                       || unit.templates.classes.index < unit.templates.classes.count
                       || unit.body.cursor.next < unit.body.cursor.columns.size()));
            if (vela && status == skarn::Error::Ok)
            {
                if (dependency) return 0;
                status = program.Resolve(object.code);
                if (status == skarn::Error::Ok)
                {
                    status = skarn::WriteVela(object.code, program, writer, appId);
                }
            }
            if (status == skarn::Error::Unsupported)
            {
                if (unit.templates.unsupportedRecord)
                {
                    diagnostics(text("unsupported Vela class specialization (expected int/bool type arguments)\n"));
                    return 2;
                }
                if (unit.templates.unsupportedType)
                {
                    diagnostics(text("Vela function templates currently require an int type argument\n"));
                    return 2;
                }
                if (vela && !program.symbols.problem.empty())
                {
                    diagnostics(program.symbols.problem);
                    diagnostics(program.symbols.offender);
                    diagnostics(text("\n"));
                    return 2;
                }
                if (dependency)
                {
                    diagnostics(text("unsupported Vela module definition\n"));
                    // Prefix declarations may be replayed from another file.
                    // Resolve the original offset before the session is reused.
                    auto point = unit.namespacePoint;
                    if (point < session.analyzer.syntax.tree.source.size() && session.fileCount)
                    {
                        unsigned i = session.fileCount - 1;
                        while (i && session.files[i].begin > point) --i;
                        auto& file = session.files[i];
                        unsigned line = 1;
                        unsigned column = 1;
                        for (unsigned j = file.begin; j < point; ++j)
                        {
                            if (session.source[j] == '\n')
                            {
                                ++line;
                                column = 1;
                            }
                            else ++column;
                        }
                        diag::TextSink sink{};
                        sink.buffer.bind(session.messages);
                        sink.Escaped(file.name);
                        sink.Put(':');
                        sink.Number(line);
                        sink.Put(':');
                        sink.Number(column);
                        sink.Escaped(text(": unsupported namespace declaration"));
                        sink.Put('\n');
                        diagnostics(written(buffer(session.messages), sink.used));
                    }
                    return 2;
                }
                diagnostics(vela ? text("expected int main() and supported integer helpers\n")
                                 : text("unsupported function for x86-64 LP64 lowering\n"));
                return 2;
            }
            if (status == skarn::Error::Limit || writer.full)
            {
                diagnostics(text("code generation capacity exceeded\n"));
                return 3;
            }
            if (status != skarn::Error::Ok)
            {
                diagnostics(text("Skarn could not encode the function\n"));
                return 5;
            }
            size = writer.size;
            return 0;
        }
    };
}
