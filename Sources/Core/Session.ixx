/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Resolve;
import Core.WorkspaceBudget;
export import Semantics.Diagnostics;
export import Parser.Diagnostics;
export import Diagnostics.Text;

export namespace luna
{
    // The session owns all arenas. The AST and diagnostics borrow their
    // storage until the next call, so lowering can consume them in place.
    struct Session
    {
        // Imported token origins share the column arena with the current
        // module. Keep all three limits in sync when replaying interfaces.
        static constexpr unsigned tokenCapacity = 16384;
        parse::Column positions[tokenCapacity];
        parse::State states[262144];
        parse::Alternative alternatives[262144];
        unsigned choices[262144];
        unsigned queue[262144];
        unsigned evidence[262144];
        ast::Node nodes[2 * tokenCapacity];
        ast::Edge edges[4 * tokenCapacity];
        ast::Edge pending[4096];
        ast::Frame frames[4096];
        unsigned buckets[32749];

        // Imported records and function bodies can coexist in one session.
        sema::Scope scopes[WorkspaceBudget::scopes + WorkspaceBudget::signatures];
        sema::Declaration symbols[4096];
        sema::Signature signatures[WorkspaceBudget::signatures];
        sema::Reference references[8192];
        sema::Issue issues[256];
        sema::Alias aliases[WorkspaceBudget::scopes];
        sema::Analyzer analyzer;
        static constexpr unsigned moduleLimit = ModuleSet::limit;
        ModuleScope modules[moduleLimit];
        static constexpr unsigned sourceLimit = 65536;
        static constexpr unsigned interfaceLimit = WorkspaceBudget::moduleBytes;
        unsigned long long exports[(WorkspaceBudget::moduleBytes + interfaceLimit) / 64];
        struct InterfaceToken
        {
            lex::Kind kind;
            unsigned short length;
        };

        parse::Chart prefix{parse::Storage{}, lex::Options{}};
        InterfaceToken tokens[tokenCapacity];
        diag::TokenOrigin origins[tokenCapacity];
        unsigned originCount = 0;
        sema::Interface retained;
        unsigned interfaceBytes = 0;

        unsigned definitions[WorkspaceBudget::signatures];
        unsigned definitionCount = 0;
        diag::SourceFile files[moduleLimit];
        unsigned fileCount = 0;
        unsigned pathBytes = 0;
        char source[WorkspaceBudget::moduleBytes + interfaceLimit];
        char scratch[65536];
        // Unlinked code can include definitions discarded during layout.
        char output[WorkspaceBudget::codeBytes];
        char messages[131072];

        // Module names use the first half. After diagnostics the second
        // half is free for a pointer-free declaration stream.
        auto InterfaceBuffer() noexcept -> Buffer
        {
            return buffer(scratch).sub(sizeof(scratch) / 2, sizeof(scratch) / 2);
        }

        auto Lookup() noexcept -> Visibility
        {
            Visibility visibility{};
            visibility.scopes.bind(modules);
            visibility.scopes = visibility.scopes.sub(0, fileCount);
            visibility.exports.bind(exports);
            visibility.definitions.bind(definitions);
            visibility.definitions = visibility.definitions.sub(0, definitionCount);
            return visibility;
        }

