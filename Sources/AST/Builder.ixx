/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import AST.Store;
export import Parser.Tree;

export namespace luna::ast
{
    auto GetRole(NodeKind kind) noexcept -> Role
    {
        switch (kind)
        {
            case NodeKind::Token: return Role::Token;
            case NodeKind::TypeId: return Role::Type;
            case NodeKind::TypeSpecifier: return Role::Specifier;
            case NodeKind::Declarator: return Role::Declarator;
            case NodeKind::ParameterDeclaration: return Role::Parameter;
            case NodeKind::TemplateArgument: return Role::TemplateArgument;
            case NodeKind::Attribute: return Role::Attribute;
            case NodeKind::ConstraintExpression: return Role::Constraint;
            case NodeKind::Initializer: return Role::Initializer;
            case NodeKind::IdentifierName:
            case NodeKind::NamespaceName:
            case NodeKind::TypeName: return Role::Name;
            case NodeKind::CompoundStatement:
            case NodeKind::FunctionBody: return Role::Body;
            default: return Role::Item;
        }
    }

    struct Frame
    {
        Node node;
        unsigned mark = 0;
    };

    struct Builder
    {
        Store store;
        slice<Frame> frames;
        slice<Edge> pending;
        unsigned depth = 0;
        unsigned count = 0;
        Cursor root;

        template <class F, class E>
        auto Bind(F& stack, E& children) noexcept -> void
        {
            frames.bind(stack);
            pending.bind(children);
        }

        auto Attach(Node node, slice<Edge> children) noexcept -> void
        {
            auto id = store.Insert(node, children);
            if (id == invalid) return;
            if (!depth)
            {
                root.id = id;
                root.begin = node.begin;
                return;
            }
            if (count >= pending.size())
            {
                store.status = Status::Scratch;
                return;
            }
            auto& e = pending[count++];
            e.child = id;
            e.offset = node.begin - frames[depth - 1].node.begin;
            e.role = GetRole(node.kind);
        }

        auto Enter(unsigned rule, unsigned kind, parse::Range range) noexcept -> void
        {
            if (store.status != Status::Ok || (!kind && depth)) return;
            if (depth >= frames.size())
            {
                store.status = Status::Scratch;
                return;
            }
            auto& f = frames[depth];
            f.mark = count;
            f.node.kind = kind ? static_cast<NodeKind>(kind) : NodeKind::SyntaxList;
            f.node.rule = rule;
            f.node.symbol = parse::tables::lhs[rule];
            f.node.begin = static_cast<unsigned>(range.begin);
            f.node.width = static_cast<unsigned>(range.end - range.begin);
            if (depth && !f.node.width && f.node.begin < frames[depth - 1].node.begin)
                f.node.begin = frames[depth - 1].node.begin;
            ++depth;
        }

        auto GetToken(unsigned symbol, parse::Range range) noexcept -> void
        {
            if (store.status != Status::Ok) return;
            Node n{};
            n.kind = NodeKind::Token;
            n.symbol = symbol;
            n.begin = static_cast<unsigned>(range.begin);
            n.width = static_cast<unsigned>(range.end - range.begin);
            Attach(n, slice<Edge>{});
        }

        auto Leave(unsigned rule) noexcept -> void
        {
            if (store.status != Status::Ok || !depth || frames[depth - 1].node.rule != rule) return;
            const auto& f = frames[--depth];
            // Each left-recursive declaration or enumerator list describes siblings, not
            // nested scopes. Keep its edges pending for the outer list.
            // The shared source origin preserves every child offset.
            if (depth && (f.node.kind == NodeKind::DeclarationSeq || f.node.kind == NodeKind::EnumeratorList)
                && frames[depth - 1].node.kind == f.node.kind
                && frames[depth - 1].node.begin == f.node.begin
                && frames[depth - 1].mark == f.mark) return;
            auto children = pending.sub(f.mark, count - f.mark);
            count = f.mark;
            Attach(f.node, children);
        }

        auto Build(const parse::Forest& forest, const parse::Decision& decision,
                   slice<unsigned> stack) noexcept -> Tree
        {
            Tree result{};
            if (decision.state != parse::Resolution::Unique)
            {
                if (decision.state == parse::Resolution::Ambiguous || decision.state == parse::Resolution::Pending)
                    result.status = Status::Pending;
                return result;
            }
            if (forest.root >= forest.states.size() || forest.GetRange(forest.root).end > store.source.size()
                || store.source.size() >= invalid) return result;
            unsigned mark = store.size;
            depth = 0;
            count = 0;
            root.id = invalid;
            store.status = Status::Ok;
            if (!parse::Visit(forest, decision, stack, *this) || store.status != Status::Ok
                || depth || root.id == invalid)
            {
                result.status = store.status == Status::Ok ? Status::Invalid : store.status;
                store.Rollback(mark);
                return result;
            }
            return store.GetSnapshot(root);
        }
    };
}
