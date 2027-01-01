export module AST;
export import AST.Catalog;
export import AST.Source;
export import AST.Types;
export import AST.Store;
export import AST.Document;
export import AST.Builder;
export import AST.Packet;
export import AST.Deferred;

export import AST.Diagnostics;

export import AST.Streaming;
export import AST.Streaming.Lexer;
export import AST.Streaming.Packet;
export import AST.Streaming.Diagnostics;
export import AST.Scc;

// Default AST construction is streaming. Snapshot APIs are retained for IDE
// use.
export namespace light::ast
{
    using CompilationGraph = stream::CompilationGraph;
    using PartialNode      = stream::PartialNode;
}  // namespace light::ast