        template <class Sink>
        auto Analyze(unsigned n, Text file, Sink& sinkOutput) -> int
        {
            auto input = written(buffer(source), n);
            ast::Frontend front{};
            front.storage.Bind(positions, states, alternatives);
            front.solver.Bind(choices, queue, evidence);
            front.builder.Bind(frames, pending);
            front.builder.store.Bind(input, nodes, edges, buckets);
            auto& store = analyzer.expressions.store;
            store.visibility = Lookup();
            store.Bind(scopes, symbols, signatures, references, issues);
            analyzer.facts.aliases.bind(aliases);
            lex::Options options{};
            auto status = sema::Status::Valid;
            if (originCount)
            {
                const auto& part = files[fileCount - 1];
                if (retained.symbols)
                {
                    // Keep the compact token columns available to lowering.
                    // The parser and AST builder see only the incoming file.
                    auto& columns = front.storage.columns;
                    if (originCount >= columns.size()) return 3;
                    columns = columns.sub(originCount, columns.size() - originCount);
                    status = analyzer.Run(front, options, 1000000, nullptr, part.begin,
                                          part.precedingLines, &retained);
                }
                else status = analyzer.Run(front, options, 1000000, &prefix, part.begin, part.precedingLines);
            }
            else status = analyzer.Run(front, options);
            diag::Broker broker{};
            diag::TextSink sink{};
            sink.buffer.bind(messages);
            sink.origins.bind(origins);
            sink.origins = sink.origins.sub(0, originCount);
            sink.files.bind(files);
            sink.files = sink.files.sub(0, fileCount);
            auto temporary = buffer(scratch).sub(pathBytes, sizeof(scratch) - pathBytes);

            auto language = diag::Language::English;
            if (status == sema::Status::Limit)
            {
                sinkOutput(file);
                auto resource = analyzer.syntax.syntax.resource;
                if (resource == parse::Resource::Columns) sinkOutput(text(": analysis limit exceeded, parser token columns exhausted\n"));
                else if (resource == parse::Resource::States) sinkOutput(text(": analysis limit exceeded, parser states exhausted\n"));
                else if (resource == parse::Resource::Alternatives) sinkOutput(text(": analysis limit exceeded, parser alternatives exhausted\n"));
                else if (resource == parse::Resource::Steps) sinkOutput(text(": analysis limit exceeded, parser step budget exhausted\n"));
                else if (analyzer.syntax.decision.state == parse::Resolution::Limit)
                    sinkOutput(text(": analysis limit exceeded, grammar resolution budget exhausted\n"));
                else if (analyzer.syntax.tree.status == ast::Status::Nodes)
                    sinkOutput(text(": analysis limit exceeded, AST nodes exhausted\n"));
                else if (analyzer.syntax.tree.status == ast::Status::Edges)
                    sinkOutput(text(": analysis limit exceeded, AST edges exhausted\n"));
                else if (analyzer.syntax.tree.status == ast::Status::Scratch)
                    sinkOutput(text(": analysis limit exceeded, AST scratch exhausted\n"));
                else if (analyzer.syntax.tree.status == ast::Status::Depth)
                    sinkOutput(text(": analysis limit exceeded, AST depth exhausted\n"));
                else if (!store.remaining)
                    sinkOutput(text(": analysis limit exceeded, semantic steps exhausted\n"));
                else if (store.scope_count == store.scopes.size())
                    sinkOutput(text(": analysis limit exceeded, semantic scopes exhausted\n"));
                else sinkOutput(text(": analysis limit exceeded\n"));
                return 3;
            }
            if (!analyzer.syntax.syntax.Accepted())
            {
                if (parse::Diagnose(analyzer.syntax.syntax, input, file, language, broker, temporary, sink)
                    != diag::Delivery::Emitted) return 4;
                sinkOutput(written(buffer(messages), sink.used));
                return 1;
            }
            for (unsigned i = 0; i < store.issue_count; ++i)
            {
                if (sema::Diagnose(store, i, input, file, language, broker, temporary, sink)
                    != diag::Delivery::Emitted) return 4;
                sinkOutput(written(buffer(messages), sink.used));
            }
            if (status == sema::Status::Valid) return 0;
            if (status == sema::Status::Invalid && store.issue_count) return 1;
            sinkOutput(file);
            sinkOutput(text(": "));
            if (status == sema::Status::Unsupported && store.stopped && !store.limitation.empty())
            {
                sinkOutput(text("unsupported semantics in "));
                sinkOutput(store.limitation);
                sinkOutput(text("\n"));
                return 2;
            }
            const auto& decision = analyzer.syntax.decision;
            const auto& forest = analyzer.syntax.syntax.forest;
            if (status == sema::Status::Pending && decision.node < forest.states.size())
            {
                const auto& state = forest.states[decision.node];
                auto range = forest.GetRange(decision.node);
                sinkOutput(decision.state == parse::Resolution::Ambiguous
                    ? text("ambiguous syntax in ") : text("unresolved syntax in "));
                sinkOutput(parse::Name(parse::tables::lhs[state.rule]));
                if (range.end > range.begin && range.end <= input.size())
                {
                    sinkOutput(text(" near "));
                    auto length = range.end - range.begin;
                    sinkOutput(input.sub(range.begin, length < 120 ? length : 120));
                }
                sinkOutput(text("\n"));
                return 2;
            }
            sinkOutput(status == sema::Status::Pending ? text("unresolved syntax\n") : text("unsupported semantics\n"));
            return 2;
        }
    };
}
