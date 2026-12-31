export module light.ast;
export import light.ast.catalog;
export import light.ast.source;
export import light.ast.types;
export import light.ast.store;
export import light.ast.document;
export import light.ast.builder;
export import light.ast.packet;
export import light.ast.deferred;

export import light.ast.diagnostics;

export import light.ast.streaming;
export import light.ast.streaming.lexer;
export import light.ast.streaming.packet;
export import light.ast.streaming.diagnostics;
export import light.ast.scc;

// Default AST construction is streaming. Snapshot APIs are retained for IDE
// use.
export namespace light::ast
{
    using CompilationGraph = stream::CompilationGraph;
    using PartialNode      = stream::PartialNode;
}  // namespace light::ast
