/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Reflection;

export namespace luna::native
{
    // An instance starts with one slot per parameter. A pack slot holds
    // its length. All elements follow that header in parameter order.
    auto PackOffset(const Pattern& pattern, const Word* keys, Id slot) noexcept -> Id
    {
        Id offset = pattern.Count;
        for (Id i = 0; i < slot; ++i)
        {
            if (!pattern.Packs[i]) continue;
            if (keys[i] > KeyLimit - offset) return KeyLimit + 1;
            offset += static_cast<Id>(keys[i]);
        }
        return offset;
    }

    auto BindPack(Workspace& w, const Pattern& pattern, Word* keys, Id slot,
        const Word* values, Id count) noexcept -> bool
    {
        Id offset = PackOffset(pattern, keys, slot);
        Id end = PackOffset(pattern, keys, pattern.Count);
        if (end > KeyLimit) return Limit(w, "partial specialization arguments exceed storage");
        if (keys[slot])
        {
            if (keys[slot] != count) return false;
            for (Id i = 0; i < count; ++i)
                if (values[i] != keys[offset + i]) return false;
            return true;
        }
        if (count > KeyLimit || end > KeyLimit - count)
            return Limit(w, "partial specialization arguments exceed storage");
        for (Id i = end; i > offset; --i) keys[i + count - 1] = keys[i - 1];
        keys[slot] = count;
        for (Id i = 0; i < count; ++i) keys[offset + i] = values[i];
        return true;
    }

    auto TemplateSlot(const Pattern& pattern, Id name) noexcept -> Id
    {
        if (name)
            for (Id i = 0; i < pattern.Count; ++i)
                if (pattern.Names[i] == name) return i;
        return pattern.Count;
    }

    // Locate a nested template-id whose final argument is a pack. Leave
    // ordinary template-ids to the more general substitution machinery.
    auto PackedPattern(Workspace& w) noexcept -> Id
    {
        Id at = w.Position;
        if (w.Stream[at].Kind == Qualify) ++at;
        while (w.Stream[at].Kind == Identifier && w.Stream[at + 1].Kind == Qualify) at += 2;
        if (w.Stream[at].Kind != Identifier || w.Stream[at + 1].Kind != '<') return 0;
        for (Id token = at + 2; token < w.Tokens; ++token)
        {
            Id op = w.Stream[token].Kind;
            if (op == Dots && (w.Stream[token + 1].Kind == '>' ||
                w.Stream[token + 1].Kind == ShiftRight)) return at;
            if (op != Identifier && op != ',') break;
        }
        return 0;
    }

    // Only an ellipsis at the outer argument level belongs to this
    // pack. An inner template-id may expand an unrelated pack of its own.
    auto ArgumentExpansion(Workspace& w, bool bases = false) noexcept -> Id
    {
        Id depth = 0;
        for (Id at = w.Position; at <= w.Tokens; ++at)
        {
            Id op = w.Stream[at].Kind;
            if (!op || op == ';' || op == ')' || op == '}') break;
            if (!depth && (op == ',' || (bases && op == '{'))) break;
            if (!depth && op == Dots && w.Stream[at + 1].Kind != '[') return at;
            if (op == '(' || op == '[' || op == '{') at = w.Stream[at].Link;
            else if (op == '<') ++depth;
            else if (op == '>' || op == ShiftRight)
            {
                Id amount = op == ShiftRight ? 2 : 1;
                if (depth < amount) break;
                depth -= amount;
            }
        }
        return 0;
    }

    // Match an explicitly selected prefix such as Base<I,T> against
    // each direct and indirect base, and deduce the remaining parameter.
    auto BaseArgument(Workspace& w, Id type, Id start, const Pattern& pattern,
        const Word* keys, Id wanted, Id& matches) noexcept -> Word
    {
        const auto& shape = w.Shapes[type];
        if (shape.Kind != RecordType) return 0;
        const auto& instance = w.Instances[shape.Generic];
        const auto& model = w.Patterns[instance.PatternId];
        if (shape.Generic && w.Names[model.SymbolId].Name == w.Stream[start].Link)
        {
            Id at = start + 2;
            for (Id part = 0; part < model.Count && at < w.Tokens; ++part)
            {
                Id slot = TemplateSlot(pattern, w.Stream[at].Link);
                if (slot == wanted)
                {
                    ++matches;
                    return instance.Keys[part];
                }
                if (slot >= wanted || instance.Keys[part] != keys[slot] ||
                    w.Stream[at + 1].Kind != ',') break;
                at += 2;
            }
        }
        Word value = shape.Base ? BaseArgument(w, shape.Base, start, pattern, keys, wanted, matches) : 0;
        for (Id id = shape.First; id && (w.Names[id].Flags & SecondaryBase); id = w.Names[id].Member)
        {
            Id prior = matches;
            Word found = BaseArgument(w, w.Names[id].TypeId, start, pattern, keys, wanted, matches);
            if (matches != prior) value = found;
        }
        return value;
    }
}
