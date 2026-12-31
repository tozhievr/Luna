/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Lifetime;

export namespace luna::native
{
    auto RuntimeType(Workspace& w, const char* name) noexcept -> Id
    {
        for (Id i = 1; i <= w.Types; ++i)
        {
            const auto& t = w.Shapes[i];
            if (t.Kind != RecordType || !t.Declaration) continue;
            const auto& symbol = w.Names[t.Declaration];
            if (!Is(w, symbol.Name, name)) continue;
            if (!Is(w, w.Regions[symbol.Scope].Owner, "__cxxabiv1")) continue;
            Complete(w, i);
            return i;
        }
        return Fail(w, "missing exception type information class");
    }

    // The runtime uses pointer identity for local types. Its single-base
    // matcher follows the third word for a public, non-virtual base.
    auto TypeDescriptor(Workspace& w, Id type) noexcept -> Id
    {
        auto& shape = w.Shapes[type];
        if (shape.TypeInfo) return shape.TypeInfo;
        Complete(w, type);
        if (shape.Kind != RecordType || !shape.Declaration)
            return Fail(w, "expected a complete class exception type");
        Id descriptor = RuntimeType(w, shape.Base
            ? "__si_class_type_info" : "__class_type_info");
        if (w.Status) return 0;
        Id offset = TableBytes(w, shape.Base ? 24 : 16, 8);
        Id name = LabelId(w);
        const auto& identifier = w.Stream[w.Names[shape.Declaration].Name];
        Id text = ConstantBytes(w, identifier.Length + 2, 1);
        if (w.Status) return 0;
        w.Data[text] = '*';
        for (Id i = 0; i < identifier.Length; ++i)
            w.Data[text + 1 + i] = static_cast<Byte>(w.Source[identifier.Begin + i]);
        Bind(w, name, ConstSection, text);
        shape.TypeInfo = LabelId(w);
        Bind(w, shape.TypeInfo, TableSection(w), offset);
        RelocateAddress(w, w.Data + offset, DispatchTable(w, descriptor));
        RelocateAddress(w, w.Data + offset + 8, name);
        if (shape.Base) RelocateAddress(w, w.Data + offset + 16, TypeDescriptor(w, shape.Base));
        return shape.TypeInfo;
    }

    // The unwinder restores RSP to the caller's value at CALL. Discard
    // the transient arguments before transferring to the lexical handler.
    // Save both personality result registers across cleanup calls.
    auto Landing(Workspace& w, Id start) noexcept -> void
    {
        if (!w.Personality || (!w.ActiveHandler && !w.CleanupCount) || w.Status) return;
        if (w.SiteCount == 4096)
        {
            Limit(w, "too many unwind sites in one function");
            return;
        }
        auto& site = w.Sites[w.SiteCount++];
        site.Start = start;
        site.Length = w.CodeSize - start;
        site.Handler = w.ActiveHandler;
        Id normal = LabelId(w);
        Jump(w, normal);
        site.Landing = w.CodeSize;
        Id depth = w.Depth;
        AdjustStack(w, depth, false);
        auto& handler = w.Handlers[w.ActiveHandler];
        if (w.CleanupCount > handler.Depth)
        {
            Push(w);
            One(w, 0x52);
            ++w.Depth;
            Cleanup(w, handler.Depth, false);
            Pop(w, 2);
            Pop(w, 0);
        }
        if (w.ActiveHandler) Jump(w, handler.Label);
        else
        {
            Emit(w, 0xc78948, 3);
            One(w, 0xe8);
            Relative(w, w.Resume);
            Emit(w, 0x0b0f, 2);
        }
        w.Depth = depth;
        Here(w, normal);
    }

    auto LebSize(Id value) noexcept -> Id
    {
        Id size = 1;
        while (value >= 128)
        {
            value >>= 7;
            ++size;
        }
        return size;
    }

    auto Leb(Byte* out, Id value) noexcept -> Id
    {
        Id n = 0;
        while (value >= 128)
        {
            out[n++] = static_cast<Byte>(value | 128);
            value >>= 7;
        }
        out[n++] = static_cast<Byte>(value);
        return n;
    }

    auto Range(Byte* out, Id start, Id length, Id landing, Id action) noexcept -> void
    {
        Little(out, start, 4);
        Little(out + 4, length, 4);
        Little(out + 8, landing, 4);
        out[12] = static_cast<Byte>(action);
    }

    // One LSDA per function. The action table uses pairs of single-byte
    // SLEBs, followed by backwards-indexed type pointers. Cover the gaps
    // between CALLs explicitly so _Unwind_Resume can re-enter this frame.
    auto ExceptionTable(Workspace& w, Function& fn) noexcept -> void
    {
        Id begin = w.Labels[fn.Label].Offset;
        Id entries = (2 * w.SiteCount + 1) * 13;
        Id payload = 1 + LebSize(entries) + entries + 10 * w.FilterCount;
        Id size = 2 + LebSize(payload) + payload;
        Id offset = TableBytes(w, size, 1);
        if (w.Status) return;
        fn.ExceptionTable = LabelId(w);
        Bind(w, fn.ExceptionTable, TableSection(w), offset);
        Byte* table = w.Data + offset;
        table[0] = 0xff;
        table[1] = 0;
        Id cursor = 2 + Leb(table + 2, payload);
        table[cursor++] = 3;
        cursor += Leb(table + cursor, entries);
        Id end = 0;
        for (Id i = 0; i < w.SiteCount; ++i)
        {
            const auto& site = w.Sites[i];
            Id start = site.Start - begin;
            Id action = site.Handler ? 2 * w.Handlers[site.Handler].First - 1 : 0;
            Range(table + cursor, end, start - end, 0, 0);
            Range(table + cursor + 13, start, site.Length, site.Landing - begin, action);
            end = start + site.Length;
            cursor += 26;
        }
        Range(table + cursor, end, fn.CodeEnd - begin - end, 0, 0);
        cursor += 13;
        for (Id i = 1; i <= w.HandlerCount; ++i)
        {
            const auto& handler = w.Handlers[i];
            for (Id j = 0; j < handler.Count; ++j)
            {
                Id key = handler.First + j;
                Id slot = cursor + (key - 1) * 2;
                table[slot] = static_cast<Byte>(key);
                table[slot + 1] = j + 1 < handler.Count ? 1 : 0;
                if (w.Filters[key])
                    RelocateAddress(w, table + size - key * 8, w.Filters[key]);
            }
        }
    }
}
