/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.Archive;

export namespace luna::native
{
    // Earlier LBMI producers could omit the function bodies in an
    // interface. Retain the corresponding LMIR v1 records in the source
    // pool, using offsets only. Native never loads a host compiler.
    struct MicroModule
    {
        Id ProviderId;
        Id Start;
        Id Size;
        Id FirstSymbol;
        Id Symbols;
        Id Pool;
        Id PoolSize;
        Id Relocations;
        Id Fixups;
        Id FirstFunction;
        Id Functions;
    };

    struct MicroSymbol
    {
        Id Name;
        Id Length;
        Id Record;
        Id Routine;
        Id Label;
    };

    struct MicroFunction
    {
        Id Unit;
        Id Symbol;
        Id Result;
        Id Flags;
        Id Parameters;
        Id Values;
        Id Types;
        Id Instructions;
        Id Body;
        Id Blocks;
        Id Graph;
        Id Operands;
        Id Arguments;
    };

    struct MicroDirectory
    {
        Id Modules;
        Id Symbols;
        Id Functions;
        Id Names[SymbolLimit];
        Id Bound[FunctionLimit];
        MicroModule Units[ModuleLimit];
        MicroSymbol SymbolsById[SymbolLimit];
        MicroFunction Routines[FunctionLimit];
    };

    MicroDirectory bitcode;

    auto Read32(Workspace& w, Id pos) noexcept -> Id
    {
        const Byte* p = reinterpret_cast<const Byte*>(w.Source + pos);
        return p[0] | (static_cast<Id>(p[1]) << 8) | (static_cast<Id>(p[2]) << 16)
            | (static_cast<Id>(p[3]) << 24);
    }

    auto Read64(Workspace& w, Id pos) noexcept -> Word
    {
        return Read32(w, pos) | (static_cast<Word>(Read32(w, pos + 4)) << 32);
    }

    auto MicroTable(Workspace& w, Id& pos, Id end, Id stride, Id& count) noexcept -> Id
    {
        if (end - pos < 4) return Fail(w, "truncated LMIR table");
        Id n = Read32(w, pos);
        pos += 4;
        if (n > (end - pos) / stride) return Fail(w, "invalid LMIR table length");
        Id start = pos;
        pos += n * stride;
        count = n;
        return start;
    }

    auto DecodeRoutine(Workspace& w, Id module, Id& pos, Id end) noexcept -> bool
    {
        const auto& m = bitcode.Units[module];
        if (end - pos < 10) return Fail(w, "truncated LMIR function");
        auto& fn = bitcode.Routines[++bitcode.Functions];
        fn.Unit = module;
        Id index = Read32(w, pos);
        if (index >= m.Symbols) return Fail(w, "invalid LMIR function symbol");
        fn.Symbol = m.FirstSymbol + index;
        fn.Result = static_cast<Byte>(w.Source[pos + 4]);
        fn.Flags = static_cast<Byte>(w.Source[pos + 5]);
        fn.Parameters = Read32(w, pos + 6);
        pos += 10;
        fn.Types = MicroTable(w, pos, end, 5, fn.Values);
        fn.Body = MicroTable(w, pos, end, 28, fn.Instructions);
        if (w.Status) return false;
        if (fn.Parameters > fn.Values || fn.Result > 10 || fn.Flags > 3)
            return Fail(w, "invalid LMIR signature");
        if (end - pos < 4) return Fail(w, "missing LMIR blocks");
        fn.Blocks = Read32(w, pos);
        pos += 4;
        fn.Graph = pos;
        if (fn.Blocks > (end - pos) / 4) return Fail(w, "invalid LMIR block count");
        for (Id i = 0; i < fn.Blocks; ++i)
        {
            Id count = 0;
            Id block = MicroTable(w, pos, end, 4, count);
            if (w.Status) return false;
            for (Id j = 0; j < count; ++j)
            {
                Id entry = Read32(w, block + 4 * j);
                if (entry >= fn.Instructions) return Fail(w, "invalid LMIR instruction index");
                Id ins = fn.Body + entry * 28;
                Id dst = Read32(w, ins + 4);
                if ((dst != 0xffffffffu && dst >= fn.Values) ||
                    static_cast<Byte>(w.Source[ins]) >= 80 || static_cast<Byte>(w.Source[ins + 1]) > 10)
                    return Fail(w, "invalid LMIR instruction");
            }
        }
        fn.Arguments = MicroTable(w, pos, end, 4, fn.Operands);
        return !w.Status;
    }

    auto DecodeBitcode(Workspace& w, Id provider, const Byte* input, Id size) noexcept -> bool
    {
        if (size < 8 || !Same(reinterpret_cast<const char*>(input), "LMIR", 4) ||
            input[4] != 1 || input[5] || input[6] || input[7])
            return Fail(w, "expected LMIR v1");
        if (bitcode.Modules + 1 >= ModuleLimit || w.SourceBytes > SourceLimit - 8 ||
            size > SourceLimit - 8 - w.SourceBytes)
            return Limit(w, "LMIR storage exhausted");
        Id module = ++bitcode.Modules;
        auto& m = bitcode.Units[module];
        m.ProviderId = provider;
        m.Size = size;
        m.Start = w.SourceBytes;
        for (Id i = 0; i < size; ++i) w.Source[w.SourceBytes++] = static_cast<char>(input[i]);
        Id pos = m.Start + 8;
        Id end = w.SourceBytes;
        w.SourceBytes += 4;
        if (end - pos < 4) return Fail(w, "missing LMIR name table");
        Id strings = Read32(w, pos);
        pos += 4;
        if (strings > SymbolLimit) return Limit(w, "too many LMIR names");
        for (Id i = 0; i < strings; ++i)
        {
            bitcode.Names[i] = pos;
            Id length = 0;
            MicroTable(w, pos, end, 1, length);
            if (w.Status) return false;
        }
        Id symbols = MicroTable(w, pos, end, 24, m.Symbols);
        if (m.Symbols >= SymbolLimit - bitcode.Symbols) return Limit(w, "too many LMIR symbols");
        m.FirstSymbol = bitcode.Symbols + 1;
        for (Id i = 0; i < m.Symbols; ++i)
        {
            Id record = symbols + i * 24;
            Id name = Read32(w, record);
            if (name >= strings) return Fail(w, "invalid LMIR symbol name");
            auto& item = bitcode.SymbolsById[++bitcode.Symbols];
            item.Name = bitcode.Names[name] + 4;
            item.Length = Read32(w, item.Name - 4);
            item.Record = record;
        }
        m.Pool = MicroTable(w, pos, end, 1, m.PoolSize);
        m.Relocations = MicroTable(w, pos, end, 24, m.Fixups);
        if (w.Status || end - pos < 4) return Fail(w, "missing LMIR function table");
        m.Functions = Read32(w, pos);
        pos += 4;
        m.FirstFunction = bitcode.Functions + 1;
        if (m.Functions >= FunctionLimit - bitcode.Functions) return Limit(w, "too many LMIR functions");
        for (Id i = 0; i < m.Functions; ++i)
            if (!DecodeRoutine(w, module, pos, end)) return false;
        if (pos != end) return Fail(w, "trailing bytes after LMIR module");
        return true;
    }
}
