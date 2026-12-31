/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Core.Session;
import Core.FunctionPrefix;

export namespace luna
{
    struct ModuleImage
    {
        using K = lex::Kind;

        // The parser has already identified token boundaries. Compact in
        // place from left to right, never writing ahead of the read cursor.
        // Retain record definitions for layout and inline member lookup.
        auto Pack(Session& session, unsigned begin, unsigned& size) noexcept -> bool
        {
            auto columns = session.analyzer.syntax.syntax.forest.columns;
            unsigned first = session.originCount;
            unsigned definitions = session.definitionCount;
            session.interfaceBytes = 0;
            unsigned out = begin;
            unsigned depth = 0;
            unsigned scan = begin;
            unsigned line = 1;
            unsigned start = begin;
            unsigned function = parse::none;
            bool record = false;
            bool declaration = true;
            bool skipping = false;
            unsigned templateEnd = 0;
            bool exportedTemplate = false;
            const auto& tree = session.analyzer.syntax.tree;
            for (unsigned i = 1; i < columns.size(); ++i)
            {
                unsigned from = columns[i - 1].next_begin;
                if (from < begin) continue;
                auto token = columns[i].token;
                unsigned end = columns[i].previous_end;
                if (end > size || from >= end) return false;
                // A requires-expression can contain braces before the
                // function even starts. Only the AST knows the full extent.
                if (!depth && from >= templateEnd && token == K::KwTemplate)
                {
                    auto pattern = tree.Locate(from, ast::NodeKind::TemplateDeclaration);
                    if (pattern.id != ast::invalid && pattern.begin == from)
                    {
                        templateEnd = from + tree.nodes[pattern.id].width;
                        exportedTemplate = (session.exports[from / 64] & (1ull << (from % 64))) != 0;
                    }
                }
                if (declaration)
                {
                    function = parse::none;
                    record = token == K::KwStruct || token == K::KwClass;
                    declaration = false;
                }
                bool body = from >= templateEnd && !depth && !record && function != parse::none && token == K::LeftBrace;
                if (token == K::LeftBrace) ++depth;
                if (token == K::RightBrace)
                {
                    if (!depth) return false;
                    --depth;
                }
                if (!depth && (token == K::Semicolon || token == K::RightBrace)) declaration = true;
                if (skipping)
                {
                    if (!depth) skipping = false;
                    continue;
                }
                while (scan < from)
                {
                    if (session.source[scan++] == '\n')
                    {
                        ++line;
                        start = scan;
                    }
                }
                bool published = (session.exports[from / 64] & (1ull << (from % 64))) != 0;
                if (from < templateEnd) published = exportedTemplate;
                if (out > begin && columns[i - 1].previous_end < from) session.source[out++] = ' ';
                if (session.originCount >= sizeof(session.origins) / sizeof(session.origins[0])) return false;
                if (end - from > 65535) return false;
                auto& packed = session.tokens[session.originCount];
                packed.kind = body ? K::Semicolon : token;
                // Solver choices are dead after lowering. Reuse this
                // storage to translate physical declaration offsets.
                session.choices[session.originCount] = from;
                packed.length = static_cast<unsigned short>(body ? 1u : end - from);
                session.origins[session.originCount++] = diag::TokenOrigin{out, line, from - start + 1};
                auto bit = 1ull << (out % 64);
                if (published) session.exports[out / 64] |= bit;
                else session.exports[out / 64] &= ~bit;
                if (from >= templateEnd && !depth && !record && function == parse::none && token == K::Identifier
                    && i + 1 < columns.size() && columns[i + 1].token == K::LeftParen)
                {
                    function = out;
                }
                if (body)
                {
                    if (session.definitionCount == sizeof(session.definitions) / sizeof(session.definitions[0]))
                        return false;
                    session.definitions[session.definitionCount++] = function;
                    session.source[out++] = ';';
                    skipping = true;
                }
                else for (unsigned j = from; j < end; ++j) session.source[out++] = session.source[j];
            }
            if (depth || skipping || out > Session::interfaceLimit) return false;
            // Subsequent source files reuse the discarded tail. No export
            // bit from a previous body may survive in their private ranges.
            for (unsigned i = out; i < size; ++i) session.exports[i / 64] &= ~(1ull << (i % 64));
            size = out;
            FunctionPrefix functions{};
            if (!templateEnd && functions.Capture(session, first, definitions)) return true;
            return Commit(session, first, size);
        }

        auto Commit(Session& session, unsigned first, unsigned size) noexcept -> bool
        {
            if (first == session.originCount) return true;
            if (session.retained.symbols)
            {
                // A declaration outside the compact format needs the
                // complete chart. Rebuild it once from the packed tokens.
                session.retained = sema::Interface{};
                first = 0;
            }
            // The full parser columns are dead now. Commit only the new
            // declaration tokens to the shared forest, without an EOF.
            if (!first)
            {
                parse::Storage storage{};
                storage.Bind(session.positions, session.states, session.alternatives);
                session.prefix = parse::Chart(storage, lex::Options{});
                if (!session.prefix.Reset(parse::tables::translation_unit)) return false;
            }
            auto source = written(buffer(session.source), size);
            for (unsigned i = first; i < session.originCount; ++i)
            {
                lex::Token token{};
                token.type = session.tokens[i].kind;
                token.begin = session.origins[i].position;
                token.end = token.begin + session.tokens[i].length;
                if (!session.prefix.Push(token, source)) return false;
            }
            return session.prefix.Accepts();
        }
    };
}
