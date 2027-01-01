/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Context;

export namespace luna::native
{
    auto Schedule(Workspace& w, Id index) noexcept -> Id
    {
        auto& fn = w.Routines[index];
        Id linked = w.Names[fn.SymbolId].Linked;
        if (linked) return Schedule(w, w.Names[linked].Offset);
        if (fn.ExplicitDeclaration && !fn.ExplicitDefinition &&
            !(fn.Flags & (Inline | Immediate)) && !(w.Options & CheckBodies))
            return Fail(w, "missing explicit template definition");
        if (fn.Label) return fn.Label;
        if (!fn.Body && !bitcode.Bound[index] && !(fn.Flags & ContextRoutine) &&
            !((fn.Flags & Defaulted) && (fn.Flags & Destructor)))
        {
            auto& symbol = w.Names[fn.SymbolId];
            if (w.Options & CheckBodies)
            {
                fn.Label = LabelId(w);
                return fn.Label;
            }
            if (w.Gate && Is(w, symbol.Name, "__luna_nextos_syscall") && fn.Count == 4)
                return w.Gate;
            // Direct Vela images have no external linker. C linkage gives
            // declarations in different namespaces one symbol identity, but
            // it does not permit an incompatible signature or two bodies.
            if (!(w.Options & ObjectFile) && (fn.Flags & External))
            {
                Id definition = 0;
                for (Id i = 1; i <= w.Functions; ++i)
                {
                    const auto& candidate = w.Routines[i];
                    const auto& name = w.Names[candidate.SymbolId];
                    if (!(candidate.Flags & External) || (!candidate.Body && !bitcode.Bound[i]) ||
                        (candidate.Flags & Static) || name.Name != symbol.Name) continue;
                    if (definition) return Fail(w, "duplicate external definition");
                    if (candidate.Count != fn.Count || name.TypeId != symbol.TypeId ||
                        ((candidate.Flags ^ fn.Flags) & MsAbi))
                        return Fail(w, "incompatible external definition");
                    for (Id p = 0; p < fn.Count; ++p)
                    {
                        Id expected = w.Arguments[fn.First + p].TypeId;
                        Id actual = w.Arguments[candidate.First + p].TypeId;
                        if (expected != actual) return Fail(w, "incompatible external parameter");
                    }
                    definition = i;
                }
                if (definition)
                {
                    fn.Label = Schedule(w, definition);
                    return fn.Label;
                }
            }
            if ((w.Options & ObjectFile) && (fn.Flags & External))
            {
                fn.Label = LabelId(w);
                w.Labels[fn.Label].Name = symbol.Name;
                return fn.Label;
            }
            w.File = symbol.ModuleId;
            w.Position = symbol.TokenId;
            return Fail(w, "function has no definition");
        }
        fn.Label = LabelId(w);
        w.Queue[w.Pending++] = index;
        return fn.Label;
    }

    auto ConstantBytes(Workspace& w, Id bytes, Id alignment) noexcept -> Id
    {
        Id offset = Align(w.ReadOnlySize, alignment);
        if (offset > DataLimit - w.DataSize || bytes > DataLimit - w.DataSize - offset)
            return Limit(w, "constant storage exhausted");
        w.ReadOnlySize = offset + bytes;
        return offset;
    }

    auto WritableBytes(Workspace& w, Id bytes, Id alignment) noexcept -> Id
    {
        if (bytes > DataLimit - w.DataSize) return Limit(w, "static data exhausted");
        Id size = Align(w.DataSize + bytes, alignment);
        if (size > DataLimit - w.ReadOnlySize) return Limit(w, "static data exhausted");
        w.DataSize = size;
        return DataLimit - size;
    }

    // The Vela entry point applies relative fixups after mapping the image.
    // Only tables containing runtime addresses need writable storage in a PIE.
    auto TableSection(const Workspace& w) noexcept -> Id
    {
        return (w.Options & PieFile) ? DataSection : ConstSection;
    }

    auto TableBytes(Workspace& w, Id bytes, Id alignment) noexcept -> Id
    {
        if (w.Options & PieFile) return WritableBytes(w, bytes, alignment);
        return ConstantBytes(w, bytes, alignment);
    }

