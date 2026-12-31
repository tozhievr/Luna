/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Core.Emitter;
import Core.ModuleImage;
import Core.ModuleCache;
import Skarn.Reader;
import Lexer.Lexer;

export namespace luna
{
    struct Modules
    {
        using K = lex::Kind;

        struct Unit
        {
            Text name;
            Text source;
            unsigned cursor;
            unsigned parent;
            unsigned offset;
            bool complete;
            bool reexport = false;
            ModuleSet visible;
            ModuleSet published;
            ModuleSet dependencies;

            // An ordinary edge contributes to this file only. A public
            // edge also contributes to the interface seen by importers.
            auto Import(const Unit& dependency, bool forward) noexcept -> void
            {
                dependencies.Merge(dependency.dependencies);
                visible.Merge(dependency.published);
                if (forward) published.Merge(dependency.published);
            }
        };

        ModuleCache cache;
        Unit units[Session::moduleLimit];
        // Only ancestors still being visited need their original bytes.
        char active[WorkspaceBudget::activeBytes];
        char path[4096];
        unsigned prefix = 0;
        unsigned length = 0;
        unsigned count = 0;
        unsigned used = 0;
        unsigned names = 0;
        unsigned size = 0;
        unsigned lines = 0;

        // The parser only needs byte offsets here. Advance past trivia
        // with the same scanner that handles comments and literals.
        auto Next(Unit& unit) -> lex::Token
        {
            lex::Options options{};
            lex::Token token{};
            for (;;)
            {
                token = lex::Token{};
                token.begin = unit.cursor;
                bool skip = lex::Scan(unit.source, options, token);
                if (token.type == K::EndOfFile) return token;
                if (token.end <= unit.cursor || token.end > unit.source.size())
                {
                    token.type = K::Invalid;
                    return token;
                }
                unit.cursor = token.end;
                if (!skip || token.code != lex::Code::Unknown) return token;
            }
        }

        auto Path(Unit& unit) -> bool
        {
            length = prefix;
            for (;;)
            {
                auto part = Next(unit);
                if (part.type != K::Identifier || part.begin == part.end) return false;
                for (unsigned i = part.begin; i < part.end; ++i)
                {
                    char c = unit.source[i];
                    if (length >= sizeof(path) - 5 || (!skarn::Letter(c) && !skarn::Digit(c))) return false;
                    path[length++] = c;
                }
                auto separator = Next(unit);
                if (separator.type == K::Semicolon) break;
                if (separator.type != K::Dot || length >= sizeof(path) - 5) return false;
                path[length++] = '/';
            }
            auto extension = text(".ixx");
            for (unsigned i = 0; i < extension.size(); ++i) path[length++] = extension[i];
            path[length] = 0;
            return true;
        }

        auto Register(Session& session, Unit& unit) -> int
        {
            if (session.fileCount)
            {
                if (size == sizeof(session.source)) return 3;
                session.source[size++] = '\n';
                ++lines;
            }
            if (unit.source.size() > sizeof(session.source) - size) return 3;
            unit.dependencies.Include(session.fileCount);
            unit.published.Include(session.fileCount);
            session.modules[session.fileCount] = ModuleScope{size, unit.visible};
            session.files[session.fileCount++] = diag::SourceFile{unit.name, size, lines};
            unit.complete = true;
            return 0;
        }

        // Preserve byte offsets while removing export markers. Only
        // declaration tokens in an exported definition cross file boundaries.
        auto Append(Session& session, Unit& unit, bool root) -> int
        {
            unsigned begin = unit.cursor;
            if (!root)
            {
                unsigned depth = 0;
                bool declaration = true;
                bool published = false;
                for (;;)
                {
                    auto token = Next(unit);
                    if (token.type == K::EndOfFile) break;
                    if (token.type == K::Invalid) return 1;
                    if (!depth && declaration && token.type != K::Semicolon)
                    {
                        published = token.type == K::KwExport;
                        declaration = false;
                        if (published)
                        {
                            for (unsigned i = token.begin; i < token.end; ++i)
                                active[unit.offset + i] = ' ';
                            continue;
                        }
                    }
                    if (published)
                    {
                        auto point = size + token.begin;
                        session.exports[point / 64] |= 1ull << (point % 64);
                    }
                    if (token.type == K::LeftBrace) ++depth;
                    if (token.type == K::RightBrace)
                    {
                        if (!depth) return 1;
                        --depth;
                    }
                    if (!depth && (token.type == K::Semicolon || token.type == K::RightBrace))
                        declaration = true;
                }
                if (depth || !declaration) return 1;
            }
            // Blank the import prefix in place so byte columns and lines
            // within the original file remain valid for diagnostics.
            for (unsigned i = 0; i < unit.source.size(); ++i)
            {
                char c = unit.source[i];
                if (c == '\n') ++lines;
                else if (i < begin && c != '\r') c = ' ';
                session.source[size++] = c;
            }
            return 0;
        }

