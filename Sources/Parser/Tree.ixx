/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Parser.Conditions;

export namespace luna::parse
{
    // Replay only the selected branch. Dotted prefixes are transparent.
    // The visitor can build a tree or stream nodes directly to a consumer.
    template <class Visitor>
    auto Visit(const Forest& forest, const Decision& decision, slice<Index> stack, Visitor& visitor) -> bool
    {
        if (decision.state != Resolution::Unique || forest.root >= forest.states.size() || stack.empty()
            || decision.choices.size() != forest.states.size()) return false;
        Index depth = 1;
        stack[0] = forest.root * 4;
        while (depth)
        {
            Index frame = stack[depth - 1];
            Index id = frame / 4;
            Index stage = frame % 4;
            if (id >= forest.states.size()) return false;
            Index edge = decision.choices[id];
            if (edge >= forest.alternatives.size()) return false;
            const auto& alt = forest.alternatives[edge];
            const auto& item = forest.states[id];
            if (!stage)
            {
                Index member = item.first;
                while (member != none && member != edge) member = forest.alternatives[member].next;
                if (member == none) return false;
            }
            bool complete = item.Next() == none;
            if (stage == 0 && complete)
                visitor.Enter(alt.rule, tables::node_kind[alt.rule], forest.GetRange(id));
            if (stage == 2)
            {
                if (complete) visitor.Leave(alt.rule);
                --depth;
                continue;
            }
            ++stack[depth - 1];
            Index child = stage == 0 ? alt.left : alt.right;
            if (child != none)
            {
                if (depth >= stack.size() || depth >= forest.states.size()) return false;
                stack[depth++] = child * 4;
            }
            else if (stage == 1 && tables::offset[alt.rule] != tables::offset[alt.rule + 1])
            {
                Index offset = complete ? tables::offset[alt.rule + 1] : tables::offset[alt.rule] + item.dot;
                visitor.GetToken(tables::rhs[offset - 1], forest.GetTerminal(id, edge));
            }
        }
        return true;
    }
}