    auto ContainsAddress(const Workspace& w, Id id) noexcept -> bool
    {
        const auto& type = w.Shapes[id];
        if (type.Kind == PointerType || type.Kind == FunctionType ||
            type.Kind == ReferenceType) return true;
        if (type.Kind == ArrayType) return ContainsAddress(w, type.Base);
        if (type.Kind != RecordType) return false;
        if (type.DispatchCount || (type.Base && ContainsAddress(w, type.Base))) return true;
        for (Id i = type.First; i; i = w.Names[i].Member)
        {
            if (ContainsAddress(w, w.Names[i].TypeId)) return true;
        }
        return false;
    }

    auto StaticObjectLabel(Workspace& w, Id id) noexcept -> Id
    {
        auto& object = w.StaticObjects[id];
        if (object.Label) return object.Label;
        const auto& type = w.Shapes[object.TypeId];
        Id start = ConstantBytes(w, type.Size * object.Count, type.Align);
        if (w.Status) return 0;
        for (Id i = 0; i < object.Count; ++i)
            Little(w.Data + start + i * type.Size, w.StaticData[object.First + i], type.Size);
        object.Label = LabelId(w);
        Bind(w, object.Label, ConstSection, start);
        return object.Label;
    }

    auto StringData(Workspace& w, Id first, Id last) noexcept -> Id
    {
        Id element = StringType(w, first, last);
        Id size = StringUnits(w, first, last, element) * w.Shapes[element].Size;
        Id start = ConstantBytes(w, size, w.Shapes[element].Align);
        if (w.Status) return 0;
        StringUnits(w, first, last, element, w.Data + start);
        Id id = LabelId(w);
        Bind(w, id, ConstSection, start);
        return id;
    }

    auto EmptyInitializer(Workspace& w, Id pos) noexcept -> bool
    {
        if (!pos) return true;
        return w.Stream[pos].Kind == '{' && w.Stream[pos + 1].Kind == '}';
    }

    auto NeedsInitialization(Workspace& w, Id type) noexcept -> bool
    {
        auto& t = w.Shapes[type];
        if (t.Kind == ArrayType) return NeedsInitialization(w, t.Base);
        if (t.Kind != RecordType) return false;
        if (t.InitialState) return t.InitialState == 2;
        t.InitialState = 2;
        if (t.DispatchCount || t.VirtualBases || t.Constructor || NeedsInitialization(w, t.Base)) return true;
        for (Id id = t.First; id; id = w.Names[id].Member)
        {
            const auto& field = w.Names[id];
            if (!EmptyInitializer(w, field.Init) || NeedsInitialization(w, field.TypeId)) return true;
        }
        t.InitialState = 1;
        return false;
    }

    auto RelocateAddress(Workspace& w, Byte* data, Id target) noexcept -> void
    {
        if (w.Fixups == FixupLimit)
        {
            Limit(w, "relocation storage exhausted");
            return;
        }
        auto& fixup = w.References[w.Fixups++];
        fixup.Site = static_cast<Id>(data - w.Data);
        fixup.Addend = 0;
        fixup.Target = target;
        fixup.Section = fixup.Site < w.ReadOnlySize ? ConstSection : DataSection;
    }

    auto DispatchTable(Workspace& w, Id type) noexcept -> Id
    {
        auto& shape = w.Shapes[type];
        if (shape.VTable) return shape.VTable;
        // Reserve the offset-to-top and type-info words before the
        // virtual dispatch address point used by freestanding RTTI.
        // A private word before both ABI entries points at the complete
        // destruction sequence, including implicit member destructors.
        bool destroy = VirtualDestructor(w, type);
        Id prefix = destroy ? 24 : 16;
        Id offset = TableBytes(w, prefix + shape.DispatchCount * 8, 8) + prefix;
        shape.VTable = LabelId(w);
        Bind(w, shape.VTable, TableSection(w), offset);
        if (destroy && !w.Status)
        {
            shape.CompleteDestructor = LabelId(w);
            RelocateAddress(w, w.Data + offset - 24, shape.CompleteDestructor);
            w.Destructions[w.DestructionCount++] = type;
        }
        for (Id i = 1; i <= shape.DispatchCount && !w.Status; ++i)
        {
            Id method = VirtualMethod(w, type, i);
            if (!method) return Fail(w, "missing virtual method");
            // An abstract base can still run its own constructor. Its
            // pure slots have no target until the derived object is live.
            if (w.Routines[method].Flags & Pure) continue;
            RelocateAddress(w, w.Data + offset + (i - 1) * 8, Schedule(w, method));
        }
        return shape.VTable;
    }

