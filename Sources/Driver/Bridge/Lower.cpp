/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import Semantics.Resolve;
import Bridge.Expression;
import Skarn.Printer;
import Skarn.Verify;

using namespace luna;

extern "C" int getchar();
extern "C" int putchar(int c);

parse::Column positions[4096];
parse::State states[65536];
parse::Alternative alternatives[65536];
unsigned choices[65536];
unsigned queue[65536];
unsigned evidence[65536];
ast::Node nodes[16384];
ast::Edge edges[32768];
ast::Edge pending[4096];
ast::Frame frames[4096];
unsigned buckets[16381];
unsigned ids[16384];
char source[65536];
char output[1048576];
Text parameters[skarn::signature_limit];
skarn::Function function;
skarn::Analysis analysis;

sema::Expressions checker;
sema::Scope scopes[1];
sema::Declaration bindings[skarn::signature_limit];
sema::Reference references[4096];
sema::Issue issues[16];

auto Check(const ast::Tree& tree, unsigned count, sema::Type type) -> bool
{
    if (tree.nodes[tree.root.id].height > 512) return false;
    checker.tree = tree;
    auto& store = checker.store;
    store.scopes.bind(scopes);
    store.symbols.bind(bindings);
    store.references.bind(references);
    store.issues.bind(issues);
    store.Reset();
    if (!store.Enter(0, tree.source.size())) return false;
    for (unsigned i = 0; i < count; ++i)
        if (sema::Declare(store, parameters[i], 0, type, sema::NameKind::Parameter) == sema::none) return false;
    auto value = checker.Evaluate(tree.root);
    return store.status == sema::Status::Valid && value.type >= sema::Type::Int && value.type <= sema::Type::ULongLong;
}

auto main() -> int
{
    int mode = getchar();
    unsigned n = 0;
    unsigned count = 0;
    unsigned start = 0;
    int c = getchar();
    while (c != 10)
    {
        if (c < 0 || c > 127 || n == sizeof(source)) return 1;
        if (c == ',')
        {
            if (n == start || count == skarn::signature_limit) return 1;
            parameters[count++] = written(buffer(source), n).sub(start, n - start);
            start = n;
        }
        else source[n++] = static_cast<char>(c);
        c = getchar();
    }
    if (start != n) return 1;
    while ((c = getchar()) != -1)
    {
        if (n == sizeof(source)) return 1;
        source[n++] = static_cast<char>(c);
    }
    auto input = written(buffer(source), n).sub(start, n - start);
    ast::Frontend front{};
    front.storage.Bind(positions, states, alternatives);
    front.solver.Bind(choices, queue, evidence);
    front.builder.Bind(frames, pending);
    front.builder.store.Bind(input, nodes, edges, buckets);
    lex::Options options{};
    sema::Facts facts{};
    facts.source = input;
    auto result = front.Analyze(options, facts, parse::tables::expression);
    if (!result.Complete()) return 2;
    if (!Check(result.tree, count, mode == 'u' ? sema::Type::ULong : sema::Type::Long)) return 3;
    bridge::Expression expression{};
    if (mode == 'u') expression.mode = bridge::Arithmetic::Unsigned64;
    expression.ids.bind(ids);
    slice<const Text> names;
    names.bind(parameters);
    if (expression.Lower(result.tree, names.sub(0, count), function) != skarn::Error::Ok) return 3;
    if (analysis.Verify(function) != skarn::Error::Ok) return 4;
    skarn::Writer writer{};
    writer.bytes.bind(output);
    writer.Print(function);
    if (writer.full) return 5;
    for (unsigned i = 0; i < writer.size; ++i) putchar(output[i]);
    return 0;
}