        // Complete a dependency before resuming its parent. The graph
        // keeps the interface, never an AST or a body for each sibling.
        template <class Reader, class Sink>
        auto Prepare(Session& session, Text file, unsigned& bytes, Reader& read,
                     Sink& report, Emitter& emitter, bool generate) -> int
        {
            session.originCount = 0;
            session.retained = sema::Interface{};
            session.definitionCount = 0;
            emitter.started = false;
            emitter.index = bridge::ImportIndex{};
            session.fileCount = 0;
            session.pathBytes = 0;
            lines = 0;
            count = 1;
            size = 0;
            used = bytes;
            names = 0;
            prefix = 0;

            for (unsigned i = 0; i < file.size(); ++i)
                if (file[i] == '/') prefix = i + 1;
            if (prefix >= sizeof(path)) return 3;
            for (unsigned i = 0; i < prefix; ++i) path[i] = file[i];
            unsigned current = 0;
            units[0] = Unit{file, written(buffer(session.source), bytes), 0, 0, 0, false};
            for (;;)
            {
                auto& unit = units[current];
                unsigned start = unit.cursor;
                auto token = Next(unit);
                bool exported = token.type == K::KwExport;
                if (exported) token = Next(unit);
                if (token.type != K::Identifier
                    || !skarn::Equal(unit.source.sub(token.begin, token.end - token.begin), text("import")))
                {
                    if (!current && !start) return 0;
                    unit.cursor = start;
                    bool caching = current && generate && cache.directory;
                    if (caching) cache.Start(unit.name, unit.source, unit.visible,
                        unit.dependencies, session, emitter);
                    int status = Register(session, unit);
                    unsigned begin = size;
                    int hit = 0;
                    if (!status && caching && unit.source.size())
                    {
                        // Validate against the raw extent, but materialize
                        // only the interface when the cached code matches.
                        unsigned end = begin + unit.source.size();
                        hit = cache.Load(read, session, emitter, begin, end);
                        if (hit > 0) size = end;
                    }
                    if (!status && !hit) status = Append(session, unit, !current);
                    if (status)
                    {
                        report(text("invalid or oversized module: "));
                        report(unit.name);
                        report(text("\n"));
                        return status;
                    }
                    if (!current) break;
                    session.pathBytes = names;
                    if (hit < 0)
                    {
                        report(text("module cache replay failed\n"));
                        return 3;
                    }
                    if (!hit && size > begin)
                    {
                        status = session.Analyze(size, unit.name, report);
                        if (!status && generate)
                        {
                            status = emitter.Emit(session, report, true, Text{}, true);
                            if (status)
                            {
                                report(text("while lowering import "));
                                report(unit.name);
                                report(text("\n"));
                            }
                        }
                        if (status) return status;
                        ModuleImage image{};
                        if (!image.Pack(session, begin, size))
                        {
                            report(text("module interface capacity exceeded\n"));
                            return 3;
                        }
                        if (caching) cache.Save(read, session, emitter, begin, size);
                    }
                    if (caching) cache.Advance(session, emitter, begin, size);
                    lines = session.fileCount - 1;
                    used = unit.offset;
                    unit.source = Text{};
                    units[unit.parent].Import(unit, unit.reexport);
                    current = unit.parent;
                    continue;
                }
                if (!current && !start)
                {
                    for (unsigned i = 0; i < sizeof(session.exports) / sizeof(session.exports[0]); ++i)
                        session.exports[i] = 0;
                    for (unsigned i = 0; i < bytes; ++i) active[i] = session.source[i];
                    unit.source = written(buffer(active), bytes);
                }
                if (!Path(unit))
                {
                    report(text("invalid module path in "));
                    report(unit.name);
                    report(text("\n"));
                    return 1;
                }
                auto name = written(buffer(path), length).sub(prefix, length - prefix);
                if (skarn::Equal(name, text("std/utility.ixx")))
                {
                    unit.visible.utility = true;
                    if (exported) unit.published.utility = true;
                    continue;
                }
                unsigned id = 1;
                while (id < count && !skarn::Equal(name, units[id].name)) ++id;
                if (id < count)
                {
                    if (units[id].complete)
                    {
                        unit.Import(units[id], exported);
                        continue;
                    }
                    report(text("cyclic import: "));
                    report(unit.name);
                    report(text(" -> "));
                    report(name);
                    report(text("\n"));
                    return 1;
                }
                if (count == sizeof(units) / sizeof(Unit) || name.size() > sizeof(session.scratch) / 2 - names)
                {
                    report(text("module graph capacity exceeded\n"));
                    return 3;
                }
                unsigned n = 0;
                unsigned room = sizeof(active) - used;
                if (room > WorkspaceBudget::moduleBytes) room = WorkspaceBudget::moduleBytes;
                int status = read(path, length, active + used, room, n);
                if (status)
                {
                    if (status == 3 && room < WorkspaceBudget::moduleBytes) report(text("active import path capacity exceeded: "));
                    else report(status == 3 ? text("module input capacity exceeded: ") : text("cannot read module: "));
                    report(written(buffer(path), length));
                    report(text("\n"));
                    return status;
                }
                for (unsigned i = 0; i < name.size(); ++i) session.scratch[names + i] = name[i];
                names += name.size();
                auto saved = written(buffer(session.scratch), names).sub(names - name.size(), name.size());
                used += n;
                auto source = written(buffer(active), used).sub(used - n, n);
                units[count] = Unit{saved, source, 0, current, used - n, false, exported};
                current = count++;
            }
            session.pathBytes = names;
            bytes = size;
            return 0;
        }
    };
}