    // A freestanding ABI may take the address of an Itanium vtable by
    // its external name. Resolve the two-component form _ZTVN...E against
    // the declared namespace and class, never a similarly named local.
    auto Component(Workspace& w, Id& pos, Id end, Id name) noexcept -> bool
    {
        if (!name || name >= TokenLimit) return false;
        const auto& token = w.Stream[name];
        Id size = 0;
        while (pos < end && w.Source[pos] >= '0' && w.Source[pos] <= '9')
        {
            if (size > SourceLimit) return false;
            size = size * 10 + w.Source[pos++] - '0';
        }
        if (size != token.Length || size > end - pos
            || !Same(w.Source + token.Begin, w.Source + pos, size)) return false;
        pos += size;
        return true;
    }

    auto VTableDefinition(Workspace& w, Id name, Id label) noexcept -> void
    {
        const auto& token = w.Stream[name];
        if (token.Length < 10 || !Same(w.Source + token.Begin, "_ZTVN", 5)) return;
        Id end = token.Begin + token.Length - 1;
        if (w.Source[end] != 'E') return;
        for (Id i = 1; i <= w.Types && !w.Status; ++i)
        {
            const auto& shape = w.Shapes[i];
            if (shape.Kind != RecordType || !shape.Declaration) continue;
            const auto& symbol = w.Names[shape.Declaration];
            Id pos = token.Begin + 5;
            if (!Component(w, pos, end, w.Regions[symbol.Scope].Owner)
                || !Component(w, pos, end, symbol.Name) || pos != end) continue;
            Complete(w, i);
            if (!shape.DispatchCount || w.Status) return;
            Id address = DispatchTable(w, i);
            if (!w.Status) Bind(w, label, w.Labels[address].Section, w.Labels[address].Offset - 16);
            return;
        }
    }

    // Scalar globals with a direct non-constexpr call need a startup thunk.
    // Look up the callee in the declaration's module, not the first use site.
    auto RuntimeScalar(Workspace& w, const Symbol& item) noexcept -> bool
    {
        if (item.Kind != Global || !item.Init || item.TypeId < Boolean || item.TypeId > Double
            || (item.Flags & (Immediate | ConstInit))) return false;
        const auto& first = w.Stream[item.Init];
        if (first.Kind != Identifier || w.Stream[item.Init + 1].Kind != '(') return false;
        Id file = w.File;
        w.File = item.ModuleId;
        Id target = Lookup(w, item.Scope, first.Link);
        w.File = file;
        return w.Names[target].Kind == Routine && !(w.Routines[w.Names[target].Offset].Flags & Immediate);
    }

    auto RootGlobal(Workspace& w, const Symbol& item) noexcept -> bool
    {
        if (RuntimeScalar(w, item)) return true;
        if (!w.StaticCleanup || item.Kind != Global || item.Linked || !item.Name ||
            !w.Files[item.ModuleId].Input || ((item.Flags & External) && !item.Init) ||
            w.Regions[item.Scope].Record || (item.Scope != 1 && !w.Regions[item.Scope].Owner))
            return false;
        return Nontrivial(w, item.TypeId);
    }

    auto GlobalLabel(Workspace& w, Id id) noexcept -> Id;

    // Static pointers stay symbolic until the final link. This covers data
    // tables whose targets live in another section or an external object.
    auto AddressConstant(Workspace& w, Byte* data) noexcept -> void
    {
        Id target = 0;
        if (Kind(w) == String)
        {
            Id start = w.Position;
            while (Take(w, String)) {}
            target = StringData(w, start, w.Position);
        }
        else
        {
            Take(w, '&');
            Id id = Qualified(w);
            const auto& item = w.Names[id];
            if (item.Kind == Routine) target = Schedule(w, item.Offset);
            else if (item.Kind == Global) target = GlobalLabel(w, id);
            else if (item.Kind == Constant && StaticTarget(w, item.Value))
                target = StaticObjectLabel(w, StaticTarget(w, item.Value));
            else
            {
                Fail(w, "expected a static address");
                return;
            }
        }
        RelocateAddress(w, data, target);
    }

