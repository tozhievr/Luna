/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.BitcodeValues;

export namespace luna::native
{
    auto MicroSymbolLabel(Workspace& w, const MicroModule& unit, Word id, Id depth = 0) noexcept -> Id
    {
        if (depth >= 128) return Limit(w, "LMIR relocation chain too deep");
        if (id >= unit.Symbols) return Fail(w, "invalid LMIR symbol");
        auto& symbol = bitcode.SymbolsById[unit.FirstSymbol + static_cast<Id>(id)];
        if (symbol.Routine) return Schedule(w, symbol.Routine);
        if (symbol.Label) return symbol.Label;
        Id pos = symbol.Record;
        if (w.Source[pos + 4] != 2 || !w.Source[pos + 7])
            return Fail(w, "unresolved LMIR symbol");
        Id section = static_cast<Byte>(w.Source[pos + 6]);
        Id size = Read32(w, pos + 8);
        Id alignment = Read32(w, pos + 12);
        Id data = Read32(w, pos + 16);
        if (!alignment || alignment > 4096 || (alignment & (alignment - 1)) ||
            !size || size > DataLimit || section > 2)
            return Fail(w, "invalid LMIR data layout");
        bool constant = section == 1 && !(w.Options & PieFile);
        Id offset = constant ? ConstantBytes(w, size, alignment) : WritableBytes(w, size, alignment);
        if (w.Status) return 0;
        if (section != 2)
        {
            if (data > unit.PoolSize || size > unit.PoolSize - data)
                return Fail(w, "invalid LMIR initializer");
            for (Id i = 0; i < size; ++i)
                w.Data[offset + i] = static_cast<Byte>(w.Source[unit.Pool + data + i]);
        }
        symbol.Label = LabelId(w);
        Bind(w, symbol.Label, constant ? ConstSection : DataSection, offset);
        for (Id i = 0; i < unit.Fixups && !w.Status; ++i)
        {
            Id fixup = unit.Relocations + i * 24;
            if (Read32(w, fixup) != id) continue;
            Id site = Read32(w, fixup + 4);
            if (site > size || size - site < 8 || Read64(w, fixup + 12) || Read32(w, fixup + 20))
                return Fail(w, "unsupported LMIR data relocation");
            Id target = MicroSymbolLabel(w, unit, Read32(w, fixup + 8), depth + 1);
            if (target) RelocateAddress(w, w.Data + offset + site, target);
        }
        return symbol.Label;
    }

    auto MicroCall(Workspace& w, const MicroFunction& body, Id ins) noexcept -> void
    {
        const auto& unit = bitcode.Units[body.Unit];
        Word symbol = Read64(w, ins + 20);
        Id start = Read32(w, ins + 12);
        Id count = Read32(w, ins + 16);
        if (symbol >= unit.Symbols || (w.Source[ins + 3] & 1))
        {
            Fail(w, "unsupported indirect or variadic LMIR call");
            return;
        }
        Id callee = bitcode.SymbolsById[unit.FirstSymbol + static_cast<Id>(symbol)].Routine;
        const auto& fn = w.Routines[callee];
        if (!callee || count != fn.Count || count > ArgumentLimit ||
            start > body.Operands || count > body.Operands - start ||
            MicroTag(w, w.Names[fn.SymbolId].TypeId) != static_cast<Byte>(w.Source[ins + 1]))
        {
            Fail(w, "invalid LMIR call signature");
            return;
        }
        CallLayout layout;
        Classify(w, fn, 0, layout);
        Id stacked = count - layout.Registers;
        Id padding = (w.Depth + stacked) & 1;
        AdjustStack(w, count + padding, true);
        for (Id i = 0; i < count; ++i)
        {
            Id arg = Read32(w, body.Arguments + 4 * (start + i));
            Id type = w.Arguments[fn.First + i].TypeId;
            if (ValueTag(w, body, arg) != MicroTag(w, type))
            {
                Fail(w, "invalid LMIR argument type");
                return;
            }
            MicroLoad(w, body, arg, IsSigned(w, type));
            PutArgument(w, layout.Slot[i]);
        }
        bool ms = fn.Flags & MsAbi;
        LoadRegisters(w, layout, count, ms);
        One(w, 0xe8);
        Relative(w, Schedule(w, callee));
        AdjustStack(w, stacked + padding + (ms ? 4 : 0), false);
        Id result = w.Names[fn.SymbolId].TypeId;
        if (Floating(result)) RealResult(w, result);
    }
}
