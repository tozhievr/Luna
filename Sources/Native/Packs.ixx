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
            if (pattern.Packs[i]) offset += static_cast<Id>(keys[i]);
        return offset;
    }

    auto BindPack(Workspace& w, const Pattern& pattern, Word* keys, Id slot,
        const Word* values, Id count) noexcept -> bool
    {
        Id offset = PackOffset(pattern, keys, slot);
        Id end = PackOffset(pattern, keys, pattern.Count);
        if (keys[slot])
        {
            if (keys[slot] != count) return false;
            for (Id i = 0; i < count; ++i)
                if (values[i] != keys[offset + i]) return false;
            return true;
        }
        if (count > GenericLimit || end > GenericLimit - count)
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
}