    auto WriteConstant(Workspace& w, Id type, Byte* data) noexcept -> void
    {
        if (w.Status) return;
        const auto& value = w.Shapes[type];
        bool braces = Take(w, '{');
        if (value.Kind == ArrayType && Kind(w) == String && CharacterArray(value.Base))
        {
            Id first = w.Position;
            Id element = 0;
            Id count = StringLength(w, &element);
            if (count > value.Count || w.Shapes[element].Size != w.Shapes[value.Base].Size)
            {
                Fail(w, "string exceeds array bound or element width");
                return;
            }
            StringUnits(w, first, w.Position, element, data);
        }
        else if (value.Kind == ArrayType || value.Kind == RecordType)
        {
            if (!braces && !AggregateElements(w, type))
            {
                Fail(w, "expected aggregate initializer");
                return;
            }
            Id index = 0;
            Id member = value.First;
            bool base = value.Kind == RecordType && value.Base;
            while (!w.Status && Kind(w) != '}')
            {
                if (value.Kind == RecordType && Take(w, '.'))
                {
                    member = Find(w, value.Scope, Name(w));
                    if (w.Names[member].Kind != Field)
                    {
                        Fail(w, "unknown designator");
                        return;
                    }
                    if (Kind(w) != '{') Need(w, '=');
                    base = false;
                }
                if (base)
                {
                    WriteConstant(w, value.Base, data);
                    base = false;
                }
                else if (value.Kind == ArrayType && index < value.Count)
                {
                    WriteConstant(w, value.Base, data + index * w.Shapes[value.Base].Size);
                    ++index;
                }
                else if (member)
                {
                    const auto& field = w.Names[member];
                    if (field.BitWidth)
                    {
                        bool nested = Take(w, '{');
                        Word bits = nested && Kind(w) == '}' ? 0 : ConstExpr(w, 2);
                        if (nested) Need(w, '}');
                        Word mask = BitMask(field.BitWidth) << field.BitShift;
                        Word part = (bits << field.BitShift) & mask;
                        for (Id i = 0; i < w.Shapes[field.TypeId].Size; ++i)
                        {
                            auto& byte = data[field.Offset + i];
                            byte = static_cast<Byte>((byte & ~(mask >> (i * 8))) | (part >> (i * 8)));
                        }
                    }
                    else WriteConstant(w, field.TypeId, data + field.Offset);
                    member = field.Member;
                }
                else Fail(w, "too many static initializers");
                if (!braces && !member && index == value.Count) break;
                if (!Take(w, ',')) break;
            }
        }
        else if ((value.Kind == PointerType || value.Kind == FunctionType)
            && Kind(w) != '}' && Kind(w) != Literal && !At(w, "nullptr"))
        {
            AddressConstant(w, data);
        }
        else if (!braces || Kind(w) != '}')
        {
            Word bits = ConstExpr(w, 2);
            if (value.Size > 8) Fail(w, "unsupported constant width");
            else Little(data, Truncate(w, bits, type), value.Size);
        }
        if (braces) Need(w, '}');
    }

    auto GlobalLabel(Workspace& w, Id id) noexcept -> Id
    {
        auto& symbol = w.Names[id];
        if (symbol.Linked) return GlobalLabel(w, symbol.Linked);
        if (symbol.Label) return symbol.Label;
        if ((symbol.Flags & External) && !symbol.Init && w.Files[symbol.ModuleId].Input &&
            !(w.Options & ObjectFile))
            return Fail(w, "object has no definition");
        auto& type = w.Shapes[symbol.TypeId];
        Id label = LabelId(w);
        symbol.Label = label;
        if ((w.Options & ObjectFile) && (symbol.Flags & External))
            w.Labels[label].Name = symbol.Name;
        if ((w.Options & ObjectFile) && (symbol.Flags & External) && !symbol.Init)
        {
            VTableDefinition(w, symbol.Name, label);
            return label;
        }
        Complete(w, symbol.TypeId);
        if (!type.Size) return Fail(w, "incomplete global object");
        if (w.StaticCleanup && symbol.Kind == Global && Nontrivial(w, symbol.TypeId))
        {
            symbol.FiniFunction = LabelId(w);
            w.PendingCleanup = true;
            w.GlobalCleanup = true;
        }
        if (symbol.Kind == Constant && type.Size <= 8 && type.Kind != PointerType)
        {
            Id offset = ConstantBytes(w, type.Size, type.Align);
            if (w.Status) return 0;
            Little(w.Data + offset, symbol.Value, type.Size);
            Bind(w, label, ConstSection, offset);
            return label;
        }
        Id alignment = symbol.Alignment > type.Align ? symbol.Alignment : type.Align;
        bool empty = EmptyInitializer(w, symbol.Init);
        bool dynamic = !(symbol.Flags & Immediate) && (RuntimeScalar(w, symbol) || NeedsInitialization(w, symbol.TypeId)
            || (!empty && (type.Kind == RecordType || type.Kind == FunctionType ||
                (!symbol.Name && type.Kind == ArrayType))));
        if (!empty && (symbol.Flags & Immediate) &&
            (type.Kind == RecordType || type.Kind == ArrayType))
        {
            // Aggregates made of primitive constants are emitted directly.
            // For class constructors and function results generate an
            // ordered startup call, preserving expression evaluation order.
            Id element = symbol.TypeId;
            while (w.Shapes[element].Kind == ArrayType) element = w.Shapes[element].Base;
            if (w.Shapes[element].Kind == RecordType)
            {
                dynamic = w.Shapes[element].Constructor || w.Stream[symbol.Init].Kind != '{';
                // A string initializing a fixed char array contributes its
                // bytes directly. A view can require a converting constructor.
                bool addresses = ContainsAddress(w, element);
                Id end = w.Stream[symbol.Init].Link;
                for (Id at = symbol.Init + 1; !dynamic && at < end; ++at)
                {
                    if ((addresses && w.Stream[at].Kind == String) || (w.Stream[at].Kind == '(' &&
                        w.Stream[at - 1].Kind == Identifier && !Is(w, at - 1, "sizeof")))
                        dynamic = true;
                }
            }
        }
        // A linker may patch an initialized descriptor before the process
        // starts. A startup thunk must never overwrite those bytes.
        if (symbol.Flags & ConstInit)
        {
            if (NeedsInitialization(w, symbol.TypeId))
                return Fail(w, "constinit requires a constant initializer");
            dynamic = false;
        }
        else if (dynamic && !empty && type.Kind == RecordType
            && !NeedsInitialization(w, symbol.TypeId) && w.Stream[symbol.Init].Kind == '{')
        {
            dynamic = false;
            Id end = w.Stream[symbol.Init].Link;
            for (Id at = symbol.Init + 1; !dynamic && at < end; ++at)
            {
                Id token = w.Stream[at].Kind;
                if (token != Literal && token != ',' && token != '{' && token != '}')
                    dynamic = true;
            }
        }
        // A zero-initialized inline object with C linkage denotes the same
        // storage in every translation unit. A common symbol has no section,
        // so all references bind by name, including in its defining object.
        if ((w.Options & ObjectFile) && (symbol.Flags & External) && (symbol.Flags & Inline)
            && empty && !dynamic && symbol.Init && !(symbol.Flags & Static) && !symbol.FiniFunction)
        {
            if ((w.Options & WindowsHost) && alignment > 16)
                return Fail(w, "COFF common data alignment exceeds 16 bytes");
            w.Labels[label].CommonAlignment = alignment;
            w.Labels[label].Offset = type.Size;
            return label;
        }
        if (empty || dynamic)
        {
            if (dynamic) w.Initializers[w.InitCount++] = id;
            Id offset = Align(w.ZeroSize, alignment);
            if (type.Size > 0x7fffffffu - offset) return Limit(w, "zero data exceeds address range");
            w.ZeroSize = offset + type.Size;
            Bind(w, label, ZeroSection, offset);
            return label;
        }
        Id offset = 0;
        if ((symbol.Flags & Immediate) &&
            (!(w.Options & PieFile) || !ContainsAddress(w, symbol.TypeId)))
        {
            offset = ConstantBytes(w, type.Size, alignment);
            Bind(w, label, ConstSection, offset);
        }
        else
        {
            offset = WritableBytes(w, type.Size, alignment);
            if (w.Status) return 0;
            Bind(w, label, DataSection, offset);
        }
        Id pos = w.Position;
        Id scope = w.ScopeId;
        Id file = w.File;
        w.Position = symbol.Init;
        w.ScopeId = symbol.Scope;
        w.File = symbol.ModuleId;
        WriteConstant(w, symbol.TypeId, w.Data + offset);
        w.File = file;
        w.ScopeId = scope;
        w.Position = pos;
        return label;
    }
}
