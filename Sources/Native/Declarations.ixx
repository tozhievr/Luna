/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Bases;

export namespace luna::native
{

    constexpr Id LValue = 1;
    constexpr Id Braced = 2;
    constexpr Id Expiring = 4;
    constexpr Id Evaluated = 8;

    auto Stable(Workspace& w, Id value) noexcept -> bool
    {
        return (w.Tree[value].Flags & (LValue | Expiring)) == LValue;
    }

    constexpr Id OperatorBase = TokenLimit + 1;
    constexpr Id ConversionBase = OperatorBase + 4096;
    constexpr Id LiteralBase = ConversionBase + TypeLimit;
    auto Complete(Workspace& w, Id type) noexcept -> void;
    auto Instantiate(Workspace& w, Id index, const Word* keys, bool probe = false,
        Id capacity = GenericLimit) noexcept -> Id;
    struct ReflectedArguments
    {
        Id Values[GenericLimit];
        Id Count;
        bool Probe;
    };

    auto Specialize(Workspace& w, Id symbol, Id supplied = 0,
                    const ReflectedArguments* reflected = nullptr) noexcept -> Id;

    auto TemplateName(Id kind) noexcept -> bool
    {
        return kind == GenericAlias || kind == GenericRecord || kind == GenericValue || kind == Concept;
    }

    auto TemplateMatches(Id parameter, Id argument) noexcept -> bool
    {
        return parameter == GenericRecord ? argument == GenericRecord || argument == GenericAlias :
            parameter == argument;
    }

    auto GrantAccess(Workspace& w, Id type) noexcept -> void
    {
        type = Unqualified(w, type);
        if (w.Shapes[type].Kind != RecordType) return;
        auto& scope = w.Regions[w.ScopeId];
        Id grant = Declare(w, w.ScopeId, 0, Alias, type, 0);
        w.Names[grant].Member = scope.FirstFriend;
        scope.FirstFriend = grant;
    }

    auto GrantTemplate(Workspace& w, Id kind, Id name, Id pattern) noexcept -> void
    {
        auto& scope = w.Regions[w.ScopeId];
        Id parent = scope.Parent;
        while (parent > 1 && (!w.Regions[parent].Owner || w.Regions[parent].Record))
            parent = w.Regions[parent].Parent;
        Id grant = Declare(w, w.ScopeId, 0, kind, 0, 0);
        auto& item = w.Names[grant];
        item.Previous = parent;
        item.TokenId = name;
        item.Offset = pattern;
        item.Member = scope.FirstFriend;
        scope.FirstFriend = grant;
    }

    auto CheckAccess(Workspace& w, Id symbol) noexcept -> bool
    {
        return CanAccess(w, symbol) || Fail(w, "member is inaccessible in this context");
    }

    auto SpliceName(Workspace& w, Id owner) noexcept -> Id;

    auto PackPosition(Workspace& w, Id id) noexcept -> Id;

    auto IndexedTemplate(Workspace& w, Id id) noexcept -> Id
    {
        const auto& pack = w.Names[id];
        if (pack.Kind != PackArgument || !pack.Member) return id;
        const auto& instance = w.Instances[pack.Member];
        const auto& pattern = w.Patterns[instance.PatternId];
        Id slot = TemplateSlot(pattern, pack.Name);
        if (slot == pattern.Count || !pattern.Templates[slot]) return id;
        if (Kind(w) == Dots && w.Stream[w.Position + 1].Kind == '[' && !archives.Draft)
            return Fail(w, "template pack indexing requires C++29");
        Id index = PackPosition(w, id);
        if (!index) return id;
        Id target = static_cast<Id>(instance.Keys[pack.Offset + index - 1]);
        if (target > w.Symbols || !TemplateMatches(pattern.Templates[slot], w.Names[target].Kind))
            return Fail(w, "incompatible template pack element");
        return target;
    }

    auto Qualified(Workspace& w, bool baseMember = false) noexcept -> Id
    {
        Id start = w.Position;
        bool global = Take(w, Qualify);
        if (Kind(w) != Identifier)
        {
            w.Position = start;
            return 0;
        }
        Id name = Name(w);
        Id id = global ? Find(w, 1, name) : Lookup(w, w.ScopeId, name);
        // Ordinary lookup in a template observes the declarations that
        // preceded its definition. Associated-class lookup is performed
        // separately after the call argument types are known.
        Id function = w.ConstantFunction ? w.ConstantFunction : w.Current;
        Id origin = w.Routines[function].Origin;
        if (origin && id > origin && !global && Kind(w) == '(' &&
            w.Names[id].Kind == Routine && !w.Routines[w.Names[id].Offset].Owner &&
            w.Names[id].ModuleId == w.Names[origin].ModuleId)
        {
            const auto& later = w.Names[id];
            for (Id prior = later.Next; prior; prior = w.Names[prior].Next)
            {
                const auto& item = w.Names[prior];
                if (prior < origin && item.Scope == later.Scope && item.Name == name &&
                    (item.Kind == Routine || item.Kind == GenericFunction) && Visible(w, prior))
                {
                    id = prior;
                    break;
                }
            }
        }
        // A nested-name-specifier only considers types and namespaces.
        // A field named like a namespace must not hide that namespace.
        if (!global && Kind(w) == Qualify && !Region(w, id))
        {
            for (Id s = w.ScopeId; s; s = w.Regions[s].Parent)
            {
                Id candidate = Imported(w, s, name, 0);
                if (!Region(w, candidate)) continue;
                id = candidate;
                break;
            }
        }
        if (Kind(w) == '<' && w.Names[id].Kind == Routine)
        {
            Id origin = w.Routines[w.Names[id].Offset].Origin;
            if (origin) id = origin;
        }
        if (Kind(w) == '<' && w.Names[id].Kind == Alias)
        {
            Id instance = w.Shapes[w.Names[id].TypeId].Generic;
            Id original = w.Patterns[w.Instances[instance].PatternId].SymbolId;
            if (instance && w.Names[original].Name == name)
            {
                // An injected class name with template arguments starts a
                // fresh lookup, including partial specializations declared
                // between this class template and its instantiation.
                id = Find(w, w.Names[original].Scope, name);
                if (!id) id = original;
            }
        }
        if (w.Names[id].Kind == PackArgument) id = IndexedTemplate(w, id);
        if (Kind(w) == '<' && TemplateName(w.Names[id].Kind)) id = Specialize(w, id);
        while (id && Kind(w) == Qualify)
        {
            if (baseMember && w.Names[id].Kind == Alias &&
                (w.Stream[w.Position + 1].Link == w.Names[id].Name || Is(w, w.Position + 1, "operator")))
                break;
            ++w.Position;
            bool space = w.Names[id].Kind == Namespace;
            if (w.Names[id].Kind == Alias) Complete(w, w.Names[id].TypeId);
            Id scope = Region(w, id);
            Eat(w, "template");
            if (scope && Kind(w) == '[' && w.Stream[w.Position + 1].Kind == ':')
                return SpliceName(w, w.Regions[scope].Record);
            if (!scope || Kind(w) != Identifier)
            {
                id = 0;
                break;
            }
            name = Name(w);
            id = space ? Imported(w, scope, name, 0) : Find(w, scope, name);
            if (!space && !CheckAccess(w, id)) return 0;
            if (Kind(w) == '<' && TemplateName(w.Names[id].Kind)) id = Specialize(w, id);
        }
        if (!id) w.Position = start;
        return id;
    }

    auto Qualifiers(Workspace& w) noexcept -> Id
    {
        Id cv = 0;
        while (Kind(w))
        {
            if (Eat(w, "const")) cv |= 1;
            else if (Eat(w, "volatile")) cv |= 2;
            else if (!Eat(w, "__restrict")) break;
        }
        return cv;
    }

    auto TypeName(Workspace& w, bool preserve = false, Id* objectCv = nullptr, Id* pointedCv = nullptr) noexcept -> Id;
    auto Dimensions(Workspace& w, Id type) noexcept -> Id;
    auto SignatureType(Workspace& w, Id result) noexcept -> Id;
    auto ReflectionOperand(Workspace& w) noexcept -> Id;
    auto ConstExpr(Workspace& w, Id minimum, bool angle = false, Id* resultType = nullptr) noexcept -> Word;
    auto ConstCondition(Workspace& w) noexcept -> bool;

    auto ValueKey(Workspace& w, Id expected) noexcept -> Word
    {
        if (expected < TypeLimit && (expected == Auto || w.Shapes[expected].Kind == PointerType))
        {
            if (Kind(w) == String) return Fail(w, "string literal cannot be a pointer template argument");
            Id start = w.Position;
            Id target = Qualified(w);
            const auto& variable = w.Names[target];
            const auto& array = w.Shapes[variable.TypeId];
            if (variable.Kind == Global && array.Kind == ArrayType &&
                (Kind(w) == ',' || Kind(w) == '>' || Kind(w) == ShiftRight))
            {
                Id pointer = PointerTo(w, array.Base);
                Word address = ObjectPointer(target);
                if (expected != Auto && Unqualified(w, w.Shapes[expected].Base) != Unqualified(w, array.Base))
                    return Fail(w, "array element type does not match template parameter");
                return expected == Auto ? TypedKey(w, pointer, address) : address;
            }
            w.Position = start;
        }
        Id type = 0;
        Word value = ConstExpr(w, 2, true, &type);
        return expected == Auto ? TypedKey(w, type, value) : value;
    }

    auto BindValueKey(Workspace& w, Id name, Id type, Word key, Id flags = 0) noexcept -> void
    {
        Word value = ArgumentValue(w, type, key);
        Id id = Declare(w, w.ScopeId, name, Constant, type, flags);
        w.Names[id].Value = value;
    }

    // Use a one-based position for both implicit expansion and explicit
    // pack indexing. The parser keeps zero for an unexpanded pack.
    auto PackPosition(Workspace& w, Id id) noexcept -> Id
    {
        if (Kind(w) == Dots && w.Stream[w.Position + 1].Kind == '[')
        {
            w.Position += 2;
            Word index = ConstExpr(w, 2);
            Need(w, ']');
            if (index >= w.Names[id].Value) return Fail(w, "pack index out of range");
            return static_cast<Id>(index) + 1;
        }
        if (w.Expansion > w.Names[id].Value) return Fail(w, "invalid pack expansion");
        return w.Expansion;
    }


    auto DeclvalType(Workspace& w) noexcept -> Id
    {
        Need(w, '<');
        Id type = TypeName(w);
        Need(w, '>');
        Need(w, '(');
        Need(w, ')');
        return type;
    }

    auto ConditionalType(Workspace& w) noexcept -> Id
    {
        Id types[2]{};
        ++w.Position;
        for (Id i = 0; i < 2; ++i)
        {
            Need(w, i ? ':' : '?');
            Take(w, Qualify);
            if (Eat(w, "std")) Need(w, Qualify);
            if (!Eat(w, "declval")) return Fail(w, "expected declval in conditional type");
            Id type = DeclvalType(w);
            types[i] = type == VoidType ? type : ReferenceTo(w, type, true);
        }
        if (types[0] == types[1]) return types[0];
        Id a = Plain(w, types[0]);
        Id b = Plain(w, types[1]);
        if (Unqualified(w, a) == Unqualified(w, b))
        {
            Id type = WithQualifiers(w, a, w.Shapes[b].Cv);
            if (a != types[0] && b != types[1]) return ReferenceTo(w, type,
                RValueReference(w, types[0]) && RValueReference(w, types[1]));
            return type;
        }
        if (w.Shapes[a].Kind == RecordType || w.Shapes[b].Kind == RecordType)
            return Fail(w, "no common type for conditional expression");
        return Common(w, a, b);
    }

    auto RequiredBinary(Workspace& w, Id op, Id left, Id right, bool* safe = nullptr) noexcept -> Id;
    auto RequiredCall(Workspace& w, Id type, Id symbol = 0, bool* safe = nullptr) noexcept -> Id;
    auto RequiredSource(Workspace& w) noexcept -> Id;
    auto Unevaluated(Workspace& w, Id minimum, bool* safe = nullptr) noexcept -> Id;

    auto Splice(Workspace& w) noexcept -> bool
    {
        return Kind(w) == '[' && w.Stream[w.Position + 1].Kind == ':';
    }

    auto SpliceValue(Workspace& w) noexcept -> Word
    {
        Need(w, '[');
        Need(w, ':');
        Id kind = 0;
        Word value = ConstExpr(w, 2, false, &kind);
        Need(w, ':');
        Need(w, ']');
        if (kind != ReflectionInfo || !value) return Fail(w, "expected a reflection in splice");
        return value;
    }

    auto SpliceName(Workspace& w, Id owner = 0) noexcept -> Id
    {
        Word value = SpliceValue(w);
        Id constant = ReflectedValue(w, value);
        if (constant && !owner) return constant;
        if (value <= ReflectedName || value - ReflectedName > w.Symbols)
            return Fail(w, "expected a declaration in splice");
        Id symbol = static_cast<Id>(value - ReflectedName);
        const auto& item = w.Names[symbol];
        if (owner && w.Regions[item.Scope].Record != Unqualified(w, owner))
            return Fail(w, "spliced member does not belong to this class");
        if (!CheckAccess(w, symbol)) return 0;
        return symbol;
    }

    auto BaseType(Workspace& w, bool preserve = false, Id* objectCv = nullptr) noexcept -> Id
    {
        Id start = w.Position;
        Id cv = Qualifiers(w);
        Id type = 0;
        if (Splice(w)) type = ReflectedType(w, SpliceValue(w));
        else if (At(w, "template") && w.Stream[w.Position + 1].Kind == '[')
        {
            ++w.Position;
            Id target = SpliceName(w);
            if (!TemplateName(w.Names[target].Kind) || Kind(w) != '<')
                return Fail(w, "expected a reflected template");
            Id symbol = Specialize(w, target);
            if (w.Names[symbol].Kind != Alias) return Fail(w, "expected a type specialization");
            type = w.Names[symbol].TypeId;
        }
        else if (Eat(w, "decltype"))
        {
            if (Kind(w) != '(') return Fail(w, "invalid decltype expression");
            Id end = w.Stream[w.Position].Link;
            ++w.Position;
            if (Eat(w, "static_cast") || Eat(w, "reinterpret_cast") || Eat(w, "const_cast"))
            {
                Need(w, '<');
                type = BaseType(w);
                while (Take(w, '*')) type = PointerTo(w, type);
                Need(w, '>');
                if (Kind(w) == '(' && w.Stream[w.Stream[w.Position].Link + 1].Kind == '-' &&
                    w.Shapes[type].Kind == PointerType) type = Long;
            }
            else if ((At(w, "true") || At(w, "false")) && w.Stream[w.Position + 1].Kind == '?')
                type = ConditionalType(w);
            else if (Eat(w, "auto")) type = Auto;
            else if (Eat(w, "nullptr")) type = NullPointer;
            else if (Take(w, '^') && Take(w, '^'))
            {
                if (!ReflectionOperand(w)) return Fail(w, "invalid reflection operand");
                if (w.Position != end) return Fail(w, "invalid reflection operand");
                type = ReflectionInfo;
            }
            else if (Take(w, '*'))
            {
                Id source = Eat(w, "declval") ? DeclvalType(w) : w.Names[Qualified(w)].TypeId;
                Id pointer = Decay(w, source);
                if (w.Shapes[pointer].Kind == PointerType)
                    type = ReferenceTo(w, w.Shapes[pointer].Base);
            }
            else if (At(w, "sizeof") || At(w, "alignof")) type = ULong;
            else if (At(w, "nullptr")) type = PointerTo(w, VoidType);
            else if (Eat(w, "declval"))
            {
                type = DeclvalType(w);
                while (Take(w, '.'))
                {
                    Id object = Plain(w, type);
                    Complete(w, object);
                    Id member = Find(w, w.Shapes[object].Scope, Name(w));
                    if (Kind(w) == '(') Group(w);
                    type = w.Names[member].TypeId;
                }
            }
            else type = Unevaluated(w, 3);
            if (!type && !w.Substituting) return Fail(w, "unknown decltype operand");
            w.Position = end + 1;
        }
        else if (Eat(w, "__builtin_va_list"))
        {
            // SysV x86-64 uses one 24-byte record, passed by address.
            // Win64 advances a pointer over homed 8-byte argument slots.
            if (!w.ArgumentListType) w.ArgumentListType = (w.Options & WindowsHost)
                ? PointerTo(w, Char) : ArrayOf(w, ULong, 3);
            type = w.ArgumentListType;
        }
        else if (Eat(w, "void")) type = VoidType;
        else if (Eat(w, "bool")) type = Boolean;
        else if (Eat(w, "wchar_t")) type = w.Options & WindowsHost ? UShort : Int;
        else if (Eat(w, "char8_t")) type = UChar;
        else if (Eat(w, "char16_t")) type = UShort;
        else if (Eat(w, "char32_t")) type = UInt;
        else if (Eat(w, "__SIZE_TYPE__") || Eat(w, "__UINT64_TYPE__") || Eat(w, "__UINTPTR_TYPE__"))
            type = w.Options & WindowsHost ? ULong : CULong;
        else if (Eat(w, "__UINT32_TYPE__")) type = UInt;
        else if (Eat(w, "__UINT16_TYPE__")) type = UShort;
        else if (Eat(w, "__UINT8_TYPE__")) type = UChar;
        else if (Eat(w, "__INT64_TYPE__")) type = w.Options & WindowsHost ? Long : CLong;
        else if (Eat(w, "__INT32_TYPE__")) type = Int;
        else if (Eat(w, "__INT16_TYPE__")) type = Short;
        else if (Eat(w, "auto")) type = Auto;
        else if (Eat(w, "float")) type = Float;
        else if (Eat(w, "double")) type = Double;
        else
        {
            bool positive = Eat(w, "unsigned");
            bool sign = !positive && Eat(w, "signed");
            if (Eat(w, "char")) type = positive ? UChar : sign ? SChar : Char;
            else if (Eat(w, "short"))
            {
                Eat(w, "int");
                type = positive ? UShort : Short;
            }
            else if (Eat(w, "long"))
            {
                if (Eat(w, "double")) type = LongDouble;
                else
                {
                    bool twice = Eat(w, "long");
                    Eat(w, "int");
                    type = twice ? (positive ? ULong : Long) : (positive ? CULong : CLong);
                }
            }
            else if (Eat(w, "int") || positive || sign) type = positive ? UInt : Int;
            else
            {
                Eat(w, "typename");
                Id symbol = Qualified(w);
                if (w.Names[symbol].Kind == Alias) type = w.Names[symbol].TypeId;
                else if (w.Names[symbol].Kind == PackArgument && w.Names[symbol].Member)
                {
                    const auto& instance = w.Instances[w.Names[symbol].Member];
                    const auto& binding = w.Names[symbol];
                    if (!binding.TypeId)
                    {
                        Id position = PackPosition(w, symbol);
                        if (position) type = static_cast<Id>(instance.Keys[binding.Offset + position - 1]);
                    }
                }
            }
        }
        if (!type)
        {
            w.Position = start;
            return 0;
        }
        cv |= Qualifiers(w);
        if (objectCv) *objectCv = cv | w.Shapes[Plain(w, type)].Cv;
        return preserve ? WithQualifiers(w, type, cv) : Unqualified(w, type);
    }

    // Suffixes are identifiers adjacent to the literal. Resolve them
    // separately from ordinary functions with the same identifier.
    auto LiteralSuffix(Workspace& w, Id& type) noexcept -> Id
    {
        if (Kind(w) != Identifier) return 0;
        const auto& token = w.Stream[w.Position - 1];
        if (token.Begin + token.Length != w.Stream[w.Position].Begin) return 0;
        Id key = LiteralBase + Name(w);
        if (token.Kind == Literal) type = Floating(type) ? LongDouble : ULong;
        Id first = Lookup(w, w.ScopeId, key);
        for (Id id = first; id; id = w.Names[id].Next)
        {
            const auto& entry = w.Names[id];
            if (entry.Name != key || entry.Scope != w.Names[first].Scope || entry.Kind != Routine) continue;
            const auto& fn = w.Routines[entry.Offset];
            Id arity = token.Kind == String ? 2 : 1;
            if (fn.Count != arity || (fn.Flags & Deleted) || w.Arguments[fn.First].TypeId != type) continue;
            if (arity == 1 || MachineType(w, w.Arguments[fn.First + 1].TypeId) == ULong) return id;
        }
        return Fail(w, "no matching literal operator");
    }

    // Determine expression types without executing the operands. In
    // particular, decltype(a{} / b{}) does not divide by zero.
    auto Unevaluated(Workspace& w, Id minimum, bool* safe) noexcept -> Id
    {
        Id type = 0;
        Id kind = Kind(w);
        if (kind == Literal || kind == Character)
        {
            Number(w, type);
            Id literal = LiteralSuffix(w, type);
            if (literal) type = w.Names[literal].TypeId;
        }
        else if (Eat(w, "true") || Eat(w, "false")) type = Boolean;
        else if (Take(w, '('))
        {
            Id start = w.Position;
            type = Unevaluated(w, 3, safe);
            if (w.Position == start + 1 && w.Stream[start].Kind == Identifier && type &&
                !Is(w, start, "true") && !Is(w, start, "false"))
                type = ReferenceTo(w, Plain(w, type));
            Need(w, ')');
        }
        else if (Take(w, '+') || Take(w, '-') || Take(w, '!') || Take(w, '~'))
        {
            Id operand = Unevaluated(w, 13, safe);
            if (!operand) return 0;
            type = kind == '!' ? Boolean : Common(w, operand, Int);
        }
        else
        {
            Id id = Qualified(w);
            if (safe && w.Names[id].Kind == GenericFunction && Kind(w) == '<') id = Specialize(w, id);
            if (id)
            {
                type = w.Names[id].TypeId;
                // Parameter copies and structured bindings use private
                // addresses. decltype still sees the declared value type.
                if (w.Names[id].IndirectValue)
                    type = WithQualifiers(w, Plain(w, type), w.Names[id].ObjectCv);
            }
            else type = BaseType(w, true);
            if (safe && Kind(w) == '(' && w.Names[id].Kind == Routine)
                type = RequiredCall(w, 0, id, safe);
            else if (safe && Kind(w) == '(' && w.Shapes[Plain(w, type)].Kind == RecordType &&
                w.Names[id].Kind != Alias)
            {
                Id owner = Plain(w, type);
                Id method = Find(w, w.Shapes[owner].Scope, OperatorBase + '(');
                type = method ? RequiredCall(w, owner, method, safe) : 0;
            }
            else if (Kind(w) == '{' || Kind(w) == '(')
            {
                Group(w);
                if (safe && w.Shapes[type].Kind == RecordType)
                {
                    Complete(w, type);
                    Id init = w.Shapes[type].Constructor;
                    if (init && !(w.Routines[init].Flags & NoThrow)) *safe = false;
                }
            }
            while ((safe || w.Substituting) && type && (Kind(w) == '.' || Kind(w) == Arrow))
            {
                type = Plain(w, type);
                if (Take(w, Arrow)) type = w.Shapes[type].Base;
                else Need(w, '.');
                type = RequiredCall(w, type, 0, safe);
            }
        }
        while (type && !w.Status)
        {
            Id op = Kind(w);
            Id level = Precedence(op);
            if (level < minimum) break;
            ++w.Position;
            Id rhs = Unevaluated(w, level + 1, safe);
            type = RequiredBinary(w, op, type, rhs, safe);
        }
        return type;
    }

    auto MemberOwner(Workspace& w) noexcept -> Id
    {
        Id symbol = Lookup(w, w.ScopeId, Name(w));
        Need(w, Qualify);
        Need(w, '*');
        if (w.Names[symbol].Kind != Alias) return Fail(w, "expected a class name");
        return w.Names[symbol].TypeId;
    }

    auto Declarator(Workspace& w, Id type, bool preserve = false, Id* objectCv = nullptr,
                    Id* pointedCv = nullptr) noexcept -> Id
    {
        while (Take(w, '*'))
        {
            if (w.Shapes[type].Kind == ReferenceType) return Fail(w, "pointer to a reference");
            if (objectCv && pointedCv) *pointedCv = *objectCv;
            Id cv = Qualifiers(w);
            if (objectCv && Kind(w) == '*') type = WithQualifiers(w, type, *objectCv);
            type = PointerTo(w, type);
            if (objectCv) *objectCv = cv;
            if (preserve) type = WithQualifiers(w, type, cv);
        }
        if (Kind(w) == Identifier && w.Stream[w.Position + 1].Kind == Qualify &&
            w.Stream[w.Position + 2].Kind == '*')
        {
            type = MemberPointerTo(w, MemberOwner(w), type);
            Id cv = Qualifiers(w);
            if (objectCv) *objectCv = cv;
            if (preserve) type = WithQualifiers(w, type, cv);
        }
        if (Unqualified(w, type) == VoidType && (Kind(w) == '&' || Kind(w) == Both))
            return Fail(w, "reference to void");
        if (Take(w, '&')) type = ReferenceTo(w, type);
        else if (Take(w, Both)) type = ReferenceTo(w, type, true);
        const auto& object = w.Shapes[Plain(w, type)];
        if (pointedCv && object.Kind == PointerType) *pointedCv |= w.Shapes[object.Base].Cv;
        return type;
    }

    auto TypeName(Workspace& w, bool preserve, Id* objectCv, Id* pointedCv) noexcept -> Id
    {
        Id type = BaseType(w, preserve, objectCv);
        if (!type) return 0;
        if (Kind(w) == '(' && w.Stream[w.Position + 1].Kind == '*'
            && w.Stream[w.Position + 2].Kind == ')' && w.Stream[w.Position + 3].Kind == '['
            && w.Stream[w.Position + 4].Kind == ']')
        {
            w.Position += 5;
            return PointerTo(w, ArrayOf(w, type, 0));
        }
        return Declarator(w, type, preserve, objectCv, pointedCv);
    }

    auto ReflectionOperand(Workspace& w) noexcept -> Id
    {
        if (Kind(w) == Qualify && w.Stream[w.Position + 1].Kind != Identifier)
        {
            ++w.Position;
            return 1;
        }
        Id start = w.Position;
        Id id = Qualified(w);
        if (id && w.Names[id].Kind == Constant && w.Names[id].Previous &&
            w.Shapes[w.Names[id].TypeId].Kind == EnumType)
            return Fail(w, "an enumerator introduced by using cannot be reflected by its alias");
        if (id && w.Names[id].Kind != Alias) return ReflectDeclaration(w, id);
        w.Position = start;
        Id type = TypeName(w, true);
        if (!type) return Fail(w, "expected a reflected name or type");
        // In ^^T && expr, the operator belongs to the surrounding
        // expression. Keep a trailing && in a type-id such as ^^T&&).
        if (w.Shapes[type].Kind == ReferenceType && w.Position > start &&
            (w.Stream[w.Position - 1].Kind == Both || w.Stream[w.Position - 1].Kind == '&') &&
            (Kind(w) == Identifier || Kind(w) == '^' || Kind(w) == '!' || Kind(w) == '('))
        {
            --w.Position;
            type = Plain(w, type);
        }
        if (Kind(w) == '[') type = Dimensions(w, type);
        if (Kind(w) == '(') type = SignatureType(w, type);
        if (id && type == w.Names[id].TypeId) return ReflectDeclaration(w, id);
        return ReflectType(w, type);
    }

    // A nested specialization can refer to a pack owned by a different
    // scope. Always expand against the binding that declared the pack.
    auto PackIn(Workspace& w, Id begin, Id end, bool required = true) noexcept -> Id
    {
        Id pack = 0;
        for (Id at = begin; at < end; ++at)
        {
            if (w.Stream[at].Kind != Identifier) continue;
            if (w.Stream[at + 1].Kind == Dots)
            {
                if (Is(w, at, "sizeof") && w.Stream[at + 2].Kind == '(')
                {
                    at = w.Stream[at + 2].Link;
                    continue;
                }
                if (w.Stream[at + 2].Kind == '[') continue;
            }
            Id name = Lookup(w, w.ScopeId, w.Stream[at].Link);
            if (w.Names[name].Kind != PackArgument) continue;
            if (pack && w.Names[pack].Value != w.Names[name].Value)
                return Fail(w, "mismatched pack lengths");
            pack = name;
        }
        if (!pack && required) return Fail(w, "expansion contains no parameter pack");
        return pack;
    }

    auto Record(Workspace& w, Id flags, Id alignment, bool alias = false) noexcept -> Id;
    auto ConstTruth(Workspace& w, Word value, Id type) noexcept -> bool;
    auto ConstDecision(Workspace& w) noexcept -> bool;
    auto ConstStep(Workspace& w, Id id, Id op, bool postfix, Id* result = nullptr) noexcept -> Word;
    auto ConstAggregate(Workspace& w, Id type, bool omitted = false, bool defaults = false,
        bool defaulted = false) noexcept -> Word;
    auto ConstObject(Workspace& w, Id type, bool empty = true) noexcept -> Word;
    auto InitConstants(Workspace& w, const Function& fn, Word receiver) noexcept -> void;
    auto SkipInitializer(Workspace& w) noexcept -> Id;

    auto InferBound(Workspace& w, Id type) noexcept -> void;

    auto InitializeStorage(Workspace& w, Id id, Id count, Id type) noexcept -> void
    {
        Id close = Take(w, '{') ? '}' : Take(w, '(') ? ')' : 0;
        if (!ConstantStorage(w, id, count, type, close != 0) || !close) return;
        Id index = 0;
        while (Kind(w) && Kind(w) != close)
        {
            if (index >= count)
            {
                Fail(w, "too many constant initializers");
                return;
            }
            Id source = Int;
            Word value = ConstExpr(w, 2, false, &source);
            w.Names[w.Names[id].Offset + index++].Value = ConstantCast(w, value, source, type);
            if (!Take(w, ',')) break;
        }
        Need(w, close);
    }

    auto AllocateConstant(Workspace& w, Id* resultType) noexcept -> Word
    {
        Id type = TypeName(w);
        if (!type) return Fail(w, "missing constant allocation type");
        bool array = Take(w, '[');
        Word count = 1;
        if (array)
        {
            count = ConstExpr(w, 2);
            Need(w, ']');
            if (count >= SymbolLimit) return Limit(w, "constant allocation too large");
        }
        Id id = Declare(w, w.ScopeId, 0, Allocation, type, 0);
        w.Names[id].Member = static_cast<Id>(count);
        w.Names[id].Init = array;
        ++w.LiveAllocations;
        InitializeStorage(w, id, static_cast<Id>(count), type);
        if (resultType) *resultType = PointerTo(w, type);
        return ObjectPointer(id);
    }

    auto ExplicitField(Workspace& w) noexcept -> Id
    {
        if (!w.ConstantMemberScope) return Fail(w, "this requires a constant member function");
        Need(w, Arrow);
        Id id = Find(w, w.ConstantMemberScope, Name(w));
        if (!id) return Fail(w, "unknown constant member");
        return id;
    }

    auto ConstUpdate(Workspace& w) noexcept -> void
    {
        Id op = Kind(w);
        bool prefix = Take(w, PlusPlus) || Take(w, MinusMinus);
        bool indirect = Take(w, '*');
        Id id = 0;
        if (Take(w, '('))
        {
            Id start = w.Position;
            Id source = 0;
            Word condition = w.Stream[start + 1].Kind == ')' ? 0 : ConstExpr(w, 3, false, &source);
            if (Take(w, '?'))
            {
                Id yes = Qualified(w);
                Need(w, ':');
                Id no = Qualified(w);
                if (!yes || !no || w.Names[yes].TypeId != w.Names[no].TypeId)
                {
                    Fail(w, "conditional assignment requires compatible lvalues");
                    return;
                }
                id = ConstTruth(w, condition, source) ? yes : no;
            }
            else
            {
                w.Position = start;
                id = Qualified(w);
            }
            Need(w, ')');
        }
        else id = Eat(w, "this") ? ExplicitField(w) : Qualified(w);
        while (Take(w, '.'))
        {
            const auto& object = w.Names[id];
            Id member = Find(w, w.Shapes[object.TypeId].Scope, Name(w));
            if (!StoredRecord(w, object.TypeId))
            {
                Fail(w, "expected a stored constant record");
                return;
            }
            id = StoredField(w, object.Value, member);
        }
        if (indirect || Kind(w) == '[')
        {
            Word pointer = w.Names[id].Value;
            Id type = w.Names[id].TypeId;
            if (Take(w, '['))
            {
                Word index = ConstExpr(w, 2);
                Need(w, ']');
                pointer = ShiftPointer(w, pointer, index);
            }
            id = ConstantLvalue(w, pointer, w.Shapes[type].Base);
        }
        auto& target = w.Names[id];
        if (target.Kind != Constant || (target.Flags & Immediate))
        {
            Fail(w, "constant evaluation cannot modify this object");
            return;
        }
        if (!prefix)
        {
            op = Kind(w);
            ++w.Position;
        }
        if ((op == PlusPlus || op == MinusMinus) && w.Shapes[target.TypeId].Kind == RecordType)
        {
            ConstStep(w, id, op, !prefix);
            return;
        }
        if (target.Uninitialized && op != '=') Fail(w, "read of uninitialized constant");
        Word result = target.Value;
        if (op == PlusPlus) ++result;
        else if (op == MinusMinus) --result;
        else if (op == '=') result = ConstExpr(w, 2);
        else if (op >= Compound)
            result = Fold(w, op - Compound, result, ConstExpr(w, 2), IsSigned(w, target.TypeId));
        else Fail(w, "expected assignment in constant evaluation");
        target.Value = Truncate(w, result, target.TypeId);
        target.Uninitialized = false;
    }

    auto ConstBindings(Workspace& w, Id flags, bool reference = false) noexcept -> void;

    auto ConstInvoke(Workspace& w, Id id, Word* args, Id count, Word receiver = 0,
        Id object = 0, Id* referent = nullptr, const Id* bindings = nullptr) noexcept -> Word;

    auto ConstReference(Workspace& w, Id name, Id type) noexcept -> Id
    {
        Id source = Qualified(w);
        const auto& original = w.Names[source];
        if (original.Kind != Constant) return Fail(w, "expected a constant lvalue");
        Id target = source;
        Id conversion = Find(w, w.Shapes[original.TypeId].Scope, ConversionBase + type);
        if (conversion && w.Names[conversion].Kind == Routine)
        {
            const auto& fn = w.Routines[w.Names[conversion].Offset];
            if ((fn.Flags & ExplicitMember) || fn.Count) return Fail(w, "invalid implicit reference conversion");
            if (!CheckAccess(w, conversion)) return 0;
            if ((original.Flags & Immediate) && !(fn.Flags & ReadOnly))
                return Fail(w, "non-const conversion on a constant object");
            ConstInvoke(w, conversion, nullptr, 0, original.Value, source, &target);
        }
        if (!target || !ConstantLifetime(w, target)) return Fail(w, "invalid constant reference target");
        Id actual = w.Names[target].TypeId;
        if (Plain(w, type) != Auto && !SameValueType(w, Plain(w, type), actual))
            return Fail(w, "incompatible constant reference types");
        Id alias = Declare(w, w.ScopeId, name, ObjectAlias, actual, 0);
        w.Names[alias].Offset = target;
        return alias;
    }

    auto ConstVariable(Workspace& w, Id type, bool immediate) noexcept -> Id
    {
        Id key = DeclaredName(w);
        if (Kind(w) == '[')
        {
            Id array = Dimensions(w, type);
            Take(w, '=');
            InferBound(w, array);
            Id object = Declare(w, w.ScopeId, key, Constant, array, immediate ? Immediate : 0);
            w.Names[object].Value = ObjectPointer(object);
            InitializeStorage(w, object, w.Shapes[array].Count, type);
            return object;
        }
        if (Kind(w) == ';' || Kind(w) == ',')
        {
            if (type == Auto || immediate) return Fail(w, "missing constant initializer");
            Id local = Declare(w, w.ScopeId, key, Constant, type, 0);
            if (w.Shapes[type].Kind == RecordType)
            {
                Complete(w, type);
                w.Names[local].Value = w.Shapes[type].Constructor ? ConstObject(w, type)
                    : ConstAggregate(w, type, true, true);
            }
            else w.Names[local].Uninitialized = true;
            return local;
        }
        bool copy = Kind(w) != '{' && Kind(w) != '(';
        if (copy) Need(w, '=');
        if (w.Shapes[type].Kind == RecordType) Complete(w, type);
        if (w.Shapes[type].Kind == ReferenceType && !RValueReference(w, type) &&
            Kind(w) == Identifier && (w.Stream[w.Position + 1].Kind == ';' || w.Stream[w.Position + 1].Kind == ','))
            return ConstReference(w, key, type);
        Word initial = 0;
        Id source = Int;
        if (w.Shapes[type].Kind == RecordType && (Kind(w) == '{' ||
            (!copy && Kind(w) == '(' && (w.Shapes[type].Constructor || w.Shapes[type].Inherited))))
        {
            initial = Kind(w) == '(' ? ConstObject(w, type, false) : ConstAggregate(w, type);
            source = type;
        }
        else
        {
            bool braces = Take(w, '{');
            if (Kind(w) != '}') initial = ConstExpr(w, 2, false, &source);
            if (braces) Need(w, '}');
        }
        if (type == Auto) type = source;
        Id local = Declare(w, w.ScopeId, key, Constant, type, immediate ? Immediate : 0);
        w.Names[local].Value = ConstantCast(w, initial, source, type);
        return local;
    }

    auto ConstLocal(Workspace& w) noexcept -> void
    {
        if (Eat(w, "delete"))
        {
            bool array = Take(w, '[');
            if (array) Need(w, ']');
            Word pointer = ConstExpr(w, 2);
            ReleaseConstant(w, pointer, array);
            return;
        }
        bool immediate = Eat(w, "constexpr");
        Id type = TypeName(w);
        if (!type)
        {
            Id start = w.Position;
            Id entity = Qualified(w);
            bool call = (Kind(w) == '(' && (w.Stream[w.Stream[w.Position].Link + 1].Kind == ';' ||
                Is(w, w.Position + 1, "void"))) ||
                (Kind(w) == '.' && w.Stream[w.Position + 2].Kind == '(') ||
                (Kind(w) == '<' && w.Names[entity].Kind == GenericFunction) ||
                (Kind(w) == '(' && (w.Names[entity].Kind == Routine ||
                w.Names[entity].Kind == GenericFunction || w.Shapes[w.Names[entity].TypeId].Kind == RecordType))
                || (Kind(w) == '[' && !entity);
            w.Position = start;
            if (call) ConstExpr(w, 2);
            else ConstUpdate(w);
            return;
        }
        if (Plain(w, type) == Auto && Kind(w) == '[')
        {
            ConstBindings(w, immediate ? Immediate : 0, type != Auto);
            return;
        }
        do
        {
            ConstVariable(w, type, immediate);
        }
        while (Take(w, ','));
    }

    // Consume exactly one discarded statement. An if-chain may contain
    // only compound bodies, with no semicolon before the next function.
    auto Discard(Workspace& w) noexcept -> void
    {
        while (Kind(w) == '[' && w.Stream[w.Position + 1].Kind == '[') Group(w);
        if (Kind(w) == '{') Group(w);
        else if (Eat(w, "if"))
        {
            Eat(w, "constexpr");
            Take(w, '!');
            if (!Eat(w, "consteval"))
            {
                if (Kind(w) != '(')
                {
                    Fail(w, "missing condition");
                    return;
                }
                Group(w);
            }
            Discard(w);
            if (Eat(w, "else")) Discard(w);
        }
        else if (Eat(w, "while") || Eat(w, "for") || Eat(w, "switch"))
        {
            Group(w);
            Discard(w);
        }
        else
        {
            while (Kind(w) && Kind(w) != ';' && Kind(w) != '}') Group(w);
            Need(w, ';');
        }
    }

    auto Using(Workspace& w, Id flags) noexcept -> void;
    auto StaticAssertion(Workspace& w) noexcept -> void;
    auto ConstBlock(Workspace& w, Word& result, Id& fuel, bool method = false) noexcept -> bool;
    auto SkipValue(Workspace& w) noexcept -> void;

    struct ExpansionList
    {
        Id TypeId;
        Id Name;
        Id Body;
        Id After;
        Id Count;
        bool ConstantElements;
        bool Reflected;
        Id Record;
        Id Source;
        Id Object;
        Word Range;
        Id First[GenericLimit];
        Id Limit[GenericLimit];
        Id Position[GenericLimit];
    };

    auto NarrowField(Workspace& w, const Symbol& field, Word value) noexcept -> Word;
    auto PutConstantField(Workspace& w, Id field, Word object, Word value) noexcept -> Word;

    auto ReadExpansion(Workspace& w, ExpansionList& list, bool runtime = false) noexcept -> bool
    {
        if (!Eat(w, "for")) return Fail(w, "expected for after template");
        Need(w, '(');
        list.ConstantElements = Eat(w, "constexpr");
        list.TypeId = TypeName(w);
        if (!list.TypeId) return Fail(w, "expected a range element type");
        list.Name = Name(w);
        Need(w, ':');
        if (Kind(w) != '{')
        {
            Id start = w.Position;
            Id object = Qualified(w);
            const auto& named = w.Names[object];
            Id type = Plain(w, named.TypeId);
            bool evaluate = !runtime || list.ConstantElements;
            if (!evaluate && w.Shapes[type].Kind == RecordType && !MetaSpan(w, type) &&
                (named.Kind == Alias || named.Kind == Local || named.Kind == Global))
            {
                list.Source = start;
                if (Kind(w) == '{' || Kind(w) == '(') Group(w);
            }
            else
            {
                w.Position = start;
                list.Range = ConstExpr(w, 2, false, &type);
            }
            if (MetaSpan(w, type))
            {
                if (list.TypeId != Auto && list.TypeId != ReflectionInfo)
                    return Fail(w, "expected a reflection range element");
                list.Reflected = true;
                list.Count = static_cast<Id>(list.Range);
            }
            else
            {
                Complete(w, type);
                const auto& shape = w.Shapes[type];
                if (shape.Kind != RecordType || shape.Base || (shape.Flags & UnionType))
                    return Fail(w, "expected a decomposable expansion range");
                list.Record = type;
                if (named.Kind == Constant) list.Object = object;
                if (!list.Source) list.ConstantElements = true;
                for (Id field = shape.First; field && !w.Status; field = w.Names[field].Member)
                {
                    if (list.Count == GenericLimit) return Limit(w, "too many expansion members");
                    if (!CheckAccess(w, field)) return false;
                    list.First[list.Count++] = field;
                }
            }
            Need(w, ')');
            list.Body = w.Position;
            Discard(w);
            list.After = w.Position;
            return !w.Status;
        }
        Need(w, '{');
        while (!w.Status && Kind(w) && Kind(w) != '}')
        {
            Id first = w.Position;
            while (Kind(w) && Kind(w) != ',' && Kind(w) != '}') Group(w);
            bool expand = w.Stream[w.Position - 1].Kind == Dots;
            Id limit = w.Position - (expand ? 1 : 0);
            if (first >= limit) return Fail(w, "empty range element");
            Id pack = expand ? PackIn(w, first, limit) : 0;
            Id count = expand ? static_cast<Id>(w.Names[pack].Value) : 1;
            for (Id i = 0; i < count; ++i)
            {
                if (list.Count == GenericLimit) return Limit(w, "expansion list too large");
                list.First[list.Count] = first;
                list.Limit[list.Count] = limit;
                list.Position[list.Count++] = expand ? i + 1 : w.Expansion;
            }
            if (!Take(w, ',')) break;
        }
        Need(w, '}');
        Need(w, ')');
        list.Body = w.Position;
        Discard(w);
        list.After = w.Position;
        return !w.Status;
    }

    auto BindExpansion(Workspace& w, const ExpansionList& list, Id index) noexcept -> void
    {
        Id type = ReflectionInfo;
        Word value = 0;
        if (list.Reflected) value = MetaElement(w, list.Range, index);
        else if (list.Record)
        {
            Id id = list.First[index];
            const auto& field = w.Names[id];
            type = field.TypeId;
            if (StoredRecord(w, list.Record)) value = w.Names[StoredField(w, list.Range, id)].Value;
            else value = NarrowField(w, field, list.Range >> (8 * field.Offset + field.BitShift));
        }
        else
        {
            Id saved = w.Expansion;
            w.Expansion = list.Position[index];
            w.Position = list.First[index];
            value = ConstExpr(w, 2, false, &type);
            if (w.Position != list.Limit[index]) Fail(w, "invalid template for element");
            w.Expansion = saved;
        }
        w.ScopeId = NewScope(w, w.ScopeId);
        Id target = Plain(w, list.TypeId) == Auto ? type : Plain(w, list.TypeId);
        Id local = Declare(w, w.ScopeId, list.Name, Constant, target, 0);
        w.Names[local].Value = ConstantCast(w, value, type, target);
    }

    constexpr Id ConstBreak = 1;
    constexpr Id ConstContinue = 2;
    constexpr Id ConstThrow = 3;

    auto ConsumeFlow(Workspace& w, Id flow, Id label) noexcept -> bool;

    auto ConstExpansion(Workspace& w, Word& result, Id& fuel) noexcept -> bool
    {
        ExpansionList list{};
        if (!ReadExpansion(w, list)) return false;
        Id outer = w.ScopeId;
        bool returned = false;
        for (Id i = 0; i < list.Count && !w.Status && !returned; ++i)
        {
            BindExpansion(w, list, i);
            Id local = Find(w, w.ScopeId, list.Name);
            w.Position = list.Body;
            returned = ConstBlock(w, result, fuel);
            if (list.Record && list.Object && w.Shapes[list.TypeId].Kind == ReferenceType)
            {
                Id field = list.First[i];
                Word value = w.Names[local].Value;
                if (StoredRecord(w, list.Record)) w.Names[StoredField(w, list.Range, field)].Value = value;
                else list.Range = PutConstantField(w, field, list.Range, value);
                w.Names[list.Object].Value = list.Range;
            }
            w.ScopeId = outer;
            if (ConsumeFlow(w, ConstBreak, 0))
            {
                returned = false;
                break;
            }
            if (ConsumeFlow(w, ConstContinue, 0)) returned = false;
        }
        w.Position = list.After;
        return returned;
    }

    auto ConstRange(Workspace& w, Id end, Word& result, Id& fuel, Id label) noexcept -> bool
    {
        Id elementType = TypeName(w);
        if (!elementType) return Fail(w, "expected a range variable");
        Id key = DeclaredName(w);
        Need(w, ':');
        Id id = Qualified(w);
        const auto& array = w.Names[id];
        const auto& shape = w.Shapes[array.TypeId];
        bool local = array.Kind == Constant && array.Offset;
        if ((!local && (array.Kind != Global || !(array.Flags & Immediate))) || shape.Kind != ArrayType)
            return Fail(w, "constant range requires an array");
        Need(w, ')');
        Id start = end + 1;
        if (Kind(w) == '{') Group(w);
        else
        {
            while (Kind(w) && Kind(w) != ';') Group(w);
            Need(w, ';');
        }
        Id after = w.Position;
        Id value = local ? Declare(w, w.ScopeId, 0, Constant, shape.Base, 0)
                         : Declare(w, array.Scope, 0, Global, shape.Base, Immediate);
        w.Names[value].ModuleId = array.ModuleId;
        Id alias = Declare(w, w.ScopeId, key, ObjectAlias, shape.Base, 0);
        w.Names[alias].Offset = value;
        Id position = array.Init + 1;
        for (Id index = 0; index < shape.Count && !w.Status; ++index)
        {
            if (local)
            {
                Id element = array.Offset + index;
                if (w.Shapes[elementType].Kind == ReferenceType) w.Names[alias].Offset = element;
                else
                {
                    if (w.Names[element].Uninitialized) return Fail(w, "read of uninitialized range element");
                    w.Names[value].Value = w.Names[element].Value;
                }
            }
            else
            {
                w.Position = position;
                w.Names[value].Init = 0;
                if (Kind(w) != '}')
                {
                    w.Names[value].Init = position;
                    SkipValue(w);
                    Take(w, ',');
                    position = w.Position;
                }
            }
            w.Position = start;
            if (ConstBlock(w, result, fuel))
            {
                if (ConsumeFlow(w, ConstBreak, label)) break;
                if (!ConsumeFlow(w, ConstContinue, label)) return true;
            }
        }
        w.Position = after;
        return false;
    }

    auto HeaderHas(Workspace& w, Id wanted) noexcept -> bool
    {
        Id start = w.Position;
        while (Kind(w) && Kind(w) != ')' && Kind(w) != ';' && Kind(w) != wanted) Group(w);
        bool result = Kind(w) == wanted;
        w.Position = start;
        return result;
    }

    auto ConstControl(Workspace& w) noexcept -> bool
    {
        if (HeaderHas(w, ';'))
        {
            if (Kind(w) != ';') ConstLocal(w);
            Need(w, ';');
        }
        Id start = w.Position;
        Id type = TypeName(w);
        if (type && Plain(w, type) == Auto && Kind(w) == '[') return ConstDecision(w);
        if (type && Kind(w) == Identifier)
        {
            Id local = ConstVariable(w, type, false);
            return ConstTruth(w, w.Names[local].Value, w.Names[local].TypeId);
        }
        w.Position = start;
        return ConstCondition(w);
    }

    // A string thrown by a constant function can describe the rejected
    // argument. Only read storage owned by the evaluator.
    auto ConstantExceptionText(Workspace& w) noexcept -> void
    {
        const auto& exception = w.ConstantException;
        if (w.Shapes[exception.TypeId].Kind != PointerType ||
            Unqualified(w, w.Shapes[exception.TypeId].Base) != Char) return;
        Id text = StaticTarget(w, exception.Value);
        if (text)
        {
            const auto& literal = w.StaticObjects[text];
            if (literal.TypeId != Char) return;
            Id count = 0;
            while (count < literal.Count && w.StaticData[literal.First + count]) ++count;
            MessageText(w, literal.First, count);
            return;
        }
        Id storage = PointerObject(w, exception.Value);
        const auto& object = w.Names[storage];
        const auto& array = w.Shapes[object.TypeId];
        if (!storage || object.Kind != Constant || array.Kind != ArrayType ||
            array.Base != Char || !object.Init || w.Stream[object.Init].Kind != String) return;
        Id index = PointerIndex(exception.Value);
        while (index < array.Count && w.DetailLength < sizeof(w.Detail))
        {
            Id ch = static_cast<Id>(w.Names[object.Offset + index++].Value);
            if (!ch) break;
            w.Detail[w.DetailLength++] = ch < 32 || ch == 127 ? ' ' : static_cast<char>(ch);
        }
    }

    auto ThrowConstant(Workspace& w) noexcept -> void
    {
        if (Kind(w) == ';')
        {
            if (!w.ConstantCaught.TypeId) Fail(w, "rethrow outside a constant handler");
            w.ConstantException = w.ConstantCaught;
        }
        else
        {
            Id type = 0;
            Word value = ConstExpr(w, 2, false, &type);
            if (w.ConstantFlow == ConstThrow) return;
            type = Unqualified(w, Decay(w, type));
            if (!type || type == VoidType || w.Shapes[type].Size > 8)
                Fail(w, "unsupported constant exception object");
            w.ConstantException.TypeId = type;
            w.ConstantException.Value = value;
        }
        Need(w, ';');
        w.ConstantFlow = ConstThrow;
    }

    auto TryConstant(Workspace& w, Word& result, Id& fuel, bool method) noexcept -> bool
    {
        if (Kind(w) != '{') return Fail(w, "try requires a block");
        Id after = w.Stream[w.Position].Link + 1;
        ++w.ConstantHandlers;
        bool returned = ConstBlock(w, result, fuel, method);
        --w.ConstantHandlers;
        w.Position = after;
        if (!At(w, "catch")) return Fail(w, "missing constant handler");
        bool handled = false;
        bool all = false;
        while (Eat(w, "catch"))
        {
            if (all) return Fail(w, "catch-all must be last");
            Need(w, '(');
            all = Take(w, Dots);
            Id type = all ? 0 : Unqualified(w, Plain(w, TypeName(w)));
            Id name = Kind(w) == Identifier ? DeclaredName(w) : 0;
            Need(w, ')');
            if (Kind(w) != '{') return Fail(w, "expected a catch block");
            if (handled || w.ConstantFlow != ConstThrow || (!all && type != w.ConstantException.TypeId))
            {
                Group(w);
                continue;
            }
            handled = true;
            after = w.Stream[w.Position].Link + 1;
            Id scope = w.ScopeId;
            w.ScopeId = NewScope(w, scope);
            auto previous = w.ConstantCaught;
            w.ConstantCaught = w.ConstantException;
            w.ConstantFlow = 0;
            if (name)
            {
                Id object = Declare(w, w.ScopeId, name, Constant, type, 0);
                w.Names[object].Value = w.ConstantCaught.Value;
            }
            returned = ConstBlock(w, result, fuel, method);
            w.ConstantCaught = previous;
            w.ScopeId = scope;
            w.Position = after;
        }
        return returned;
    }

    auto ConsumeFlow(Workspace& w, Id flow, Id label) noexcept -> bool
    {
        if (w.ConstantFlow != flow || (w.ConstantLabel && w.ConstantLabel != label)) return false;
        w.ConstantFlow = 0;
        w.ConstantLabel = 0;
        return true;
    }

    auto ConstSwitch(Workspace& w, Word& result, Id& fuel, bool method, Id label) noexcept -> bool
    {
        Id parent = w.ScopeId;
        w.ScopeId = NewScope(w, parent);
        Need(w, '(');
        if (HeaderHas(w, ';'))
        {
            if (Kind(w) != ';') ConstLocal(w);
            Need(w, ';');
        }
        Id start = w.Position;
        Id type = TypeName(w);
        Word selector = 0;
        if (type && Kind(w) == Identifier)
        {
            Id variable = ConstVariable(w, type, false);
            selector = w.Names[variable].Value;
        }
        else
        {
            w.Position = start;
            selector = ConstExpr(w, 2);
        }
        Need(w, ')');
        Id end = w.Stream[w.Position].Link;
        Need(w, '{');
        Id match = 0;
        Id fallback = 0;
        while (w.Position < end && Kind(w))
        {
            if (Eat(w, "case"))
            {
                Word key = ConstExpr(w, 2);
                Need(w, ':');
                if (key == selector) match = w.Position;
            }
            else if (Eat(w, "default"))
            {
                Need(w, ':');
                fallback = w.Position;
            }
            else Group(w);
        }
        w.Position = match ? match : fallback ? fallback : end;
        bool returned = false;
        while (w.Position < end && Kind(w))
        {
            if (Eat(w, "case"))
            {
                ConstExpr(w, 2);
                Need(w, ':');
            }
            else if (Eat(w, "default")) Need(w, ':');
            else if (ConstBlock(w, result, fuel, method))
            {
                returned = !ConsumeFlow(w, ConstBreak, label);
                break;
            }
        }
        w.Position = end + 1;
        w.ScopeId = parent;
        return returned;
    }

    // The step budget is shared by all nested loops in the evaluation.
    // Scope IDs keep block locals isolated from the next iteration.
    auto ConstBlock(Workspace& w, Word& result, Id& fuel, bool method) noexcept -> bool
    {
        while (Kind(w) == '[' && w.Stream[w.Position + 1].Kind == '[') Group(w);
        bool group = Take(w, '{');
        Id outer = w.ScopeId;
        if (group) w.ScopeId = NewScope(w, outer);
        while (Kind(w) && Kind(w) != '}' && !w.ConstantFlow)
        {
            if (!fuel--)
            {
                Limit(w, "constant expression step limit");
                return false;
            }
            while (Kind(w) == '[' && w.Stream[w.Position + 1].Kind == '[') Group(w);
            if (Take(w, ';'))
            {
                if (!group) break;
                continue;
            }
            Id label = 0;
            if (archives.Draft && Kind(w) == Identifier && w.Stream[w.Position + 1].Kind == ':')
            {
                label = Name(w);
                Need(w, ':');
            }
            if (Eat(w, "throw"))
            {
                ThrowConstant(w);
                w.ScopeId = outer;
                return true;
            }
            if (At(w, "break") || At(w, "continue"))
            {
                w.ConstantFlow = At(w, "break") ? ConstBreak : ConstContinue;
                ++w.Position;
                w.ConstantLabel = archives.Draft && Kind(w) == Identifier ? Name(w) : 0;
                Need(w, ';');
                w.ScopeId = outer;
                return true;
            }
            if (Eat(w, "return"))
            {
                if (method && Kind(w) == '*' && Is(w, w.Position + 1, "this") &&
                    w.Stream[w.Position + 2].Kind == ';') w.Position += 2;
                else if (Kind(w) == ';') w.ConstantReturn = VoidType;
                else if (Kind(w) == '{')
                {
                    Id target = w.Names[w.Routines[w.ConstantFunction].SymbolId].TypeId;
                    if (w.Shapes[target].Kind == RecordType) result = ConstAggregate(w, target);
                    else
                    {
                        Need(w, '{');
                        Id source = 0;
                        if (Kind(w) != '}') result = ConstExpr(w, 2, false, &source);
                        Need(w, '}');
                        if (source) result = ConstantCast(w, result, source, target);
                    }
                    w.ConstantReturn = target;
                }
                else
                {
                    Id target = w.Names[w.Routines[w.ConstantFunction].SymbolId].TypeId;
                    if (w.Shapes[target].Kind == ReferenceType && Kind(w) == Identifier &&
                        w.Stream[w.Position + 1].Kind == ';')
                        w.ConstantReferent = Lookup(w, w.ScopeId, w.Stream[w.Position].Link);
                    result = ConstExpr(w, 2, false, &w.ConstantReturn);
                }
                Need(w, ';');
                w.ScopeId = outer;
                return true;
            }
            if (Kind(w) == '(' && w.Stream[w.Stream[w.Position].Link - 1].Kind == Dots)
            {
                Id end = w.Stream[w.Position++].Link;
                Id start = w.Position;
                Id pack = PackIn(w, start, end - 2);
                Id saved = w.Expansion;
                for (Id i = 0; i < w.Names[pack].Value && !w.Status; ++i)
                {
                    if (!fuel--) return Limit(w, "constant fold step limit");
                    w.Position = start;
                    w.Expansion = i + 1;
                    bool parens = Take(w, '(');
                    ConstLocal(w);
                    if (parens) Need(w, ')');
                    Need(w, ',');
                    Need(w, Dots);
                    Need(w, ')');
                }
                w.Expansion = saved;
                w.Position = end + 1;
                Need(w, ';');
                if (!group) break;
                continue;
            }
            if (Kind(w) == '{')
            {
                if (ConstBlock(w, result, fuel, method))
                {
                    w.ScopeId = outer;
                    return true;
                }
            }
            else if (Take(w, ';')) {}
            else if (Kind(w) == '[' && w.Stream[w.Position + 1].Kind == '[')
            {
                Group(w);
                Need(w, ';');
            }
            else if (Eat(w, "try"))
            {
                if (TryConstant(w, result, fuel, method))
                {
                    w.ScopeId = outer;
                    return true;
                }
            }
            else if (Eat(w, "switch"))
            {
                if (ConstSwitch(w, result, fuel, method, label))
                {
                    w.ScopeId = outer;
                    return true;
                }
            }
            else if (At(w, "struct") || At(w, "class") || At(w, "union")) Record(w, 0, 0);
            else if (Eat(w, "while"))
            {
                Id test = w.Position;
                Id loop = w.ScopeId;
                while (!w.Status)
                {
                    if (!fuel--) return Limit(w, "constant expression loop limit");
                    w.Position = test;
                    w.ScopeId = NewScope(w, loop);
                    Need(w, '(');
                    bool run = ConstControl(w);
                    Need(w, ')');
                    if (!run)
                    {
                        Discard(w);
                        break;
                    }
                    Id body = w.Position;
                    if (ConstBlock(w, result, fuel, method))
                    {
                        if (ConsumeFlow(w, ConstBreak, label))
                        {
                            w.Position = body;
                            Discard(w);
                            break;
                        }
                        if (ConsumeFlow(w, ConstContinue, label)) continue;
                        w.ScopeId = outer;
                        return true;
                    }
                }
                w.ScopeId = loop;
            }
            else if (Eat(w, "template"))
            {
                if (ConstExpansion(w, result, fuel))
                {
                    w.ScopeId = outer;
                    return true;
                }
            }
            else if (Eat(w, "for"))
            {
                Id loop = w.ScopeId;
                w.ScopeId = NewScope(w, loop);
                Id end = w.Stream[w.Position].Link;
                Need(w, '(');
                bool range = HeaderHas(w, ':') && !HeaderHas(w, '?');
                if (!range)
                {
                    if (Kind(w) != ';') ConstLocal(w);
                    Need(w, ';');
                    range = HeaderHas(w, ':') && !HeaderHas(w, '?');
                }
                if (range)
                {
                    bool returned = ConstRange(w, end, result, fuel, label);
                    w.ScopeId = returned ? outer : loop;
                    if (returned) return true;
                    if (!group) break;
                    continue;
                }
                Id test = w.Position;
                Id body = end + 1;
                w.Position = body;
                Discard(w);
                Id after = w.Position;
                while (!w.Status)
                {
                    if (!fuel--)
                    {
                        Limit(w, "constant expression loop limit");
                        return false;
                    }
                    w.Position = test;
                    if (Kind(w) != ';' && !ConstCondition(w)) break;
                    Need(w, ';');
                    Id update = w.Position;
                    w.Position = body;
                    if (ConstBlock(w, result, fuel, method))
                    {
                        if (ConsumeFlow(w, ConstBreak, label))
                        {
                            break;
                        }
                        if (!ConsumeFlow(w, ConstContinue, label))
                        {
                            w.ScopeId = outer;
                            return true;
                        }
                    }
                    w.Position = update;
                    if (Kind(w) != ')') ConstUpdate(w);
                    Need(w, ')');
                }
                w.Position = after;
                w.ScopeId = loop;
            }
            else if (Eat(w, "if"))
            {
                Id branch = w.ScopeId;
                w.ScopeId = NewScope(w, branch);
                bool run = false;
                if (At(w, "consteval") || (Kind(w) == '!' && Is(w, w.Position + 1, "consteval")))
                {
                    run = !Take(w, '!');
                    Eat(w, "consteval");
                }
                else
                {
                    Eat(w, "constexpr");
                    Need(w, '(');
                    run = ConstControl(w);
                    Need(w, ')');
                }
                for (Id i = 0; i < 2 && !w.Status; ++i)
                {
                    if (run)
                    {
                        if (ConstBlock(w, result, fuel, method))
                        {
                            w.ScopeId = outer;
                            return true;
                        }
                    }
                    else Discard(w);
                    if (i || !Eat(w, "else")) break;
                    run = !run;
                }
                w.ScopeId = branch;
            }
            else if (Eat(w, "contract_assert"))
            {
                Need(w, '(');
                if (!ConstCondition(w)) Fail(w, "constant contract assertion failed");
                Need(w, ')');
                Need(w, ';');
            }
            else if (Eat(w, "static_assert")) StaticAssertion(w);
            else if (Eat(w, "using")) Using(w, 0);
            else
            {
                ConstLocal(w);
                Need(w, ';');
            }
            if (!group) break;
        }
        if (group && !w.ConstantFlow) Need(w, '}');
        w.ScopeId = outer;
        return w.ConstantFlow != 0;
    }

    // Leave the cursor at the next predicate of the requested kind.
    // Each postcondition has its own optional name for the return value.
    auto Predicate(Workspace& w, bool post, Id& name) noexcept -> bool
    {
        name = 0;
        while (!w.Status && (At(w, "pre") || At(w, "post")))
        {
            bool result = At(w, "post");
            ++w.Position;
            if (post != result)
            {
                Group(w);
                continue;
            }
            Need(w, '(');
            if (post && Kind(w) == Identifier && w.Stream[w.Position + 1].Kind == ':')
            {
                name = Name(w);
                Need(w, ':');
            }
            return true;
        }
        return false;
    }

    // Contract parameter names belong to the declaration that introduced
    // them. A later definition can use other names for the same arguments.
    auto ContractScope(Workspace& w, const Function& fn, Id scope) noexcept -> Id
    {
        Id block = NewScope(w, scope);
        if (!fn.ContractFirst) return block;
        for (Id i = 0; i < fn.Count && !w.Status; ++i)
        {
            const auto& prior = w.Arguments[fn.ContractFirst + i];
            const auto& arg = w.Arguments[fn.First + i];
            if (!prior.Name || prior.Name == arg.Name) continue;
            Id alias = Declare(w, block, prior.Name, ObjectAlias, prior.TypeId, 0);
            w.Names[alias].Offset = Find(w, scope, arg.Name);
        }
        return block;
    }

    auto ConstContracts(Workspace& w, const Function& fn, bool post, Word result) noexcept -> void
    {
        if (!fn.Contracts || w.Status) return;
        Id resume = w.Position;
        w.Position = fn.Contracts;
        Id name = 0;
        while (Predicate(w, post, name))
        {
            Id scope = w.ScopeId;
            w.ScopeId = ContractScope(w, fn, scope);
            if (name)
            {
                Id type = w.Names[fn.SymbolId].TypeId;
                Id value = Declare(w, w.ScopeId, name, Constant, type, Immediate);
                w.Names[value].Value = Truncate(w, result, type);
            }
            if (!ConstCondition(w)) Fail(w, post ? "constant postcondition failed" :
                                               "constant precondition failed");
            Need(w, ')');
            w.ScopeId = scope;
        }
        w.Position = resume;
    }

    auto LiteralMessage(Workspace& w, Id start, Id end) noexcept -> void
    {
        Id count = StringUnits(w, start, end, Char);
        Id first = StaticWords(w, count);
        if (w.Status || !count) return;
        StringUnits(w, start, end, Char, nullptr, w.StaticData + first);
        MessageText(w, first, count - 1);
    }

    auto DeletedCall(Workspace& w, const Function& fn) noexcept -> Id
    {
        if (fn.DeleteToken && w.Stream[fn.DeleteToken + 1].Kind == '(')
        {
            Id start = fn.DeleteToken + 2;
            Id end = start;
            while (w.Stream[end].Kind == String) ++end;
            LiteralMessage(w, start, end);
        }
        return Fail(w, "use of deleted function");
    }


    // Bind inherited members first. A declaration in the derived class can
    // hide a base name without replacing the storage belonging to that base.
    auto BindConstantFields(Workspace& w, Id type, Word receiver, Id cv, bool stored) noexcept -> void
    {
        if (w.Shapes[type].Base) BindConstantFields(w, w.Shapes[type].Base, receiver, cv, stored);
        for (Id field = w.Shapes[type].First; field && !w.Status; field = w.Names[field].Member)
        {
            const auto& member = w.Names[field];
            if (!member.Name || (!stored && member.Offset >= 8)) continue;
            Id flags = (member.Flags & MutableMember) ? 0 : cv;
            Id local = Declare(w, w.ScopeId, member.Name, stored ? ObjectAlias : Constant, member.TypeId, flags);
            if (stored)
            {
                Id target = StoredField(w, receiver, field);
                w.Names[local].Offset = target;
                w.Names[local].Flags = w.Names[target].Flags;
                w.Names[target].Flags |= flags;
            }
            else
            {
                Word bits = receiver >> (8 * member.Offset + member.BitShift);
                w.Names[local].Value = NarrowField(w, member, bits);
            }
        }
    }

    auto ConstInvoke(Workspace& w, Id id, Word* args, Id count, Word receiver,
        Id object, Id* referent, const Id* bindings) noexcept -> Word
    {
        const auto& item = w.Names[id];
        const auto& fn = w.Routines[item.Offset];
        if (fn.Flags & Deleted) return DeletedCall(w, fn);
        if (!fn.Body || !(fn.Flags & Immediate))
            return Fail(w, "constant evaluation requires a constexpr definition");
        if (++w.Recursion > 128 || w.ConstantFrames >= 128) return Limit(w, "constant call depth exceeded");
        w.CallerScopes[w.ConstantFrames++] = w.ScopeId;
        if (count > fn.Count && !(fn.Flags & Variadic)) return Fail(w, "too many constant arguments");
        Id resume = w.Position;
        Id file = w.File;
        Id scope = w.ScopeId;
        w.File = item.ModuleId;
        bool constructing = (fn.Flags & Constructor) != 0;
        if (constructing && !receiver && StoredRecord(w, fn.Owner))
            receiver = ObjectPointer(ReserveFields(w, fn.Owner));
        w.ScopeId = NewScope(w, item.Scope);
        Id members = 0;
        if (fn.Owner && !(fn.Flags & Static))
        {
            Id cv = (fn.Flags & ReadOnly) ? Immediate : 0;
            if (fn.ObjectName)
            {
                Id object = Declare(w, w.ScopeId, fn.ObjectName, Constant, fn.Owner, cv);
                w.Names[object].Value = receiver;
            }
            members = w.Symbols + 1;
            Id storage = PointerObject(w, receiver);
            bool stored = StoredRecord(w, fn.Owner) || (storage && StoredRecord(w, w.Names[storage].TypeId));
            BindConstantFields(w, fn.Owner, receiver, cv, stored);
            w.ScopeId = NewScope(w, w.ScopeId);
        }
        Id lastMember = w.Symbols;
        for (Id i = 0; i < fn.Count && !w.Status; ++i)
        {
            const auto& arg = w.Arguments[fn.First + i];
            if (i >= count)
            {
                if (!arg.Init) return Fail(w, "missing constant argument");
                w.Position = arg.Init;
                args[i] = ConstExpr(w, 2);
            }
            if (w.Shapes[Plain(w, arg.TypeId)].Kind == ArrayType)
            {
                Id alias = Declare(w, w.ScopeId, arg.Name, ObjectAlias, Plain(w, arg.TypeId), 0);
                Id target = PointerObject(w, args[i]);
                if (!target && args[i] <= w.Symbols) target = static_cast<Id>(args[i]);
                if (!target) return Fail(w, "invalid constant array argument");
                w.Names[alias].Offset = target;
                continue;
            }
            Id type = Plain(w, arg.TypeId);
            if (bindings && i < count && bindings[i] && type != arg.TypeId)
            {
                const auto& actual = w.Names[bindings[i]];
                bool same = SameValueType(w, type, actual.TypeId);
                // A pointer alias carries the pointee qualifiers in the
                // shape. A direct parameter may carry them in PointedCv.
                if (!same && w.Shapes[type].Kind == PointerType &&
                    w.Shapes[actual.TypeId].Kind == PointerType)
                {
                    Id a = w.Shapes[type].Base;
                    Id b = w.Shapes[actual.TypeId].Base;
                    same = SameValueType(w, a, b) && (w.Shapes[a].Cv | arg.PointedCv) ==
                        (w.Shapes[b].Cv | actual.PointedCv);
                }
                if (same && !(arg.ObjectCv & 1))
                {
                    Id alias = Declare(w, w.ScopeId, arg.Name, ObjectAlias, type, 0);
                    w.Names[alias].Offset = bindings[i];
                    continue;
                }
            }
            Id param = Declare(w, w.ScopeId, arg.Name, Constant, type, (arg.ObjectCv & 1) ? Immediate : 0);
            w.Names[param].Value = StoredRecord(w, type) ? args[i] : Truncate(w, args[i], type);
        }
        if (fn.PackName)
        {
            Id start = w.Symbols + 1 - fn.PackCount;
            Id pack = Declare(w, w.ScopeId, fn.PackName, PackArgument, 0, 0);
            w.Names[pack].Offset = start;
            w.Names[pack].Value = fn.PackCount;
        }
        Id enclosingMembers = w.ConstantMemberScope;
        w.ConstantMemberScope = members ? w.Regions[w.ScopeId].Parent : 0;
        ConstContracts(w, fn, false, 0);
        if (constructing) InitConstants(w, fn, receiver);
        w.Position = fn.Body;
        Id fuel = 1000000;
        Word value = 0;
        Id previous = w.ConstantReturn;
        Id caller = w.ConstantFunction;
        Id previousTarget = w.ConstantReferent;
        w.ConstantReferent = 0;
        w.ConstantFunction = item.Offset;
        w.ConstantReturn = 0;
        if (!w.Status && !ConstBlock(w, value, fuel) && item.TypeId != VoidType)
        {
            if ((fn.Flags & ClosureBody) && item.TypeId == Auto) w.ConstantReturn = VoidType;
            else Fail(w, "constant function is missing a return");
        }
        if (w.ConstantFlow == ConstThrow)
        {
            if (!w.Status && (!w.ConstantHandlers || (fn.Flags & NoThrow)))
            {
                ConstantExceptionText(w);
                Fail(w, "uncaught constant exception");
            }
        }
        else if (w.ConstantFlow) Fail(w, "invalid control transfer in constant function");
        if (members && members <= lastMember && w.Names[members].Kind == ObjectAlias)
        {
            while (members <= lastMember && !w.Status)
            {
                const auto& local = w.Names[members++];
                if (constructing && w.Names[local.Offset].Uninitialized)
                    Fail(w, "uninitialized member of a constant object");
                w.Names[local.Offset].Flags = local.Flags;
            }
        }
        else if ((object || constructing) && members && !(fn.Flags & ReadOnly))
        {
            if (w.Names[object].Flags & Immediate) Fail(w, "non-const call on a constant object");
            for (Id field = w.Shapes[fn.Owner].First; field && !w.Status; field = w.Names[field].Member)
            {
                const auto& member = w.Names[field];
                if (!member.Name || member.Offset >= 8) continue;
                if (w.Names[members].Uninitialized) Fail(w, "uninitialized member of a constant object");
                receiver = PutConstantField(w, field, receiver, w.Names[members++].Value);
            }
            if (object) w.Names[object].Value = receiver;
        }
        if (item.TypeId == Auto && w.ConstantReturn) w.Names[id].TypeId = w.ConstantReturn;
        w.ConstantReturn = previous;
        if (referent) *referent = w.ConstantReferent;
        w.ConstantReferent = previousTarget;
        w.ConstantFunction = caller;
        if (!w.ConstantFlow) ConstContracts(w, fn, true, value);
        w.ConstantMemberScope = enclosingMembers;
        w.Position = resume;
        w.ScopeId = scope;
        w.File = file;
        --w.Recursion;
        --w.ConstantFrames;
        if (constructing)
        {
            if (StoredRecord(w, fn.Owner)) TransferScope(w, PointerObject(w, receiver), scope);
            return receiver;
        }
        if (w.Shapes[item.TypeId].Kind == PointerType && PointerObject(w, value))
            ConstantLifetime(w, PointerObject(w, value));
        if (StoredRecord(w, item.TypeId) && PointerObject(w, value))
        {
            TransferScope(w, PointerObject(w, value), scope);
            return value;
        }
        return Truncate(w, value, item.TypeId);
    }

    auto BestTemplate(Workspace& w, Id symbol, Id args, Id explicitKind = 0) noexcept -> Id;
    auto Deduce(Workspace& w, Id symbol, Id args) noexcept -> Id;

    // Supply the same argument types to deduction as a runtime call. The
    // nodes are scratch storage, and no argument expression is replayed.
    auto DeduceCallable(Workspace& w, Id symbol, Id args) noexcept -> Id;

    auto ConstDeduce(Workspace& w, Id symbol, const Id* types, Id count) noexcept -> Id
    {
        Id saved = w.Nodes;
        if (count >= NodeLimit - saved) return Limit(w, "constant call arguments exhausted");
        Id first = count ? saved + 1 : 0;
        for (Id i = 0; i < count; ++i)
        {
            auto& node = w.Tree[++w.Nodes];
            node.Op = 0;
            node.TypeId = Plain(w, types[i]);
            node.Flags = node.TypeId != types[i] && !RValueReference(w, types[i]) ? LValue : 0;
            node.Next = i + 1 < count ? w.Nodes + 1 : 0;
        }
        Id result = w.Names[symbol].Kind == GenericRecord ? Deduce(w, symbol, first)
            : DeduceCallable(w, symbol, first);
        w.Nodes = saved;
        return result;
    }

    auto DeduceObject(Workspace& w, Id symbol) noexcept -> Id
    {
        Id start = w.Position;
        Id close = Take(w, '{') ? '}' : ')';
        if (close == ')') Need(w, '(');
        Id types[ArgumentLimit]{};
        Id count = 0;
        while (Kind(w) && Kind(w) != close)
        {
            if (count == ArgumentLimit) return Limit(w, "too many initializer arguments");
            Id type = Unevaluated(w, 3);
            if (!type) return Fail(w, "cannot deduce initializer type");
            types[count++] = type;
            if (!Take(w, ',')) break;
        }
        Need(w, close);
        w.Position = start;
        Id target = ConstDeduce(w, symbol, types, count);
        return w.Names[target].TypeId;
    }

    // Parse arguments once, including side effects in constexpr calls.
    // Keep the type next to the value for conversion ranking. A named
    // constant array is represented by its symbol until reference binding.
    auto ConstRank(Workspace& w, Id id, const Id* types, Id count, Id object) noexcept -> Id
    {
        const auto& fn = w.Routines[w.Names[id].Offset];
        if (((fn.Flags & Deleted) && !fn.DeleteToken) || (count > fn.Count && !(fn.Flags & Variadic)) ||
            (count < fn.Count && !w.Arguments[fn.First + count].Init)) return 0xffffffffu;
        Id rank = count > fn.Count ? 1024 : 0;
        if (fn.Owner)
        {
            if (object && (fn.Flags & RValueMethod)) return 0xffffffffu;
            if (!object && (fn.Flags & LValueMethod) && !(fn.Flags & ReadOnly)) return 0xffffffffu;
            if (object && (w.Names[object].Flags & Immediate) && !(fn.Flags & ReadOnly)) return 0xffffffffu;
            if ((fn.Flags & ReadOnly) && !(w.Names[object].Flags & Immediate)) ++rank;
        }
        if (!fn.Body) ++rank;
        if (fn.Origin && !w.Patterns[w.Names[fn.Origin].Offset].Requires) ++rank;
        for (Id j = 0; j < fn.Count && j < count; ++j)
        {
            Id expected = Unqualified(w, Plain(w, w.Arguments[fn.First + j].TypeId));
            Id actual = Unqualified(w, Plain(w, types[j]));
            if (expected == actual) continue;
            if (w.Shapes[actual].Kind == ArrayType && (expected == Decay(w, actual) ||
                (w.Shapes[expected].Kind == ArrayType && w.Shapes[expected].Base == w.Shapes[actual].Base &&
                 w.Shapes[expected].Count == w.Shapes[actual].Count))) continue;
            if (w.Shapes[expected].Kind == ArrayType || w.Shapes[actual].Kind == ArrayType ||
                w.Shapes[expected].Kind == RecordType || w.Shapes[actual].Kind == RecordType)
            {
                rank = 0xffffffffu;
                break;
            }
            rank += (actual < Int && expected == Int) || (actual == Float && expected == Double) ? 2 : 4;
        }
        return rank;
    }

    auto ApplyConstant(Workspace& w, Id id, Word* args, const Id* types, Id count,
        Word receiver, Id object, const Id* bindings = nullptr) noexcept -> Word
    {
        const auto& fn = w.Routines[w.Names[id].Offset];
        if (fn.Flags & Constructor)
        {
            if (!CheckAccess(w, id)) return 0;
            if (!count && (fn.Flags & Defaulted)) return ConstAggregate(w, fn.Owner, true, false, true);
        }
        for (Id i = 0; i < count && i < fn.Count; ++i)
        {
            Id type = Plain(w, w.Arguments[fn.First + i].TypeId);
            if (w.Shapes[type].Kind != ArrayType)
                args[i] = ConstantCast(w, args[i], types[i], type);
        }
        return ConstInvoke(w, id, args, count, receiver, object, nullptr, bindings);
    }

    auto ConstCall(Workspace& w, Id& id, Word receiver = 0, Id object = 0,
        bool empty = false) noexcept -> Word
    {
        const auto& entry = w.Names[id];
        Id choices[ArgumentLimit]{};
        Id size = 0;
        Id begin = w.Position;
        Id half = w.HalfAngle;
        bool infer = entry.Kind == GenericFunction && Kind(w) == '(';
        // A template can be the newest declaration of an overload set.
        // Keep the ordinary candidates when its arguments must be deduced.
        for (Id i = id; i && !w.Status; i = w.Names[i].Next)
        {
            const auto& item = w.Names[i];
            if (item.Name != entry.Name || item.Kind != (infer ? Routine : entry.Kind) || item.Scope != entry.Scope ||
                (entry.ModuleId != item.ModuleId && !Visible(w, i))) continue;
            Id choice = i;
            if (item.Kind == GenericFunction)
            {
                const auto& first = w.Patterns[entry.Offset];
                const auto& other = w.Patterns[item.Offset];
                if (first.Count != other.Count || first.Pack != other.Pack) continue;
                Id j = 0;
                while (j < first.Count && first.Types[j] == other.Types[j] &&
                    first.Templates[j] == other.Templates[j]) ++j;
                if (j != first.Count) continue;
                w.Position = begin;
                w.HalfAngle = half;
                choice = Specialize(w, i);
            }
            if (!choice || w.Names[choice].Kind != Routine) continue;
            if (size == ArgumentLimit) return Limit(w, "too many constant overloads");
            choices[size++] = choice;
        }
        Word args[ArgumentLimit]{};
        Id types[ArgumentLimit]{};
        Id bindings[ArgumentLimit]{};
        Id count = 0;
        Id open = Kind(w) == '[' || Kind(w) == '{' ? Kind(w) : '(';
        Id close = open == '[' ? ']' : open == '{' ? '}' : ')';
        if (!empty) Need(w, open);
        while (!empty && Kind(w) && Kind(w) != close)
        {
            if (count == ArgumentLimit) return Limit(w, "too many constant arguments");
            Id saved = w.Position;
            Id source = Kind(w) == Identifier ? Lookup(w, w.ScopeId, w.Stream[w.Position].Link) : 0;
            Id type = w.Names[source].TypeId;
            if (w.Names[source].Kind == Global && w.Shapes[type].Kind == ArrayType &&
                (w.Stream[saved + 1].Kind == ',' || w.Stream[saved + 1].Kind == close))
            {
                ++w.Position;
                types[count] = type;
                args[count] = source;
            }
            else if (Kind(w) == String)
            {
                Id element = 0;
                Id length = StringLength(w, &element);
                if (Kind(w) == close || Kind(w) == ',')
                {
                    Id array = ArrayOf(w, element, length);
                    types[count] = array;
                    args[count] = ObjectPointer(ConstantText(w, saved, w.Position, array));
                }
                else
                {
                    w.Position = saved;
                    args[count] = ConstExpr(w, 2, false, &types[count]);
                }
            }
            else args[count] = ConstExpr(w, 2, false, &types[count]);
            // An lvalue bound to T& still denotes the caller's object.
            // In particular a parser may advance a cursor through several
            // nested helper calls during constant evaluation.
            if (w.Position == saved + 1 && w.Names[source].Kind == Constant)
                bindings[count] = source;
            ++count;
            if (!Take(w, ',')) break;
        }
        if (!empty) Need(w, close);
        if (infer && !w.Status)
        {
            Id match = ConstDeduce(w, id, types, count);
            if (match && w.Names[match].Kind == Routine)
            {
                if (size == ArgumentLimit) return Limit(w, "too many constant overloads");
                choices[size++] = match;
            }
        }
        Id score = 0xffffffffu;
        Id best = 0;
        for (Id i = 0; i < size && !w.Status; ++i)
        {
            Id rank = ConstRank(w, choices[i], types, count, object);
            if (rank < score)
            {
                score = rank;
                best = choices[i];
            }
        }
        if (!best) return Fail(w, "no viable constant overload");
        id = best;
        return ApplyConstant(w, id, args, types, count, receiver, object, bindings);
    }

    auto ConstPackCall(Workspace& w, Id id, Id* resultType) noexcept -> Word
    {
        Id index = w.Names[id].Offset;
        Word keys[GenericLimit]{};
        Word args[ArgumentLimit]{};
        Id count = 0;
        Need(w, '(');
        while (Kind(w) && Kind(w) != ')' && !w.Status)
        {
            if (count + 1 >= GenericLimit || count >= ArgumentLimit)
                return Limit(w, "too many constant arguments in pack");
            Id type = 0;
            args[count] = ConstExpr(w, 2, false, &type);
            keys[++count] = Decay(w, type);
            if (!Take(w, ',')) break;
        }
        Need(w, ')');
        keys[0] = count;
        Id routine = Instantiate(w, index, keys);
        if (!routine || w.Names[routine].Kind != Routine)
            return Fail(w, "cannot deduce constant function pack");
        if (resultType) *resultType = w.Names[routine].TypeId;
        return ConstInvoke(w, routine, args, count);
    }

    auto Requirements(Workspace& w) noexcept -> bool;

    auto PackSize(Workspace& w) noexcept -> Id
    {
        ++w.Position;
        Need(w, Dots);
        Need(w, '(');
        Id id = Qualified(w);
        Need(w, ')');
        if (w.Names[id].Kind != PackArgument) return Fail(w, "expected a parameter pack");
        return static_cast<Id>(w.Names[id].Value);
    }

    auto VirtualDestructor(Workspace& w, Id type) noexcept -> bool
    {
        for (; w.Shapes[type].Kind == RecordType; type = w.Shapes[type].Base)
            if (w.Routines[w.Shapes[type].Destructor].Flags & Virtual) return true;
        return false;
    }

    auto Nontrivial(Workspace& w, Id type) noexcept -> bool
    {
        const auto& t = w.Shapes[type];
        if (t.Kind == ArrayType) return Nontrivial(w, t.Base);
        if (t.Kind != RecordType) return false;
        if (t.Destructor && !(w.Routines[t.Destructor].Flags & Defaulted)) return true;
        if (t.Base && Nontrivial(w, t.Base)) return true;
        for (Id i = t.First; i; i = w.Names[i].Member)
        {
            if (Nontrivial(w, w.Names[i].TypeId)) return true;
        }
        return false;
    }

    auto AssignableMembers(Workspace& w, Id type) noexcept -> bool
    {
        const auto& shape = w.Shapes[type];
        if (shape.Kind == ArrayType) return AssignableMembers(w, shape.Base);
        if (shape.Kind != RecordType) return shape.Kind != ReferenceType;
        Complete(w, type);
        if (shape.Base && !AssignableMembers(w, shape.Base)) return false;
        for (Id id = shape.First; id; id = w.Names[id].Member)
        {
            const auto& field = w.Names[id];
            if (field.ObjectCv & 1) return false;
            Id object = field.TypeId;
            Id assignment = Find(w, w.Shapes[object].Scope, OperatorBase + '=');
            if (assignment && w.Names[assignment].Kind == Routine)
            {
                Id flags = w.Routines[w.Names[assignment].Offset].Flags;
                if (flags & Deleted) return false;
                if (!(flags & Defaulted)) continue;
            }
            if (!AssignableMembers(w, object)) return false;
        }
        return true;
    }

    auto TrivialCopy(Workspace& w, Id type) noexcept -> bool
    {
        const auto& item = w.Shapes[type];
        if (item.Kind == ArrayType) return TrivialCopy(w, item.Base);
        if (item.Kind != RecordType) return item.Kind != ReferenceType && type != VoidType;
        Complete(w, type);
        if (item.DispatchCount || item.VirtualBases || Nontrivial(w, type)) return false;
        if (item.Base && !TrivialCopy(w, item.Base)) return false;
        for (Id id = item.First; id; id = w.Names[id].Member)
        {
            Id member = w.Names[id].TypeId;
            if (w.Shapes[member].Kind != ReferenceType && !TrivialCopy(w, member)) return false;
        }
        for (Id op = 0; op < 2; ++op)
        {
            Id key = TokenLimit + 1 + (op ? '=' : '{');
            for (Id id = Find(w, item.Scope, key); id; id = w.Names[id].Next)
            {
                const auto& f = w.Names[id];
                if (f.Name != key || f.Scope != item.Scope || f.Kind != Routine) continue;
                const auto& fn = w.Routines[f.Offset];
                if (fn.Count == 1 && Plain(w, w.Arguments[fn.First].TypeId) == type
                    && !(fn.Flags & (Deleted | Defaulted))) return false;
            }
        }
        return true;
    }


    // A later constraint may refer to members that only exist when its
    // predecessor succeeds. Never instantiate it just to find its end.
    // A constraint can contain several qualified template-ids, including
    // a trailing member such as traits<T>::value. Use the same boundary
    // when recording the template and when skipping a short-circuit branch.
    auto SkipConstraintName(Workspace& w) noexcept -> void
    {
        Take(w, Qualify);
        do
        {
            Eat(w, "template");
            Name(w);
            if (!Take(w, '<')) continue;
            Id depth = 1;
            while (depth && Kind(w) && !w.Status)
            {
                if (Take(w, '<')) ++depth;
                else if (Take(w, '>')) --depth;
                else if (Take(w, ShiftRight))
                {
                    if (depth < 2)
                    {
                        Fail(w, "invalid constraint arguments");
                        return;
                    }
                    depth -= 2;
                }
                else Group(w);
            }
        }
        while (Take(w, Qualify));
    }

    auto Constraints(Workspace& w) noexcept -> bool
    {
        bool result = false;
        bool group = true;
        while (!w.Status)
        {
            if (!result && group) group = ConstExpr(w, Precedence(Both) + 1) != 0;
            else
            {
                Take(w, '!');
                if (Eat(w, "requires"))
                {
                    if (Kind(w) == '(') Group(w);
                    if (Kind(w) == '{') Group(w);
                    else Fail(w, "missing requirement list");
                }
                else if (Kind(w) == '(') Group(w);
                else
                {
                    SkipConstraintName(w);
                }
            }
            if (Take(w, Both)) continue;
            result = result || group;
            if (!Take(w, Either)) break;
            group = true;
        }
        return result;
    }

    // Constructor constraints can depend on the concrete argument, even
    // when the constructor body is never emitted. Substitute its signature
    // in a private scope before answering a type trait.
    auto ConstructionArgument(Workspace& w, const Parameter& param, Id arg) noexcept -> bool
    {
        if (!SameValueType(w, Decay(w, param.TypeId), Decay(w, arg))) return false;
        return w.Shapes[param.TypeId].Kind != ReferenceType || !(w.Shapes[Plain(w, arg)].Cv & ~param.ObjectCv);
    }

    // The key array stores pack lengths beside ordinary arguments
    // and their values in a trailing region. Parameter deduction sees
    // the actual arguments in source order, without these length keys.
    auto FlatArguments(Workspace& w, const Instance& instance, Word* flat) noexcept -> Id
    {
        const auto& model = w.Patterns[instance.PatternId];
        Id size = 0;
        for (Id i = 0; i < model.Count; ++i)
        {
            if (model.Packs[i])
            {
                Id offset = PackOffset(model, instance.Keys, i);
                for (Id j = 0; j < instance.Keys[i]; ++j) flat[size++] = instance.Keys[offset + j];
            }
            else flat[size++] = instance.Keys[i];
        }
        return size;
    }

    auto DeduceTail(Workspace& w, const Pattern& pattern, Word* keys, Id slot,
                    const Instance& instance, Id first) noexcept -> bool
    {
        Word flat[KeyLimit]{};
        Id count = FlatArguments(w, instance, flat);
        if (first > count || count - first > GenericLimit - pattern.Count) return false;
        keys[slot] = count - first;
        for (Id i = first; i < count; ++i) keys[pattern.Count + i - first] = flat[i];
        return true;
    }

    auto ConversionCandidate(Workspace& w, Id index, Id source, bool noThrow, bool implicit) noexcept -> bool
    {
        const auto& pattern = w.Patterns[index];
        Id pos = pattern.Arguments + 1;
        if (pos >= w.Stream[pattern.Arguments].Link) return false;
        Word keys[GenericLimit]{};
        source = Plain(w, source);
        if (pattern.Count == 1 && pattern.Types[0] &&
            w.Stream[pos + 1].Kind == '(' && w.Stream[pos + 2].Kind == '&' &&
            w.Stream[w.Stream[pos + 1].Link + 1].Kind == '[')
        {
            if (w.Shapes[source].Kind != ArrayType) return false;
            keys[0] = w.Shapes[source].Count;
        }
        else if (w.Stream[pos + 1].Kind == '<')
        {
            Id instance = w.Shapes[source].Generic;
            if (!instance || w.Names[w.Shapes[source].Declaration].Name != w.Stream[pos].Link)
                return false;
            pos += 2;
            Id i = 0;
            Word flat[KeyLimit]{};
            Id count = FlatArguments(w, w.Instances[instance], flat);
            while (w.Stream[pos].Kind == Identifier)
            {
                Id slot = TemplateSlot(pattern, w.Stream[pos].Link);
                if (slot < pattern.Count && pattern.Packs[slot] && w.Stream[pos + 1].Kind == Dots)
                {
                    if (!DeduceTail(w, pattern, keys, slot, w.Instances[instance], i)) return false;
                    break;
                }
                if (i >= count) return false;
                if (slot < pattern.Count) keys[slot] = flat[i];
                ++i;
                if (w.Stream[++pos].Kind != ',') break;
                ++pos;
            }
        }
        else if (pattern.Count == 1 && pattern.Names[0] == w.Stream[pos].Link)
        {
            if (pattern.Pack)
            {
                keys[0] = 1;
                keys[1] = source;
            }
            else keys[0] = source;
        }
        else return false;
        for (Id i = 0; i < pattern.Count; ++i)
            if (!keys[i] && !pattern.Packs[i]) return false;
        Id result = Instantiate(w, index, keys);
        if (!result) return false;
        const auto& fn = w.Routines[w.Names[result].Offset];
        return fn.Count == 1 && (fn.Flags & Constructor) && (!implicit || !(fn.Flags & ExplicitMember)) &&
            !(fn.Flags & Deleted) && (!noThrow || (fn.Flags & NoThrow)) &&
            ConstructionArgument(w, w.Arguments[fn.First], source);
    }

    // Query constructor viability from the declarations alone. In particular
    // a deleted default constructor must never satisfy a requires clause.
    auto Constructible(Workspace& w, Id type, Id* args, Id count, bool trivial,
        bool noThrow, bool templates = true, bool implicit = false) noexcept -> bool
    {
        if (!type || type == VoidType || type == Auto) return false;
        const auto& shape = w.Shapes[type];
        if (shape.Kind == ReferenceType)
            return count == 1 && Plain(w, args[0]) == shape.Base;
        if (shape.Kind == ArrayType)
            return !count && Constructible(w, shape.Base, args, 0, trivial, noThrow);
        if (shape.Kind != RecordType)
        {
            if (!count) return true;
            if (count != 1 || !args[0]) return false;
            Id value = Decay(w, args[0]);
            if (value == type) return true;
            if (shape.Kind == PointerType)
            {
                if (w.Shapes[value].Kind != PointerType) return false;
                Id base = w.Shapes[value].Base;
                if (shape.Base == VoidType || base == VoidType) return true;
                if (w.Shapes[base].Kind == ArrayType && w.Shapes[shape.Base].Kind == ArrayType)
                    return w.Shapes[base].Base == w.Shapes[shape.Base].Base &&
                        w.Shapes[base].Count == w.Shapes[shape.Base].Count;
                while (w.Shapes[base].Kind == RecordType)
                {
                    if (shape.Base == base) return true;
                    base = w.Shapes[base].Base;
                }
                return false;
            }
            if (w.Shapes[value].Kind == RecordType) return w.Shapes[value].Conversion == type;
            return value != VoidType && (type == Boolean || w.Shapes[value].Kind != PointerType);
        }
        Complete(w, type);
        if (!shape.Size) return false;
        bool copy = count == 1 && SameValueType(w, Plain(w, args[0]), type);
        Id key = TokenLimit + 1 + '{';
        bool declared = false;
        for (Id id = Find(w, shape.Scope, key); id; id = w.Names[id].Next)
        {
            const auto& name = w.Names[id];
            if (name.Name != key || name.Scope != shape.Scope || name.Kind != Routine) continue;
            const auto& fn = w.Routines[name.Offset];
            if (fn.Count < count) continue;
            Id i = 0;
            for (; i < count; ++i)
                if (!ConstructionArgument(w, w.Arguments[fn.First + i], args[i])) break;
            if (i < count || (i < fn.Count && !w.Arguments[fn.First + i].Init)) continue;
            if (implicit && (fn.Flags & ExplicitMember)) continue;
            declared = true;
            if (fn.Flags & Deleted) continue;
            if (trivial && !(fn.Flags & Defaulted)) continue;
            if (noThrow && !(fn.Flags & (NoThrow | Defaulted))) continue;
            return true;
        }
        if (declared) return false;
        if (copy) return !trivial || TrivialCopy(w, type);
        if (templates && count > 1 && !trivial)
        {
            Id first = Find(w, shape.Scope, key);
            Id candidate = ConstDeduce(w, first, args, count);
            if (candidate && w.Names[candidate].Kind == Routine)
            {
                const auto& fn = w.Routines[w.Names[candidate].Offset];
                if (!(fn.Flags & Constructor) || (fn.Flags & Deleted) || fn.Count < count ||
                    (fn.Count > count && !w.Arguments[fn.First + count].Init)) return false;
                if (noThrow && !(fn.Flags & NoThrow)) return false;
                for (Id i = 0; i < count; ++i)
                    if (!ConstructionArgument(w, w.Arguments[fn.First + i], args[i])) return false;
                return true;
            }
        }
        if (templates && count == 1 && !trivial)
        {
            for (Id id = Find(w, shape.Scope, key); id && !w.Status; id = w.Names[id].Next)
            {
                const auto& name = w.Names[id];
                if (name.Name == key && name.Scope == shape.Scope && name.Kind == GenericFunction
                    && ConversionCandidate(w, name.Offset, args[0], noThrow, implicit)) return true;
            }
        }
        if (count || shape.Constructor) return false;
        for (Id id = shape.First; id; id = w.Names[id].Member)
        {
            if (w.Names[id].Init)
            {
                if (trivial) return false;
            }
            else if (!Constructible(w, w.Names[id].TypeId, args, 0, trivial, noThrow))
                return false;
        }
        return true;
    }

    // Match the leading type of each parameter before instantiating the
    // candidate. Instantiating unrelated templates (e.g. a tag constructor)
    // eagerly would diagnose constraints which are not part of this call.
    auto Candidate(Workspace& w, Id symbol, Id args) noexcept -> Id
    {
        const auto& entry = w.Names[symbol];
        const auto& pattern = w.Patterns[entry.Offset];
        Id pos = pattern.Arguments + 1;
        Id end = w.Stream[pattern.Arguments].Link;
        Id score = 1;
        Id inferred[GenericLimit]{};
        if (pattern.Owner && Is(w, pos, "this"))
        {
            while (pos < end && w.Stream[pos].Kind != ',') ++pos;
            if (pos < end) ++pos;
        }
        while (pos < end)
        {
            while (Is(w, pos, "const") || Is(w, pos, "volatile")) ++pos;
            Id first = pos;
            bool optional = false;
            bool pack = false;
            Id angle = 0;
            Id binding = 0;
            while (pos < end)
            {
                Id op = w.Stream[pos].Kind;
                if (!angle && op == ',') break;
                if (op == '<') ++angle;
                if (op == '>' && angle) --angle;
                if (op == ShiftRight && angle >= 2) angle -= 2;
                if (op == '(' || op == '[' || op == '{') pos = w.Stream[pos].Link;
                if (!angle && !optional && (op == '&' || op == Both)) binding = op;
                if (op == '=') optional = true;
                if (!angle && op == Dots) pack = true;
                ++pos;
            }
            if (pack) return score;
            if (!args)
            {
                if (!optional) return 0;
                ++pos;
                continue;
            }
            Id key = w.Stream[first].Link;
            Id type = w.Tree[args].TypeId;
            if (!type)
            {
                // A braced initializer in a fixed parameter is checked after
                // deduction from the remaining typed arguments.
                ++pos;
                args = w.Tree[args].Next;
                continue;
            }
            Id suffix = first + 1;
            while (suffix < pos && (Is(w, suffix, "const") || Is(w, suffix, "volatile"))) ++suffix;
            Id token = w.Stream[suffix].Kind;
            bool parameter = false;
            for (Id i = 0; i < pattern.Count; ++i)
            {
                if (pattern.Names[i] != key) continue;
                parameter = true;
                // Reject conflicts before scoring a template. Otherwise an
                // invalid candidate can hide an applicable sibling overload.
                if (pattern.Types[i] || binding || token == '(' || token == '<' || token == Qualify)
                    continue;
                Id deduced = Decay(w, type);
                if (token == '*') deduced = w.Shapes[deduced].Base;
                if (inferred[i] && inferred[i] != deduced) return 0;
                inferred[i] = deduced;
            }
            // A fixed-array reference is more specific than a forwarding
            // reference and preserves the extent used by non-type arguments.
            if (token == '(' && w.Stream[first + 2].Kind == '&' &&
                w.Stream[w.Stream[first + 1].Link + 1].Kind == '[')
            {
                if (w.Shapes[type].Kind != ArrayType) return 0;
                type = w.Shapes[type].Base;
                score += 8;
            }
            if (token == '*')
            {
                type = Decay(w, type);
                if (w.Shapes[type].Kind != PointerType) return 0;
                type = w.Shapes[type].Base;
                score += 2;
            }
            if (!parameter && w.Stream[first].Kind == Identifier)
            {
                Id declared = Lookup(w, entry.Scope, key);
                if (token == '<' && (w.Names[declared].Kind == GenericRecord ||
                    (w.Names[declared].Kind == Alias && w.Shapes[w.Names[declared].TypeId].Generic)))
                {
                    Id actualType = Decay(w, type);
                    if (w.Shapes[actualType].Kind == PointerType)
                        actualType = w.Shapes[actualType].Base;
                    Id instance = w.Shapes[actualType].Generic;
                    Id actual = w.Patterns[w.Instances[instance].PatternId].SymbolId;
                    if (!instance || w.Names[actual].Name != key) return 0;
                    score += 8;
                }
                else if (w.Names[declared].Kind == Alias)
                {
                    Id expected = w.Names[declared].TypeId;
                    if (expected == type) score += 8;
                    else if (w.Shapes[expected].Kind == RecordType)
                    {
                        Id source = Decay(w, type);
                        if (binding == '&' && !Is(w, first + 1, "const") &&
                            !Is(w, first - 1, "const") && w.Shapes[source].Kind != RecordType) return 0;
                        if (w.Shapes[source].Conversion != expected &&
                            !Constructible(w, expected, &source, 1, false, false)) return 0;
                    }
                }
            }
            if (binding == (Stable(w, args) ? '&' : Both)) ++score;
            ++score;
            ++pos;
            args = w.Tree[args].Next;
        }
        return args ? 0 : score;
    }

    auto CompatibleArgument(const Pattern& pattern, Id kind) noexcept -> bool
    {
        if (!kind) return true;
        return pattern.Types[0] ? kind == Constant : kind == Alias;
    }

    auto BestTemplate(Workspace& w, Id symbol, Id args, Id explicitKind) noexcept -> Id
    {
        const auto& entry = w.Names[symbol];
        Id best = 0;
        Id score = 0;
        Id file = w.File;
        for (Id id = symbol; id; id = w.Names[id].Next)
        {
            const auto& item = w.Names[id];
            if (item.Name != entry.Name || item.Scope != entry.Scope ||
                item.Kind != GenericFunction ||
                (item.ModuleId != entry.ModuleId && !Visible(w, id))) continue;
            if (!CompatibleArgument(w.Patterns[item.Offset], explicitKind)) continue;
            w.File = item.ModuleId;
            Id rank = Candidate(w, id, args);
            w.File = file;
            if (rank > score)
            {
                best = id;
                score = rank;
            }
        }
        return best;
    }

    // A structurally matching pattern can fail its requires-clause. Both
    // constant evaluation and runtime calls must try the other overloads.
    auto DeduceCallable(Workspace& w, Id symbol, Id args) noexcept -> Id
    {
        Id generic = BestTemplate(w, symbol, args);
        if (!generic) return 0;
        Id match = Deduce(w, generic, args);
        const auto& decl = w.Names[generic];
        for (Id id = symbol; id && !match && !w.Status; id = w.Names[id].Next)
        {
            const auto& other = w.Names[id];
            if (id == generic || other.Kind != GenericFunction ||
                other.Name != decl.Name || other.Scope != decl.Scope ||
                (other.ModuleId != decl.ModuleId && !Visible(w, id))) continue;
            Id file = w.File;
            w.File = other.ModuleId;
            Id rank = Candidate(w, id, args);
            w.File = file;
            if (rank) match = Deduce(w, id, args);
        }
        return match;
    }

    // Direct declarators can store the pointee cv on the symbol. A type
    // used as a substitution key must retain it after leaving that scope.
    auto DeductionType(Workspace& w, Id value) noexcept -> Id
    {
        Id type = w.Tree[value].TypeId;
        if (w.Shapes[type].Kind != PointerType) return type;
        Id pointee = WithQualifiers(w, w.Shapes[type].Base, PointedQualifiers(w, value));
        return WithQualifiers(w, PointerTo(w, pointee), w.Shapes[type].Cv);
    }

    auto Deduce(Workspace& w, Id symbol, Id args) noexcept -> Id
    {
        Id index = w.Names[symbol].Offset;
        if (w.Names[symbol].Kind == GenericRecord)
        {
            while (w.Patterns[index].Partial)
            {
                Id prior = w.Names[symbol].Next;
                while (prior && (w.Names[prior].Scope != w.Names[symbol].Scope ||
                    w.Names[prior].Name != w.Names[symbol].Name ||
                    w.Names[prior].Kind != GenericRecord)) prior = w.Names[prior].Next;
                if (!prior) return Fail(w, "missing primary class template");
                symbol = prior;
                index = w.Names[symbol].Offset;
            }
            if (w.Patterns[index].Guide) index = w.Patterns[index].Guide;
        }
        const auto& pattern = w.Patterns[index];
        Id open = pattern.Arguments;
        Id separator = ',';
        if (!open && w.Names[symbol].Kind == GenericRecord)
        {
            // The implicit deduction candidate of an aggregate uses the
            // member declarations in their original order.
            open = pattern.Body;
            while (w.Stream[open].Kind == Identifier) ++open;
            if (w.Stream[open].Kind != '{') return Fail(w, "missing class template deduction guide");
            separator = ';';
        }
        Id end = w.Stream[open].Link;
        Id pos = open + 1;
        Word keys[GenericLimit]{};
        if (pattern.Owner && Is(w, pos, "this"))
        {
            ++pos;
            for (Id i = 0; i < pattern.Count; ++i)
                if (pattern.Names[i] == w.Stream[pos].Link) keys[i] = pattern.Owner;
            while (pos < end && w.Stream[pos].Kind != ',') ++pos;
            if (pos < end) ++pos;
        }
        while (pos < end && args && !w.Status)
        {
            Id type = DeductionType(w, args);
            Id depth = 0;
            Id argument = 0;
            Id head = 0;
            while (pos < end && (depth || w.Stream[pos].Kind != separator))
            {
                const auto& token = w.Stream[pos];
                if (separator == ';' && !depth && token.Kind == '=')
                {
                    while (pos < end && w.Stream[pos].Kind != ';') ++pos;
                    break;
                }
                if (token.Kind == '<')
                {
                    if (!depth)
                    {
                        Id file = w.File;
                        w.File = w.Names[symbol].ModuleId;
                        head = Lookup(w, w.Names[symbol].Scope, w.Stream[pos - 1].Link);
                        w.File = file;
                    }
                    ++depth;
                }
                if (token.Kind == '>' && depth) --depth;
                if (token.Kind == ShiftRight && depth >= 2) depth -= 2;
                if (token.Kind == ',' && depth == 1) ++argument;
                if (token.Kind == Identifier)
                {
                    for (Id i = 0; i < pattern.Count; ++i)
                    {
                        if (token.Link != pattern.Names[i]) continue;
                        // The nested-name-specifier of T::member is a
                        // non-deduced context. Another parameter supplies T.
                        if (w.Stream[pos + 1].Kind == Qualify) continue;
                        // The dependent qualified type on the right of
                        // "using A = typename B<T>::type" is non-deduced,
                        // even when the caller supplies A<C<T>>.
                        if (depth && w.Names[head].Kind == GenericAlias &&
                            Is(w, w.Patterns[w.Names[head].Offset].Body + 3, "typename")) continue;
                        if (pattern.Pack == i + 1)
                        {
                            // A nested use in an alias such as format_string<T...>
                            // must not swallow the values of the trailing T&&... .
                            // Deduce the pack from the function parameters first.
                            if (depth)
                            {
                                bool later = false;
                                for (Id k = pos + 1; k < end; ++k)
                                {
                                    if (w.Stream[k].Link != pattern.Names[i]) continue;
                                    Id after = k + 1;
                                    if (w.Stream[after].Kind == Both || w.Stream[after].Kind == '&') ++after;
                                    if (w.Stream[after].Kind == Dots) later = true;
                                }
                                if (later) continue;
                                Id nested = w.Shapes[Unqualified(w, type)].Generic;
                                if (nested && depth == 1 && w.Stream[pos + 1].Kind == Dots)
                                {
                                    // A variadic alias can introduce a fixed prefix,
                                    // e.g. index_sequence<I...> adds its index type.
                                    const auto& source = w.Instances[nested];
                                    const auto& model = w.Patterns[source.PatternId];
                                    Id start = argument;
                                    if (!argument && model.Pack && w.Names[head].Kind == GenericAlias)
                                    {
                                        const auto& alias = w.Patterns[w.Names[head].Offset];
                                        if (alias.Count == 1 && alias.Pack) start = model.Pack - 1;
                                    }
                                    if (!DeduceTail(w, pattern, keys, i, source, start))
                                        return Fail(w, "invalid nested parameter pack");
                                    continue;
                                }
                            }
                            Id count = 0;
                            while (args)
                            {
                                if (pattern.Count + count >= GenericLimit)
                                    return Limit(w, "parameter pack too large");
                                Id item = DeductionType(w, args);
                                Id suffix = w.Stream[pos + 1].Kind;
                                if (suffix == '&' || suffix == Both)
                                {
                                    item = WithQualifiers(w, item, ObjectQualifiers(w, args));
                                    if (suffix == Both && Stable(w, args)) item = ReferenceTo(w, item);
                                }
                                else if (w.Shapes[item].Kind == ArrayType)
                                    item = PointerTo(w, WithQualifiers(w, w.Shapes[item].Base, PointedQualifiers(w, args)));
                                keys[pattern.Count + count++] = item;
                                args = w.Tree[args].Next;
                            }
                            keys[i] = count;
                            break;
                        }
                        Word actual = type;
                        if (!depth && !pattern.Types[i] && !Is(w, pos - 1, "const") &&
                            !Is(w, pos - 1, "volatile"))
                        {
                            Id after = w.Stream[pos + 1].Kind;
                            if (after == '&' || after == Both)
                                actual = WithQualifiers(w, type, ObjectQualifiers(w, args));
                            if (after == Both && Stable(w, args))
                                actual = ReferenceTo(w, static_cast<Id>(actual));
                        }
                        if (!depth && !pattern.Types[i] && w.Shapes[type].Kind == ArrayType)
                        {
                            Id after = pos + 1;
                            while (Is(w, after, "const") || Is(w, after, "volatile")) ++after;
                            Id next = w.Stream[after].Kind;
                            // Array bound deduction on a reference keeps the
                            // extent. A by-value iterator instead decays to T*.
                            if (next != '(' && next != '&' && next != Both)
                                actual = PointerTo(w, WithQualifiers(w, w.Shapes[type].Base, PointedQualifiers(w, args)));
                        }
                        if (w.Stream[pos - 1].Kind == '[' && pattern.Types[i])
                        {
                            if (w.Shapes[type].Kind != ArrayType) return Fail(w, "expected an array argument");
                            actual = w.Shapes[type].Count;
                        }
                        Id suffix = pos + 1;
                        while (suffix < end && (Is(w, suffix, "const") || Is(w, suffix, "volatile"))) ++suffix;
                        if (w.Stream[suffix].Kind == '*')
                        {
                            actual = w.Shapes[Decay(w, w.Tree[args].TypeId)].Base;
                            if (suffix == pos + 1 && !Is(w, pos - 1, "const") && !Is(w, pos - 1, "volatile"))
                                actual = WithQualifiers(w, static_cast<Id>(actual), PointedQualifiers(w, args));
                        }
                        if (depth == 1 && (w.Stream[pos - 1].Kind == '<' ||
                            w.Stream[pos - 1].Kind == ','))
                        {
                            Id record = type;
                            if (w.Shapes[record].Kind == PointerType) record = w.Shapes[record].Base;
                            Id instance = w.Shapes[record].Generic;
                            if (!instance) return Fail(w, "expected a template instance");
                            if (argument >= w.Instances[instance].KeyCount)
                                return Fail(w, "invalid nested template argument");
                            actual = w.Instances[instance].Keys[argument];
                        }
                        if (keys[i] && keys[i] != actual) return Fail(w, "inconsistent template arguments");
                        keys[i] = actual;
                    }
                }
                ++pos;
            }
            ++pos;
            args = w.Tree[args].Next;
        }
        for (Id i = 0; i < pattern.Count; ++i)
        {
            if (pattern.Pack == i + 1) continue;
            if (!keys[i] && pattern.Defaults[i])
            {
                Id saved = w.Position;
                Id outer = w.ScopeId;
                Id file = w.File;
                const auto& decl = w.Names[pattern.SymbolId];
                w.ScopeId = NewScope(w, decl.Scope);
                w.File = decl.ModuleId;
                for (Id j = 0; j < i; ++j)
                {
                    if (pattern.Templates[j])
                    {
                        Id source = static_cast<Id>(keys[j]);
                        Id bound = Declare(w, w.ScopeId, pattern.Names[j], w.Names[source].Kind,
                            w.Names[source].TypeId, 0);
                        w.Names[bound].Offset = w.Names[source].Offset;
                    }
                    else if (!pattern.Types[j])
                        Declare(w, w.ScopeId, pattern.Names[j], Alias, static_cast<Id>(keys[j]), 0);
                    else
                    {
                        BindValueKey(w, pattern.Names[j], pattern.Types[j], keys[j]);
                    }
                }
                w.Position = pattern.Defaults[i];
                keys[i] = pattern.Templates[i] ? Qualified(w)
                    : pattern.Types[i] ? ValueKey(w, pattern.Types[i]) : TypeName(w);
                w.Position = saved;
                w.ScopeId = outer;
                w.File = file;
            }
            if (!keys[i]) return Fail(w, "cannot deduce template argument");
        }
        return Instantiate(w, index, keys);
    }

    auto AggregateElements(Workspace& w, Id type) noexcept -> bool
    {
        const auto& shape = w.Shapes[type];
        if (shape.Kind == ArrayType) return shape.Count != 0;
        if (shape.Kind != RecordType) return false;
        Complete(w, type);
        return shape.First && !shape.Constructor && !shape.Base && !shape.Conversion &&
            !(shape.Flags & (UnionType | NonPublic));
    }

    // Count initializers by the subobject they initialize, including rows
    // without braces. Leave the comma for the enclosing object untouched.
    auto SkipElement(Workspace& w, Id type) noexcept -> void
    {
        if (w.Status) return;
        const auto& shape = w.Shapes[type];
        if (Kind(w) == '{' || !AggregateElements(w, type) ||
            (Kind(w) == String && shape.Kind == ArrayType && w.Shapes[shape.Base].Size == 1))
        {
            SkipValue(w);
            return;
        }
        if (Kind(w) == Identifier)
        {
            Id id = Lookup(w, w.ScopeId, w.Stream[w.Position].Link);
            if (w.Names[id].TypeId == type)
            {
                SkipValue(w);
                return;
            }
        }
        Id field = shape.First;
        for (Id i = 0; (field || i < shape.Count) && Kind(w) && Kind(w) != '}'; ++i)
        {
            if (i && !Take(w, ',')) break;
            if (Kind(w) == '}') break;
            SkipElement(w, field ? w.Names[field].TypeId : shape.Base);
            if (field) field = w.Names[field].Member;
        }
    }

    // Walk an aggregate initializer by its declared shape. The initializer
    // belongs to its own module, while index expressions belong to the user.
    // Hidden friends have class scope for access checks but no receiver.
    // Their associated class, including one reached by import, participates
    // in unqualified call lookup without exporting the name globally.
    auto HiddenFriend(Workspace& w, Id type, Id name) noexcept -> Id
    {
        if (w.Shapes[type].Kind != RecordType) return 0;
        Complete(w, type);
        Id scope = w.Shapes[type].Scope;
        for (Id id = w.Buckets[Hash(scope, name)]; id; id = w.Names[id].Next)
        {
            const auto& item = w.Names[id];
            if (item.Scope != scope || item.Name != name || (item.Flags & Static)) continue;
            if (item.Kind == Routine && !w.Routines[item.Offset].Owner) return id;
            if (item.Kind == GenericFunction && !w.Patterns[item.Offset].Owner) return id;
        }
        return 0;
    }

    auto ConstAtom(Workspace& w, Id* resultType = nullptr) noexcept -> Word;

    auto AddressType(Workspace& w, Id symbol) noexcept -> Id
    {
        const auto& item = w.Names[symbol];
        const auto& fn = w.Routines[item.Offset];
        Id type = NewType(w, FunctionType, 8, 8);
        w.Shapes[type].Base = item.TypeId;
        w.Shapes[type].Count = item.Offset;
        w.Shapes[type].Flags = fn.Flags;
        if (fn.Owner) type = MemberPointerTo(w, fn.Owner, type);
        return type;
    }

    // Data member pointers use a one-based byte displacement in Native.
    // Zero remains a null member pointer even for a field at offset zero.
    auto ConstIndirectMember(Workspace& w, Id type) noexcept -> Id
    {
        Id pointer = 0;
        Word offset = ConstAtom(w, &pointer);
        const auto& target = w.Shapes[pointer];
        if (target.Kind != MemberPointerType || target.Enclosing != type || !offset)
            return Fail(w, "invalid pointer to member");
        if (w.Shapes[target.Base].Kind == FunctionType)
        {
            if (offset > w.Functions || w.Routines[offset].Owner != type)
                return Fail(w, "invalid pointer to member function");
            return w.Routines[offset].SymbolId;
        }
        for (Id id = w.Shapes[type].First; id; id = w.Names[id].Member)
            if (w.Names[id].Offset + 1 == offset && w.Names[id].TypeId == target.Base) return id;
        return Fail(w, "unknown data member");
    }

    auto BitMask(Id width) noexcept -> Word
    {
        return ~Word(0) >> (64 - width);
    }

    auto NarrowField(Workspace& w, const Symbol& field, Word value) noexcept -> Word
    {
        if (!field.BitWidth) return Truncate(w, value, field.TypeId);
        Word bits = value & BitMask(field.BitWidth);
        Word sign = Word(1) << (field.BitWidth - 1);
        return IsSigned(w, field.TypeId) ? (bits ^ sign) - sign : bits;
    }

    // Find the original clause so unevaluated fields need not fit in one
    // machine word. A designated base member is named in the outer list.
    auto ConstantClause(Workspace& w, Id type, Id target) noexcept -> Id
    {
        const auto& shape = w.Shapes[type];
        if (!target || w.Names[target].Kind != Field) return Fail(w, "unknown constant member");
        Take(w, '{');
        if (shape.Base && Kind(w) != '.')
        {
            if (w.Names[target].Scope != shape.Scope) return ConstantClause(w, shape.Base, target);
            SkipElement(w, shape.Base);
            Take(w, ',');
        }
        Id member = shape.First;
        while (Kind(w) && Kind(w) != '}' && (member || Kind(w) == '.'))
        {
            bool named = Take(w, '.');
            if (named)
            {
                member = Find(w, shape.Scope, Name(w));
                if (!member || w.Names[member].Kind != Field) return Fail(w, "unknown designator");
                if (Kind(w) != '{') Need(w, '=');
            }
            if (member == target) return w.Position;
            if ((shape.Flags & UnionType) || (w.Names[member].AnonymousUnion &&
                w.Names[member].AnonymousUnion == w.Names[target].AnonymousUnion))
                return Fail(w, "inactive union member in constant expression");
            SkipElement(w, w.Names[member].TypeId);
            member = w.Names[member].Member;
            if (!Take(w, ',')) break;
        }
        return w.Names[target].Init;
    }

    // A trivial copy has the same initializer clauses as its source.
    // Follow only earlier definitions and preserve their lookup context.
    auto ConstMember(Workspace& w, Id symbol, Id* resultType) noexcept -> Word
    {
        if (w.Shapes[w.Names[symbol].TypeId].Kind == RecordType)
        {
            Id saved = w.Position;
            Id file = w.File;
            Id scope = w.ScopeId;
            while (symbol && !w.Status)
            {
                const auto& object = w.Names[symbol];
                if (!object.Init || w.Stream[object.Init].Kind != Identifier) break;
                w.Position = object.Init;
                w.File = object.ModuleId;
                w.ScopeId = object.Scope;
                Id source = Qualified(w);
                if (!source || source >= symbol || (Kind(w) != ';' && Kind(w) != ',')) break;
                const auto& other = w.Names[source];
                if (other.Kind != Global || !(other.Flags & Immediate) || other.TypeId != object.TypeId) break;
                symbol = source;
            }
            w.Position = saved;
            w.File = file;
            w.ScopeId = scope;
        }
        const auto& item = w.Names[symbol];
        Id pos = item.Init;
        Id type = item.TypeId;
        Id bitField = 0;
        while (!w.Status && (Kind(w) == '[' || Kind(w) == '.'))
        {
            const auto& shape = w.Shapes[type];
            Word index = 0;
            if (Take(w, '['))
            {
                index = ConstExpr(w, 2);
                Need(w, ']');
                if (shape.Kind != ArrayType || index >= shape.Count)
                    return Fail(w, "constant array index out of bounds");
                type = shape.Base;
                Id text = w.Stream[pos].Kind == '{' ? pos + 1 : pos;
                if (w.Stream[text].Kind == String && CharacterArray(type))
                {
                    Id resume = w.Position;
                    w.Position = text;
                    Id element = 0;
                    Id count = StringLength(w, &element);
                    Id first = StaticWords(w, count);
                    if (w.Status) return 0;
                    StringUnits(w, text, w.Position, element, nullptr, w.StaticData + first);
                    Word value = index < count ? w.StaticData[first + index] : 0;
                    w.StaticWords = first;
                    w.Position = resume;
                    if (resultType) *resultType = type;
                    return Truncate(w, value, type);
                }
            }
            else
            {
                Need(w, '.');
                Id target = 0;
                if (Take(w, '*')) target = ConstIndirectMember(w, type);
                else if (Splice(w))
                {
                    Word reflection = SpliceValue(w);
                    if (reflection == ReflectedBase + type && shape.Base)
                    {
                        type = shape.Base;
                        if (pos && w.Stream[pos].Kind == '{') ++pos;
                        continue;
                    }
                    target = ReflectedSymbol(w, reflection);
                }
                else target = Find(w, shape.Scope, Name(w));
                if (!CheckAccess(w, target)) return 0;
                if (pos)
                {
                    Id resume = w.Position;
                    w.Position = pos;
                    pos = ConstantClause(w, type, target);
                    w.Position = resume;
                }
                if (w.Names[target].BitWidth) bitField = target;
                type = w.Names[target].TypeId;
                continue;
            }
            if (!pos) continue;
            Id resume = w.Position;
            w.Position = pos;
            Take(w, '{');
            while (index && Kind(w) && Kind(w) != '}' && !w.Status)
            {
                SkipElement(w, shape.Base);
                --index;
                if (!Take(w, ',')) break;
            }
            pos = Kind(w) == '}' ? 0 : w.Position;
            w.Position = resume;
        }
        if (resultType) *resultType = type;
        if (!pos) return 0;
        if (type == item.TypeId) return Fail(w, "expected a scalar constant");
        Id resume = w.Position;
        Id file = w.File;
        Id scope = w.ScopeId;
        w.File = item.ModuleId;
        w.ScopeId = item.Scope;
        w.Position = pos;
        bool braces = Take(w, '{');
        Word value = Kind(w) == '}' ? 0 : ConstExpr(w, 2);
        if (braces) Need(w, '}');
        w.File = file;
        w.ScopeId = scope;
        w.Position = resume;
        return bitField ? NarrowField(w, w.Names[bitField], value) : Truncate(w, value, type);
    }

    // Static layout queries read the completed type, never host ABI metadata.
    // The member-list form rejects non-public records, bases and unions.
    auto LayoutQuery(Workspace& w) noexcept -> Word
    {
        bool fields = At(w, "__luna_fields") || At(w, "__luna_field");
        bool count = At(w, "__luna_fields") || At(w, "__luna_enumerators");
        ++w.Position;
        Need(w, '(');
        Id type = TypeName(w);
        if (w.Shapes[type].Kind != (fields ? RecordType : EnumType))
            return Fail(w, "layout query requires a record or enumeration");
        Complete(w, type);
        const auto& t = w.Shapes[type];
        if (fields && (t.Base || t.Constructor || t.DispatchCount || (t.Flags & (UnionType | NonPublic))))
            return Fail(w, "layout query requires a public aggregate");
        Id item = t.First;
        if (count)
        {
            Id size = 0;
            for (; item; item = w.Names[item].Member) ++size;
            Need(w, ')');
            return size;
        }
        Need(w, ',');
        Word index = ConstExpr(w, 2);
        for (; item && index; --index) item = w.Names[item].Member;
        Need(w, ',');
        Id name = Name(w);
        Need(w, ',');
        Id expected = 0;
        if (fields)
        {
            expected = TypeName(w);
            Need(w, ',');
        }
        Word value = ConstExpr(w, 2);
        Need(w, ')');
        const auto& member = w.Names[item];
        if (!item || member.Name != name) return 0;
        if (!fields) return member.Value == value;
        return member.TypeId == expected && member.Offset == value;
    }

    // Pack small constexpr records by their target layout. Field offsets
    // include padding and writes must not change neighbouring bytes.
    auto PutConstantField(Workspace& w, Id field, Word object, Word value) noexcept -> Word
    {
        const auto& member = w.Names[field];
        Id size = w.Shapes[member.TypeId].Size;
        if (member.Kind != Field || !size || size > 8 || member.Offset > 8 - size)
            return Fail(w, "constant field does not fit in one word");
        Id shift = member.Offset * 8 + member.BitShift;
        Word mask = BitMask(member.BitWidth ? member.BitWidth : size * 8);
        return (object & ~(mask << shift)) | ((value & mask) << shift);
    }

    auto InstallConstantBase(Workspace& w, Id object, Id type, Word value) noexcept -> void
    {
        Id base = w.Shapes[type].Base;
        bool stored = StoredRecord(w, base);
        for (Id id = w.Names[object].Offset; id && !w.Status; id = w.Names[id].Member)
        {
            auto& part = w.Names[id];
            const auto& field = w.Names[part.Previous];
            if (field.Scope == w.Shapes[type].Scope) break;
            if (stored)
            {
                const auto& prior = w.Names[StoredField(w, value, part.Previous)];
                part.Value = prior.Value;
                part.Uninitialized = prior.Uninitialized;
                part.Offset = prior.Offset;
                if (w.Shapes[part.TypeId].Kind == ArrayType) part.Value = ObjectPointer(id);
            }
            else part.Value = NarrowField(w, field, value >> (8 * field.Offset + field.BitShift));
        }
    }

    auto ConstElement(Workspace& w, Id type, Id field, bool empty = false) noexcept -> Word
    {
        Id kind = w.Shapes[type].Kind;
        if (kind == RecordType || kind == ArrayType)
            return Fail(w, "expected a scalar constant element");
        Id end = w.Position;
        Id outer = w.ScopeId;
        Id module = w.File;
        bool omitted = empty || Kind(w) == '}';
        if (omitted)
        {
            if (!field || !w.Names[field].Init) return 0;
            w.ScopeId = w.Names[field].Scope;
            w.File = w.Names[field].ModuleId;
            w.Position = w.Names[field].Init;
        }
        Id source = Int;
        bool braces = Take(w, '{');
        Word value = Kind(w) == '}' ? 0 : ConstExpr(w, 2, false, &source);
        if (braces) Need(w, '}');
        if (omitted)
        {
            w.Position = end;
            w.ScopeId = outer;
            w.File = module;
        }
        else if (Kind(w) != '}') Need(w, ',');
        return ConstantCast(w, value, source, type);
    }

    auto ConstAggregate(Workspace& w, Id type, bool omitted, bool defaults, bool defaulted) noexcept -> Word
    {
        const auto& shape = w.Shapes[type];
        Complete(w, type);
        if (shape.Kind == RecordType && shape.Constructor && !defaulted) return ConstObject(w, type, omitted);
        bool record = shape.Kind == RecordType && shape.Size && !shape.DispatchCount &&
            !(shape.Flags & UnionType);
        if (!record && shape.Kind != ArrayType)
            return Fail(w, "expected an aggregate in constant evaluation");
        bool inherited = shape.Base && shape.Inherited && !defaulted;
        if (!omitted && !inherited) Need(w, '{');
        if (StoredRecord(w, type))
        {
            Id object = ReserveFields(w, type);
            if (shape.VirtualBases && !omitted && Kind(w) != '}')
                return Fail(w, "a class with virtual bases is not an aggregate");
            if (shape.Base && !shape.VirtualBases)
            {
                bool empty = omitted || (!inherited && Kind(w) == '}');
                Word base = ConstAggregate(w, shape.Base, empty, defaults);
                InstallConstantBase(w, object, type, base);
                if (inherited) omitted = true;
                else if (!empty && Kind(w) != '}') Need(w, ',');
            }
            for (Id part = w.Names[object].Offset; part && !w.Status; part = w.Names[part].Member)
            {
                auto& item = w.Names[part];
                Id field = item.Previous;
                if (!shape.VirtualBases && w.Names[field].Scope != shape.Scope) continue;
                Id member = item.TypeId;
                const auto& element = w.Shapes[member];
                if (element.Kind == ArrayType || element.Kind == RecordType)
                {
                    bool empty = omitted || Kind(w) == '}';
                    Id init = empty ? w.Names[field].Init : 0;
                    Id resume = w.Position;
                    Id file = w.File;
                    Id outer = w.ScopeId;
                    if (init)
                    {
                        w.Position = init;
                        w.File = w.Names[field].ModuleId;
                        w.ScopeId = w.Names[field].Scope;
                    }
                    if (element.Kind == RecordType)
                        item.Value = ConstAggregate(w, member, empty && !init, defaults && !init);
                    else
                    {
                        item.Value = ObjectPointer(part);
                        if (empty && !init) ConstantStorage(w, part, element.Count, element.Base, !defaults);
                        else InitializeStorage(w, part, element.Count, element.Base);
                    }
                    if (init)
                    {
                        w.Position = resume;
                        w.File = file;
                        w.ScopeId = outer;
                    }
                    else if (!empty && Kind(w) != '}') Need(w, ',');
                }
                else
                {
                    item.Uninitialized = defaults && !w.Names[field].Init;
                    item.Value = ConstElement(w, member, field, omitted);
                }
            }
            if (!omitted) Need(w, '}');
            return ObjectPointer(object);
        }
        Word object = 0;
        for (Id field = w.Shapes[type].First; field && !w.Status; field = w.Names[field].Member)
            object = PutConstantField(w, field, object, ConstElement(w, w.Names[field].TypeId, field, omitted));
        if (!omitted) Need(w, '}');
        return object;
    }

    // A defaulted postfix operator copies the receiver and calls the real
    // prefix operator. Give its body mutable bindings for the data members.
    auto ConstStep(Workspace& w, Id id, Id op, bool postfix, Id* resultType) noexcept -> Word
    {
        auto& object = w.Names[id];
        Id type = object.TypeId;
        Word before = object.Value;
        if (object.Kind != Constant || (object.Flags & Immediate))
            return Fail(w, "constant evaluation cannot modify this object");
        const auto& shape = w.Shapes[type];
        if (shape.Kind != RecordType)
        {
            object.Value = Truncate(w, op == PlusPlus ? before + 1 : before - 1, type);
            return postfix ? before : object.Value;
        }
        Id prefix = 0;
        Id suffix = 0;
        Id name = OperatorBase + op;
        for (Id item = Find(w, shape.Scope, name); item; item = w.Names[item].Next)
        {
            const auto& decl = w.Names[item];
            if (decl.Scope != shape.Scope || decl.Name != name || decl.Kind != Routine) continue;
            const auto& fn = w.Routines[decl.Offset];
            if (!fn.Count && fn.Body && (fn.Flags & Immediate)) prefix = decl.Offset;
            if (postfix && fn.Count == 1 && fn.Body && (fn.Flags & Immediate))
            {
                Word zero = 0;
                Word result = ConstInvoke(w, item, &zero, 1, before, id);
                if (resultType) *resultType = decl.TypeId;
                return result;
            }
            if (fn.Count == 1 && (fn.Flags & Defaulted)) suffix = decl.Offset;
        }
        if (!prefix || (postfix && !suffix) || shape.Size > 8)
            return Fail(w, "expected a constexpr prefix and a defaulted postfix operator");
        if (++w.Recursion > 128) return Limit(w, "constant call depth exceeded");
        const auto& fn = w.Routines[prefix];
        Id file = w.File;
        Id scope = w.ScopeId;
        Id resume = w.Position;
        w.File = w.Names[fn.SymbolId].ModuleId;
        w.ScopeId = NewScope(w, shape.Scope);
        w.Position = fn.Body;
        for (Id field = shape.First; field && !w.Status; field = w.Names[field].Member)
        {
            const auto& member = w.Names[field];
            Id param = Declare(w, w.ScopeId, member.Name, Constant, member.TypeId, 0);
            w.Names[param].Value = NarrowField(w, member, before >> (8 * member.Offset + member.BitShift));
        }
        Word result = 0;
        Id fuel = 1000000;
        if (!ConstBlock(w, result, fuel, true)) Fail(w, "missing constexpr operator result");
        for (Id field = shape.First; field && !w.Status; field = w.Names[field].Member)
        {
            Id param = Find(w, w.ScopeId, w.Names[field].Name);
            object.Value = PutConstantField(w, field, object.Value, w.Names[param].Value);
        }
        w.File = file;
        w.ScopeId = scope;
        w.Position = resume;
        --w.Recursion;
        return postfix ? before : object.Value;
    }

    struct BindingList
    {
        Id Names[GenericLimit];
        Id Count;
        Id Pack;
        Id First;
        Id Length;
    };

    auto BindingNames(Workspace& w, BindingList& bindings) noexcept -> void
    {
        Need(w, '[');
        do
        {
            if (bindings.Count == GenericLimit)
            {
                Limit(w, "too many structured bindings");
                return;
            }
            bool pack = Take(w, Dots);
            Id name = Name(w);
            while (Kind(w) == '[' && w.Stream[w.Position + 1].Kind == '[') Group(w);
            if (Find(w, w.ScopeId, name)) Fail(w, "duplicate structured binding");
            for (Id i = 0; i < bindings.Count; ++i)
                if (bindings.Names[i] == name) Fail(w, "duplicate structured binding");
            if (pack)
            {
                if (bindings.Pack) Fail(w, "only one binding pack is permitted");
                bindings.Pack = name;
                bindings.First = bindings.Count;
            }
            bindings.Names[bindings.Count++] = name;
        }
        while (Take(w, ',') && !w.Status);
        Need(w, ']');
    }

    // Keep the prefix and suffix fixed around the binding pack. Unnamed
    // contiguous locals in between are accessed by ordinary pack expansion.
    auto SizeBindings(Workspace& w, BindingList& bindings, Id size) noexcept -> void
    {
        if (!bindings.Pack)
        {
            if (size != bindings.Count) Fail(w, "wrong number of structured bindings");
            return;
        }
        if (size >= GenericLimit || size + 1 < bindings.Count)
        {
            Fail(w, "invalid structured binding pack size");
            return;
        }
        bindings.Length = size + 1 - bindings.Count;
        if (bindings.Length)
        {
            for (Id i = bindings.Count; i > bindings.First + 1; --i)
                bindings.Names[i + bindings.Length - 2] = bindings.Names[i - 1];
            for (Id i = 0; i < bindings.Length; ++i) bindings.Names[bindings.First + i] = 0;
        }
        else
        {
            for (Id i = bindings.First; i < size; ++i) bindings.Names[i] = bindings.Names[i + 1];
        }
        bindings.Count = size;
    }

    auto ExpandBindings(Workspace& w, BindingList& bindings, Id type) noexcept -> void
    {
        const auto& shape = w.Shapes[type];
        Id size = shape.Kind == ArrayType ? shape.Count : 0;
        for (Id field = shape.First; field; field = w.Names[field].Member) ++size;
        SizeBindings(w, bindings, size);
    }

    auto FinishBindings(Workspace& w, const BindingList& bindings, Id first) noexcept -> void
    {
        if (!bindings.Pack || w.Status) return;
        Id pack = Declare(w, w.ScopeId, bindings.Pack, PackArgument, 0, 0);
        w.Names[pack].Offset = first + bindings.First;
        w.Names[pack].Value = bindings.Length;
    }

    auto ConstDecision(Workspace& w) noexcept -> bool
    {
        BindingList bindings{};
        BindingNames(w, bindings);
        Need(w, '=');
        Id type = 0;
        Word value = ConstExpr(w, 2, false, &type);
        if (w.Shapes[type].Kind != RecordType || w.Shapes[type].Size > 8)
            return Fail(w, "expected a small decision object");
        ExpandBindings(w, bindings, type);
        bool result = ConstTruth(w, value, type);
        Id member = w.Shapes[type].First;
        Id first = w.Symbols + 1;
        for (Id i = 0; i < bindings.Count && !w.Status; ++i)
        {
            const auto& field = w.Names[member];
            Id name = Declare(w, w.ScopeId, bindings.Names[i], Constant, field.TypeId, 0);
            w.Names[name].Value = NarrowField(w, field, value >> (8 * field.Offset + field.BitShift));
            member = field.Member;
        }
        FinishBindings(w, bindings, first);
        return result;
    }

    // Namespace bindings name subobjects. Value decomposition owns a
    // single hidden copy, while reference decomposition aliases the source.
    auto GlobalBindings(Workspace& w, Id flags, Id cv, bool reference) noexcept -> void
    {
        BindingList names{};
        BindingNames(w, names);
        Need(w, '=');
        Id start = w.Position;
        Id source = Qualified(w);
        Id type = w.Names[source].TypeId;
        const auto& shape = w.Shapes[type];
        Complete(w, type);
        if (w.Names[source].Kind != Global || (shape.Kind != ArrayType && shape.Kind != RecordType) ||
            (shape.Flags & UnionType))
        {
            Fail(w, "expected a global array or record in structured binding");
            return;
        }
        ExpandBindings(w, names, type);
        Id object = source;
        if (reference) cv |= w.Names[source].ObjectCv;
        else
        {
            object = Declare(w, w.ScopeId, 0, Global, type, flags & Static);
            w.Names[object].Init = start;
            w.Names[object].ObjectCv = cv;
        }
        Id field = shape.First;
        Id first = w.Symbols + 1;
        for (Id i = 0; i < names.Count && !w.Status; ++i)
        {
            Id element = field ? w.Names[field].TypeId : shape.Base;
            Id binding = Declare(w, w.ScopeId, names.Names[i], GlobalBinding, element, flags);
            auto& entry = w.Names[binding];
            entry.Member = object;
            entry.Offset = field ? w.Names[field].Offset : i * w.Shapes[element].Size;
            entry.BitWidth = w.Names[field].BitWidth;
            entry.BitShift = w.Names[field].BitShift;
            entry.ObjectCv = cv | w.Names[field].ObjectCv;
            entry.PointedCv = w.Names[field].PointedCv;
            if (field) field = w.Names[field].Member;
        }
        FinishBindings(w, names, first);
    }

    // Decompose the initialized object before introducing any of the
    // names. A binding may hide a name used in its own initializer.
    auto ConstBindings(Workspace& w, Id flags, bool reference) noexcept -> void
    {
        BindingList bindings{};
        Id types[GenericLimit]{};
        Word values[GenericLimit]{};
        BindingNames(w, bindings);
        Need(w, '=');
        Id scope = w.ScopeId;
        Id file = w.File;
        Id resume = 0;
        Id type = TypeName(w);
        if (!type)
        {
            const auto& object = w.Names[Qualified(w)];
            if (object.Kind == Constant && w.Shapes[object.TypeId].Kind == ArrayType && object.Offset)
            {
                ExpandBindings(w, bindings, object.TypeId);
                Id first = w.Symbols + 1;
                for (Id i = 0; i < bindings.Count && !w.Status; ++i)
                {
                    Id element = object.Offset + i;
                    const auto& item = w.Names[element];
                    Id local = Declare(w, scope, bindings.Names[i], reference ? ObjectAlias : Constant,
                        item.TypeId, flags);
                    if (reference) w.Names[local].Offset = element;
                    else
                    {
                        w.Names[local].Value = item.Value;
                        w.Names[local].Uninitialized = item.Uninitialized;
                    }
                }
                FinishBindings(w, bindings, first);
                return;
            }
            if (object.Kind != Global || !(object.Flags & Immediate) || !object.Init)
            {
                Fail(w, "expected a constant aggregate");
                return;
            }
            type = object.TypeId;
            resume = w.Position;
            w.ScopeId = object.Scope;
            w.File = object.ModuleId;
            w.Position = object.Init;
        }
        if (!AggregateElements(w, type)) Fail(w, "expected an aggregate in structured binding");
        const auto& shape = w.Shapes[type];
        Id field = shape.First;
        bool array = shape.Kind == ArrayType;
        ExpandBindings(w, bindings, type);
        Id count = bindings.Count;
        Need(w, '{');
        for (Id i = 0; i < count && !w.Status; ++i)
        {
            if (!array && !field)
            {
                Fail(w, "too many names in structured binding");
                break;
            }
            types[i] = array ? shape.Base : w.Names[field].TypeId;
            values[i] = ConstElement(w, types[i], field);
            if (field) field = w.Names[field].Member;
        }
        if (field) Fail(w, "not enough names in structured binding");
        Need(w, '}');
        w.ScopeId = scope;
        w.File = file;
        if (resume) w.Position = resume;
        Id first = w.Symbols + 1;
        for (Id i = 0; i < count && !w.Status; ++i)
        {
            Id local = Declare(w, scope, bindings.Names[i], Constant, types[i], flags);
            w.Names[local].Value = values[i];
        }
        FinishBindings(w, bindings, first);
    }

    auto ConstObject(Workspace& w, Id type, bool empty) noexcept -> Word
    {
        Complete(w, type);
        const auto& shape = w.Shapes[type];
        if (!shape.Constructor) return ConstAggregate(w, type, empty);
        if (shape.Flags & UnionType) return Fail(w, "unsupported constant union constructor");
        Id ctor = Find(w, shape.Scope, OperatorBase + '{');
        if (!ctor) return Fail(w, "missing constant constructor");
        return ConstCall(w, ctor, 0, 0, empty);
    }

    auto InitConstants(Workspace& w, const Function& fn, Word receiver) noexcept -> void
    {
        const auto& shape = w.Shapes[fn.Owner];
        Id first = fn.Initializers;
        bool delegate = first && w.Stream[first].Link == w.Regions[shape.Scope].Owner &&
            (w.Stream[first + 1].Kind == '(' || w.Stream[first + 1].Kind == '{');
        if (delegate)
        {
            w.Position = first + 1;
            Id target = Find(w, shape.Scope, OperatorBase + '{');
            receiver = ConstCall(w, target, receiver);
            if (StoredRecord(w, fn.Owner)) return;
        }
        if (shape.Base)
        {
            Id init = 0;
            if (first)
            {
                w.Position = first;
                do
                {
                    Id start = w.Position;
                    Id args = SkipInitializer(w);
                    if (w.Stream[start].Link == w.Regions[w.Shapes[shape.Base].Scope].Owner) init = args;
                }
                while (Take(w, ','));
            }
            if (init) w.Position = init;
            Word base = ConstObject(w, shape.Base, !init);
            InstallConstantBase(w, PointerObject(w, receiver), fn.Owner, base);
        }
        // The member scope precedes parameters. In x(x) the initializer
        // reads the parameter, while this->x always selects the member.
        for (Id field = shape.First; field && !w.Status; field = w.Names[field].Member)
        {
            const auto& item = w.Names[field];
            if (!item.Name) continue;
            Id id = Find(w, w.ConstantMemberScope, item.Name);
            auto& part = w.Names[id];
            if (delegate)
            {
                part.Value = NarrowField(w, item, receiver >> (8 * item.Offset + item.BitShift));
                continue;
            }
            Id init = 0;
            if (first)
            {
                w.Position = first;
                do
                {
                    Id start = w.Position;
                    Id arguments = SkipInitializer(w);
                    if (arguments != start + 1 || w.Stream[start].Link != item.Name) continue;
                    if (init) Fail(w, "duplicate constant member initializer");
                    init = arguments;
                }
                while (Take(w, ','));
            }
            Id scope = w.ScopeId;
            if (!init)
            {
                init = item.Init;
                w.ScopeId = w.ConstantMemberScope;
            }
            Id type = item.TypeId;
            w.Position = init;
            if (w.Shapes[type].Kind == RecordType)
            {
                if (!init || Kind(w) == '{') part.Value = ConstAggregate(w, type, !init);
                else part.Value = ConstObject(w, type, false);
            }
            else if (init)
            {
                Id end = Take(w, '(') ? ')' : Take(w, '{') ? '}' : 0;
                Id source = Int;
                Word value = Kind(w) == end ? 0 : ConstExpr(w, 2, false, &source);
                if (end) Need(w, end);
                part.Value = ConstantCast(w, value, source, type);
            }
            else part.Uninitialized = true;
            w.ScopeId = scope;
        }
    }

    auto MetaSubscript(Workspace& w, Id type, Word range, Id* resultType) noexcept -> Word
    {
        if (Take(w, '['))
        {
            Word index = ConstExpr(w, 2);
            Need(w, ']');
            if (resultType) *resultType = ReflectionInfo;
            return MetaElement(w, range, index);
        }
        if (Take(w, '.'))
        {
            if (!Eat(w, "size")) return Fail(w, "unknown reflection range property");
            if (Take(w, '(')) Need(w, ')');
            if (resultType) *resultType = ULong;
            return static_cast<Id>(range);
        }
        if (resultType) *resultType = type;
        return range;
    }

    auto OperatorName(Workspace& w) noexcept -> Id;

    auto Template(Workspace& w, Id owner, Id flags) noexcept -> void;

    auto ConstField(Workspace& w, Id type, Word value, Id* resultType, Id object = 0) noexcept -> Word
    {
        if (w.Shapes[type].Kind == FunctionType && w.Shapes[type].Enclosing && Kind(w) == '(')
        {
            Id method = w.Routines[w.Shapes[type].Count].SymbolId;
            value = ConstCall(w, method, value, object);
            type = Plain(w, w.Names[method].TypeId);
            object = 0;
        }
        while (w.Shapes[type].Kind == RecordType && !MetaSpan(w, type) && (Kind(w) == '(' || Kind(w) == '['))
        {
            Id method = Find(w, w.Shapes[type].Scope, OperatorBase + Kind(w));
            if (!method || !CheckAccess(w, method)) return Fail(w, "missing constant call or subscript operator");
            value = ConstCall(w, method, value, object);
            type = Plain(w, w.Names[method].TypeId);
            object = 0;
        }
        if (w.Shapes[type].Kind == RecordType && (Kind(w) == PlusPlus || Kind(w) == MinusMinus))
        {
            if (!object)
            {
                object = Declare(w, w.ScopeId, 0, Constant, type, 0);
                w.Names[object].Value = value;
            }
            Id op = Kind(w);
            ++w.Position;
            value = ConstStep(w, object, op, true, &type);
            object = 0;
        }
        if (MetaSpan(w, type)) return MetaSubscript(w, type, value, resultType);
        if ((w.Shapes[type].Kind == ArrayType || w.Shapes[type].Kind == PointerType) &&
            PointerObject(w, value) && Take(w, '['))
        {
            Word index = ConstExpr(w, 2);
            Need(w, ']');
            return ReadConstant(w, ShiftPointer(w, value, index), w.Shapes[type].Base, resultType);
        }
        if (w.Shapes[type].Kind == PointerType && StaticTarget(w, value) && Take(w, '['))
        {
            Word index = ConstExpr(w, 2);
            Need(w, ']');
            return StaticElement(w, StaticTarget(w, value), index, resultType);
        }
        while (!w.Status && (Kind(w) == '.' || Kind(w) == Arrow))
        {
            if (Take(w, Arrow))
            {
                for (Id depth = 0; !w.Status && w.Shapes[type].Kind == RecordType; ++depth)
                {
                    if (depth == 64) return Limit(w, "recursive constant operator->");
                    Id method = Find(w, w.Shapes[type].Scope, OperatorBase + Arrow);
                    if (w.Names[method].Kind != Routine || !CheckAccess(w, method))
                        return Fail(w, "missing constant operator->");
                    if (w.Routines[w.Names[method].Offset].Count)
                        return Fail(w, "operator-> must not take arguments");
                    value = ConstInvoke(w, method, nullptr, 0, value, object);
                    type = Plain(w, w.Names[method].TypeId);
                    object = 0;
                }
                if (w.Shapes[type].Kind != PointerType) return Fail(w, "expected a constant pointer");
                type = Unqualified(w, w.Shapes[type].Base);
                object = ConstantLvalue(w, value, type);
                if (!object || w.Names[object].Uninitialized) return Fail(w, "invalid constant object");
                value = w.Names[object].Value;
            }
            else ++w.Position;
            Complete(w, type);
            const auto& shape = w.Shapes[type];
            if (shape.Kind != RecordType) return Fail(w, "expected constant object");
            bool indirect = Take(w, '*');
            Id member = indirect ? ConstIndirectMember(w, type) :
                Splice(w) ? SpliceName(w, type) :
                Find(w, shape.Scope, Eat(w, "operator") ? OperatorName(w) : Name(w));
            if (!CheckAccess(w, member)) return 0;
            const auto& field = w.Names[member];
            if (indirect && field.Kind == Routine)
            {
                // Hold the receiver through the parentheses of (object.*pointer)(args).
                Id bound = NewType(w, FunctionType, 8, 8);
                w.Shapes[bound].Count = field.Offset;
                w.Shapes[bound].Enclosing = type;
                type = bound;
                break;
            }
            if ((field.Kind == Routine || field.Kind == GenericFunction) && (Kind(w) == '(' || Kind(w) == '<'))
            {
                value = ConstCall(w, member, value, object);
                object = 0;
                type = w.Names[member].TypeId;
                continue;
            }
            if (field.Kind == Constant)
                return ConstField(w, field.TypeId, field.Value, resultType);
            if (StoredRecord(w, type) && field.Kind == Field)
            {
                Id child = StoredField(w, value, member);
                if (w.Names[child].Uninitialized) return Fail(w, "read of uninitialized constant member");
                return ConstField(w, field.TypeId, w.Names[child].Value, resultType);
            }
            if (field.Kind != Field || field.Offset >= 8)
                return Fail(w, "expected a constant data member");
            type = field.TypeId;
            value = NarrowField(w, field, value >> (8 * field.Offset + field.BitShift));
        }
        if (resultType) *resultType = type;
        return value;
    }

    auto ConstantRange(Workspace& w, Id type, Id op, Word a, Word b) noexcept -> bool
    {
        if (type < Int || type > ULong) return true;
        Id width = 8 * w.Shapes[type].Size;
        if ((op == ShiftLeft || op == ShiftRight) && b >= width)
            return Fail(w, "invalid constant shift count");
        if (!IsSigned(w, type)) return true;
        Word high = 1ull << (width - 1);
        bool negative = (a & high) != 0;
        bool other = (b & high) != 0;
        bool overflow = false;
        if (op == '+' && negative == other) overflow = (((a + b) ^ a) & high) != 0;
        if (op == '-' && negative != other) overflow = (((a - b) ^ a) & high) != 0;
        if (op == '*' && a && b)
        {
            Word x = negative ? 0 - a : a;
            Word y = other ? 0 - b : b;
            Word limit = negative != other ? high : high - 1;
            overflow = x > limit / y;
        }
        if (op == '/' || op == '%') overflow = a == 0 - high && b == ~0ull;
        if (overflow) return Fail(w, "signed overflow in constant expression");
        return true;
    }

    auto ConstTruth(Workspace& w, Word value, Id type) noexcept -> bool
    {
        if (w.Shapes[type].Kind != RecordType) return ConstantCast(w, value, type, Boolean);
        Id method = Find(w, w.Shapes[type].Scope, ConversionBase + Boolean);
        if (!method || !CheckAccess(w, method)) return Fail(w, "missing constant conversion to bool");
        return ConstInvoke(w, method, nullptr, 0, value) != 0;
    }

    auto ConstCondition(Workspace& w) noexcept -> bool
    {
        Id type = 0;
        Word value = ConstExpr(w, 2, false, &type);
        return ConstTruth(w, value, type);
    }

    // Ordinary lookup and the namespaces of both operand types contribute
    // non-member operators. Hidden friends are stored in the record scope.
    auto AssociatedScope(Workspace& w, Id type) noexcept -> Id
    {
        const auto& shape = w.Shapes[type];
        Id scope = w.Regions[shape.Scope].Parent;
        if (shape.Generic)
        {
            Id pattern = w.Instances[shape.Generic].PatternId;
            scope = w.Names[w.Patterns[pattern].SymbolId].Scope;
        }
        while (scope && w.Regions[scope].Record) scope = w.Regions[scope].Parent;
        return scope;
    }

    auto BinaryCandidate(Workspace& w, Id op, Id left, Id right, Id step) noexcept -> Id
    {
        Id name = OperatorBase + op;
        if (step == 4) return Lookup(w, w.ScopeId, name);
        Id type = step & 1 ? right : left;
        if (type == left && (step & 1)) return 0;
        if (w.Shapes[type].Kind != RecordType) return 0;
        Id scope = step >= 2 ? AssociatedScope(w, type) : w.Shapes[type].Scope;
        return Find(w, scope, name);
    }

    auto ConstOperator(Workspace& w, Id op, Id left, Id right) noexcept -> Id
    {
        Id types[2]{left, right};
        Id score = 0xffffffffu;
        Id best = 0;
        for (Id step = 0; step < 5; ++step)
        {
            Id symbol = BinaryCandidate(w, op, left, right, step);
            const auto& head = w.Names[symbol];
            for (Id i = symbol; i; i = w.Names[i].Next)
            {
                const auto& decl = w.Names[i];
                if (decl.Kind != Routine || decl.Scope != head.Scope || decl.Name != head.Name ||
                    !Visible(w, i)) continue;
                const auto& fn = w.Routines[decl.Offset];
                if ((fn.Owner && step) || (fn.Flags & Defaulted)) continue;
                Id member = fn.Owner ? 1 : 0;
                Id rank = ConstRank(w, i, types + member, 2 - member, 0);
                if (rank >= score) continue;
                score = rank;
                best = i;
            }
        }
        return best;
    }

    auto ConstBinary(Workspace& w, Id op, Word value, Id& left, Word right, Id type) noexcept -> Word
    {
        Id prec = Precedence(op);
        if (w.Shapes[left].Kind == RecordType || w.Shapes[type].Kind == RecordType)
        {
            Id callee = ConstOperator(w, op, left, type);
            if (callee)
            {
                if (!CheckAccess(w, callee)) return 0;
                Id member = w.Routines[w.Names[callee].Offset].Owner ? 1 : 0;
                Id types[2]{left, type};
                Word args[ArgumentLimit]{value, right};
                left = Plain(w, w.Names[callee].TypeId);
                return ApplyConstant(w, callee, args + member, types + member, 2 - member, value, 0);
            }
        }
        bool a = w.Shapes[left].Kind == PointerType && PointerObject(w, value);
        bool b = w.Shapes[type].Kind == PointerType && PointerObject(w, right);
        if ((op == '+' || op == '-') && (a || b))
        {
            if (a && b)
            {
                if (op != '-' || PointerObject(w, value) != PointerObject(w, right))
                    return Fail(w, "invalid arithmetic between constant pointers");
                left = Long;
                return static_cast<Word>(PointerIndex(value)) - PointerIndex(right);
            }
            if (a) return ShiftPointer(w, value, op == '-' ? 0 - right : right);
            if (op != '+') return Fail(w, "cannot subtract a constant pointer from an integer");
            left = type;
            return ShiftPointer(w, right, value);
        }
        if (!ArithmeticOperands(w, prec, left, type)) return 0;
        Id common = Common(w, left, type);
        if (op == ShiftLeft || op == ShiftRight) common = Common(w, left, Int);
        if (Floating(common))
        {
            if (op == Both || op == Either)
            {
                value = Fold(w, op, ConstantCast(w, value, left, Boolean),
                             ConstantCast(w, right, type, Boolean), false);
                left = Boolean;
            }
            else
            {
                value = FoldReal(w, op, ConstantCast(w, value, left, common),
                                 ConstantCast(w, right, type, common), common);
                left = prec == 8 || prec == 9 ? Boolean : common;
            }
            return value;
        }
        if (op != Both && op != Either)
        {
            value = Truncate(w, value, common);
            if (op != ShiftLeft && op != ShiftRight) right = Truncate(w, right, common);
        }
        if (!ConstantRange(w, common, op, value, right)) return 0;
        value = Fold(w, op, value, right, IsSigned(w, common));
        left = prec == 8 || prec == 9 || op == Both || op == Either ? Boolean : common;
        value = Truncate(w, value, left);
        return value;
    }

    struct FoldPlan
    {
        Id Op;
        Id First;
        Id Limit;
        Id Initial;
        Id InitialEnd;
        Id Count;
        Id End;
        bool Right;
    };

    // Scan only this pair of parentheses. A nested call or sizeof...(T)
    // owns its own ellipsis. Both evaluation paths use the same direction.
    auto ReadFold(Workspace& w, FoldPlan& plan) noexcept -> bool
    {
        Id start = w.Position + 1;
        Id end = w.Stream[w.Position].Link;
        for (Id i = start; i < end; ++i)
        {
            Id kind = w.Stream[i].Kind;
            if (kind == '(' || kind == '[' || kind == '{')
            {
                i = w.Stream[i].Link;
                continue;
            }
            if (kind != Dots) continue;
            Id before = i == start ? 0 : w.Stream[i - 1].Kind;
            Id after = i + 1 == end ? 0 : w.Stream[i + 1].Kind;
            Id op = before ? before : after;
            if ((op != ',' && Precedence(op) < 3) || (before && after && before != after)) continue;
            Id a = before ? PackIn(w, start, i - 1, false) : 0;
            Id b = after ? PackIn(w, i + 2, end, false) : 0;
            if ((!a && !b) || (a && b)) return Fail(w, "expected one unexpanded operand in fold");
            plan.Right = a != 0;
            plan.Count = static_cast<Id>(w.Names[a ? a : b].Value);
            plan.First = a ? start : i + 2;
            plan.Limit = a ? i - 1 : end;
            plan.Op = op;
            plan.End = end;
            if (before && after)
            {
                plan.Initial = a ? i + 2 : start;
                plan.InitialEnd = a ? end : i - 1;
            }
            if (!plan.Count && !plan.Initial && op != Both && op != Either && op != ',')
                return Fail(w, "fold needs a nonempty pack or an initializer");
            return true;
        }
        return false;
    }

    auto VirtualMethod(Workspace& w, Id type, Id slot) noexcept -> Id;

    auto AbstractClass(Workspace& w, Id type) noexcept -> bool
    {
        for (Id slot = 1; slot <= w.Shapes[type].DispatchCount; ++slot)
        {
            Id method = VirtualMethod(w, type, slot);
            if (!method || (w.Routines[method].Flags & Pure)) return true;
        }
        return false;
    }

    auto MetaContext(Workspace& w) noexcept -> Id
    {
        Id id = Qualified(w);
        const auto& method = w.Names[id];
        const auto& owner = w.Regions[method.Scope];
        if (method.Kind != Routine || !Is(w, owner.Owner, "access_context") ||
            !Is(w, w.Regions[owner.Parent].Owner, "meta"))
            return Fail(w, "expected a reflection access context");
        Need(w, '(');
        Need(w, ')');
        if (Is(w, method.Name, "unchecked")) return UncheckedAccess;
        if (Is(w, method.Name, "unprivileged")) return PublicAccess;
        if (!Is(w, method.Name, "current")) return Fail(w, "invalid reflection access context");
        return CurrentAccess;
    }

    auto MetaConstant(Workspace& w, Id name, Id* resultType) noexcept -> Word
    {
        Id target = 0;
        if (Take(w, '<'))
        {
            target = TypeName(w);
            if (!target) return Fail(w, "expected a type argument");
            Need(w, '>');
        }
        Need(w, '(');
        Id type = 0;
        Word value = ConstExpr(w, 2, false, &type);
        Need(w, ')');
        if (Is(w, name, "extract"))
        {
            Id constant = type == ReflectionInfo ? ReflectedValue(w, value) : 0;
            if (!constant || !target || w.Names[constant].TypeId != target)
                return Fail(w, "extraction requires a reflected constant of the requested type");
            if (resultType) *resultType = target;
            return w.Names[constant].Value;
        }
        if (!target) target = Unqualified(w, type);
        if (Is(w, name, "define_static_object"))
        {
            if (!target || !w.Shapes[target].Size || w.Shapes[target].Size > 8 ||
                w.Shapes[target].Kind == PointerType || w.Shapes[target].Kind == ReferenceType)
                return Fail(w, "expected a small static object");
            Id first = StaticWords(w, 1);
            if (w.Status) return 0;
            w.StaticData[first] = ConstantCast(w, value, type, target);
            Id pointer = PointerTo(w, target);
            if (resultType) *resultType = pointer;
            return ConstField(w, pointer, StaticPointer(w, target, first, 1), resultType);
        }
        if (!target || target == Auto || target == VoidType || w.Shapes[target].Size > 8 ||
            !StructuralType(w, target) || w.Shapes[target].Kind == ReferenceType)
            return Fail(w, "unsupported reflected constant type");
        if (resultType) *resultType = ReflectionInfo;
        return ReflectedConstant + ConstantSymbol(w, target, ConstantCast(w, value, type, target));
    }

    auto Substitute(Workspace& w, Word info, bool probe) noexcept -> Word
    {
        Id symbol = ReflectedSymbol(w, info);
        ReflectedArguments args{};
        args.Probe = probe;
        Need(w, ',');
        if (Take(w, '{'))
        {
            while (Kind(w) && Kind(w) != '}' && !w.Status)
            {
                if (args.Count == GenericLimit) return Limit(w, "too many reflected arguments");
                Id type = 0;
                Word value = ConstExpr(w, 2, false, &type);
                if (type != ReflectionInfo) return Fail(w, "expected a reflected argument");
                args.Values[args.Count++] = static_cast<Id>(value);
                if (!Take(w, ',')) break;
            }
            Need(w, '}');
        }
        else
        {
            Id type = 0;
            Word range = ConstExpr(w, 2, false, &type);
            if (!MetaSpan(w, type)) return Fail(w, "expected a reflection range");
            args.Count = static_cast<Id>(range);
            if (args.Count > GenericLimit) return Limit(w, "too many reflected arguments");
            for (Id i = 0; i < args.Count; ++i) args.Values[i] = MetaElement(w, range, i);
        }
        Need(w, ')');
        if (!TemplateName(w.Names[symbol].Kind) && w.Names[symbol].Kind != GenericFunction)
            return probe ? 0 : Fail(w, "expected a reflected template");
        Id result = Specialize(w, symbol, 0, &args);
        if (probe) return result != 0;
        if (w.Names[result].Kind == Alias) return ReflectType(w, w.Names[result].TypeId);
        return ReflectDeclaration(w, result);
    }

    auto StaticArray(Workspace& w, Id* resultType) noexcept -> Word
    {
        Need(w, '(');
        Id start = w.Position;
        Id type = TypeName(w);
        if (!type || Kind(w) != '{')
        {
            w.Position = start;
            Word range = ConstExpr(w, 2, false, &type);
            Need(w, ')');
            if (!MetaSpan(w, type)) return Fail(w, "expected a constant range");
            return MetaSubscript(w, type, range, resultType);
        }
        const auto& instance = w.Instances[w.Shapes[type].Generic];
        const auto& model = w.Names[w.Patterns[instance.PatternId].SymbolId];
        if (!instance.KeyCount) return Fail(w, "expected an initializer list");
        Id element = static_cast<Id>(instance.Keys[0]);
        if (!Is(w, model.Name, "initializer_list") || !Is(w, w.Regions[model.Scope].Owner, "std") ||
            !element || element > w.Types || !w.Shapes[element].Size || w.Shapes[element].Size > 8 ||
            w.Shapes[element].Kind == PointerType || w.Shapes[element].Kind == ReferenceType)
            return Fail(w, "expected an initializer_list of small constant values");
        Need(w, '{');
        start = w.Position;
        Id count = 0;
        while (Kind(w) && Kind(w) != '}' && !w.Status)
        {
            ++count;
            SkipValue(w);
            if (!Take(w, ',')) break;
        }
        Id first = StaticWords(w, count);
        w.Position = start;
        for (Id i = 0; i < count && !w.Status; ++i)
        {
            if (i) Need(w, ',');
            Id from = 0;
            Word value = ConstExpr(w, 2, false, &from);
            w.StaticData[first + i] = ConstantCast(w, value, from, element);
        }
        if (count) Take(w, ',');
        Need(w, '}');
        Need(w, ')');
        Id pointer = PointerTo(w, element);
        if (resultType) *resultType = pointer;
        return ConstField(w, pointer, StaticPointer(w, element, first, count), resultType);
    }

    constexpr Id ReflectedMemberSpec = 0x50000000;

    auto Member(Workspace& w, Id owner, Id symbol, Id alignment) noexcept -> void;

    auto GeneratedName(Workspace& w, Word text) noexcept -> Id
    {
        const auto& object = w.StaticObjects[StaticTarget(w, text)];
        if (object.TypeId != Char || object.Count < 2 || w.StaticData[object.First + object.Count - 1])
            return Fail(w, "expected a nonempty member identifier");
        if (w.Tokens >= TokenLimit - 8 || object.Count > SourceLimit - w.SourceBytes)
            return Limit(w, "generated identifier exceeds storage");
        Id id = ++w.Tokens;
        auto& token = w.Stream[id];
        token.Kind = Identifier;
        token.Begin = w.SourceBytes;
        token.Length = object.Count - 1;
        for (Id i = 0; i < token.Length; ++i)
        {
            char c = static_cast<char>(w.StaticData[object.First + i]);
            if (!Letter(c) && (!i || !Digit(c))) return Fail(w, "invalid generated member identifier");
            w.Source[w.SourceBytes++] = c;
        }
        w.Source[w.SourceBytes++] = 0;
        token.Link = InternName(w, id);
        return token.Link;
    }

    auto DataMemberSpec(Workspace& w, Word info) noexcept -> Word
    {
        Id type = ReflectedType(w, info);
        if (!type || type == VoidType || w.Shapes[type].Kind == FunctionType)
            return Fail(w, "invalid data member type");
        Need(w, ',');
        Need(w, '{');
        Id name = 0;
        Id flags = 0;
        Id alignment = 0;
        Id width = 0;
        while (Kind(w) && Kind(w) != '}' && !w.Status)
        {
            Need(w, '.');
            Id option = Name(w);
            Need(w, '=');
            Word value = ConstExpr(w, 2);
            if (Is(w, option, "name")) name = GeneratedName(w, value);
            else if (Is(w, option, "alignment"))
            {
                if (value > DataLimit || (value & (value - 1))) return Fail(w, "invalid member alignment");
                alignment = static_cast<Id>(value);
            }
            else if (Is(w, option, "width"))
            {
                Id number = Underlying(w, type);
                if (number < Boolean || number > ULong || value > w.Shapes[type].Size * 8)
                    return Fail(w, "invalid data member width");
                width = static_cast<Id>(value);
            }
            else if (Is(w, option, "no_unique_address"))
            {
                if (value) flags |= NoUniqueAddress;
            }
            else return Fail(w, "unsupported data member option");
            if (!Take(w, ',')) break;
        }
        Need(w, '}');
        Need(w, ')');
        if (!name) return Fail(w, "missing data member name");
        Id spec = Declare(w, 0, name, Field, type, flags);
        if (width && (alignment || flags)) return Fail(w, "invalid bit-field options");
        w.Names[spec].Alignment = alignment;
        w.Names[spec].BitWidth = width;
        return ReflectedMemberSpec + spec;
    }

    auto DefineAggregate(Workspace& w, Word info) noexcept -> Word
    {
        Id type = ReflectedType(w, info);
        auto& shape = w.Shapes[type];
        if (shape.Kind != RecordType || shape.Size || shape.Scope || shape.Definition ||
            !shape.Declaration || shape.Unqualified) return Fail(w, "expected a forward-declared class");
        const auto& declaration = w.Names[shape.Declaration];
        shape.Scope = NewScope(w, declaration.Scope);
        auto& region = w.Regions[shape.Scope];
        region.Record = type;
        region.Owner = declaration.Name;
        Need(w, ',');
        Need(w, '{');
        while (!w.Status && Kind(w) && Kind(w) != '}')
        {
            Id kind = 0;
            Word key = ConstExpr(w, 2, false, &kind);
            if (kind != ReflectionInfo || key <= ReflectedMemberSpec || key - ReflectedMemberSpec > w.Symbols)
                return Fail(w, "expected a data member specification");
            const auto& spec = w.Names[key - ReflectedMemberSpec];
            if (spec.Scope || spec.Kind != Field || spec.TypeId == type)
                return Fail(w, "invalid data member specification");
            if (Find(w, shape.Scope, spec.Name) || spec.Name == declaration.Name)
                return Fail(w, "duplicate generated member name");
            Id id = Declare(w, shape.Scope, spec.Name, Field, spec.TypeId, spec.Flags);
            w.Names[id].Alignment = spec.Alignment;
            w.Names[id].BitWidth = spec.BitWidth;
            Member(w, type, id, spec.Alignment);
            if (!Take(w, ',')) break;
        }
        Need(w, '}');
        Need(w, ')');
        shape.Size = shape.Size ? Align(shape.Size, shape.Align) : shape.Align;
        return info;
    }

    auto MetaCall(Workspace& w, Id id, Id* resultType) noexcept -> Word
    {
        const auto& function = w.Names[id];
        Id name = function.Name;
        if (Is(w, name, "define_static_array")) return StaticArray(w, resultType);
        if (function.Kind == GenericFunction) return MetaConstant(w, name, resultType);
        if (resultType) *resultType = function.TypeId;
        Need(w, '(');
        Id argument = 0;
        Word info = ConstExpr(w, 2, false, &argument);
        if (Is(w, name, "data_member_spec") || Is(w, name, "define_aggregate"))
        {
            if (argument != ReflectionInfo) return Fail(w, "expected a reflection");
            if (Is(w, name, "data_member_spec")) return DataMemberSpec(w, info);
            return DefineAggregate(w, info);
        }
        if (Is(w, name, "define_static_string"))
        {
            Need(w, ')');
            if (argument != PointerTo(w, Char) || !StaticTarget(w, info))
                return Fail(w, "expected a constant string");
            return ConstField(w, argument, info, resultType);
        }
        if (Is(w, name, "substitute") || Is(w, name, "can_substitute"))
        {
            if (argument != ReflectionInfo) return Fail(w, "expected a reflection");
            return Substitute(w, info, Is(w, name, "can_substitute"));
        }
        Id access = CurrentAccess;
        if (w.Routines[function.Offset].Count > 1 && Take(w, ',')) access = MetaContext(w);
        Need(w, ')');
        if (argument != ReflectionInfo || !info) return Fail(w, "expected a reflection");
        Id type = ReflectedType(w, info);
        if (MetaSpan(w, function.TypeId))
        {
            type = Unqualified(w, type);
            Complete(w, type);
            Word range = MetaRange(w, name, info, type, access);
            return MetaSubscript(w, function.TypeId, range, resultType);
        }
        if (Is(w, name, "identifier_of"))
        {
            Id identifier = info > ReflectedParameter && info - ReflectedParameter <= w.Parameters ?
                w.Arguments[info - ReflectedParameter].Name : w.Names[ReflectedSymbol(w, info)].Name;
            return ConstField(w, function.TypeId, IdentifierText(w, identifier), resultType);
        }
        if (Is(w, name, "is_accessible")) return MetaAccess(w, ReflectedSymbol(w, info), access);
        if (Is(w, name, "is_bit_field") || Is(w, name, "bit_size_of"))
        {
            const auto& member = w.Names[ReflectedSymbol(w, info)];
            if (Is(w, name, "is_bit_field")) return member.Kind == Field && member.BitWidth;
            if (member.Kind == Field)
                return member.BitWidth ? member.BitWidth : w.Shapes[member.TypeId].Size * 8;
        }
        if (Is(w, name, "offset_of"))
        {
            const auto& member = w.Names[ReflectedSymbol(w, info)];
            if (member.Kind != Field) return Fail(w, "expected a data member");
            Need(w, '.');
            if (resultType) *resultType = Long;
            if (Eat(w, "bytes")) return member.Offset + member.BitShift / 8;
            if (Eat(w, "bits")) return member.BitShift % 8;
            if (!Eat(w, "total_bits")) return Fail(w, "expected a member offset property");
            Need(w, '(');
            Need(w, ')');
            return member.Offset * 8 + member.BitShift;
        }
        if (Is(w, name, "is_type")) return type != 0;
        if (Is(w, name, "is_type_alias")) return type && info > ReflectedName;
        bool handled = false;
        Word value = MetaDeclaration(w, name, info, type, handled);
        if (handled) return value;
        if (function.TypeId == ReflectionInfo)
            return ReflectType(w, MetaTransform(w, name, type));
        if (!type) return Fail(w, "expected a reflected type");
        Id plain = Unqualified(w, type);
        Complete(w, plain);
        const auto& shape = w.Shapes[plain];
        if (Is(w, name, "is_structural_type")) return StructuralType(w, type);
        if (Is(w, name, "is_standard_layout_type")) return StandardLayout(w, type);
        if (Is(w, name, "is_trivially_copyable_type"))
            return shape.Kind != FunctionType && TrivialCopy(w, plain);
        if (Is(w, name, "is_abstract_type")) return AbstractClass(w, plain);
        if (Is(w, name, "size_of") || Is(w, name, "alignment_of") || Is(w, name, "bit_size_of"))
        {
            Id target = Unqualified(w, Plain(w, type));
            Complete(w, target);
            const auto& object = w.Shapes[target];
            if (!object.Size || object.Kind == FunctionType) return Fail(w, "expected a complete object type");
            if (Is(w, name, "alignment_of")) return object.Align;
            if (Is(w, name, "bit_size_of")) return object.Size * 8;
            return object.Size;
        }
        return MetaPredicate(w, name, type);
    }

    auto ConstFold(Workspace& w, const FoldPlan& plan, Id* resultType) noexcept -> Word
    {
        Id saved = w.Expansion;
        Id type = Boolean;
        Word result = plan.Op == Both;
        if (plan.Op == ',')
        {
            // The built-in comma operator always sequences left to right,
            // including a right fold. An empty unary comma fold is void.
            type = VoidType;
            Id count = plan.Count + (plan.Initial ? 1 : 0);
            for (Id i = 0; i < count && !w.Status; ++i)
            {
                bool initial = plan.Initial && i == (plan.Right ? plan.Count : 0);
                w.Expansion = initial ? saved : i + (plan.Initial && !plan.Right ? 0 : 1);
                w.Position = initial ? plan.Initial : plan.First;
                result = ConstAtom(w, &type);
                if (w.Position != (initial ? plan.InitialEnd : plan.Limit))
                    Fail(w, "invalid constant comma fold operand");
            }
            w.Expansion = saved;
            w.Position = plan.End + 1;
            if (resultType) *resultType = type;
            return result;
        }
        if (plan.Initial)
        {
            w.Position = plan.Initial;
            result = ConstAtom(w, &type);
            if (w.Position != plan.InitialEnd) Fail(w, "invalid fold initializer");
        }
        for (Id i = 0; i < plan.Count && !w.Status; ++i)
        {
            w.Expansion = plan.Right ? plan.Count - i : i + 1;
            w.Position = plan.First;
            Id next = Int;
            Word value = ConstAtom(w, &next);
            if (w.Position != plan.Limit) Fail(w, "invalid constant fold operand");
            if (!i && !plan.Initial)
            {
                result = value;
                type = next;
            }
            else if (plan.Right)
            {
                result = ConstBinary(w, plan.Op, value, next, result, type);
                type = next;
            }
            else result = ConstBinary(w, plan.Op, result, type, value, next);
        }
        w.Expansion = saved;
        w.Position = plan.End + 1;
        if (resultType) *resultType = type;
        return result;
    }

    auto TypeExtent(Workspace& w, Id type, bool size) noexcept -> Id
    {
        type = Unqualified(w, Plain(w, type));
        Complete(w, type);
        const auto& shape = w.Shapes[type];
        if (!type || type == VoidType || !shape.Size)
            return Fail(w, "size or alignment requires a complete object type");
        return size ? shape.Size : shape.Align;
    }

    auto Signature(Workspace& w, Id owner, Id name, Id type, Id flags, Id suffix = 0) noexcept -> void;

    // Evaluate the captures in the enclosing scope, from left to right.
    // The call operator has its own persistent scope, so a mutable closure
    // keeps changes between calls and an alias updates the original object.
    auto ConstCapture(Workspace& w, Id scope, Id name, Id source, bool reference, Id flags) noexcept -> Id
    {
        const auto& variable = w.Names[source];
        if (variable.Kind != Constant || variable.Uninitialized)
            return Fail(w, "expected initialized capture");
        Id symbol = Declare(w, scope, name, reference ? ObjectAlias : Constant, variable.TypeId, flags);
        w.Names[symbol].Offset = reference ? source : 0;
        w.Names[symbol].Value = variable.Value;
        return symbol;
    }

    // The pack name lives in the closure. Initializers are expanded in
    // the enclosing scope, before the new name participates in lookup.
    auto CaptureExpansion(Workspace& w, Id scope, Id name, bool init) noexcept -> Id
    {
        Id begin = init ? w.Position : w.Position - 2;
        if (init)
            while (Kind(w) && Kind(w) != ',' && Kind(w) != ']') Group(w);
        Id source = PackIn(w, begin, w.Position);
        if (!source) return 0;
        if (w.Names[source].Value > KeyLimit) return Limit(w, "too many captured values");
        Id pack = Declare(w, scope, name, PackArgument, 0, 0);
        w.Names[pack].Value = w.Names[source].Value;
        return pack;
    }

    auto ConstCapturePack(Workspace& w, Id scope, Id name, bool reference, bool init) noexcept -> void
    {
        Id begin = init ? w.Position : w.Position - 2;
        Id pack = CaptureExpansion(w, scope, name, init);
        Id end = w.Position;
        Id saved = w.Expansion;
        Id count = static_cast<Id>(w.Names[pack].Value);
        w.Names[pack].Offset = w.Symbols + 1;
        for (Id i = 0; i < count; ++i)
            Declare(w, scope, 0, reference ? ObjectAlias : Constant, 0, 0);
        if (w.Status) return;
        for (Id i = 0; i < count && !w.Status; ++i)
        {
            w.Position = begin;
            w.Expansion = i + 1;
            auto& element = w.Names[w.Names[pack].Offset + i];
            if (reference)
            {
                Id source = Qualified(w);
                const auto& binding = w.Names[source];
                if (binding.Kind != PackArgument || binding.Member)
                {
                    Fail(w, "expected reference to a function argument pack");
                    break;
                }
                element.Offset = binding.Offset + i;
                element.TypeId = w.Names[element.Offset].TypeId;
            }
            else element.Value = ConstExpr(w, 2, false, &element.TypeId);
            if (w.Position != end - (init ? 0 : 1)) Fail(w, "invalid pack capture initializer");
        }
        w.Expansion = saved;
        w.Position = end;
    }

    auto ClosureMethod(Workspace& w, Id type, Id flags) noexcept -> Id
    {
        Id outer = w.ScopeId;
        w.ScopeId = w.Shapes[type].Scope;
        if (Kind(w) == '<') Template(w, type, ClosureBody | flags);
        else Signature(w, type, OperatorBase + '(', Auto, ClosureBody | flags);
        Id symbol = Find(w, w.ScopeId, OperatorBase + '(');
        w.ScopeId = outer;
        return symbol;
    }

    auto ConstClosure(Workspace& w, Id* resultType) noexcept -> Word
    {
        Id outer = w.ScopeId;
        Id type = NewType(w, RecordType, 1, 1);
        Id scope = NewScope(w, outer);
        w.Shapes[type].Scope = scope;
        w.Regions[scope].Record = type;
        w.Regions[scope].ClosureScope = true;
        Need(w, '[');
        Id next = w.Stream[w.Position + 1].Kind;
        bool refs = Kind(w) == '&' && (next == ']' || next == ',');
        bool all = refs || Kind(w) == '=';
        if (all) ++w.Position;
        Id begin = w.Symbols + 1;
        bool comma = all;
        while (Kind(w) && Kind(w) != ']')
        {
            if (comma && !Need(w, ',')) return 0;
            comma = true;
            bool reference = Take(w, '&');
            bool expansion = Take(w, Dots);
            Id name = Name(w);
            bool simplePack = Take(w, Dots);
            bool init = Take(w, '=');
            if (Find(w, scope, name) && !(init && Is(w, name, "_")))
                return Fail(w, "duplicate lambda capture");
            if (expansion || simplePack)
            {
                if (expansion != init || simplePack == init) return Fail(w, "invalid pack capture syntax");
                if (!init && all && reference == refs) return Fail(w, "capture repeats capture default");
                ConstCapturePack(w, scope, name, reference, init);
                if (w.Status) return 0;
                continue;
            }
            if (!init && all && refs == reference) return Fail(w, "capture repeats capture default");
            if (init && !reference)
            {
                Id field = 0;
                Word value = ConstExpr(w, 2, false, &field);
                Id capture = Declare(w, scope, name, Constant, field, 0);
                w.Names[capture].Value = value;
            }
            else
            {
                Id source = init ? Qualified(w) : Lookup(w, outer, name);
                ConstCapture(w, scope, name, source, reference, 0);
            }
        }
        Need(w, ']');
        Id last = w.Symbols;
        Id symbol = ClosureMethod(w, type, Immediate);
        const auto& method = w.Names[symbol];
        bool generic = method.Kind == GenericFunction;
        auto& fn = w.Routines[generic ? 0 : method.Offset];
        Id body = generic ? w.Patterns[method.Offset].ClosureStart : fn.Body;
        if (!body) return Fail(w, "missing constant lambda body");
        if (!generic && !all && last < begin && !fn.ObjectName) fn.Owner = 0;
        Id flags = (method.Flags & ReadOnly) ? Immediate : 0;
        for (Id i = begin; i <= last; ++i)
            if (w.Names[i].Scope == scope && w.Names[i].Kind == Constant) w.Names[i].Flags |= flags;
        if (all)
        {
            for (Id i = body + 1; i < w.Stream[body].Link && !w.Status; ++i)
            {
                Id prev = w.Stream[i - 1].Kind;
                if (w.Stream[i].Kind != Identifier || prev == '.' || prev == Arrow || prev == Qualify) continue;
                Id name = w.Stream[i].Link;
                if (Find(w, scope, name)) continue;
                bool parameter = false;
                for (Id j = 0; j < fn.Count; ++j)
                    if (w.Arguments[fn.First + j].Name == name) parameter = true;
                if (parameter) continue;
                Id source = Lookup(w, outer, name);
                if (w.Names[source].Kind == Constant && !(w.Names[source].Flags & Immediate))
                    ConstCapture(w, scope, name, source, refs, flags);
            }
        }
        return ConstField(w, type, 0, resultType);
    }

    auto ConstantRealBuiltin(Workspace& w, Id op, Id type, Id* resultType) noexcept -> Word
    {
        Need(w, '(');
        if (resultType) *resultType = op <= RealSign ? Boolean : type;
        if (op >= RealInfinityValue) return NonFinite(w, op, type);
        Id source = 0;
        Word x = ConstExpr(w, 2, false, &source);
        if (op <= RealSign) type = source;
        if (!Floating(type)) return Fail(w, "expected floating-point argument");
        Word sign = type == Float ? 0x80000000ull : 0x8000000000000000ull;
        Word limit = type == Float ? 0x7f800000ull : 0x7ff0000000000000ull;
        Word minimum = type == Float ? 0x00800000ull : 0x0010000000000000ull;
        Word value = ConstantCast(w, x, source, type);
        Word magnitude = value & (sign - 1);
        if (op == RealCopySign)
        {
            Need(w, ',');
            Word y = ConstExpr(w, 2, false, &source);
            magnitude |= ConstantCast(w, y, source, type) & sign;
        }
        Need(w, ')');
        if (op == RealNan) return magnitude > limit;
        if (op == RealInfinite) return magnitude == limit;
        if (op == RealFinite) return magnitude < limit;
        if (op == RealNormal) return magnitude >= minimum && magnitude < limit;
        if (op == RealSign) return (value & sign) != 0;
        return magnitude;
    }

    auto ConstAtom(Workspace& w, Id* resultType) noexcept -> Word
    {
        Id realType = 0;
        Id real = RealBuiltin(w, realType);
        if (real) return ConstantRealBuiltin(w, real, realType, resultType);
        if (resultType) *resultType = Int;
        Id kind = Kind(w);
        Id type = 0;
        if (kind == String)
        {
            Id start = w.Position;
            Id element = 0;
            Id count = StringLength(w, &element);
            Id first = StaticWords(w, count);
            if (w.Status) return 0;
            StringUnits(w, start, w.Position, element, nullptr, w.StaticData + first);
            type = PointerTo(w, element);
            Word pointer = StaticPointer(w, element, first, count);
            Id literal = LiteralSuffix(w, type);
            if (literal)
            {
                Word args[2] = {pointer, count - 1};
                Word value = ConstInvoke(w, literal, args, 2);
                return ConstField(w, w.Names[literal].TypeId, value, resultType);
            }
            return ConstField(w, type, pointer, resultType);
        }
        if (kind == '[' && !Splice(w)) return ConstClosure(w, resultType);
        if (kind == Literal || kind == Character)
        {
            Word bits = Number(w, type);
            Id literal = LiteralSuffix(w, type);
            if (literal)
            {
                bits = ConstInvoke(w, literal, &bits, 1);
                type = w.Names[literal].TypeId;
            }
            if (resultType) *resultType = type;
            return bits;
        }
        if (Eat(w, "true") || Eat(w, "false"))
        {
            if (resultType) *resultType = Boolean;
            return Is(w, w.Position - 1, "true");
        }
        if (Take(w, '^'))
        {
            Need(w, '^');
            if (resultType) *resultType = ReflectionInfo;
            return ReflectionOperand(w);
        }
        if (Take(w, '&'))
        {
            bool grouped = Take(w, '(');
            Id first = w.Position;
            Id id = Qualified(w);
            if (grouped)
            {
                if (Kind(w) == '=')
                {
                    w.Position = first;
                    ConstUpdate(w);
                }
                Need(w, ')');
            }
            if (w.Names[id].Kind == Routine && w.Routines[w.Names[id].Offset].Owner)
            {
                if (!CheckAccess(w, id)) return 0;
                const auto& fn = w.Routines[w.Names[id].Offset];
                if (fn.Flags & ImmediateOnly) return Fail(w, "cannot take the address of an immediate method");
                if (resultType) *resultType = AddressType(w, id);
                return w.Names[id].Offset;
            }
            if (w.Names[id].Kind == Field)
            {
                const auto& field = w.Names[id];
                if (field.BitWidth) return Fail(w, "cannot take the address of a bit-field");
                Id owner = w.Regions[field.Scope].Record;
                if (resultType) *resultType = MemberPointerTo(w, owner, field.TypeId);
                return field.Offset + 1;
            }
            if ((w.Names[id].Kind == Constant || w.Names[id].Kind == Global) &&
                w.Names[id].TypeId != ReflectionInfo)
            {
                Id type = w.Names[id].TypeId;
                if (resultType) *resultType = PointerTo(w, type);
                return ObjectPointer(id);
            }
            if (!archives.Draft || w.Names[id].Kind != Constant || w.Names[id].TypeId != ReflectionInfo)
                return Fail(w, "expected an addressable constant");
            if (resultType) *resultType = PointerTo(w, ReflectionInfo);
            return id;
        }
        if (Take(w, '*'))
        {
            Id pointer = 0;
            Word target = ConstAtom(w, &pointer);
            if (w.Shapes[pointer].Kind == PointerType && PointerObject(w, target))
                return ReadConstant(w, target, w.Shapes[pointer].Base, resultType);
            if (w.Shapes[pointer].Kind == PointerType && StaticTarget(w, target))
                return StaticElement(w, StaticTarget(w, target), 0, resultType);
            if (!archives.Draft || pointer != PointerTo(w, ReflectionInfo) || !target ||
                target > w.Symbols || w.Names[target].Kind != Constant ||
                w.Names[target].TypeId != ReflectionInfo)
                return Fail(w, "invalid reflection constant pointer");
            if (resultType) *resultType = ReflectionInfo;
            return w.Names[target].Value;
        }
        if (Eat(w, "new")) return AllocateConstant(w, resultType);
        if (Eat(w, "requires")) return Requirements(w);
        if (Eat(w, "__STDCPP_DEFAULT_NEW_ALIGNMENT__")) return 16;
        Id target = TargetQuery(w);
        if (target != 0xffffffffu) return target;
        Id order = AtomicOrder(w);
        if (order < 6) return order;
        if (At(w, "__luna_field") || At(w, "__luna_fields") ||
            At(w, "__luna_enumerator") || At(w, "__luna_enumerators")) return LayoutQuery(w);
        if (Eat(w, "__is_same") || Eat(w, "__is_same_as"))
        {
            Need(w, '(');
            Id first = TypeName(w);
            Need(w, ',');
            Id second = TypeName(w);
            Need(w, ')');
            if (!first || !second) return Fail(w, "expected two types");
            return first == second;
        }
        if (Eat(w, "__atomic_always_lock_free"))
        {
            Need(w, '(');
            Word bytes = ConstExpr(w, 2);
            Need(w, ',');
            if (!Eat(w, "nullptr") && ConstExpr(w, 2)) return Fail(w, "expected null alignment argument");
            Need(w, ')');
            return bytes == 1 || bytes == 2 || bytes == 4 || bytes == 8;
        }
        if (Eat(w, "__builtin_bit_cast"))
        {
            Need(w, '(');
            Id target = Unqualified(w, TypeName(w));
            Need(w, ',');
            Id source = Int;
            Word value = ConstExpr(w, 2, false, &source);
            Need(w, ')');
            source = Unqualified(w, source);
            if (target < Boolean || target == Auto || target > LongDouble ||
                source < Boolean || source == Auto || source > LongDouble ||
                w.Shapes[target].Size != w.Shapes[source].Size)
                return Fail(w, "incompatible constant bit_cast");
            if (target == Boolean && (value & 255u) > 1)
                return Fail(w, "invalid bool representation");
            if (resultType) *resultType = target;
            return Truncate(w, value, target);
        }
        if (Eat(w, "__builtin_is_constant_evaluated"))
        {
            Need(w, '(');
            Need(w, ')');
            return 1;
        }
        if (At(w, "__is_assignable") || At(w, "__is_nothrow_assignable") ||
            At(w, "__is_trivially_assignable"))
        {
            bool noThrow = At(w, "__is_nothrow_assignable");
            bool trivial = At(w, "__is_trivially_assignable");
            ++w.Position;
            Need(w, '(');
            Id left = TypeName(w);
            Need(w, ',');
            Id right = Plain(w, TypeName(w));
            Need(w, ')');
            if (w.Shapes[left].Kind != ReferenceType) return false;
            Id object = w.Shapes[left].Base;
            const auto& value = w.Shapes[object];
            if (value.Kind != RecordType)
                return Constructible(w, object, &right, 1, trivial, noThrow);
            Complete(w, object);
            Id key = TokenLimit + 1 + '=';
            bool matched = false;
            for (Id id = Find(w, value.Scope, key); id; id = w.Names[id].Next)
            {
                const auto& decl = w.Names[id];
                if (decl.Name != key || decl.Kind != Routine || decl.Scope != value.Scope) continue;
                const auto& fn = w.Routines[decl.Offset];
                if (fn.Count != 1 || Plain(w, w.Arguments[fn.First].TypeId) != right) continue;
                matched = true;
                if (fn.Flags & Deleted) continue;
                if (trivial && !(fn.Flags & Defaulted)) continue;
                if ((fn.Flags & Defaulted) && !AssignableMembers(w, object)) continue;
                if (noThrow && !(fn.Flags & (Defaulted | NoThrow))) continue;
                return true;
            }
            return !matched && object == right && AssignableMembers(w, object) &&
                (!trivial || TrivialCopy(w, object));
        }
        if (At(w, "__is_enum") || At(w, "__is_union") || At(w, "__is_class") ||
            At(w, "__is_function") || At(w, "__is_empty") || At(w, "__is_polymorphic") ||
            At(w, "__is_aggregate") || At(w, "__is_base_of") || At(w, "__is_member_pointer") ||
            At(w, "__is_standard_layout") || At(w, "__builtin_is_virtual_base_of") ||
            At(w, "__is_destructible") || At(w, "__is_nothrow_destructible"))
        {
            Id property = w.Position++;
            Need(w, '(');
            type = TypeName(w);
            if (!type) return Fail(w, "expected type trait operand");
            const auto& trait = w.Shapes[type];
            bool shared = Is(w, property, "__builtin_is_virtual_base_of");
            if (shared || Is(w, property, "__is_base_of"))
            {
                Need(w, ',');
                Id child = TypeName(w);
                if (!child) return Fail(w, "expected derived type");
                Need(w, ')');
                child = Unqualified(w, child);
                type = Unqualified(w, type);
                const auto& derived = w.Shapes[child];
                if (trait.Kind != RecordType || derived.Kind != RecordType ||
                    ((trait.Flags | derived.Flags) & UnionType)) return false;
                if (type == child) return !shared;
                Complete(w, child);
                if (!derived.Size) return Fail(w, "expected complete derived class");
                if (shared) return SharedSlot(w, child, type) != 0;
                return LocateBase(w, child, type).Matches != 0;
            }
            Need(w, ')');
            if (Is(w, property, "__is_enum")) return trait.Kind == EnumType;
            if (Is(w, property, "__is_class"))
                return trait.Kind == RecordType && !(trait.Flags & UnionType);
            if (Is(w, property, "__is_union"))
                return trait.Kind == RecordType && (trait.Flags & UnionType);
            if (Is(w, property, "__is_function")) return trait.Kind == FunctionType;
            if (Is(w, property, "__is_member_pointer")) return trait.Kind == MemberPointerType;
            Complete(w, type);
            if (Is(w, property, "__is_empty")) return EmptyClass(w, type);
            if (Is(w, property, "__is_standard_layout")) return StandardLayout(w, type);
            if (Is(w, property, "__is_polymorphic")) return trait.DispatchCount != 0;
            if (Is(w, property, "__is_aggregate")) return AggregateType(w, type);
            Id flags = w.Routines[trait.Destructor].Flags;
            return type != VoidType && !(flags & Deleted) &&
                (!trait.Destructor || Is(w, property, "__is_destructible") ||
                (flags & (Defaulted | NoThrow)));
        }
        if (At(w, "__is_constructible") || At(w, "__is_nothrow_constructible")
            || At(w, "__is_trivially_constructible") || At(w, "__is_convertible_to"))
        {
            bool trivial = At(w, "__is_trivially_constructible");
            bool noThrow = At(w, "__is_nothrow_constructible");
            bool convert = At(w, "__is_convertible_to");
            ++w.Position;
            Need(w, '(');
            type = TypeName(w);
            Id inputs[GenericLimit]{};
            Id count = 0;
            while (Take(w, ','))
            {
                if (count >= GenericLimit) return Limit(w, "too many trait operands");
                Id start = w.Position;
                Id id = Qualified(w);
                if (w.Names[id].Kind == PackArgument && Take(w, Dots))
                {
                    const auto& active = w.Instances[w.ActiveInstance];
                    Id offset = w.Patterns[active.PatternId].Count;
                    for (Id i = 0; i < w.Names[id].Value; ++i)
                    {
                        if (count >= GenericLimit) return Limit(w, "trait pack too large");
                        inputs[count++] = static_cast<Id>(active.Keys[offset + i]);
                    }
                }
                else
                {
                    w.Position = start;
                    inputs[count] = TypeName(w);
                    if (!inputs[count++]) Fail(w, "expected trait operand");
                }
            }
            Need(w, ')');
            if (convert)
            {
                if (count != 1) return Fail(w, "expected conversion source and destination");
                Id to = inputs[0];
                inputs[0] = type;
                type = to;
            }
            return Constructible(w, type, inputs, count, trivial, noThrow, true, convert);
        }
        if (Eat(w, "__is_trivially_copyable"))
        {
            Need(w, '(');
            type = TypeName(w);
            Need(w, ')');
            return TrivialCopy(w, type);
        }
        if (Eat(w, "__is_trivially_destructible"))
        {
            Need(w, '(');
            type = TypeName(w);
            Need(w, ')');
            return !Nontrivial(w, type);
        }
        if (Eat(w, "nullptr")) return 0;
        if (At(w, "__builtin_popcount") || At(w, "__builtin_popcountll") ||
            At(w, "__builtin_clz") || At(w, "__builtin_clzll") ||
            At(w, "__builtin_ctz") || At(w, "__builtin_ctzll"))
        {
            bool count = At(w, "__builtin_popcount") || At(w, "__builtin_popcountll");
            bool leading = At(w, "__builtin_clz") || At(w, "__builtin_clzll");
            bool wide = At(w, "__builtin_popcountll") || At(w, "__builtin_clzll") || At(w, "__builtin_ctzll");
            ++w.Position;
            Need(w, '(');
            Word value = ConstExpr(w, 2);
            Need(w, ')');
            if (!wide) value = static_cast<Id>(value);
            Id bits = 0;
            if (count)
            {
                for (; value; value &= value - 1) ++bits;
                return bits;
            }
            if (!value) return Fail(w, "zero is invalid for a bit scan");
            Word mask = leading ? (1ull << (wide ? 63 : 31)) : 1;
            while (!(value & mask))
            {
                ++bits;
                mask = leading ? mask >> 1 : mask << 1;
            }
            return bits;
        }
        if (Eat(w, "__BYTE_ORDER__") || Eat(w, "__ORDER_LITTLE_ENDIAN__")) return 1234;
        if (Eat(w, "__ORDER_BIG_ENDIAN__")) return 4321;
        if (Take(w, PlusPlus) || Take(w, MinusMinus))
        {
            Id target = Qualified(w);
            Word value = ConstStep(w, target, kind, false);
            return ConstField(w, w.Names[target].TypeId, value, resultType);
        }
        if (Take(w, '-') || Take(w, '+') || Take(w, '~'))
        {
            Word value = ConstAtom(w, &type);
            if (type < Int) type = Int;
            if (resultType) *resultType = type;
            if (Floating(type))
            {
                if (kind == '~') return Fail(w, "bitwise complement of floating constant");
                if (kind == '-') value ^= 1ull << (type == Float ? 31 : 63);
                return value;
            }
            if (kind == '-' && !ConstantRange(w, type, '-', 0, value)) return 0;
            if (kind == '-') value = 0ull - value;
            if (kind == '~') value = ~value;
            return Truncate(w, value, type);
        }
        if (Take(w, '!'))
        {
            Id source = Int;
            Word operand = ConstAtom(w, &source);
            if (resultType) *resultType = Boolean;
            return !ConstTruth(w, operand, source);
        }
        if (kind == '(')
        {
            FoldPlan plan{};
            if (ReadFold(w, plan)) return ConstFold(w, plan, resultType);
            Id end = w.Stream[w.Position].Link;
            Id start = ++w.Position;
            if (end == start + 1 && Eat(w, "void"))
            {
                ++w.Position;
                ConstAtom(w);
                if (resultType) *resultType = VoidType;
                return 0;
            }
            if (w.Stream[end - 1].Kind == '*')
            {
                Id target = TypeName(w);
                if (target && w.Position == end && w.Shapes[target].Kind == PointerType)
                {
                    ++w.Position;
                    Id source = 0;
                    Word value = ConstAtom(w, &source);
                    if (value && w.Shapes[source].Kind != PointerType)
                        return Fail(w, "non-null integer cast to a constant pointer");
                    if (resultType) *resultType = target;
                    return value;
                }
                w.Position = start;
            }
            Id type = Int;
            Word value = ConstExpr(w, 2, false, &type);
            while (Take(w, ',')) value = ConstExpr(w, 2, false, &type);
            Need(w, ')');
            return ConstField(w, type, value, resultType);
        }
        if (Eat(w, "noexcept"))
        {
            Need(w, '(');
            bool safe = true;
            Id type = Unevaluated(w, 3, &safe);
            if (!type) return Fail(w, "invalid operand of noexcept");
            Need(w, ')');
            if (resultType) *resultType = Boolean;
            return safe;
        }
        if (At(w, "sizeof") && w.Stream[w.Position + 1].Kind == Dots) return PackSize(w);
        if (At(w, "sizeof") || At(w, "alignof"))
        {
            if (resultType) *resultType = ULong;
            bool size = At(w, "sizeof");
            ++w.Position;
            bool parens = Take(w, '(');
            if (Kind(w) == String)
            {
                Id element = 0;
                Id length = StringLength(w, &element);
                if (parens) Need(w, ')');
                return size ? length * w.Shapes[element].Size : w.Shapes[element].Align;
            }
            Id dereferences = 0;
            while (Take(w, '*')) ++dereferences;
            if (Take(w, '&'))
            {
                Id target = Qualified(w);
                if (!target) return Fail(w, "expected a named object or function");
                type = PointerTo(w, w.Names[target].TypeId);
            }
            else
            {
                type = TypeName(w);
                if (type && Kind(w) == '[') type = Dimensions(w, type);
            }
            if (!type)
            {
                Id symbol = Qualified(w);
                if (w.Names[symbol].Kind == Routine || w.Names[symbol].Kind == GenericFunction)
                {
                    if (Kind(w) != '(' && Kind(w) != '<') return Fail(w, "size of a function");
                    type = RequiredCall(w, 0, symbol);
                    if (!type) return Fail(w, "no matching call in unevaluated operand");
                }
                if (w.Names[symbol].Kind == PackArgument && !w.Names[symbol].Member)
                {
                    Id position = PackPosition(w, symbol);
                    if (!position) return Fail(w, "unexpanded pack in sizeof");
                    symbol = w.Names[symbol].Offset + position - 1;
                }
                if (w.Names[symbol].Kind == GenericRecord && (Kind(w) == '{' || Kind(w) == '('))
                    type = DeduceObject(w, symbol);
                else if (!type) type = w.Names[symbol].TypeId;
            }
            if (type && (Kind(w) == '{' || Kind(w) == '(')) Group(w);
            while (dereferences && !w.Status)
            {
                type = Decay(w, type);
                if (w.Shapes[type].Kind != PointerType)
                    return Fail(w, "expected a pointer in constant size");
                type = w.Shapes[type].Base;
                --dereferences;
            }
            while (Kind(w) == '[' || Kind(w) == '.' || Kind(w) == Arrow)
            {
                type = Plain(w, type);
                if (Take(w, '['))
                {
                    ConstExpr(w, 2);
                    Need(w, ']');
                    type = w.Shapes[type].Base;
                }
                else
                {
                    if (Take(w, Arrow)) type = w.Shapes[type].Base;
                    else Need(w, '.');
                    Complete(w, type);
                    Id member = Find(w, w.Shapes[type].Scope, Name(w));
                    type = w.Names[member].TypeId;
                }
            }
            if (parens) Need(w, ')');
            return TypeExtent(w, type, size);
        }
        if (Eat(w, "__builtin_offsetof"))
        {
            Need(w, '(');
            type = TypeName(w);
            Need(w, ',');
            Id field = Find(w, w.Shapes[type].Scope, Name(w));
            Need(w, ')');
            if (w.Names[field].Kind != Field || w.Names[field].BitWidth)
                return Fail(w, "expected addressable field in offsetof");
            return w.Names[field].Offset;
        }
        if (Eat(w, "static_cast"))
        {
            Need(w, '<');
            type = TypeName(w);
            Need(w, '>');
            if (resultType) *resultType = type;
            Id source = Int;
            Word operand = ConstAtom(w, &source);
            if (!CheckConstantCast(w, type, operand)) return 0;
            return ConstantCast(w, operand, source, type);
        }
        Id id = Eat(w, "this") ? ExplicitField(w) : Splice(w) ? SpliceName(w) : Qualified(w);
        if (MetaFunction(w, id) && (Kind(w) == '(' || Kind(w) == '<')) return MetaCall(w, id, resultType);
        if (!id && Kind(w) == Identifier && w.Stream[w.Position + 1].Kind == '(')
        {
            Id start = w.Position;
            Id name = Name(w);
            ++w.Position;
            Id first = Qualified(w);
            Id associated = Plain(w, w.Names[first].TypeId);
            while (w.Shapes[associated].Kind == PointerType) associated = w.Shapes[associated].Base;
            Id fn = HiddenFriend(w, associated, name);
            Id scope = w.Regions[w.Shapes[associated].Scope].Parent;
            if (!fn) fn = Find(w, scope, name);
            if (w.Names[fn].Kind == Routine || w.Names[fn].Kind == GenericFunction) id = fn;
            w.Position = id ? start + 1 : start;
        }
        if (resultType && w.Names[id].TypeId) *resultType = w.Names[id].TypeId;
        if (w.Names[id].Kind == Constant ||
            (w.Names[id].Kind == Local && (w.Names[id].Flags & Immediate)))
        {
            if (w.Names[id].Uninitialized) return Fail(w, "read of uninitialized constant");
            Word value = w.Names[id].Value;
            Id op = Kind(w);
            Id type = w.Names[id].TypeId;
            if (Take(w, PlusPlus) || Take(w, MinusMinus))
            {
                value = ConstStep(w, id, op, true, &type);
                id = 0;
            }
            return ConstField(w, type, value, resultType, id);
        }
        if (w.Names[id].Kind == PackArgument)
        {
            const auto& binding = w.Names[id];
            Id position = PackPosition(w, id);
            if (!position) return Fail(w, "unexpanded constant pack");
            if (binding.Member)
            {
                const auto& instance = w.Instances[binding.Member];
                if (!binding.TypeId) return Fail(w, "expected a value pack");
                Id element = binding.TypeId;
                Word value = ArgumentValue(w, element, instance.Keys[binding.Offset + position - 1]);
                if (resultType) *resultType = element;
                return value;
            }
            Id target = binding.Offset + position - 1;
            if (w.Names[target].Kind == ObjectAlias) target = w.Names[target].Offset;
            const auto& element = w.Names[target];
            if (element.Kind != Constant) return Fail(w, "pack element is not constant");
            return ConstField(w, element.TypeId, element.Value, resultType, target);
        }
        if (w.Names[id].Kind == Global && (w.Names[id].Flags & Immediate))
            return ConstMember(w, id, resultType);
        if (w.Names[id].Kind == GenericFunction && Kind(w) == '(')
        {
            Id saved = w.Position++;
            Id arg = Qualified(w);
            w.Position = saved;
            const auto& shape = w.Shapes[w.Names[arg].TypeId];
            const auto& pattern = w.Patterns[w.Names[id].Offset];
            if (pattern.Count == 1 && pattern.Pack && !pattern.Types[0] &&
                w.Stream[pattern.Arguments + 1].Link == pattern.Names[0])
                return ConstPackCall(w, id, resultType);
            if (shape.Kind == ArrayType && pattern.Count == 1)
            {
                Word keys[GenericLimit]{};
                keys[0] = pattern.Types[0] ? shape.Count : w.Names[arg].TypeId;
                id = Instantiate(w, w.Names[id].Offset, keys);
            }
        }
        if ((w.Names[id].Kind == Routine && Kind(w) == '(') ||
            (w.Names[id].Kind == GenericFunction && (Kind(w) == '<' || Kind(w) == '(')))
        {
            Word result = ConstCall(w, id);
            return ConstField(w, w.Names[id].TypeId, result, resultType);
        }
        if (Kind(w) == '{' && (w.Names[id].Kind == GenericRecord ||
            (w.Names[id].Kind == Alias && w.Shapes[w.Names[id].TypeId].Kind == RecordType)))
        {
            type = w.Names[id].Kind == GenericRecord ? DeduceObject(w, id) : w.Names[id].TypeId;
            Word value = ConstAggregate(w, type);
            return ConstField(w, type, value, resultType);
        }
        if (w.Names[id].Kind == Alias && Take(w, '{'))
        {
            Id source = Int;
            Word value = Kind(w) == '}' ? 0 : ConstExpr(w, 2, false, &source);
            Need(w, '}');
            return ConstantCast(w, value, source, w.Names[id].TypeId);
        }
        if (w.Names[id].Kind == Alias && Kind(w) == '(')
        {
            type = w.Names[id].TypeId;
            if (w.Shapes[type].Kind == RecordType && (w.Shapes[type].Constructor || w.Shapes[type].Inherited))
                return ConstField(w, type, ConstObject(w, type, false), resultType);
            if (w.Stream[w.Position + 1].Kind == ')')
            {
                w.Position += 2;
                if (w.Shapes[w.Names[id].TypeId].Kind == RecordType)
                {
                    type = w.Names[id].TypeId;
                    Word result = ConstObject(w, type);
                    return ConstField(w, type, result, resultType);
                }
                return 0;
            }
            Id source = Int;
            Word value = ConstAtom(w, &source);
            return ConstantCast(w, value, source, w.Names[id].TypeId);
        }
        if (!id && Kind(w) == Identifier)
        {
            type = BaseType(w);
            if (resultType && type) *resultType = type;
            if (type && Kind(w) == '(' && w.Stream[w.Position + 1].Kind == ')')
            {
                w.Position += 2;
                return 0;
            }
            Id source = Int;
            if (type && Kind(w) == '(')
            {
                Word value = ConstAtom(w, &source);
                return ConstantCast(w, value, source, type);
            }
            if (type && Take(w, '{'))
            {
                Word value = Kind(w) == '}' ? 0 : ConstExpr(w, 2, false, &source);
                Need(w, '}');
                return ConstantCast(w, value, source, type);
            }
        }
        return Fail(w, "expected constant expression");
    }

    // Keep the promoted type alongside the bits. In particular a negative
    // signed operand must not turn into an unsigned maximum when evaluating
    // concepts, array bounds or a compile-time branch.
    // Leave lower-precedence operations for the enclosing expression.
    // In particular a constraint in a discarded operand must not be
    // instantiated merely to locate the next && or ||.
    auto SkipLogicalOperand(Workspace& w, Id prec, bool angle) noexcept -> void
    {
        Id start = w.Position;
        Id depth = 0;
        Id conditional = 0;
        while (Kind(w))
        {
            Id op = Kind(w);
            if (op == ';' || op == ')' || op == ']' || op == '}') break;
            if (op == ':')
            {
                if (!conditional) break;
                --conditional;
            }
            if (!depth && !conditional && (op == ',' || (angle && (op == '>' || op == ShiftRight)))) break;
            if (op == '?' && prec < 2) ++conditional;
            Id level = Precedence(op);
            if (!depth && level && level <= prec) break;
            if (op == '<' && w.Position > start && w.Stream[w.Position - 1].Kind == Identifier)
            {
                Id sym = Lookup(w, w.ScopeId, w.Stream[w.Position - 1].Link);
                Id kind = w.Names[sym].Kind;
                if (depth || kind == GenericFunction || kind == GenericRecord || kind == Concept ||
                    kind == GenericValue || kind == GenericAlias) ++depth;
            }
            else if (op == '>' && depth) --depth;
            else if (op == ShiftRight && depth)
            {
                if (depth == 1 && angle)
                {
                    w.HalfAngle = w.Position;
                    break;
                }
                depth = depth > 1 ? depth - 2 : 0;
            }
            Group(w);
        }
        if (w.Position == start) Fail(w, "missing operand of logical operator");
    }

    // Recover arithmetic types of simple operands without reading an
    // object, invoking a function or evaluating a discarded expression.
    auto SkipConditionalArm(Workspace& w, bool angle) noexcept -> Id
    {
        Id first = w.Position;
        SkipLogicalOperand(w, 1, angle);
        Id end = w.Position;
        if (w.Status) return 0;
        while (w.Stream[first].Kind == '(' && w.Stream[first].Link + 1 == end)
        {
            ++first;
            --end;
        }
        if (first + 1 != end) return 0;
        const auto& token = w.Stream[first];
        if (token.Kind == Identifier)
        {
            if (Is(w, first, "true") || Is(w, first, "false")) return Boolean;
            Id symbol = Lookup(w, w.ScopeId, token.Link);
            return w.Names[symbol].TypeId;
        }
        if (token.Kind != Literal && token.Kind != Character) return 0;
        Id saved = w.Position;
        w.Position = first;
        Id type = 0;
        Number(w, type);
        w.Position = saved;
        return type;
    }

    auto EvaluateConstant(Workspace& w, Id minimum, bool angle, Id* resultType) noexcept -> Word
    {
        Id left = Int;
        Word value = ConstAtom(w, &left);
        while (!w.Status)
        {
            Id op = Kind(w);
            if (angle && (op == '>' || op == ShiftRight)) break;
            Id prec = Precedence(op);
            if (prec < minimum) break;
            ++w.Position;
            if (op == '?')
            {
                bool selected = ConstTruth(w, value, left);
                Id source = 0;
                Id other = 0;
                if (selected) value = ConstExpr(w, 2, false, &source);
                else other = SkipConditionalArm(w, false);
                Need(w, ':');
                if (selected) other = SkipConditionalArm(w, angle);
                else value = ConstExpr(w, 2, angle, &source);
                Id result = !other || other == source ? source : Common(w, source, other);
                if (resultType) *resultType = result;
                return result == source ? value : ConstantCast(w, value, source, result);
            }
            if (op == Both || op == Either)
            {
                value = ConstTruth(w, value, left);
                left = Boolean;
                if ((op == Both && !value) || (op == Either && value))
                {
                    SkipLogicalOperand(w, prec, angle);
                    continue;
                }
            }
            Id type = Int;
            Word right = ConstExpr(w, prec + 1, angle, &type);
            if (op == Both || op == Either) value = ConstTruth(w, right, type);
            else value = ConstBinary(w, op, value, left, right, type);
        }
        if (resultType) *resultType = left;
        return value;
    }

    auto ConstExpr(Workspace& w, Id minimum, bool angle, Id* resultType) noexcept -> Word
    {
        Id before = w.LiveAllocations;
        ++w.EvaluationDepth;
        Word value = EvaluateConstant(w, minimum, angle, resultType);
        --w.EvaluationDepth;
        if (!w.EvaluationDepth && before != w.LiveAllocations)
            return Fail(w, "allocation survives constant evaluation");
        return value;
    }

    auto Dimensions(Workspace& w, Id type) noexcept -> Id
    {
        // Attributes may follow the name or any array bound.
        while (Kind(w) == '[' && w.Stream[w.Position + 1].Kind == '[') Group(w);
        if (!Take(w, '[')) return type;
        Complete(w, type);
        if (w.Shapes[type].Kind == ReferenceType) return Fail(w, "array of references");
        bool inferred = Kind(w) == ']';
        Word count = inferred ? 0 : ConstExpr(w, 2);
        if (!Need(w, ']') || (!inferred && !count) || count > 0x7fffffffull)
            return Fail(w, "invalid array dimension");
        return ArrayOf(w, Dimensions(w, type), static_cast<Id>(count));
    }


    auto Decorators(Workspace& w, Id& flags, Id& alignment, Word* annotations = nullptr) noexcept -> void
    {
        while (!w.Status)
        {
            if (Eat(w, "export")) flags |= Exported;
            else if (Eat(w, "virtual")) flags |= Virtual;
            else if (Eat(w, "explicit"))
            {
                if (Kind(w) != '(' || !Is(w, w.Position + 1, "false")) flags |= ExplicitMember;
                if (Kind(w) == '(') Group(w);
            }
            else if (Eat(w, "mutable")) flags |= MutableMember;
            else if (Eat(w, "inline")) flags |= Inline;
            else if (Eat(w, "constexpr")) flags |= Immediate;
            else if (Eat(w, "consteval")) flags |= Immediate | ImmediateOnly;
            else if (Eat(w, "constinit")) flags |= ConstInit;
            else if (Eat(w, "static")) flags |= Static;
            else if (Eat(w, "extern"))
            {
                flags |= External;
                if (Take(w, String))
                {
                    const auto& language = w.Stream[w.Position - 1];
                    const char* text = w.Source + language.Begin;
                    if (language.Length == 5 && Same(text, "\"C++\"", 5)) flags |= CppLinkage;
                    else if (language.Length != 3 || !Same(text, "\"C\"", 3))
                        Fail(w, "unknown linkage language");
                }
                else flags |= CppLinkage;
            }
            else if (Eat(w, "alignas"))
            {
                Need(w, '(');
                Id type = TypeName(w);
                alignment = type ? w.Shapes[type].Align : static_cast<Id>(ConstExpr(w, 2));
                if (!alignment || (alignment & (alignment - 1))) Fail(w, "invalid alignment");
                Need(w, ')');
            }
            else if (Kind(w) == '[' && w.Stream[w.Position + 1].Kind == '[')
            {
                if (w.Stream[w.Position + 2].Kind == '=')
                {
                    w.Position += 2;
                    do
                    {
                        Need(w, '=');
                        Id type = 0;
                        Word value = ConstExpr(w, 2, false, &type);
                        if (annotations && !w.Status) AppendAnnotation(w, *annotations, type, value);
                    }
                    while (Take(w, ',') && Kind(w) != ']');
                    Need(w, ']');
                    Need(w, ']');
                    continue;
                }
                Id last = w.Stream[w.Position].Link;
                for (Id i = w.Position + 2; i < last; ++i)
                {
                    if ((i == w.Position + 2 || w.Stream[i - 1].Kind == ',') &&
                        w.Stream[i + 1].Kind == '(' && (Is(w, i, "maybe_unused") ||
                        Is(w, i, "no_unique_address") || Is(w, i, "noreturn") ||
                        Is(w, i, "likely") || Is(w, i, "unlikely") || Is(w, i, "fallthrough")))
                        Fail(w, "this attribute takes no arguments");
                    if (Is(w, i, "luna_comptime")) flags |= Immediate;
                    if (Is(w, i, "luna_msabi")) flags |= MsAbi;
                    if (Is(w, i, "luna_context")) flags |= ContextRoutine;
                    if (Is(w, i, "nextos_ray_export")) flags |= RayExport;
                    if (Is(w, i, "packed")) alignment = 1;
                    if (Is(w, i, "no_unique_address")) flags |= NoUniqueAddress;
                }
                Group(w);
            }
            else break;
        }
    }

    auto SkipValue(Workspace& w) noexcept -> void
    {
        while (Kind(w) && Kind(w) != ';' && Kind(w) != ',' && Kind(w) != ')' && Kind(w) != '}')
            Group(w);
    }

    // Win64 groups adjacent bit-fields into complete, equally sized
    // units. SysV uses the next available bits within an aligned unit.
    auto PlaceBits(Workspace& w, Type& record, Id symbol, Id alignment) noexcept -> void
    {
        auto& field = w.Names[symbol];
        const auto& prev = w.Names[record.LastBits];
        Id unit = w.Shapes[field.TypeId].Size;
        Id bits = 8 * unit;
        if (record.Flags & Packed)
        {
            Fail(w, "packed bit-fields are not supported");
            return;
        }
        if (record.Flags & UnionType)
        {
            if (unit > record.Size) record.Size = unit;
        }
        else if (w.Options & MsAbiHost)
        {
            if (record.LastBits && unit == w.Shapes[prev.TypeId].Size &&
                prev.BitShift + prev.BitWidth + field.BitWidth <= bits)
            {
                field.Offset = prev.Offset;
                field.BitShift = prev.BitShift + prev.BitWidth;
            }
            else
            {
                field.Offset = Align(record.Size, alignment);
                record.Size = field.Offset + unit;
            }
        }
        else
        {
            Id byte = record.LastBits ? prev.Offset + (prev.BitShift + prev.BitWidth) / 8 : record.Size;
            Id shift = record.LastBits ? (prev.BitShift + prev.BitWidth) % 8 : 0;
            field.Offset = byte & ~(unit - 1);
            field.BitShift = (byte - field.Offset) * 8 + shift;
            if (field.BitShift + field.BitWidth > bits)
            {
                field.Offset += unit;
                field.BitShift = 0;
            }
            record.Size = field.Offset + (field.BitShift + field.BitWidth + 7) / 8;
        }
        record.LastBits = symbol;
    }

    auto Member(Workspace& w, Id owner, Id symbol, Id alignment) noexcept -> void
    {
        auto& record = w.Shapes[owner];
        auto& item = w.Names[symbol];
        for (Id id = item.Next; item.Name && id; id = w.Names[id].Next)
        {
            const auto& prior = w.Names[id];
            if (prior.Name == item.Name && prior.Scope == item.Scope && prior.Kind == Field &&
                !Is(w, item.Name, "_"))
            {
                Fail(w, "duplicate data member");
                return;
            }
        }
        const auto& type = w.Shapes[item.TypeId];
        Complete(w, item.TypeId);
        if (!type.Size) Fail(w, "incomplete member type");
        if (record.Flags & Packed) alignment = 1;
        else if (alignment < type.Align) alignment = type.Align;
        if (record.Align < alignment) record.Align = alignment;
        if (!item.BitWidth) record.LastBits = 0;
        if (item.BitWidth)
        {
            PlaceBits(w, record, symbol, alignment);
            if (!item.Name) return;
        }
        else if (record.Flags & UnionType)
        {
            item.Offset = 0;
            if (type.Size > record.Size) record.Size = type.Size;
        }
        else if ((item.Flags & NoUniqueAddress) && type.Kind == RecordType &&
                 !(type.Flags & UnionType) && !type.First && !type.Base && !type.DispatchCount)
        {
            // Distinct empty subobjects of the same type still need distinct
            // addresses. Empty members can overlap unrelated data.
            Id offset = record.Base == item.TypeId ? alignment : 0;
            for (Id id = record.First; id; id = w.Names[id].Member)
            {
                const auto& prior = w.Names[id];
                if (prior.TypeId == item.TypeId && prior.Offset == offset)
                    offset += alignment;
            }
            item.Offset = offset;
            if (offset && offset >= record.Size) record.Size = offset + 1;
        }
        else
        {
            item.Offset = Align(record.Size, alignment);
            if (!item.Offset && type.Kind == RecordType)
            {
                for (Id id = record.First; id; id = w.Names[id].Member)
                {
                    if (w.Names[id].TypeId == item.TypeId && !w.Names[id].Offset)
                        item.Offset = alignment;
                }
            }
            Id extent = (item.Flags & SecondaryBase) ? BaseExtent(type) : type.Size;
            if (item.VirtualBase) extent = 0;
            if (item.Offset > 0x7fffffffu - extent) Fail(w, "record size overflow");
            record.Size = item.Offset + extent;
        }
        item.Previous = record.Last;
        if (record.Last) w.Names[record.Last].Member = symbol;
        else record.First = symbol;
        record.Last = symbol;
    }

    auto Enumeration(Workspace& w, Id flags) noexcept -> void
    {
        bool scoped = Eat(w, "class") || Eat(w, "struct");
        Id name = Kind(w) == Identifier ? DeclaredName(w) : 0;
        bool fixed = Take(w, ':');
        Id base = fixed ? TypeName(w) : Int;
        if (base < Boolean || base > ULong)
        {
            Fail(w, "invalid enum base");
            return;
        }
        Id old = name ? Find(w, w.ScopeId, name) : 0;
        Id type = w.Names[old].TypeId;
        if (old && w.Names[old].Scope == w.ScopeId)
        {
            const auto& existing = w.Shapes[type];
            if (existing.Kind != EnumType || existing.Base != base ||
                scoped != ((existing.Flags & ScopedEnum) != 0) || (existing.Scope && Kind(w) == '{'))
                Fail(w, "conflicting enumeration declaration");
        }
        else
        {
            type = NewType(w, EnumType, w.Shapes[base].Size, w.Shapes[base].Align);
            w.Shapes[type].Base = base;
            if (name) w.Shapes[type].Declaration = Declare(w, w.ScopeId, name, Alias, type, flags);
        }
        if (Take(w, ';'))
        {
            if (!name || (!fixed && !scoped)) Fail(w, "opaque enum needs a name and fixed underlying type");
            if (scoped) w.Shapes[type].Flags |= ScopedEnum;
            return;
        }
        w.Shapes[type].Flags &= ~ScopedEnum;
        Id parent = w.ScopeId;
        w.ScopeId = NewScope(w, parent);
        w.Shapes[type].Scope = w.ScopeId;
        w.Regions[w.ScopeId].Record = type;
        Need(w, '{');
        Word value = 0;
        while (Kind(w) && Kind(w) != '}')
        {
            Id key = DeclaredName(w);
            Id source = base;
            if (Take(w, '=')) value = ConstExpr(w, 2, false, &source);
            if (Floating(source) || ((fixed || scoped) && (Truncate(w, value, base) != value ||
                (IsSigned(w, source) != IsSigned(w, base) && (value >> 63)))))
                Fail(w, "enumerator is outside its underlying type");
            Id id = Declare(w, w.ScopeId, key, Constant, type, flags);
            w.Names[id].Value = Truncate(w, value, base);
            if (w.Shapes[type].Last) w.Names[w.Shapes[type].Last].Member = id;
            else w.Shapes[type].First = id;
            w.Shapes[type].Last = id;
            if (!scoped)
            {
                Id alias = Declare(w, parent, key, Constant, type, flags);
                w.Names[alias].Value = w.Names[id].Value;
            }
            ++value;
            if (!Take(w, ',')) break;
        }
        // An enumerator of a fixed type still has its underlying type
        // while the remaining enumerators are being defined.
        if (scoped) w.Shapes[type].Flags |= ScopedEnum;
        w.ScopeId = parent;
        Need(w, '}');
        if (Kind(w) == Identifier)
        {
            Id owner = w.Regions[parent].Record;
            Id id = Declare(w, parent, Name(w), owner ? Field : Global, type, flags);
            if (owner) Member(w, owner, id, 0);
            if (Take(w, '=') || Kind(w) == '{')
            {
                w.Names[id].Init = w.Position;
                SkipValue(w);
            }
        }
        Need(w, ';');
    }

    auto CallbackDeclarator(Workspace& w) noexcept -> bool
    {
        return Kind(w) == '(' && (w.Stream[w.Position + 1].Kind == '*' ||
            (w.Stream[w.Position + 1].Kind == Identifier && w.Stream[w.Position + 2].Kind == Qualify &&
             w.Stream[w.Position + 3].Kind == '*'));
    }

    auto Callback(Workspace& w, Id result, Id& name) noexcept -> Id;

    // In a function type, top-level cv on a by-value parameter is
    // ignored. Referent and pointee qualifications remain significant.
    auto SameParameter(Workspace& w, const Parameter& a, const Parameter& b) noexcept -> bool
    {
        if (a.TypeId != b.TypeId || a.PointedCv != b.PointedCv) return false;
        return w.Shapes[a.TypeId].Kind != ReferenceType || a.ObjectCv == b.ObjectCv;
    }

    auto SameParameters(Workspace& w, Id a, Id b) noexcept -> bool
    {
        const auto& left = w.Routines[a];
        const auto& right = w.Routines[b];
        if (left.Count != right.Count || ((left.Flags ^ right.Flags) & Variadic)) return false;
        for (Id p = 0; p < left.Count; ++p)
            if (!SameParameter(w, w.Arguments[left.First + p], w.Arguments[right.First + p])) return false;
        return true;
    }

    // Deduced T can itself be a cv-qualified reference. Keep those
    // qualifiers in the same place as in a spelled-out parameter, so that
    // forwarding never creates a temporary just to add const.
    auto ParameterType(Workspace& w, Parameter& parameter, Id type) noexcept -> void
    {
        Id object = Plain(w, type);
        parameter.ObjectCv |= w.Shapes[object].Cv;
        Id plain = Unqualified(w, object);
        parameter.TypeId = object == type ? plain : ReferenceTo(w, plain, RValueReference(w, type));
    }

    auto Parameters(Workspace& w, Function& fn) noexcept -> void
    {
        // Resolving a parameter type can instantiate a class and append
        // its methods. Publish this signature only after all nested ones.
        Parameter parsed[ArgumentLimit]{};
        Need(w, '(');
        if (Eat(w, "this"))
        {
            Id object = TypeName(w);
            bool self = fn.Owner && w.Regions[w.Shapes[fn.Owner].Scope].ClosureScope && Plain(w, object) == Auto;
            if (!self && (!fn.Owner || w.Shapes[object].Kind != ReferenceType ||
                w.Shapes[object].Base != fn.Owner))
            {
                Fail(w, "explicit object parameter must reference the method owner");
                return;
            }
            if (Kind(w) == Identifier) fn.ObjectName = DeclaredName(w);
            if (Kind(w) != ')') Need(w, ',');
        }
        if (At(w, "void") && w.Stream[w.Position + 1].Kind == ')') ++w.Position;
        while (Kind(w) && Kind(w) != ')')
        {
            if (Kind(w) == '[' && w.Stream[w.Position + 1].Kind == '[')
            {
                Id flags = 0;
                Id alignment = 0;
                Decorators(w, flags, alignment);
            }
            if (Take(w, Dots))
            {
                fn.Flags |= Variadic;
                break;
            }
            if (w.Parameters + 1 >= ParameterLimit || fn.Count + 2 >= ArgumentLimit)
            {
                Limit(w, "parameter storage exhausted");
                return;
            }
            if (w.ActiveInstance)
            {
                const auto& inst = w.Instances[w.ActiveInstance];
                const auto& pat = w.Patterns[inst.PatternId];
                if (pat.Pack && w.Stream[w.Position].Link == pat.Names[pat.Pack - 1])
                {
                    ++w.Position;
                    Id cv = Qualifiers(w);
                    bool moving = Take(w, Both);
                    bool ref = moving || Take(w, '&');
                    Need(w, Dots);
                    if (Kind(w) == Identifier) fn.PackName = DeclaredName(w);
                    fn.PackCount = static_cast<Id>(inst.Keys[pat.Pack - 1]);
                    fn.PackStart = fn.Count;
                    if (fn.PackCount + fn.Count + 2 >= ArgumentLimit)
                    {
                        Limit(w, "expanded signature too large");
                        return;
                    }
                    for (Id i = 0; i < fn.PackCount; ++i)
                    {
                        Id type = static_cast<Id>(inst.Keys[pat.Count + i]);
                        auto& part = parsed[fn.Count++];
                        part.ObjectCv = cv;
                        ParameterType(w, part, ref ? ReferenceTo(w, type, moving) : Decay(w, type));
                    }
                    break;
                }
            }
            auto& parameter = parsed[fn.Count];
            ++fn.Count;
            if (Kind(w) == Identifier && Is(w, w.Position + 1, "auto"))
            {
                Id constraint = Lookup(w, w.ScopeId, w.Stream[w.Position].Link);
                if (w.Names[constraint].Kind == Concept)
                {
                    parameter.Constraint = constraint;
                    ++w.Position;
                }
            }
            Id argument = TypeName(w, false, &parameter.ObjectCv, &parameter.PointedCv);
            if (!argument) Fail(w, "unknown parameter type");
            if (CallbackDeclarator(w))
                argument = Callback(w, argument, parameter.Name);
            else if (Kind(w) == '(' && w.Stream[w.Position + 1].Kind == '&')
            {
                w.Position += 2;
                if (Kind(w) == Identifier) parameter.Name = DeclaredName(w);
                Need(w, ')');
                argument = ReferenceTo(w, Dimensions(w, argument));
            }
            else
            {
                if (Kind(w) == Identifier) parameter.Name = DeclaredName(w);
                if (Kind(w) == '[') argument = Dimensions(w, argument);
            }
            // An alias or template substitution can name an array without
            // any brackets at the point of use. Adjust exactly one extent
            // before publishing the signature. A reference keeps its bound.
            if (w.Shapes[argument].Kind == ArrayType)
            {
                parameter.PointedCv = parameter.ObjectCv;
                parameter.ObjectCv = 0;
                argument = Decay(w, argument);
            }
            if (argument == VoidType) Fail(w, "a parameter cannot have type void");
            if (parameter.Name && !Is(w, parameter.Name, "_"))
            {
                for (Id i = 0; i + 1 < fn.Count; ++i)
                    if (parsed[i].Name == parameter.Name) Fail(w, "duplicate parameter name");
            }
            ParameterType(w, parameter, argument);
            if (Take(w, '='))
            {
                parameter.Init = w.Position;
                SkipValue(w);
            }
            if (!Take(w, ',')) break;
        }
        Need(w, ')');
        if (fn.Count >= ParameterLimit - w.Parameters)
        {
            Limit(w, "parameter storage exhausted");
            return;
        }
        fn.First = w.Parameters + 1;
        for (Id i = 0; i < fn.Count; ++i) w.Arguments[++w.Parameters] = parsed[i];
    }

    auto SignatureType(Workspace& w, Id result) noexcept -> Id
    {
        if (w.Functions + 1 >= FunctionLimit) return Limit(w, "callback storage exhausted");
        Id index = ++w.Functions;
        auto& fn = w.Routines[index];
        fn.First = w.Parameters + 1;
        Parameters(w, fn);
        if (Eat(w, "const")) fn.Flags |= ReadOnly;
        if (Eat(w, "noexcept"))
        {
            bool enabled = true;
            if (Take(w, '('))
            {
                enabled = ConstExpr(w, 2) != 0;
                Need(w, ')');
            }
            if (enabled) fn.Flags |= NoThrow;
        }
        if (Take(w, Arrow)) result = TypeName(w);
        Id alignment = 0;
        Decorators(w, fn.Flags, alignment);
        if (w.Options & MsAbiHost) fn.Flags |= MsAbi;
        for (Id t = 1; t <= w.Types; ++t)
        {
            const auto& shape = w.Shapes[t];
            if (shape.Kind != FunctionType || shape.Base != result || shape.Flags != fn.Flags) continue;
            const auto& old = w.Routines[shape.Count];
            if (old.Count != fn.Count || old.SymbolId) continue;
            Id p = 0;
            while (p < fn.Count && SameParameter(w, w.Arguments[old.First + p],
                w.Arguments[fn.First + p])) ++p;
            if (p == fn.Count) return t;
        }
        Id type = NewType(w, FunctionType, 8, 8);
        w.Shapes[type].Base = result;
        w.Shapes[type].Count = index;
        w.Shapes[type].Flags = fn.Flags;
        return type;
    }

    auto Callback(Workspace& w, Id result, Id& name) noexcept -> Id
    {
        Need(w, '(');
        Id owner = Kind(w) == Identifier ? MemberOwner(w) : 0;
        if (!owner) Need(w, '*');
        Qualifiers(w);
        if (Kind(w) == Identifier) name = Name(w);
        Id dimensions = w.Position;
        while (Kind(w) == '[') Group(w);
        bool array = dimensions != w.Position;
        Need(w, ')');
        Id type = SignatureType(w, result);
        if (owner) type = MemberPointerTo(w, owner, type);
        if (!array) return type;
        Id resume = w.Position;
        w.Position = dimensions;
        type = Dimensions(w, type);
        w.Position = resume;
        return type;
    }

    auto Typedef(Workspace& w, Id flags) noexcept -> void
    {
        bool record = At(w, "struct") || At(w, "class") || At(w, "union");
        bool definition = record && (w.Stream[w.Position + 1].Kind == '{' || w.Stream[w.Position + 2].Kind == '{');
        Id base = definition ? Record(w, flags, 0, true) : BaseType(w);
        if (!base)
        {
            Fail(w, "unknown typedef target");
            return;
        }
        do
        {
            Id type = Declarator(w, base);
            Id name = 0;
            if (CallbackDeclarator(w)) type = Callback(w, type, name);
            else name = DeclaredName(w);
            if (!name || w.Status)
            {
                Fail(w, "missing typedef name");
                return;
            }
            else if (Kind(w) == '(') type = SignatureType(w, type);
            type = Dimensions(w, type);
            Declare(w, w.ScopeId, name, Alias, type, flags);
        }
        while (Take(w, ',') && !w.Status);
        Need(w, ';');
    }

    auto Using(Workspace& w, Id flags) noexcept -> void
    {
        bool enumeration = At(w, "enum");
        if (Eat(w, "namespace") || Eat(w, "enum"))
        {
            Id scope = Region(w, Qualified(w));
            if (!scope) Fail(w, "unknown namespace");
            Use(w, w.ScopeId, scope, flags, enumeration);
        }
        else if (w.Stream[w.Position + 1].Kind == '=')
        {
            Id name = DeclaredName(w);
            Need(w, '=');
            Id type = TypeName(w, true);
            if (!type) Fail(w, "unknown alias target");
            if (CallbackDeclarator(w))
            {
                Id unused = 0;
                type = Callback(w, type, unused);
            }
            else if (Kind(w) == '(') type = SignatureType(w, type);
            type = Dimensions(w, type);
            Declare(w, w.ScopeId, name, Alias, type, flags);
        }
        else
        {
            Id derived = w.Regions[w.ScopeId].Record;
            Id id = Qualified(w, derived != 0);
            if (id && Take(w, Qualify))
            {
                Id base = w.Shapes[derived].Base;
                if (!base || w.Names[id].TypeId != base) Fail(w, "using must name a base class");
                if (Eat(w, "operator")) OperatorName(w);
                else
                {
                    if (Name(w) != w.Names[id].Name) Fail(w, "expected base constructor name");
                    w.Shapes[derived].Inherited = base;
                }
                Need(w, ';');
                return;
            }
            if (!id) Fail(w, "using declaration does not resolve");
            const auto& source = w.Names[id];
            // A using-declaration binds the existing entity. Cloning a global
            // here would allocate independent storage in the importing scope,
            // disconnecting its initializer and all writes from the definition.
            if (source.Kind == Global || TemplateName(source.Kind) ||
                source.Kind == GenericFunction)
            {
                Id usingId = Declare(w, w.ScopeId, source.Name, ObjectAlias, source.TypeId, flags);
                w.Names[usingId].Offset = id;
                Need(w, ';');
                return;
            }
            // Bind every visible overload at the using-declaration. Later
            // callers may only import the interface containing these bindings.
            if (source.Kind == Routine)
            {
                for (Id entry = source.Next; entry && !w.Status; entry = w.Names[entry].Next)
                {
                    const auto& overload = w.Names[entry];
                    if (overload.Kind != Routine || overload.Scope != source.Scope ||
                        overload.Name != source.Name || !Visible(w, entry)) continue;
                    Id binding = Declare(w, w.ScopeId, source.Name, Routine, overload.TypeId, flags);
                    w.Names[binding].Offset = overload.Offset;
                }
            }
            Id target = Declare(w, w.ScopeId, source.Name, source.Kind, source.TypeId, flags);
            w.Names[target].Value = source.Value;
            w.Names[target].Offset = source.Offset;
            if (source.Kind == Constant && w.Shapes[source.TypeId].Kind == EnumType)
                w.Names[target].Previous = id;
        }
        Need(w, ';');
    }

    auto VirtualMethod(Workspace& w, Id type, Id slot) noexcept -> Id
    {
        while (type)
        {
            const auto& shape = w.Shapes[type];
            for (Id i = shape.FirstMethod; i; i = w.Routines[i].NextMethod)
            {
                if (w.Routines[i].VirtualSlot == slot) return i;
            }
            type = shape.Base;
        }
        return 0;
    }

    auto CovariantResult(Workspace& w, Id type, Id base) noexcept -> bool
    {
        if (type == base) return true;
        const auto& result = w.Shapes[type];
        const auto& parent = w.Shapes[base];
        if (result.Kind != parent.Kind || (result.Kind != PointerType && result.Kind != ReferenceType) ||
            RValueReference(w, type) != RValueReference(w, base)) return false;
        if (w.Shapes[result.Base].Kind != RecordType || w.Shapes[parent.Base].Kind != RecordType)
            return false;
        return BasePosition(w, result.Base, parent.Base) == 0;
    }

    auto Method(Workspace& w, Id owner, Id index, Id name) noexcept -> void
    {
        auto& shape = w.Shapes[owner];
        auto& fn = w.Routines[index];
        if (!fn.Owner) return;
        for (Id i = 1; i <= w.Shapes[shape.Base].DispatchCount; ++i)
        {
            const auto& inherited = w.Routines[VirtualMethod(w, shape.Base, i)];
            if (w.Names[inherited.SymbolId].Name != name || fn.Count != inherited.Count
                || ((fn.Flags ^ inherited.Flags) & (ReadOnly | VolatileMember | LValueMethod | RValueMethod)))
                continue;
            Id j = 0;
            while (j < fn.Count && SameParameter(w, w.Arguments[inherited.First + j],
                w.Arguments[fn.First + j])) ++j;
            if (j != fn.Count) continue;
            if (inherited.Flags & FinalMember) Fail(w, "cannot override a final method");
            if ((inherited.Flags & NoThrow) && !(fn.Flags & (NoThrow | Destructor)))
                Fail(w, "overriding method has a weaker exception specification");
            if (!CovariantResult(w, w.Names[fn.SymbolId].TypeId, w.Names[inherited.SymbolId].TypeId))
                Fail(w, "incompatible virtual result type");
            fn.VirtualSlot = i;
            fn.Flags |= Virtual;
            break;
        }
        if ((fn.Flags & Override) && !fn.VirtualSlot) Fail(w, "method does not override a base method");
        if ((fn.Flags & FinalMember) && !(fn.Flags & Virtual))
            Fail(w, "final requires a virtual method");
        if (!(fn.Flags & Virtual)) return;
        if (shape.VirtualBases)
        {
            Fail(w, "virtual inheritance with virtual methods requires multiple dispatch tables");
            return;
        }
        if (!shape.DispatchCount)
        {
            Id displacement = Align(8, shape.Align);
            if (shape.Align < 8) shape.Align = 8;
            shape.Size += displacement;
            for (Id i = shape.First; i; i = w.Names[i].Member) w.Names[i].Offset += displacement;
        }
        if (!fn.VirtualSlot) fn.VirtualSlot = ++shape.DispatchCount;
        fn.NextMethod = shape.FirstMethod;
        shape.FirstMethod = index;
    }

    // Return the opening delimiter and leave the cursor immediately
    // after the initializer. A base pack is evaluated per subobject.
    auto SkipInitializer(Workspace& w) noexcept -> Id
    {
        Id depth = 0;
        while (Kind(w) && !w.Status)
        {
            Id op = Kind(w);
            if (!depth && (op == '(' || op == '{'))
            {
                Id arguments = w.Position;
                Group(w);
                Take(w, Dots);
                return arguments;
            }
            if (op == ';' || op == '}' || (!depth && op == ',')) break;
            if (op == '<') ++depth;
            if (op == '>' && depth) --depth;
            if (op == ShiftRight && depth >= 2) depth -= 2;
            Group(w);
        }
        return Fail(w, "invalid constructor initializer");
    }

    auto OperatorSignature(Workspace& w, const Function& fn, Id name, Id owner) noexcept -> void
    {
        if (name < OperatorBase || name >= ConversionBase) return;
        Id op = name - OperatorBase;
        if (op == '{' || (op == '~' && (fn.Flags & Destructor)) || (op >= 2100 && op <= 2103)) return;
        if (op == '(' || op == '[')
        {
            if (!owner) Fail(w, "call and subscript operators must be members");
            return;
        }
        if ((op == '=' || op == Arrow) && !fn.Owner) Fail(w, "operator requires a non-static method");
        bool userType = fn.Owner != 0;
        Id operands = fn.Count + (fn.Owner ? 1 : 0);
        for (Id i = 0; i < fn.Count; ++i)
        {
            const auto& arg = w.Arguments[fn.First + i];
            Id type = Plain(w, arg.TypeId);
            Id kind = w.Shapes[type].Kind;
            if (kind == RecordType || kind == EnumType || type == Auto) userType = true;
            if (arg.Init) Fail(w, "default argument on operator");
        }
        if (!userType) Fail(w, "an operator requires a class or enum operand");
        bool unary = op == '!' || op == '~' || op == Arrow || op == 2105;
        bool both = op == '+' || op == '-' || op == '*' || op == '&' || op == PlusPlus || op == MinusMinus;
        if (!operands || operands > 2 || (!both && operands != (unary ? 1 : 2)) || (fn.Flags & Variadic))
            Fail(w, "invalid number of operator operands");
        if ((op == PlusPlus || op == MinusMinus) && operands == 2 &&
            w.Arguments[fn.First + fn.Count - 1].TypeId != Int)
            Fail(w, "postfix operator requires an int parameter");
    }

    auto Signature(Workspace& w, Id owner, Id name, Id type, Id flags, Id suffix) noexcept -> void
    {
        if (w.Functions + 1 >= FunctionLimit)
        {
            Limit(w, "function storage exhausted");
            return;
        }
        Id index = ++w.Functions;
        auto& fn = w.Routines[index];
        fn.First = w.Parameters + 1;
        if (owner && name >= OperatorBase + 2100 && name <= OperatorBase + 2103) flags |= Static;
        if (!(flags & Static)) fn.Owner = owner;
        if (!(flags & ClosureBody) || Kind(w) == '(') Parameters(w, fn);
        if (suffix) w.Position = suffix;
        if (flags & ClosureBody)
        {
            if (!Eat(w, "mutable")) flags |= ReadOnly;
            if (Eat(w, "constexpr")) flags |= Immediate;
            else if (Eat(w, "consteval")) flags |= Immediate | ImmediateOnly;
        }
        Id memberCv = Qualifiers(w);
        if (memberCv & 1) flags |= ReadOnly;
        if (memberCv & 2) flags |= VolatileMember;
        if (Take(w, '&')) flags |= LValueMethod;
        else if (Take(w, Both)) flags |= RValueMethod;
        if (Eat(w, "noexcept"))
        {
            if (Kind(w) != '(') flags |= NoThrow;
            else if (!(archives.Draft && (name == OperatorBase + 2101 || name == OperatorBase + 2103)) &&
                w.Stream[w.Position + 2].Kind == ')' &&
                (Is(w, w.Position + 1, "true") || Is(w, w.Position + 1, "false")))
            {
                if (Is(w, w.Position + 1, "true")) flags |= NoThrow;
                w.Position += 3;
            }
            else if (archives.Draft && (name == OperatorBase + 2101 || name == OperatorBase + 2103))
            {
                ++w.Position;
                if (!ConstExpr(w, 2)) Fail(w, "deallocation must be non-throwing in C++29");
                Need(w, ')');
                flags |= NoThrow;
            }
            else
            {
                Id start = w.Position + 1;
                bool literal = w.Stream[start].Kind == Literal || Is(w, start, "sizeof") || Is(w, start, "alignof");
                Id binding = w.Stream[start].Kind == Identifier ? Lookup(w, w.ScopeId, w.Stream[start].Link) : 0;
                if (literal || (w.Names[binding].Kind == Constant && w.Stream[start + 1].Kind == ')'))
                {
                    ++w.Position;
                    if (ConstCondition(w)) flags |= NoThrow;
                    Need(w, ')');
                }
                else Group(w);
            }
        }
        if (Take(w, Arrow))
        {
            Id outer = w.ScopeId;
            auto& instance = w.Instances[w.ActiveInstance];
            Id origin = w.Patterns[instance.PatternId].SymbolId;
            bool substitution = w.ActiveInstance && w.Names[origin].Kind == GenericFunction;
            if (substitution) ++w.Substituting;
            if (At(w, "decltype"))
            {
                w.ScopeId = NewScope(w, outer);
                for (Id i = 0; i < fn.Count; ++i)
                {
                    const auto& arg = w.Arguments[fn.First + i];
                    if (arg.Name) Declare(w, w.ScopeId, arg.Name, Local, arg.TypeId, 0);
                }
            }
            type = TypeName(w);
            w.ScopeId = outer;
            if (substitution)
            {
                --w.Substituting;
                if (!type && !w.Status)
                {
                    instance.Rejected = true;
                    if (index == w.Functions)
                    {
                        fn = Function{};
                        --w.Functions;
                    }
                    return;
                }
            }
            if (type && CallbackDeclarator(w))
            {
                Id unused = 0;
                type = Callback(w, type, unused);
            }
            if (type && Kind(w) == '(' && w.Stream[w.Position + 1].Kind == '&')
            {
                ++w.Position;
                Need(w, '&');
                Need(w, ')');
                type = ReferenceTo(w, Dimensions(w, type));
            }
        }
        if (!type) Fail(w, "unknown function result type");
        fn.PlaceholderResult = type == Auto;
        if (Eat(w, "requires"))
        {
            // Evaluate trailing constraints in the instantiated class
            // scope, then remove ineligible members from overload lookup.
            fn.Constrained = true;
            if (!ConstExpr(w, 2)) flags |= Deleted;
        }
        while (!w.Status && (At(w, "pre") || At(w, "post")))
        {
            if (!fn.Contracts) fn.Contracts = w.Position;
            bool post = At(w, "post");
            ++w.Position;
            if (Kind(w) != '(' || w.Stream[w.Position + 1].Kind == ')')
            {
                Fail(w, "expected a contract predicate");
                return;
            }
            if (w.Stream[w.Position + 1].Kind == Identifier && w.Stream[w.Position + 2].Kind == ':' &&
                (!post || type == VoidType))
                Fail(w, "a contract result name requires a non-void postcondition");
            Group(w);
        }
        while (At(w, "override") || At(w, "final"))
        {
            Id spec = Eat(w, "override") ? Override : FinalMember;
            if (spec == FinalMember) ++w.Position;
            if (flags & spec) Fail(w, "repeated virtual specifier");
            flags |= spec;
        }
        if (!fn.Owner && !(flags & ClosureBody) &&
            (memberCv || (flags & (Virtual | Override | FinalMember | LValueMethod | RValueMethod))))
            Fail(w, "member qualifier requires a non-static method");
        if (w.Options & MsAbiHost) flags |= MsAbi;
        if (flags & CppLinkage) flags &= ~(External | CppLinkage);
        flags |= fn.Flags & Variadic;
        if ((flags & Destructor) && (fn.Count || (flags & (Variadic | Static))))
            Fail(w, "destructors take no parameters");
        if ((flags & Constructor) && (flags & (Virtual | Static)))
            Fail(w, "a constructor cannot be static or virtual");
        fn.Flags = flags;
        OperatorSignature(w, fn, name, owner);
        Id symbol = Declare(w, w.ScopeId, name, Routine, type, flags);
        fn.SymbolId = symbol;
        w.Names[symbol].Offset = index;
        if (owner && !(flags & SeparateDefinition)) Method(w, owner, index, name);
        for (Id id = w.Names[symbol].Next; id; id = w.Names[id].Next)
        {
            const auto& prior = w.Names[id];
            if (prior.Scope != w.ScopeId || prior.Name != name || prior.Kind != Routine
                || prior.ModuleId != w.File) continue;
            const auto& old = w.Routines[prior.Offset];
            if (old.Count != fn.Count || old.Owner != fn.Owner || old.Body || old.Origin || old.InstanceId ||
                old.Constrained || fn.Constrained) continue;
            if ((old.Flags ^ fn.Flags) & (ReadOnly | VolatileMember | LValueMethod | RValueMethod | Variadic))
                continue;
            Id i = 0;
            while (i < fn.Count && SameParameter(w, w.Arguments[old.First + i],
                w.Arguments[fn.First + i])) ++i;
            if (i != fn.Count) continue;
            if ((old.Flags ^ fn.Flags) & NoThrow) Fail(w, "conflicting exception specification");
            if (prior.TypeId != type && type != Auto && prior.TypeId != Auto)
                Fail(w, "conflicting return type");
            if (!fn.Contracts && old.Contracts)
            {
                fn.Contracts = old.Contracts;
                fn.ContractFirst = old.ContractFirst ? old.ContractFirst : old.First;
            }
            for (i = 0; i < fn.Count; ++i)
            {
                auto& arg = w.Arguments[fn.First + i];
                Id priorInit = w.Arguments[old.First + i].Init;
                if (arg.Init && priorInit) Fail(w, "default argument already specified");
                if (!arg.Init) arg.Init = priorInit;
            }
            break;
        }
        // Defaults may be supplied by several declarations in this scope.
        for (Id i = 1; i < fn.Count && !w.Status; ++i)
        {
            if (fn.PackCount && i == fn.PackStart) break;
            if (w.Arguments[fn.First + i - 1].Init && !w.Arguments[fn.First + i].Init)
                Fail(w, "missing default argument after a default parameter");
        }
        if (owner && (flags & Constructor) && w.Shapes[owner].Scope == w.ScopeId)
            w.Shapes[owner].Constructor = index;
        if (owner && (flags & Destructor)) w.Shapes[owner].Destructor = index;
        if (flags & ContextRoutine)
        {
            bool save = Is(w, name, "setjmp") && type == Int && fn.Count == 1;
            bool restore = Is(w, name, "longjmp") && type == VoidType && fn.Count == 2 &&
                           w.Arguments[fn.First + 1].TypeId == Int;
            Id pointer = fn.Count ? w.Arguments[fn.First].TypeId : 0;
            Id storage = w.Shapes[pointer].Base;
            if (owner || (!save && !restore) || (flags & Variadic) || !(flags & NoThrow) ||
                w.Shapes[pointer].Kind != PointerType || w.Shapes[storage].Kind != RecordType ||
                w.Shapes[storage].Size != 256 || w.Shapes[storage].Align < 8 ||
                w.Arguments[fn.First].PointedCv || Kind(w) != ';')
                Fail(w, "invalid native jump function declaration");
        }
        if (Take(w, ';')) return;
        if (Take(w, '='))
        {
            if (Eat(w, "default"))
            {
                if (archives.Draft && owner && type == Auto &&
                    (name == OperatorBase + PlusPlus || name == OperatorBase + MinusMinus))
                    w.Names[symbol].TypeId = type = owner;
                if (archives.Draft && owner && name == OperatorBase + '=' && type != Auto &&
                    Plain(w, type) == Auto && !RValueReference(w, type))
                    w.Names[symbol].TypeId = type = ReferenceTo(w, owner);
                if (archives.Draft && owner && (flags & RValueMethod) && name == OperatorBase + '=' && fn.Count == 1 &&
                    Unqualified(w, Plain(w, w.Arguments[fn.First].TypeId)) == owner)
                    Fail(w, "defaulted assignment cannot be rvalue-qualified in C++29");
                if ((name == OperatorBase + PlusPlus || name == OperatorBase + MinusMinus) &&
                    (!owner || type != owner || fn.Count != 1 || w.Arguments[fn.First].TypeId != Int))
                    Fail(w, "invalid defaulted postfix operator");
                fn.Flags |= Defaulted;
            }
            else if (Eat(w, "delete"))
            {
                fn.Flags |= Deleted;
                fn.DeleteToken = w.Position - 1;
                if (Take(w, '('))
                {
                    UnevaluatedString(w);
                    Need(w, ')');
                }
            }
            else if ((fn.Flags & Virtual) && Take(w, Literal)) fn.Flags |= Pure;
            else Fail(w, "unsupported function specifier");
            Need(w, ';');
            return;
        }
        Id handler = At(w, "try") ? w.Position++ : 0;
        if (handler && (flags & (Constructor | Destructor)))
            Fail(w, "constructor and destructor function-try-blocks require member unwinding");
        if (Take(w, ':'))
        {
            fn.Initializers = w.Position;
            do
            {
                Id start = w.Position;
                Id arguments = SkipInitializer(w);
                if (!arguments) return;
                if ((flags & Constructor) && w.Stream[start].Link == w.Regions[w.Shapes[owner].Scope].Owner &&
                    arguments == start + 1)
                {
                    if (fn.Initializers != start || Kind(w) == ',')
                        Fail(w, "a delegating constructor cannot have other initializers");
                    if (!fn.Count && arguments + 1 == w.Stream[arguments].Link)
                        Fail(w, "constructor delegates to itself");
                }
                if (w.Stream[w.Position - 1].Kind == Dots)
                {
                    if (!PackIn(w, start, arguments)) return;
                }
                else if (w.Stream[start + 1].Kind == '<' || w.Stream[start + 1].Kind == Qualify)
                {
                    Id resume = w.Position;
                    w.Position = start;
                    Id base = TypeName(w);
                    bool direct = base && w.Shapes[owner].Base == base;
                    for (Id i = w.Shapes[owner].First; i && (w.Names[i].Flags & SecondaryBase); i = w.Names[i].Member)
                        if (w.Names[i].TypeId == base) direct = true;
                    if (!direct && !SharedSlot(w, owner, base))
                        Fail(w, "initializer does not name a direct or virtual base class");
                    w.Position = resume;
                }
            }
            while (Take(w, ','));
        }
        if (Kind(w) != '{')
        {
            Fail(w, "expected function body");
            return;
        }
        fn.Body = handler ? handler : w.Position;
        Group(w);
        if (handler)
        {
            if (!At(w, "catch")) Fail(w, "function try requires a handler");
            while (Eat(w, "catch"))
            {
                if (Kind(w) != '(') Fail(w, "expected exception declaration");
                Group(w);
                if (Kind(w) != '{') Fail(w, "expected handler body");
                Group(w);
            }
        }
        fn.End = w.Position;
    }

    auto OperatorName(Workspace& w) noexcept -> Id
    {
        Id op = Kind(w);
        if (Take(w, String))
        {
            if (w.Stream[w.Position - 1].Length != 2) return Fail(w, "expected an empty string after operator");
            return LiteralBase + Name(w);
        }
        if (op == '(' || op == '[') Group(w);
        else if (op == Identifier)
        {
            if (Eat(w, "new")) op = 2100;
            else if (Eat(w, "delete")) op = 2101;
            else if (Eat(w, "co_await")) op = 2105;
            else Fail(w, "invalid allocation operator");
            if (Kind(w) == '[')
            {
                Group(w);
                op += 2;
            }
        }
        else if (op)
        {
            ++w.Position;
            if (op == AtMost && Take(w, '>')) op = 2104;
        }
        return OperatorBase + op;
    }

    auto InferBound(Workspace& w, Id type) noexcept -> void
    {
        auto& array = w.Shapes[type];
        if (array.Kind != ArrayType || array.Count) return;
        Id start = w.Position;
        Id count = 0;
        bool characters = CharacterArray(array.Base);
        if (characters && Kind(w) == '{' && w.Stream[w.Position + 1].Kind == String)
            ++w.Position;
        if (characters && Kind(w) == String) count = StringLength(w);
        else if (Take(w, '{'))
        {
            while (Kind(w) && Kind(w) != '}')
            {
                SkipElement(w, array.Base);
                ++count;
                if (!Take(w, ',')) break;
            }
            Need(w, '}');
        }
        w.Position = start;
        if (!count || static_cast<Word>(count) * w.Shapes[array.Base].Size > 0x7fffffffull)
            Fail(w, "cannot infer array extent");
        array.Count = count;
        array.Size = count * w.Shapes[array.Base].Size;
    }

    auto DeclaratorValue(Workspace& w, Id symbol) noexcept -> void
    {
        auto& item = w.Names[symbol];
        Id type = item.TypeId;
        if (Take(w, '=') || Kind(w) == '{' || Kind(w) == '(')
        {
            item.Init = w.Position;
            InferBound(w, type);
            if (Kind(w) == '&' && w.Stream[w.Position + 1].Kind == Identifier &&
                w.Stream[w.Position + 2].Kind == Qualify)
            {
                Id start = w.Position++;
                Id target = Qualified(w);
                if (w.Names[target].BitWidth) Fail(w, "cannot take the address of a bit-field");
                w.Position = start;
            }
            if ((item.Flags & Immediate) && item.Kind == Global && w.Shapes[type].Kind == PointerType)
            {
                Id start = w.Position;
                bool address = Take(w, '&');
                Id source = Qualified(w);
                w.Position = start;
                if (Kind(w) == String || MetaFunction(w, source) ||
                    (w.Names[source].Kind == Constant && (address || StaticTarget(w, w.Names[source].Value) ||
                     PointerObject(w, w.Names[source].Value))))
                    item.Kind = Constant;
            }
            if (item.Kind == Constant)
            {
                if (type == Auto)
                {
                    Id saved = w.Position;
                    Take(w, '&');
                    Id target = Qualified(w);
                    if (w.Names[target].Kind == Routine && !w.Routines[w.Names[target].Offset].Owner &&
                        (Kind(w) == ';' || Kind(w) == ','))
                    {
                        if (w.Routines[w.Names[target].Offset].Flags & ImmediateOnly)
                            Fail(w, "cannot store the address of an immediate function");
                        item.Kind = ObjectAlias;
                        item.Offset = target;
                        return;
                    }
                    w.Position = saved;
                }
                bool braces = Take(w, '{');
                Id source = Int;
                Word value = Kind(w) == '}' ? 0 : ConstExpr(w, 2, false, &source);
                if (type == Auto && (Floating(source) || source == ReflectionInfo || MetaSpan(w, source) ||
                    w.Shapes[source].Kind == MemberPointerType || w.Shapes[source].Kind == RecordType ||
                    w.Shapes[source].Kind == PointerType)) item.TypeId = source;
                if (w.Shapes[type].Kind == FunctionType && w.Regions[w.Shapes[source].Scope].ClosureScope)
                {
                    Id method = Find(w, w.Shapes[source].Scope, OperatorBase + '(');
                    Id index = w.Names[method].Offset;
                    const auto& fn = w.Routines[index];
                    Id result = w.Names[method].TypeId;
                    if (fn.Owner || (fn.Flags & ImmediateOnly) || !SameParameters(w, index, w.Shapes[type].Count) ||
                        (result != Auto && result != w.Shapes[type].Base))
                        Fail(w, "lambda does not match function pointer");
                    if (result == Auto) w.Names[method].TypeId = w.Shapes[type].Base;
                    item.Kind = ObjectAlias;
                    item.Offset = method;
                }
                if (!CheckConstantCast(w, type, value)) return;
                item.Value = ConstantCast(w, value, source, type);
                if (braces) Need(w, '}');
            }
            else
            {
                if (Splice(w))
                {
                    Id start = w.Position;
                    Word value = SpliceValue(w);
                    if (ReflectedType(w, value) && Kind(w) != '{' && Kind(w) != '(')
                        Fail(w, "a type splice needs an initializer in an expression");
                    w.Position = start;
                }
                SkipValue(w);
            }
        }
    }

    auto DefineMethod(Workspace& w, Id owner, Id result, Id flags) noexcept -> void
    {
        Complete(w, owner);
        Id outer = w.ScopeId;
        w.ScopeId = w.Shapes[owner].Scope;
        if (!w.ScopeId) Fail(w, "incomplete method owner");
        Id name = 0;
        if (Take(w, '~'))
        {
            if (Name(w) != w.Regions[w.ScopeId].Owner) Fail(w, "wrong destructor name");
            name = OperatorBase + '~';
            flags |= Destructor;
            result = VoidType;
        }
        else if (Kind(w) == Identifier && w.Stream[w.Position].Link == w.Regions[w.ScopeId].Owner)
        {
            ++w.Position;
            name = OperatorBase + '{';
            flags |= Constructor;
            result = VoidType;
        }
        else name = Eat(w, "operator") ? OperatorName(w) : DeclaredName(w);
        Id prototype = Find(w, w.ScopeId, name);
        if (!prototype) Fail(w, "member has no declaration");
        auto& previous = w.Names[prototype];
        if (previous.Kind == Global || previous.Kind == Constant)
        {
            // A qualified declarator can define a static object, including
            // one belonging to a class template specialization.
            if (!(previous.Flags & Static) || previous.TypeId != result || previous.Init)
                Fail(w, "conflicting static data member definition");
            previous.Flags |= flags;
            if ((flags & Immediate) && w.Shapes[result].Kind != ArrayType
                && w.Shapes[result].Kind != RecordType && w.Shapes[result].Kind != PointerType)
                previous.Kind = Constant;
            DeclaratorValue(w, prototype);
            Need(w, ';');
            w.ScopeId = outer;
            return;
        }
        Id index = w.Functions + 1;
        Signature(w, owner, name, result, flags | SeparateDefinition);
        auto& fn = w.Routines[index];
        bool matched = false;
        for (Id id = prototype; id; id = w.Names[id].Next)
        {
            const auto& item = w.Names[id];
            if (item.Name != name || item.Kind != Routine || item.Scope != w.ScopeId) continue;
            auto& old = w.Routines[item.Offset];
            if (old.Count != fn.Count || old.Body || ((old.Flags ^ fn.Flags) & ReadOnly)) continue;
            Id i = 0;
            while (i < fn.Count && SameParameter(w, w.Arguments[old.First + i],
                w.Arguments[fn.First + i])) ++i;
            if (i != fn.Count) continue;
            fn.VirtualSlot = old.VirtualSlot;
            fn.Flags |= old.Flags;
            // All references, including inherited vtable slots, keep the
            // original function identity and pick up the out-of-line body.
            old.Body = fn.Body;
            old.End = fn.End;
            old.Initializers = fn.Initializers;
            old.Flags = fn.Flags;
            old.First = fn.First;
            old.SymbolId = fn.SymbolId;
            if (flags & Constructor) w.Shapes[owner].Constructor = item.Offset;
            if (flags & Destructor) w.Shapes[owner].Destructor = item.Offset;
            w.Names[fn.SymbolId].Offset = item.Offset;
            matched = true;
            break;
        }
        if (!matched) Fail(w, "method signature mismatch");
        w.ScopeId = outer;
    }

    auto DirectInitializer(Workspace& w) noexcept -> bool
    {
        Id start = w.Position++;
        Id kind = Kind(w);
        bool value = kind == Literal || kind == String || kind == Character ||
            kind == '&' || kind == '-' || kind == '+' || kind == '{' ||
            At(w, "true") || At(w, "false") || At(w, "nullptr");
        if (!value && kind == Identifier)
        {
            Id symbol = Qualified(w);
            Id category = w.Names[symbol].Kind;
            value = category == Constant || category == Global || category == Routine;
        }
        w.Position = start;
        return value;
    }

    auto Declarators(Workspace& w, Id owner, Id flags, Id alignment) noexcept -> void
    {
        if (!owner && Kind(w) == Identifier && w.Stream[w.Position + 1].Kind == Qualify
            && (w.Stream[w.Position + 2].Kind == '~' ||
                (w.Stream[w.Position].Link == w.Stream[w.Position + 2].Link &&
                 w.Stream[w.Position + 3].Kind == '(')))
        {
            Id record = Lookup(w, w.ScopeId, Name(w));
            Need(w, Qualify);
            DefineMethod(w, w.Names[record].TypeId, VoidType, flags);
            return;
        }
        if (owner)
        {
            if (Eat(w, "operator"))
            {
                Id target = TypeName(w);
                if (!target) Fail(w, "invalid conversion type");
                w.Shapes[owner].Conversion = target;
                Signature(w, owner, ConversionBase + target, target, flags);
                return;
            }
            bool destructor = Take(w, '~');
            Id record = w.Regions[w.Shapes[owner].Scope].Owner;
            if (Kind(w) == Identifier && w.Stream[w.Position].Link == record
                && w.Stream[w.Position + 1].Kind == '(')
            {
                ++w.Position;
                Signature(w, owner, OperatorBase + (destructor ? '~' : '{'), VoidType,
                    flags | (destructor ? Destructor : Constructor));
                return;
            }
        }
        Id baseCv = 0;
        Id base = BaseType(w, false, &baseCv);
        if (!base)
        {
            Fail(w, "unknown declaration type");
            return;
        }
        Decorators(w, flags, alignment);
        if (!owner && base == Auto && (Kind(w) == '[' ||
            ((Kind(w) == '&' || Kind(w) == Both) && w.Stream[w.Position + 1].Kind == '[')))
        {
            bool ref = Take(w, '&') || Take(w, Both);
            if (flags & Immediate) ConstBindings(w, flags);
            else GlobalBindings(w, flags, baseCv, ref);
            Need(w, ';');
            return;
        }
        Id priorAuto = 0;
        do
        {
            Id cv = baseCv;
            Id pointed = 0;
            Id type = Declarator(w, base, false, &cv, &pointed);
            if (Kind(w) == '(' && w.Stream[w.Position + 1].Kind == '&' &&
                w.Stream[w.Position + 2].Kind == Identifier && w.Stream[w.Position + 3].Kind == '(' &&
                w.Stream[w.Stream[w.Position].Link + 1].Kind == '[')
            {
                // R (&f(args))[N] binds the array extent to the returned
                // reference. Leave the function parameters for Signature.
                Id end = w.Stream[w.Position].Link;
                w.Position += 2;
                Id name = DeclaredName(w);
                Id parameters = w.Position;
                if (w.Stream[parameters].Link + 1 != end)
                    Fail(w, "unexpected tokens in array reference declarator");
                w.Position = end + 1;
                Id result = ReferenceTo(w, Dimensions(w, type));
                Id suffix = w.Position;
                w.Position = parameters;
                Signature(w, owner, name, result, flags, suffix);
                return;
            }
            Id name = 0;
            if (CallbackDeclarator(w)) type = Callback(w, type, name);
            else if (!owner || Kind(w) != ':') name = Eat(w, "operator") ? OperatorName(w) : DeclaredName(w);
            if (w.Specializing && Kind(w) == '<') w.Position = w.Specializing;
            if (!owner && Kind(w) == '<')
            {
                Id ownerTemplate = Lookup(w, w.ScopeId, name);
                if (w.Names[ownerTemplate].Kind == GenericRecord)
                {
                    Id record = Specialize(w, ownerTemplate);
                    Need(w, Qualify);
                    DefineMethod(w, w.Names[record].TypeId, type, flags);
                    return;
                }
            }
            if (!owner && Take(w, Qualify))
            {
                Id record = Lookup(w, w.ScopeId, name);
                DefineMethod(w, w.Names[record].TypeId, type, flags);
                return;
            }
            if (Kind(w) == '(')
            {
                if (owner || w.Shapes[type].Kind != RecordType || !DirectInitializer(w))
                {
                    Signature(w, owner, name, type, flags);
                    return;
                }
            }
            type = Dimensions(w, type);
            bool field = owner && !(flags & Static);
            if (!(flags & External) && w.Shapes[type].DispatchCount) Complete(w, type);
            if (!(flags & External) && AbstractClass(w, type))
                Fail(w, "cannot instantiate abstract class");
            if (!field && w.Shapes[type].Kind == ReferenceType && Take(w, '='))
            {
                Id first = w.Position;
                Id target = Qualified(w);
                Id referred = Plain(w, type);
                bool object = w.Names[target].Kind == Global || w.Names[target].Kind == Constant;
                if (!object || (Kind(w) != ';' && Kind(w) != ','))
                {
                    if (!(cv & 1) && !RValueReference(w, type))
                    {
                        Fail(w, "non-const lvalue reference requires a static object");
                        return;
                    }
                    // Lifetime extension gives the temporary its own storage.
                    // Bind references to that object, including subsequent aliases.
                    w.Position = first - 1;
                    Id kind = (flags & Immediate) && (referred <= ULong || Floating(referred)) ? Constant : Global;
                    target = Declare(w, w.ScopeId, 0, kind, referred, flags);
                    w.Names[target].ObjectCv = cv;
                    DeclaratorValue(w, target);
                }
                else if (RValueReference(w, type)) Fail(w, "rvalue reference bound to a named object");
                else if (w.Names[target].ObjectCv & ~cv) Fail(w, "reference binding discards qualifiers");
                Id binding = Declare(w, w.ScopeId, name, ObjectAlias, w.Names[target].TypeId, flags);
                w.Names[binding].Offset = target;
                continue;
            }
            bool constant = !field && (flags & Immediate) && w.Shapes[type].Kind != ArrayType
                && w.Shapes[type].Kind != RecordType && w.Shapes[type].Kind != PointerType;
            Id symbol = Declare(w, w.ScopeId, name, field ? Field : constant ? Constant : Global, type, flags);
            auto& item = w.Names[symbol];
            item.Alignment = alignment;
            item.ObjectCv = cv;
            item.PointedCv = pointed;
            if (Take(w, ':'))
            {
                Id baseType = Underlying(w, type);
                Word width = ConstExpr(w, 2);
                if (!field || baseType < Boolean || baseType > ULong || alignment ||
                    (name && !width) || width > w.Shapes[type].Size * 8)
                {
                    Fail(w, "invalid bit-field type, width or alignment");
                    return;
                }
                if (!width)
                {
                    auto& record = w.Shapes[owner];
                    record.Size = Align(record.Size, w.Shapes[type].Align);
                    record.LastBits = 0;
                    continue;
                }
                item.BitWidth = static_cast<Id>(width);
            }
            if (field) Member(w, owner, symbol, alignment);
            DeclaratorValue(w, symbol);
            if (!owner && !constant && base == Auto)
            {
                if (!item.Init) Fail(w, "auto variable requires an initializer");
                item.Previous = priorAuto;
                priorAuto = symbol;
            }
        }
        while (Take(w, ','));
        Need(w, ';');
    }

    auto Declarations(Workspace& w, Id owner, Id flags) noexcept -> void;

    auto InheritanceAccess(Workspace& w, Id type) noexcept -> Id
    {
        if (Eat(w, "public")) return 0;
        if (Eat(w, "protected")) return ProtectedMember;
        if (Eat(w, "private")) return PrivateMember;
        return (w.Shapes[type].Flags & NonPublic) ? PrivateMember : 0;
    }

    auto AddBase(Workspace& w, Id type, Id base, Id access, bool shared) noexcept -> bool
    {
        auto& shape = w.Shapes[type];
        Complete(w, base);
        const auto& parent = w.Shapes[base];
        if (parent.Kind != RecordType || !parent.Size || base == type ||
            (parent.Flags & UnionType) || (w.Names[parent.Declaration].Flags & FinalMember))
            return Fail(w, "invalid base class");
        for (Id i = parent.VirtualBases; i; i = w.Names[i].Member)
            RememberBase(w, type, w.Names[i].TypeId);
        if (shared) RememberBase(w, type, base);
        if (shape.VirtualBases && (shape.DispatchCount || parent.DispatchCount))
            return Fail(w, "virtual inheritance with virtual methods requires multiple dispatch tables");
        if (!shape.Base)
        {
            shape.PublicBase = access == 0;
            shape.ProtectedBase = access == ProtectedMember;
            shape.Base = base;
            shape.DispatchCount = parent.DispatchCount;
            shape.Conversion = parent.Conversion;
            shape.VirtualBase = shared;
            shape.Size = shared ? 0 : BaseExtent(parent);
            if (shape.Align < parent.Align) shape.Align = parent.Align;
            return true;
        }
        if (base == shape.Base) return Fail(w, "duplicate base class");
        if (parent.DispatchCount) return Fail(w, "secondary base requires a second virtual table");
        // Secondary bases are unnamed subobjects in declaration order.
        for (Id i = shape.First; i; i = w.Names[i].Member)
            if (w.Names[i].TypeId == base) return Fail(w, "duplicate base class");
        Id field = Declare(w, w.ScopeId, 0, Field, base, SecondaryBase | access);
        w.Names[field].VirtualBase = shared;
        Member(w, type, field, 0);
        return !w.Status;
    }

    auto BaseLayout(Workspace& w, Id type) noexcept -> bool
    {
        if (!Take(w, ':')) return true;
        do
        {
            bool shared = Eat(w, "virtual");
            Id access = InheritanceAccess(w, type);
            if (!shared) shared = Eat(w, "virtual");
            Id start = w.Position;
            Id end = ArgumentExpansion(w, true);
            Id pack = end ? PackIn(w, start, end) : 0;
            Id length = pack ? static_cast<Id>(w.Names[pack].Value) : 1;
            Id saved = w.Expansion;
            for (Id i = 0; i < length && !w.Status; ++i)
            {
                w.Position = start;
                if (pack) w.Expansion = i + 1;
                Id base = TypeName(w);
                if (pack && w.Position != end) Fail(w, "invalid base pack");
                if (!AddBase(w, type, base, access, shared)) break;
            }
            w.Expansion = saved;
            if (end) w.Position = end + 1;
        }
        while (!w.Status && Take(w, ','));
        return !w.Status;
    }

    // A specialization may defer its body until a layout or member is
    // needed. Ordinary classes are checked at their definition.
    auto Complete(Workspace& w, Id type) noexcept -> void
    {
        auto& shape = w.Shapes[type];
        if (!shape.Definition || w.Status) return;
        const auto& declaration = w.Names[shape.Declaration];
        Id position = w.Position;
        Id scope = w.ScopeId;
        Id file = w.File;
        w.Position = shape.Definition;
        shape.Definition = 0;
        Id active = w.ActiveInstance;
        if (shape.Generic) w.ActiveInstance = shape.Generic;
        w.File = declaration.ModuleId;
        w.ScopeId = declaration.Scope;
        if (Kind(w) == ':') BaseLayout(w, type);
        w.ScopeId = shape.Scope;
        Need(w, '{');
        Declarations(w, type, declaration.Flags & Exported);
        Need(w, '}');
        FinishBases(w, shape);
        shape.Size = shape.Size ? Align(shape.Size, shape.Align) : shape.Align;
        w.ActiveInstance = active;
        w.ScopeId = scope;
        w.File = file;
        w.Position = position;
    }

    // The anonymous union occupies one subobject. Its injected field
    // names share that storage, but each keeps its own initializer and type.
    auto AnonymousUnion(Workspace& w, Id owner, Id type, Id flags, Id alignment) noexcept -> void
    {
        Id storage = Declare(w, w.ScopeId, 0, Field, type, flags);
        Member(w, owner, storage, alignment);
        auto& object = w.Names[storage];
        object.AnonymousUnion = storage;
        for (Id i = w.Shapes[type].First; i; i = w.Names[i].Member)
        {
            const auto& field = w.Names[i];
            Id prior = Find(w, w.ScopeId, field.Name);
            if (prior && w.Names[prior].Scope == w.ScopeId)
            {
                Fail(w, "duplicate anonymous union member");
                return;
            }
            Id alias = Declare(w, w.ScopeId, field.Name, Field, field.TypeId, flags | field.Flags);
            auto& item = w.Names[alias];
            item.AnonymousUnion = storage;
            item.ObjectCv = field.ObjectCv;
            item.PointedCv = field.PointedCv;
            item.BitWidth = field.BitWidth;
            item.BitShift = field.BitShift;
            item.Offset = object.Offset + field.Offset;
            item.Init = field.Init;
            if (field.Init)
            {
                if (object.Init) Fail(w, "multiple anonymous union initializers");
                object.Init = field.Init;
                object.Value = alias;
            }
        }
    }

    auto Record(Workspace& w, Id flags, Id alignment, bool alias) noexcept -> Id
    {
        bool shared = At(w, "union");
        bool hidden = At(w, "class");
        ++w.Position;
        Word annotations = 0;
        Decorators(w, flags, alignment, &annotations);
        Id name = Kind(w) == '{' ? 0 : DeclaredName(w);
        Id symbol = name ? Find(w, w.ScopeId, name) : 0;
        Id type = 0;
        if (symbol && w.Names[symbol].Kind == Alias)
        {
            type = w.Names[symbol].TypeId;
            if (w.Shapes[type].Kind != RecordType || w.Shapes[type].Size)
            {
                if (!Take(w, ';')) Fail(w, "record already defined");
                return 0;
            }
        }
        else
        {
            type = NewType(w, RecordType, 0, 1);
            symbol = Declare(w, w.ScopeId, name, Alias, type, flags);
            w.Shapes[type].Declaration = symbol;
        }
        if (annotations) w.Names[symbol].Annotations = annotations;
        if (w.Specializing && Kind(w) == '<')
        {
            w.Position = w.Specializing;
        }
        if (Take(w, ';')) return 0;
        auto& shape = w.Shapes[type];
        if (alignment == 1) shape.Flags |= Packed;
        if (shared) shape.Flags |= UnionType;
        if (hidden) shape.Flags |= NonPublic;
        if (alignment) shape.Align = alignment;
        if (w.Names[symbol].ModuleId != w.File)
            symbol = Declare(w, w.ScopeId, name, Alias, type, flags);
        shape.Declaration = symbol;
        // Publish the injected class name before parsing its members.
        // A return type may name this same specialization recursively.
        if (w.ActiveInstance)
        {
            auto& instance = w.Instances[w.ActiveInstance];
            const auto& primary = w.Patterns[instance.PatternId];
            if (w.Names[primary.SymbolId].Name == name &&
                w.Names[primary.SymbolId].Kind == GenericRecord && !instance.Result)
            {
                shape.Generic = w.ActiveInstance;
                instance.Result = symbol;
            }
        }
        if (Eat(w, "final")) w.Names[symbol].Flags |= FinalMember;
        Id definition = w.Position;
        if (shape.Generic && Kind(w) == ':')
        {
            // A dependent base can require many other specializations.
            // Preserve the complete base-clause until the class is needed.
            while (Kind(w) && Kind(w) != '{' && Kind(w) != ';') Group(w);
        }
        else
        {
            if (!BaseLayout(w, type)) return 0;
            definition = w.Position;
        }
        Id parent = w.ScopeId;
        w.ScopeId = NewScope(w, parent);
        w.Regions[w.ScopeId].Record = type;
        w.Regions[w.ScopeId].Owner = name;
        shape.Scope = w.ScopeId;
        shape.DefinitionToken = w.Position;
        shape.Definition = definition;
        if (Kind(w) != '{') Fail(w, "expected record body");
        Group(w);
        w.ScopeId = parent;
        // Naming a class template in a using-declaration does not require
        // its members. Instantiate them on the first layout or lookup.
        if (!shape.Generic) Complete(w, type);
        Id owner = w.Regions[parent].Record;
        if (Take(w, ';'))
        {
            if (owner && !name && shared) AnonymousUnion(w, owner, type, flags, alignment);
            return 0;
        }
        if (alias || (w.Current && !owner && !w.Specializing)) return type;
        do
        {
            Id key = DeclaredName(w);
            Id declared = Dimensions(w, type);
            Id id = Declare(w, parent, key, owner ? Field : Global, declared, flags);
            if (owner) Member(w, owner, id, 0);
            if (Take(w, '=') || Kind(w) == '{')
            {
                w.Names[id].Init = w.Position;
                InferBound(w, declared);
                SkipValue(w);
            }
        }
        while (Take(w, ','));
        Need(w, ';');
        return 0;
    }

    auto NamespaceBody(Workspace& w, Id flags) noexcept -> void
    {
        Id parent = w.ScopeId;
        if (Kind(w) == Identifier && w.Stream[w.Position + 1].Kind == '=')
        {
            Id key = DeclaredName(w);
            Need(w, '=');
            Id target = Qualified(w);
            if (w.Names[target].Kind != Namespace) Fail(w, "namespace alias requires a namespace");
            Id alias = Declare(w, parent, key, Namespace, 0, flags);
            w.Names[alias].Offset = w.Names[target].Offset;
            w.Names[alias].Previous = target;
            Need(w, ';');
            return;
        }
        if (Kind(w) == '{')
        {
            w.ScopeId = NewScope(w, parent);
            Use(w, parent, w.ScopeId, 0, false);
            flags = 0;
        }
        else
        {
            do
            {
                bool visible = (flags & Inline) || Eat(w, "inline");
                flags &= ~Inline;
                Id name = Name(w);
                Id id = Find(w, w.ScopeId, name);
                if (!id)
                {
                    id = Declare(w, w.ScopeId, name, Namespace, 0, flags);
                    w.Names[id].Offset = NewScope(w, w.ScopeId);
                    w.Regions[w.Names[id].Offset].Owner = name;
                }
                if (w.Names[id].Kind != Namespace) Fail(w, "namespace name collision");
                if (visible) Use(w, w.ScopeId, w.Names[id].Offset, flags, true);
                w.ScopeId = w.Names[id].Offset;
            }
            while (Take(w, Qualify));
        }
        Need(w, '{');
        Declarations(w, 0, flags);
        Need(w, '}');
        w.ScopeId = parent;
    }

    auto AssertionMessage(Workspace& w, bool display) noexcept -> void
    {
        if (Kind(w) == String)
        {
            Id start = w.Position;
            if (!UnevaluatedString(w) || !display) return;
            LiteralMessage(w, start, w.Position);
            return;
        }
        Id type = 0;
        Word value = ConstExpr(w, 2, false, &type);
        Id size = MemberNamed(w, type, "size");
        Id data = MemberNamed(w, type, "data");
        if (w.Names[size].Kind != Routine || w.Names[data].Kind != Routine ||
            w.Routines[w.Names[size].Offset].Count || w.Routines[w.Names[data].Offset].Count ||
            !CheckAccess(w, size) || !CheckAccess(w, data))
        {
            Fail(w, "assertion message requires size() and data()");
            return;
        }
        Word count = ConstInvoke(w, size, nullptr, 0, value);
        Word address = ConstInvoke(w, data, nullptr, 0, value);
        Id text = StaticTarget(w, address);
        const auto& object = w.StaticObjects[text];
        Id lengthType = w.Names[size].TypeId;
        if (lengthType < Boolean || lengthType > ULong || w.Names[data].TypeId != PointerTo(w, Char) ||
            !text || object.TypeId != Char || count > object.Count)
        {
            Fail(w, "invalid constant assertion message");
            return;
        }
        if (display) MessageText(w, object.First, static_cast<Id>(count));
    }

    auto StaticAssertion(Workspace& w) noexcept -> void
    {
        Id keyword = w.Position - 1;
        Need(w, '(');
        bool passed = ConstCondition(w);
        if (Take(w, ',')) AssertionMessage(w, !passed);
        Need(w, ')');
        Need(w, ';');
        if (!passed && !w.Status)
        {
            Fail(w, "static assertion failed");
            w.LineToken = keyword;
        }
    }

    // An explicit instantiation names a specialization in the surrounding
    // namespace. It must not add a second, non-template overload there.
    auto ExplicitInstantiation(Workspace& w, bool external) noexcept -> void
    {
        if (Eat(w, "class") || Eat(w, "struct"))
        {
            Id record = TypeName(w);
            if (!record || !w.Shapes[record].Generic)
                Fail(w, "expected class template specialization");
            else if (!external) Complete(w, record);
            Need(w, ';');
            return;
        }
        Id result = TypeName(w);
        Id symbol = Qualified(w);
        if (!result || w.Names[symbol].Kind != GenericFunction)
        {
            Fail(w, "expected function template to instantiate");
            return;
        }
        Id target = Kind(w) == '<' ? Specialize(w, symbol) : 0;
        Function signature{};
        Parameters(w, signature);
        Eat(w, "noexcept");
        Need(w, ';');
        if (w.Status) return;
        if (!target)
        {
            Id types[ArgumentLimit]{};
            for (Id i = 0; i < signature.Count; ++i)
                types[i] = w.Arguments[signature.First + i].TypeId;
            target = ConstDeduce(w, symbol, types, signature.Count);
        }
        const auto& entity = w.Names[target];
        if (entity.Kind != Routine || entity.TypeId != result)
        {
            Fail(w, "incompatible template instantiation");
            return;
        }
        auto& fn = w.Routines[entity.Offset];
        Id i = 0;
        if (fn.Count == signature.Count)
            while (i < fn.Count && SameParameter(w, w.Arguments[fn.First + i],
                w.Arguments[signature.First + i])) ++i;
        if (i != fn.Count || i != signature.Count || ((fn.Flags ^ signature.Flags) & Variadic))
            Fail(w, "incompatible template parameter list");
        else if (fn.ExplicitDefinition) Fail(w, "duplicate template instantiation");
        else if (external) fn.ExplicitDeclaration = true;
        else if (!fn.Body) Fail(w, "template instantiation needs a definition");
        else fn.ExplicitDefinition = true;
    }

    auto Declarations(Workspace& w, Id owner, Id flags) noexcept -> void
    {
        Id access = owner && (w.Shapes[owner].Flags & NonPublic) ? PrivateMember : 0;
        while (Kind(w) && Kind(w) != '}')
        {
            if (Take(w, ';')) continue;
            if (owner && (Eat(w, "public") || Eat(w, "private") || Eat(w, "protected")))
            {
                access = Is(w, w.Position - 1, "public") ? 0 :
                    Is(w, w.Position - 1, "protected") ? ProtectedMember : PrivateMember;
                if (access) w.Shapes[owner].Flags |= NonPublic;
                Need(w, ':');
                continue;
            }
            if (At(w, "consteval") && w.Stream[w.Position + 1].Kind == '{')
            {
                ++w.Position;
                Word result = 0;
                Id fuel = 1000000;
                if (ConstBlock(w, result, fuel)) Fail(w, "return in consteval block");
                continue;
            }
            auto& file = w.Files[w.File];
            if (file.Named && At(w, "module") && w.Stream[w.Position + 1].Kind == ':')
            {
                w.Position += 2;
                if (owner || w.ScopeId != 1 || file.PrivateFragment || file.Stem + 4 != file.Length ||
                    !Eat(w, "private") || !Need(w, ';'))
                {
                    Fail(w, "invalid private module fragment");
                    return;
                }
                file.PrivateFragment = true;
                continue;
            }
            if (file.Primary && At(w, "export"))
            {
                Fail(w, "cannot export from a module implementation");
                return;
            }
            if (file.PrivateFragment && At(w, "export"))
            {
                Fail(w, "cannot export from a private module fragment");
                return;
            }
            Id modifiers = flags;
            Id alignment = 0;
            Word annotations = 0;
            bool attribute = Kind(w) == '[' && w.Stream[w.Position + 1].Kind == '[';
            Decorators(w, modifiers, alignment, &annotations);
            if (attribute && Take(w, ';')) continue;
            Id first = w.Symbols + 1;
            if (Eat(w, "template"))
            {
                if (!owner && Kind(w) != '<') ExplicitInstantiation(w, (modifiers & External) != 0);
                else Template(w, owner, modifiers);
            }
            else if (Eat(w, "__luna_consteval_context"))
            {
                Need(w, '{');
                Declarations(w, owner, modifiers | Immediate);
                Need(w, '}');
            }
            else if (Eat(w, "namespace")) NamespaceBody(w, modifiers);
            else if (Eat(w, "enum")) Enumeration(w, modifiers);
            else if (At(w, "struct") || At(w, "class") || At(w, "union"))
                Record(w, modifiers, alignment);
            else if (owner && Eat(w, "friend"))
            {
                if (Kind(w) == Identifier && w.Stream[w.Position + 1].Kind == Dots)
                {
                    Id id = Lookup(w, w.ScopeId, Name(w));
                    const auto& binding = w.Names[id];
                    if (binding.Kind != PackArgument || !binding.Member)
                    {
                        Fail(w, "expected a friend type pack");
                        return;
                    }
                    const auto& inst = w.Instances[binding.Member];
                    const auto& pattern = w.Patterns[inst.PatternId];
                    if (pattern.Types[pattern.Pack - 1]) Fail(w, "expected a friend type pack");
                    for (Id i = 0; i < binding.Value && !w.Status; ++i)
                        GrantAccess(w, static_cast<Id>(inst.Keys[pattern.Count + i]));
                    Need(w, Dots);
                    Need(w, ';');
                }
                else if (Eat(w, "struct") || Eat(w, "class"))
                {
                    Id name = Name(w);
                    Id id = Lookup(w, w.ScopeId, name);
                    if (!id)
                    {
                        Id parent = w.Regions[w.ScopeId].Parent;
                        id = Declare(w, parent, name, Alias, NewType(w, RecordType, 0, 1), modifiers);
                    }
                    GrantAccess(w, w.Names[id].TypeId);
                    Need(w, ';');
                }
                else if (Kind(w) == Identifier && w.Stream[w.Position + 1].Kind == ';')
                {
                    Id type = TypeName(w);
                    if (!type) Fail(w, "expected a friend type");
                    GrantAccess(w, type);
                    Need(w, ';');
                }
                else
                {
                    Decorators(w, modifiers, alignment);
                    Declarators(w, 0, modifiers, alignment);
                }
            }
            else if (Eat(w, "using")) Using(w, modifiers);
            else if (!owner && Kind(w) == Identifier && w.Stream[w.Position + 1].Kind == '(' &&
                w.Stream[w.Stream[w.Position + 1].Link + 1].Kind == Arrow &&
                w.Names[Lookup(w, w.ScopeId, w.Stream[w.Position].Link)].Kind == GenericRecord)
            {
                if (w.PatternCount + 1 >= PatternLimit)
                {
                    Limit(w, "template storage exhausted");
                    return;
                }
                Id symbol = Lookup(w, w.ScopeId, Name(w));
                Id index = ++w.PatternCount;
                auto& guide = w.Patterns[index];
                guide.Arguments = w.Position;
                guide.SymbolId = symbol;
                Group(w);
                Need(w, Arrow);
                guide.Body = w.Position;
                if (w.Stream[w.Position].Link != w.Names[symbol].Name || w.Stream[w.Position + 1].Kind != '<')
                    Fail(w, "deduction guide must return its class template");
                w.Patterns[w.Names[symbol].Offset].Guide = index;
                while (Kind(w) && Kind(w) != ';') Group(w);
                Need(w, ';');
            }
            else if (Eat(w, "typedef")) Typedef(w, modifiers);
            else if (Eat(w, "static_assert")) StaticAssertion(w);
            else if ((modifiers & (External | Exported)) && Take(w, '{'))
            {
                Declarations(w, owner, modifiers);
                Need(w, '}');
            }
            else Declarators(w, owner, modifiers | access, alignment);
            if (annotations)
            {
                for (Id i = first; i <= w.Symbols; ++i)
                {
                    auto& entity = w.Names[i];
                    if (entity.Name && entity.Scope == w.ScopeId) entity.Annotations = annotations;
                }
            }
        }
    }


    auto PatternMatch(Workspace& w, Id index, Id primary, Id count, const Word* args, Word* keys,
        Id& specificity) noexcept -> bool;

    auto CheckSpecialization(Workspace& w, Id index, Id primary) noexcept -> void
    {
        const auto& pattern = w.Patterns[index];
        const auto& first = w.Patterns[primary];
        if (SameTemplateArguments(w, first, pattern))
        {
            Fail(w, "partial specialization repeats the primary template");
            return;
        }
        if (pattern.Count || !first.First || first.Pack) return;
        for (Id i = first.First; i && !w.Status; i = w.Instances[i].Next)
        {
            const auto& instance = w.Instances[i];
            if (!instance.Result) continue;
            Id type = w.Names[instance.Result].TypeId;
            bool complete = w.Shapes[type].Size != 0;
            // A by-value declaration needs the complete type even if
            // the layout pass has not yet materialized its members.
            for (Id j = 1; !complete && j < w.Symbols; ++j)
            {
                const auto& object = w.Names[j];
                if (object.TypeId == type && (object.Kind == Field ||
                    (object.Kind == Global && !(object.Flags & External)))) complete = true;
            }
            if (!complete) continue;
            Word keys[GenericLimit]{};
            Id rank = 0;
            if (PatternMatch(w, index, primary, instance.KeyCount, instance.Keys, keys, rank))
                Fail(w, "explicit specialization after instantiation");
        }
    }

    auto Template(Workspace& w, Id owner, Id flags) noexcept -> void
    {
        if (w.PatternCount + 1 >= PatternLimit)
        {
            Limit(w, "template storage exhausted");
            return;
        }
        Id index = ++w.PatternCount;
        auto& pattern = w.Patterns[index];
        pattern.Owner = owner;
        Need(w, '<');
        while (Kind(w) && Kind(w) != '>')
        {
            if (pattern.Count == GenericLimit)
            {
                Limit(w, "too many template parameters");
                return;
            }
            Id i = pattern.Count++;
            if (Eat(w, "template"))
            {
                Need(w, '<');
                Id depth = 1;
                while (Kind(w) && depth)
                {
                    if (Take(w, '<')) ++depth;
                    else if (Take(w, '>')) --depth;
                    else if (Kind(w) == ShiftRight)
                    {
                        if (depth < 2) break;
                        depth -= 2;
                        ++w.Position;
                    }
                    else Group(w);
                }
                if (depth) Need(w, '>');
                if (Eat(w, "class") || Eat(w, "typename")) pattern.Templates[i] = GenericRecord;
                else if (Eat(w, "auto")) pattern.Templates[i] = GenericValue;
                else if (Eat(w, "concept")) pattern.Templates[i] = Concept;
                else Fail(w, "expected a template template parameter");
            }
            else if (!Eat(w, "class") && !Eat(w, "typename"))
            {
                Id point = w.Position;
                Id declaration = Kind(w) == Identifier
                    ? Lookup(w, w.ScopeId, w.Stream[point].Link) : 0;
                while (declaration && w.Stream[w.Position + 1].Kind == Qualify
                    && w.Stream[w.Position + 2].Kind == Identifier)
                {
                    w.Position += 2;
                    declaration = Find(w, Region(w, declaration), w.Stream[w.Position].Link);
                }
                if (w.Names[declaration].Kind == Concept)
                {
                    ++w.Position;
                    pattern.Constraints[i] = declaration;
                    if (Take(w, '<'))
                    {
                        pattern.ConstraintArgs[i] = w.Position;
                        Id depth = 1;
                        while (Kind(w) && depth)
                        {
                            if (Take(w, '<')) ++depth;
                            else if (Take(w, '>')) --depth;
                            else if (Take(w, ShiftRight))
                            {
                                if (depth < 2) Fail(w, "invalid constrained parameter");
                                depth -= 2;
                            }
                            else Group(w);
                        }
                    }
                }
                else
                {
                    w.Position = point;
                    for (Id j = 0; j < i; ++j)
                    {
                        if (Kind(w) == Identifier && pattern.Names[j] == w.Stream[point].Link)
                        {
                            pattern.Types[i] = TypeLimit + j;
                            ++w.Position;
                            break;
                        }
                    }
                    if (!pattern.Types[i]) pattern.Types[i] = TypeName(w);
                    if (!pattern.Types[i]) Fail(w, "unknown template parameter type");
                    Id type = pattern.Types[i];
                    if (type < TypeLimit && type != Auto && type != ReflectionInfo && !StructuralType(w, type))
                        Fail(w, "non-type template parameter requires a structural type");
                    if (Kind(w) == Identifier && w.Stream[w.Position + 1].Kind == Qualify
                        && w.Stream[w.Position + 2].Kind == '*')
                    {
                        Id ownerName = Name(w);
                        for (Id j = 0; j < i; ++j)
                        {
                            if (ownerName == pattern.Names[j]) pattern.MemberOf[i] = j + 1;
                        }
                        if (!pattern.MemberOf[i]) Fail(w, "unknown member pointer owner");
                        w.Position += 2;
                    }
                }
            }
            if (Take(w, Dots))
            {
                pattern.Pack = i + 1;
                pattern.Packs[i] = true;
            }
            if (Kind(w) == Identifier)
            {
                pattern.Names[i] = DeclaredName(w);
                for (Id j = 0; j < i; ++j)
                    if (pattern.Names[j] == pattern.Names[i]) Fail(w, "duplicate template parameter");
            }
            if (Take(w, '='))
            {
                pattern.Defaults[i] = w.Position;
                Id angles = 0;
                while (Kind(w))
                {
                    if (!angles && (Kind(w) == ',' || Kind(w) == '>')) break;
                    if (Take(w, '<')) ++angles;
                    else if (Take(w, '>')) --angles;
                    else if (Kind(w) == ShiftRight)
                    {
                        if (angles == 1)
                        {
                            w.HalfAngle = w.Position;
                            break;
                        }
                        if (angles < 2) break;
                        angles -= 2;
                        ++w.Position;
                    }
                    else Group(w);
                }
            }
            if (!Take(w, ',')) break;
        }
        if (Kind(w) == ShiftRight && w.HalfAngle != w.Position) ++w.Position;
        else Need(w, '>');
        if (Eat(w, "requires"))
        {
            pattern.Requires = w.Position;
            do
            {
                Take(w, '!');
                if (Eat(w, "requires"))
                {
                    if (Kind(w) == '(') Group(w);
                    if (Kind(w) == '{') Group(w);
                    else Fail(w, "expected nested requirements body");
                }
                else if (Kind(w) == '(') Group(w);
                else
                {
                    SkipConstraintName(w);
                }
            }
            while (Take(w, Both) || Take(w, Either));
        }
        Id alignment = 0;
        Decorators(w, flags, alignment);
        pattern.Body = w.Position;
        if (flags & ClosureBody)
        {
            if (Kind(w) == '(')
            {
                pattern.Arguments = w.Position;
                Group(w);
            }
            if (!At(w, "mutable")) flags |= ReadOnly;
            while (Kind(w) && Kind(w) != '{' && Kind(w) != ';') Group(w);
            if (Kind(w) != '{')
            {
                Fail(w, "expected generic lambda body");
                return;
            }
            pattern.ClosureStart = w.Position;
            pattern.SymbolId = Declare(w, w.ScopeId, OperatorBase + '(', GenericFunction, Auto, flags);
            w.Names[pattern.SymbolId].Offset = index;
            Group(w);
            return;
        }
        if (owner && Eat(w, "friend"))
        {
            if (Eat(w, "class") || Eat(w, "struct"))
            {
                GrantTemplate(w, GenericRecord, Name(w), index);
                Need(w, ';');
                return;
            }
            pattern.Owner = 0;
            pattern.Body = w.Position;
        }
        if (Eat(w, "using"))
        {
            Id key = DeclaredName(w);
            Need(w, '=');
            pattern.SymbolId = Declare(w, w.ScopeId, key, GenericAlias, 0, flags);
            w.Names[pattern.SymbolId].Offset = index;
            while (Kind(w) && Kind(w) != ';') Group(w);
            Need(w, ';');
            return;
        }
        if (Eat(w, "concept"))
        {
            Id key = DeclaredName(w);
            Need(w, '=');
            pattern.Body = w.Position;
            pattern.SymbolId = Declare(w, w.ScopeId, key, Concept, Boolean, flags);
            w.Names[pattern.SymbolId].Offset = index;
            while (Kind(w) && Kind(w) != ';') Group(w);
            Need(w, ';');
            return;
        }
        bool record = At(w, "struct") || At(w, "class");
        Id earlier = 0;
        Id name = 0;
        if (record)
        {
            ++w.Position;
            Decorators(w, flags, alignment);
            name = Name(w);
            // The declaration can supply defaults omitted by a later
            // definition, even when the parameter names differ.
            Id prior = Find(w, w.ScopeId, name);
            while (prior && (w.Names[prior].Kind != GenericRecord ||
                w.Names[prior].Scope != w.ScopeId || w.Names[prior].Name != name ||
                w.Patterns[w.Names[prior].Offset].Partial)) prior = w.Names[prior].Next;
            earlier = w.Names[prior].Offset;
            if (prior && Kind(w) != '<')
            {
                const auto& first = w.Patterns[w.Names[prior].Offset];
                if (!first.Partial && first.Count == pattern.Count)
                {
                    for (Id i = 0; i < pattern.Count; ++i)
                    {
                        if (pattern.Defaults[i] && first.Defaults[i])
                            Fail(w, "template argument already has a default");
                        if (!pattern.Defaults[i]) pattern.Defaults[i] = first.Defaults[i];
                    }
                }
            }
            if (Kind(w) != '<')
            {
                bool defaults = false;
                for (Id i = 0; i < pattern.Count && !w.Status; ++i)
                {
                    if (pattern.Packs[i] && i + 1 != pattern.Count)
                        Fail(w, "a class template parameter pack must be last");
                    if (pattern.Defaults[i]) defaults = true;
                    else if (defaults && !pattern.Packs[i]) Fail(w, "missing template parameter default");
                }
            }
            if (Kind(w) == '<')
            {
                // Keep the partial pattern intact. Deduction operates on
                // canonical types without substituting text into its body.
                pattern.Partial = w.Position;
                while (Kind(w) && Kind(w) != '{' && Kind(w) != ';' &&
                    Kind(w) != ':' && !At(w, "final")) Group(w);
                pattern.Arguments = w.Position;
            }
            if (Kind(w) == ':' || At(w, "final"))
            {
                while (Kind(w) && Kind(w) != '{' && Kind(w) != ';')
                {
                    if (Eat(w, "requires"))
                    {
                        if (Kind(w) == '(') Group(w);
                        if (Kind(w) == '{') Group(w);
                    }
                    else Group(w);
                }
            }
            if (!pattern.Partial && Kind(w) == '{')
            {
                Id end = w.Stream[w.Position].Link;
                for (Id at = w.Position + 1; at < end; ++at)
                {
                    Id kind = w.Stream[at].Kind;
                    if (kind == '{' || kind == '[' || kind == '(') at = w.Stream[at].Link;
                    else if (kind == Identifier && w.Stream[at].Link == name &&
                        w.Stream[at + 1].Kind == '(' && w.Stream[at - 1].Kind != '~'
                        && w.Stream[at + 1].Link > at + 2)
                    {
                        pattern.Arguments = at + 1;
                        break;
                    }
                }
            }
        }
        else
        {
            while (Kind(w) && Kind(w) != '(' && Kind(w) != '{' && Kind(w) != ';'
                && Kind(w) != '=' && !At(w, "operator"))
            {
                if (Eat(w, "decltype") || Eat(w, "alignas")) Group(w);
                else ++w.Position;
            }
            if (Eat(w, "operator")) name = OperatorName(w);
            if (Kind(w) == '=' || Kind(w) == '{')
            {
                Id variable = w.Position - 1;
                if (!owner && !pattern.Count && variable >= pattern.Body + 3 &&
                    w.Stream[variable - 1].Kind == Qualify)
                {
                    // An explicit static member specialization defines an
                    // object in its class, not a new variable template.
                    w.Position = pattern.Body;
                    Declarators(w, 0, flags, alignment);
                    return;
                }
                if (w.Stream[variable].Kind == '>' || w.Stream[variable].Kind == ShiftRight)
                {
                    Id depth = 0;
                    while (variable > pattern.Body)
                    {
                        Id op = w.Stream[variable].Kind;
                        if (op == '>') ++depth;
                        else if (op == ShiftRight) depth += 2;
                        else if (op == '<' && !--depth) break;
                        --variable;
                    }
                    pattern.Partial = variable--;
                    pattern.Arguments = w.Position;
                }
                if (w.Stream[variable].Kind != Identifier) Fail(w, "invalid variable template");
                name = w.Stream[variable].Link;
                pattern.SymbolId = Declare(w, w.ScopeId, name, GenericValue, 0, flags);
                w.Names[pattern.SymbolId].Offset = index;
                while (Kind(w) && Kind(w) != ';') Group(w);
                Need(w, ';');
                return;
            }
            if (Kind(w) != '(' || (!name && w.Stream[w.Position - 1].Kind != Identifier))
            {
                Fail(w, "expected function template declarator");
                return;
            }
            if (!name) name = w.Stream[w.Position - 1].Link;
            if (owner && name == w.Regions[w.Shapes[owner].Scope].Owner)
                name = OperatorBase + '{';
            if (flags & Virtual) Fail(w, "a member function template cannot be virtual");
            pattern.Arguments = w.Position;
            Id primary = Find(w, w.ScopeId, name);
            if (!owner && w.Names[primary].Kind == GenericRecord
                && w.Stream[w.Stream[w.Position].Link + 1].Kind == Arrow)
            {
                // Deduction guides describe construction. They never hide
                // the primary class or introduce a callable function.
                Group(w);
                Need(w, Arrow);
                pattern.Body = w.Position;
                pattern.SymbolId = primary;
                w.Patterns[w.Names[primary].Offset].Guide = index;
                while (Kind(w) && Kind(w) != ';') Group(w);
                Need(w, ';');
                return;
            }
            // A trailing constraint may itself contain a requires-expression.
            // Consume its requirement body without treating it as the function.
            bool constrained = false;
            while (Kind(w) && Kind(w) != '{' && Kind(w) != ';')
            {
                if (!Eat(w, "requires")) Group(w);
                else if (!constrained) constrained = true;
                else
                {
                    if (Kind(w) == '(') Group(w);
                    if (Kind(w) == '{') Group(w);
                    else Fail(w, "expected requirements body");
                }
            }
        }
        Id symbol = Declare(w, w.ScopeId, name, record ? GenericRecord : GenericFunction, 0, flags);
        w.Names[symbol].Offset = index;
        pattern.SymbolId = symbol;
        if (record && pattern.Partial && earlier) CheckSpecialization(w, index, earlier);
        if (record && pattern.Count && Kind(w) == '{') TemplateMemberNames(w, pattern);
        if (owner && !pattern.Owner && !record) GrantTemplate(w, GenericFunction, name, index);
        if (Kind(w) == '{') Group(w);
        else if (!Take(w, ';')) Fail(w, "missing template declaration");
        if (record) Take(w, ';');
    }

    auto InstanceFor(Workspace& w, Id index, const Word* keys, Id capacity) noexcept -> Id
    {
        auto& pattern = w.Patterns[index];
        Id length = PackOffset(pattern, keys, pattern.Count);
        if (length > capacity) return Limit(w, "template argument list too long");
        for (Id id = pattern.First; id; id = w.Instances[id].Next)
        {
            const auto& item = w.Instances[id];
            if (item.KeyCount != length) continue;
            Id i = 0;
            while (i < length && keys[i] == item.Keys[i]) ++i;
            if (i == length) return id;
        }
        if (w.InstanceCount + 1 >= InstanceLimit) return Limit(w, "template instance storage exhausted");
        if (length > KeyStorage - w.UsedKeys) return Limit(w, "template key storage exhausted");
        Id instance = ++w.InstanceCount;
        auto& item = w.Instances[instance];
        item.Keys = w.ArgumentKeys + w.UsedKeys;
        item.KeyCount = length;
        w.UsedKeys += length;
        item.PatternId = index;
        item.Next = pattern.First;
        pattern.First = instance;
        for (Id i = 0; i < length; ++i) item.Keys[i] = keys[i];
        return instance;
    }

    // A specialization gets a private lexical parent containing only its
    // template arguments. Siblings never mutate each other's type bindings.
    auto Instantiate(Workspace& w, Id index, const Word* keys, bool probe, Id capacity) noexcept -> Id
    {
        Id instance = InstanceFor(w, index, keys, capacity);
        if (!instance) return 0;
        auto& item = w.Instances[instance];
        if (item.Rejected) return 0;
        if (item.Result) return item.Result;
        const auto& pattern = w.Patterns[index];
        const auto& original = w.Names[pattern.SymbolId];
        Id file = w.File;
        Id pos = w.Position;
        Id scope = w.ScopeId;
        Id active = w.Specializing;
        Id outerHalf = w.HalfAngle;
        w.HalfAngle = 0;
        Id parentInstance = w.ActiveInstance;
        w.ActiveInstance = instance;
        if (++w.Recursion > 128) return Limit(w, "template instantiation nesting too deep");
        w.Position = pattern.Body;
        w.File = original.ModuleId;
        w.ScopeId = NewScope(w, original.Scope);
        for (Id i = 0; i < pattern.Count; ++i)
        {
            Id type = pattern.Types[i];
            if (type >= TypeLimit) type = static_cast<Id>(keys[type - TypeLimit]);
            if (pattern.Packs[i])
            {
                Id arg = Declare(w, w.ScopeId, pattern.Names[i], PackArgument, type, Exported);
                w.Names[arg].Member = instance;
                w.Names[arg].Offset = PackOffset(pattern, keys, i);
                w.Names[arg].Value = keys[i];
            }
            else if (w.Shapes[type].Kind == ReferenceType)
            {
                Id target = static_cast<Id>(keys[i]);
                Id arg = Declare(w, w.ScopeId, pattern.Names[i], ObjectAlias,
                    w.Names[target].TypeId, Exported);
                w.Names[arg].Offset = target;
            }
            else if (pattern.Templates[i])
            {
                Id source = static_cast<Id>(keys[i]);
                Id bound = Declare(w, w.ScopeId, pattern.Names[i], w.Names[source].Kind,
                    w.Names[source].TypeId, Exported);
                w.Names[bound].Offset = w.Names[source].Offset;
            }
            else if (type)
            {
                BindValueKey(w, pattern.Names[i], type, keys[i], Exported);
            }
            else Declare(w, w.ScopeId, pattern.Names[i], Alias, static_cast<Id>(keys[i]), Exported);
        }
        bool allowed = true;
        for (Id i = 0; i < pattern.Count && !w.Status && allowed; ++i)
        {
            Id constraint = pattern.Constraints[i];
            if (!constraint) continue;
            Word key[GenericLimit]{};
            key[0] = keys[i];
            if (pattern.ConstraintArgs[i])
            {
                Id saved = w.Position;
                w.Position = pattern.ConstraintArgs[i];
                Id n = 1;
                do
                {
                    if (n == GenericLimit) return Limit(w, "too many constraint arguments");
                    key[n++] = TypeName(w);
                    if (!key[n - 1]) return Fail(w, "invalid constraint type");
                }
                while (Take(w, ','));
                Need(w, '>');
                w.Position = saved;
            }
            Id test = Instantiate(w, w.Names[constraint].Offset, key);
            allowed = w.Names[test].Value != 0;
        }
        if (allowed && pattern.Requires)
        {
            w.Position = pattern.Requires;
            allowed = Constraints(w);
            w.Position = pattern.Body;
        }
        if (!allowed || probe)
        {
            if (!probe && (original.Kind != GenericFunction || w.Status))
                Fail(w, "template constraint not satisfied");
            w.File = file;
            w.Position = pos;
            w.ScopeId = scope;
            w.Specializing = active;
            w.HalfAngle = outerHalf;
            w.ActiveInstance = parentInstance;
            --w.Recursion;
            return allowed ? pattern.SymbolId : 0;
        }
        w.Specializing = pattern.Partial ? pattern.Arguments : 0;
        bool guide = original.Kind == GenericRecord && original.Offset != index;
        if (guide)
        {
            Id target = TypeName(w);
            if (w.Shapes[target].Kind != RecordType) Fail(w, "invalid guide result");
            Declare(w, w.ScopeId, original.Name, Alias, target, original.Flags);
        }
        else if (original.Kind == GenericRecord) Record(w, original.Flags, 0);
        else if (original.Kind == GenericAlias)
        {
            Eat(w, "using");
            Using(w, original.Flags);
        }
        else if (original.Kind == Concept)
        {
            Word satisfied = ConstExpr(w, 2);
            Need(w, ';');
            Id value = Declare(w, w.ScopeId, original.Name, Constant, Boolean, original.Flags);
            w.Names[value].Value = satisfied;
        }
        else if (original.Kind == GenericFunction && (original.Flags & ClosureBody))
            Signature(w, pattern.Owner, original.Name, Auto, original.Flags);
        else Declarators(w, pattern.Owner, original.Flags, 0);
        Id result = item.Rejected ? 0 : Find(w, w.ScopeId, original.Name);
        if (!result && !item.Rejected) Fail(w, "invalid template instance");
        if (!guide && original.Kind == GenericRecord) w.Shapes[w.Names[result].TypeId].Generic = instance;
        item.Result = result;
        if (result && original.Kind == GenericFunction)
        {
            auto& fn = w.Routines[w.Names[result].Offset];
            fn.Origin = pattern.SymbolId;
            fn.InstanceId = instance;
        }
        w.File = file;
        w.Position = pos;
        w.ScopeId = scope;
        w.Specializing = active;
        w.HalfAngle = outerHalf;
        w.ActiveInstance = parentInstance;
        --w.Recursion;
        return result;
    }

    auto MatchNestedPack(Workspace& w, const Pattern& pattern, Word* keys, Id type, Id at) noexcept -> bool
    {
        if (type > w.Types || !w.Shapes[type].Generic) return false;
        const auto& instance = w.Instances[w.Shapes[type].Generic];
        const auto& model = w.Patterns[instance.PatternId];
        Id scope = Take(w, Qualify) ? 1 : 0;
        while (w.Position < at && !w.Status)
        {
            Id key = Name(w);
            Id id = scope ? Find(w, scope, key) : Lookup(w, w.ScopeId, key);
            scope = Region(w, id);
            if (!scope || !Take(w, Qualify)) return false;
        }
        Id name = Name(w);
        Id slot = TemplateSlot(pattern, name);
        Id nested = scope ? Find(w, scope, name) : Lookup(w, w.ScopeId, name);
        bool alias = w.Names[nested].Kind == GenericAlias;
        if (slot != pattern.Count && pattern.Templates[slot])
        {
            if (keys[slot] && keys[slot] != model.SymbolId) return false;
            keys[slot] = model.SymbolId;
        }
        else if (!alias && (!nested || name != w.Names[model.SymbolId].Name ||
                 w.Names[nested].Scope != w.Names[model.SymbolId].Scope)) return false;
        Need(w, '<');
        Id part = 0;
        Word flat[KeyLimit]{};
        Id size = FlatArguments(w, instance, flat);
        do
        {
            Id parameter = TemplateSlot(pattern, Name(w));
            if (parameter == pattern.Count) return false;
            if (pattern.Packs[parameter] && Take(w, Dots))
            {
                if (alias)
                {
                    // A variadic alias may prepend fixed arguments. Verify
                    // the alias by substituting the actual tail back into it.
                    const auto& target = w.Patterns[w.Names[nested].Offset];
                    if (target.Count != 1 || !target.Pack || !model.Pack || part) return false;
                    part = model.Pack - 1;
                    if (part > size || size - part >= KeyLimit) return false;
                    Word inputs[KeyLimit]{};
                    inputs[0] = size - part;
                    for (Id i = part; i < size; ++i) inputs[i - part + 1] = flat[i];
                    Id applied = Instantiate(w, w.Names[nested].Offset, inputs, false, KeyLimit);
                    if (!applied || w.Names[applied].TypeId != type) return false;
                }
                if (!BindPack(w, pattern, keys, parameter, flat + part, size - part)) return false;
                part = size;
                break;
            }
            if (part == size || (keys[parameter] && keys[parameter] != flat[part])) return false;
            keys[parameter] = flat[part++];
        }
        while (Take(w, ','));
        if (Kind(w) == ShiftRight) w.HalfAngle = w.Position;
        else if (!Take(w, '>')) return false;
        return part == size;
    }

    auto PatternMatch(Workspace& w, Id index, Id primary, Id count, const Word* args, Word* keys,
        Id& specificity) noexcept -> bool
    {
        const auto& pattern = w.Patterns[index];
        const auto& original = w.Names[pattern.SymbolId];
        Id file = w.File;
        Id scope = w.ScopeId;
        Id pos = w.Position;
        Id savedHalf = w.HalfAngle;
        w.HalfAngle = 0;
        w.Position = pattern.Partial + 1;
        w.File = original.ModuleId;
        w.ScopeId = original.Scope;
        bool valid = true;
        for (Id i = 0; i < count && valid && !w.Status; ++i)
        {
            if (i && !Take(w, ','))
            {
                if (w.Patterns[primary].Defaults[i] && Kind(w) == '>') break;
                valid = false;
                break;
            }
            Id type = static_cast<Id>(args[i]);
            if (Kind(w) == Literal || At(w, "true") || At(w, "false"))
            {
                ++specificity;
                valid = ConstAtom(w) == args[i];
                continue;
            }
            // An unrelated qualified specialization must be discarded
            // before attempting to substitute its dependent arguments.
            if (Kind(w) == Identifier && w.Stream[w.Position + 1].Kind == Qualify)
            {
                Id at = w.Position;
                Id scope = w.ScopeId;
                Id target = 0;
                while (w.Stream[at].Kind == Identifier)
                {
                    target = at == w.Position ? Lookup(w, scope, w.Stream[at].Link) :
                                                Find(w, scope, w.Stream[at].Link);
                    if (w.Stream[at + 1].Kind != Qualify) break;
                    scope = Region(w, target);
                    if (!scope) break;
                    at += 2;
                }
                if (w.Stream[at + 1].Kind == '<' && w.Names[target].Kind == GenericRecord)
                {
                    Id record = type <= w.Types ? w.Shapes[type].Declaration : 0;
                    if (!record || w.Names[record].Name != w.Names[target].Name)
                    {
                        valid = false;
                        break;
                    }
                }
            }
            Id packed = PackedPattern(w);
            if (packed)
            {
                ++specificity;
                valid = MatchNestedPack(w, pattern, keys, type, packed);
                continue;
            }
            Id start = w.Position;
            Id leading = Qualifiers(w);
            Id slot = TemplateSlot(pattern, w.Stream[w.Position].Link);
            if (slot == pattern.Count)
            {
                w.Position = start;
                ++specificity;
                const auto& parameters = w.Patterns[primary];
                Id actual = parameters.Pack && i >= parameters.Pack ? parameters.Pack - 1 : i;
                if (actual < parameters.Count && parameters.Types[actual])
                {
                    valid = ConstExpr(w, 2, true) == args[i];
                    continue;
                }
                if (Kind(w) == Identifier && w.Stream[w.Position + 1].Kind == '<' &&
                    w.Stream[w.Position + 3].Kind == ',')
                {
                    Id nested = Lookup(w, w.ScopeId, Name(w));
                    Id instance = w.Shapes[type].Generic;
                    if (!instance || w.Names[nested].Kind != GenericRecord ||
                        w.Names[w.Shapes[type].Declaration].Name != w.Names[nested].Name)
                    {
                        valid = false;
                        break;
                    }
                    const auto& actual = w.Instances[instance];
                    const auto& originalTemplate = w.Patterns[actual.PatternId];
                    Need(w, '<');
                    Id part = 0;
                    do
                    {
                        if (part >= originalTemplate.Count)
                        {
                            valid = false;
                            break;
                        }
                        Id parameter = 0;
                        while (parameter < pattern.Count &&
                            pattern.Names[parameter] != w.Stream[w.Position].Link) ++parameter;
                        if (parameter < pattern.Count)
                        {
                            keys[parameter] = actual.Keys[part];
                            ++w.Position;
                        }
                        else
                        {
                            Word concrete = originalTemplate.Types[part] ?
                                ConstExpr(w, 2, true) : TypeName(w);
                            if (concrete != actual.Keys[part]) valid = false;
                            ++specificity;
                        }
                        ++part;
                    }
                    while (valid && Take(w, ',') && !w.Status);
                    if (!valid) break;
                    if (Kind(w) == ShiftRight) w.HalfAngle = w.Position;
                    else Need(w, '>');
                    continue;
                }
                if (Kind(w) == Identifier && w.Stream[w.Position + 1].Kind == '<' &&
                    w.Stream[w.Position + 2].Kind == Identifier &&
                    (w.Stream[w.Position + 3].Kind == ShiftRight || w.Stream[w.Position + 3].Kind == '>'))
                {
                    Id nested = Lookup(w, w.ScopeId, w.Stream[w.Position].Link);
                    Id argument = w.Stream[w.Position + 2].Link;
                    Id generic = w.Shapes[type].Generic;
                    if (!generic || !TemplateName(w.Names[nested].Kind))
                    {
                        valid = false;
                        break;
                    }
                    const auto& actual = w.Instances[generic];
                    const auto& model = w.Patterns[w.Names[nested].Offset];
                    const auto& source = w.Patterns[actual.PatternId];
                    Id target = 0;
                    while (target < pattern.Count && pattern.Names[target] != argument) ++target;
                    if (target == pattern.Count || model.Count != 1)
                    {
                        valid = false;
                        break;
                    }
                    Id from = 0;
                    if (w.Names[nested].Kind == GenericAlias)
                    {
                        // Invert a simple alias by locating its argument in
                        // the underlying specialization, then substitute to
                        // verify the fixed arguments too.
                        Id cursor = model.Body;
                        while (w.Stream[cursor].Kind && w.Stream[cursor].Kind != ';' &&
                            w.Stream[cursor].Kind != '<') ++cursor;
                        if (w.Stream[cursor].Kind != '<' ||
                            w.Stream[cursor - 1].Link != w.Names[source.SymbolId].Name)
                        {
                            valid = false;
                            break;
                        }
                        ++cursor;
                        while (w.Stream[cursor].Kind && w.Stream[cursor].Kind != ';' &&
                            w.Stream[cursor].Link != model.Names[0])
                        {
                            if (w.Stream[cursor].Kind == ',') ++from;
                            ++cursor;
                        }
                    }
                    else if (w.Names[source.SymbolId].Name != w.Names[nested].Name)
                    {
                        valid = false;
                        break;
                    }
                    if (from >= source.Count)
                    {
                        valid = false;
                        break;
                    }
                    Word values[GenericLimit]{};
                    values[0] = actual.Keys[from];
                    Id check = Instantiate(w, w.Names[nested].Offset, values);
                    valid = w.Names[check].TypeId == type;
                    keys[target] = values[0];
                    w.Position += 3;
                    if (Kind(w) == ShiftRight) w.HalfAngle = w.Position;
                    else Need(w, '>');
                    continue;
                }
                // The remaining type may depend on an argument deduced
                // earlier in this partial specialization, e.g. void_t<T&>.
                Id outer = w.ScopeId;
                if (i)
                {
                    w.ScopeId = NewScope(w, outer);
                    for (Id j = 0; j < pattern.Count; ++j)
                    {
                        if (!keys[j] || !pattern.Names[j] || pattern.Types[j] || j + 1 == pattern.Pack) continue;
                        Declare(w, w.ScopeId, pattern.Names[j], Alias, static_cast<Id>(keys[j]), 0);
                    }
                }
                ++w.Substituting;
                Id concrete = TypeName(w, true);
                --w.Substituting;
                w.ScopeId = outer;
                if (Take(w, '['))
                {
                    Id extent = Name(w);
                    Need(w, ']');
                    if (w.Shapes[type].Kind != ArrayType) valid = false;
                    for (Id j = 0; j < pattern.Count; ++j)
                        if (pattern.Names[j] == extent) keys[j] = w.Shapes[type].Count;
                    type = w.Shapes[type].Base;
                }
                valid = valid && concrete && concrete == type;
                continue;
            }
            ++w.Position;
            if (Kind(w) == '(')
            {
                // Match a function specialization R(Args...) and bind its
                // argument pack, independently of cv and noexcept qualifiers.
                if (type > w.Types || w.Shapes[type].Kind != FunctionType || !pattern.Pack ||
                    w.Stream[w.Position + 1].Link != pattern.Names[pattern.Pack - 1] ||
                    w.Stream[w.Position + 2].Kind != Dots || w.Stream[w.Position + 3].Kind != ')')
                {
                    valid = false;
                    break;
                }
                w.Position += 4;
                const auto& signature = w.Routines[w.Shapes[type].Count];
                Id flags = Eat(w, "const") ? ReadOnly : 0;
                if (Eat(w, "noexcept")) flags |= NoThrow;
                if ((signature.Flags & (ReadOnly | NoThrow)) != flags ||
                    signature.Count > GenericLimit - pattern.Count)
                {
                    valid = false;
                    break;
                }
                keys[slot] = w.Shapes[type].Base;
                keys[pattern.Pack - 1] = signature.Count;
                for (Id j = 0; j < signature.Count; ++j)
                    keys[pattern.Count + j] = w.Arguments[signature.First + j].TypeId;
                ++specificity;
                continue;
            }
            if (pattern.Packs[slot] && Take(w, Dots))
            {
                valid = BindPack(w, pattern, keys, slot, args + i, count - i);
                break;
            }
            Id cv = leading | Qualifiers(w);
            if (Take(w, '['))
            {
                ++specificity;
                Id extent = Kind(w) == Identifier ? Name(w) : 0;
                Need(w, ']');
                if (!extent && w.Shapes[type].Count) valid = false;
                if (w.Shapes[type].Kind != ArrayType)
                {
                    valid = false;
                    break;
                }
                for (Id j = 0; j < pattern.Count; ++j)
                {
                    if (pattern.Names[j] == extent) keys[j] = w.Shapes[type].Count;
                }
                type = w.Shapes[type].Base;
            }
            else if (Take(w, '*'))
            {
                ++specificity;
                Id pointerCv = Qualifiers(w);
                if (w.Shapes[type].Kind != PointerType || pointerCv != w.Shapes[type].Cv) valid = false;
                type = w.Shapes[type].Base;
            }
            else if (Take(w, '&') || Take(w, Both))
            {
                bool moving = w.Stream[w.Position - 1].Kind == Both;
                if (w.Shapes[type].Kind != ReferenceType || RValueReference(w, type) != moving) valid = false;
                type = w.Shapes[type].Base;
            }
            if (cv)
            {
                if (type > w.Types || (w.Shapes[type].Cv & cv) != cv)
                {
                    valid = false;
                    break;
                }
                ++specificity;
                type = WithQualifiers(w, Unqualified(w, type), w.Shapes[type].Cv & ~cv);
            }
            if (keys[slot] && keys[slot] != type) valid = false;
            keys[slot] = type;
        }
        if (valid && pattern.Pack && Take(w, ','))
        {
            valid = Kind(w) == Identifier &&
                w.Stream[w.Position].Link == pattern.Names[pattern.Pack - 1];
            if (valid)
            {
                ++w.Position;
                valid = Take(w, Dots);
            }
        }
        valid = valid && Kind(w) == '>';
        if (valid && pattern.Requires)
        {
            // Unsatisfied constraints remove this specialization before
            // ranking. Do not instantiate its class body during the probe.
            valid = Instantiate(w, index, keys, true, KeyLimit) != 0;
            if (valid) ++specificity;
        }
        for (Id i = 0; i < pattern.Count && valid && !w.Status; ++i)
        {
            if (!pattern.Constraints[i]) continue;
            Word bound[GenericLimit]{};
            bound[0] = keys[i];
            Id conceptId = Instantiate(w, w.Names[pattern.Constraints[i]].Offset, bound);
            valid = w.Names[conceptId].Value != 0;
        }
        w.Position = pos;
        w.ScopeId = scope;
        w.File = file;
        w.HalfAngle = savedHalf;
        return valid;
    }

    auto ReflectedKey(Workspace& w, const Pattern& pattern, Id slot, Id info, Word& key) noexcept -> bool
    {
        if (pattern.Templates[slot])
        {
            Id id = ReflectedSymbol(w, info);
            if (!TemplateMatches(pattern.Templates[slot], w.Names[id].Kind)) return false;
            key = id;
        }
        else if (pattern.Types[slot])
        {
            Id id = ReflectedValue(w, info);
            if (!id) return false;
            Id target = pattern.Types[slot];
            const auto& value = w.Names[id];
            if (target != Auto && target < TypeLimit && target != value.TypeId) return false;
            key = target == Auto ? info : value.Value;
        }
        else
        {
            key = ReflectedType(w, info);
            if (!key) return false;
        }
        return true;
    }

    auto ReadSpecialization(Workspace& w, Id symbol, Id supplied, const ReflectedArguments* reflected,
        SpecializationFrame& frame) noexcept -> Id
    {
        const auto& entry = w.Names[symbol];
        Id index = 0;
        for (Id id = symbol; id; id = w.Names[id].Next)
        {
            const auto& item = w.Names[id];
            if (item.Name != entry.Name || item.Scope != entry.Scope || item.Kind != entry.Kind) continue;
            if (!w.Patterns[item.Offset].Partial)
            {
                index = item.Offset;
                break;
            }
        }
        if (!index) return Fail(w, "missing primary template");
        const auto& pattern = w.Patterns[index];
        Word* keys = frame.Keys;
        for (Id i = 0; i < pattern.Count; ++i) keys[i] = 0;
        bool probe = reflected && reflected->Probe;
        if (!reflected) Need(w, '<');
        else if (reflected->Count > pattern.Count && !pattern.Pack)
            return probe ? 0 : Fail(w, "too many template arguments");
        for (Id i = 0; i < pattern.Count && !w.Status; ++i)
        {
            if (reflected && pattern.Pack == i + 1 && (!supplied || reflected->Count > i))
            {
                Id length = reflected->Count > i ? reflected->Count - i : 0;
                if (pattern.Count + length > KeyLimit) return Limit(w, "template argument pack too large");
                keys[i] = length;
                for (Id j = 0; j < length; ++j)
                    if (!ReflectedKey(w, pattern, i, reflected->Values[i + j], keys[pattern.Count + j]))
                        return probe ? 0 : Fail(w, "invalid reflected pack element");
                break;
            }
            if (reflected && i < reflected->Count)
            {
                if (!ReflectedKey(w, pattern, i, reflected->Values[i], keys[i]))
                    return probe ? 0 : Fail(w, "invalid reflected template argument");
                continue;
            }
            if (pattern.Pack == i + 1)
            {
                Id n = 0;
                bool separator = i != 0;
                while (!reflected && Kind(w) && Kind(w) != '>' && Kind(w) != ShiftRight && !w.Status)
                {
                    if (separator) Need(w, ',');
                    separator = true;
                    Id expansion = ArgumentExpansion(w);
                    Id marker = Kind(w) == Identifier
                        ? Lookup(w, w.ScopeId, w.Stream[w.Position].Link) : 0;
                    if (expansion && expansion != w.Position + 1)
                    {
                        Id start = w.Position;
                        Id pack = PackIn(w, start, expansion);
                        Id saved = w.Expansion;
                        Id half = w.HalfAngle;
                        for (Id j = 0; j < w.Names[pack].Value && !w.Status; ++j)
                        {
                            if (pattern.Count + n >= KeyLimit)
                                return Limit(w, "template argument pack too large");
                            w.Expansion = j + 1;
                            w.Position = start;
                            w.HalfAngle = half;
                            Word value = pattern.Types[i] ? ValueKey(w, pattern.Types[i]) : TypeName(w, true);
                            if (w.Position != expansion || (!value && !pattern.Types[i]))
                                return Fail(w, "invalid expanded template argument");
                            keys[pattern.Count + n++] = value;
                        }
                        w.Expansion = saved;
                        w.Position = expansion + 1;
                    }
                    else if (!pattern.Types[i] && At(w, "typename") && w.Substituting)
                    {
                        // An absent dependent member is a failed match in
                        // an immediate context (e.g. void_t<typename T::x>).
                        if (pattern.Count + n >= KeyLimit)
                            return Limit(w, "template argument pack too large");
                        Id member = TypeName(w, true);
                        if (!member) return 0;
                        keys[pattern.Count + n++] = member;
                    }
                    else if (w.Names[marker].Kind == PackArgument &&
                        w.Stream[w.Position + 1].Kind == Dots)
                    {
                        w.Position += 2;
                        const auto& parent = w.Instances[w.Names[marker].Member];
                        Id offset = w.Names[marker].Offset;
                        for (Id j = 0; j < w.Names[marker].Value; ++j)
                        {
                            if (pattern.Count + n >= KeyLimit)
                                return Limit(w, "template argument pack too large");
                            keys[pattern.Count + n++] = parent.Keys[offset + j];
                        }
                    }
                    else
                    {
                        if (pattern.Count + n >= KeyLimit)
                            return Limit(w, "template argument pack too large");
                        Word value = pattern.Templates[i] ? Qualified(w)
                            : pattern.Types[i] ? ValueKey(w, pattern.Types[i]) : TypeName(w);
                        if (pattern.Templates[i] &&
                            !TemplateMatches(pattern.Templates[i], w.Names[static_cast<Id>(value)].Kind))
                            return Fail(w, "incompatible template pack argument");
                        if (!pattern.Types[i] && !pattern.Templates[i] && !value)
                            return Fail(w, "expected a pack type");
                        keys[pattern.Count + n++] = value;
                        if (!pattern.Types[i] && Kind(w) == '(')
                            keys[pattern.Count + n - 1] = SignatureType(w, static_cast<Id>(value));
                    }
                }
                if (!n && supplied && pattern.Arguments)
                {
                    Id at = pattern.Arguments + 1;
                    Id end = w.Stream[pattern.Arguments].Link;
                    while (at < end && w.Stream[at].Link != pattern.Names[i])
                    {
                        if (w.Stream[at].Kind == ',') supplied = w.Tree[supplied].Next;
                        ++at;
                    }
                    if (supplied && at < end && w.Stream[at - 1].Kind == '<' &&
                        w.Stream[at + 1].Kind == Dots)
                    {
                        // In f<I>(Tuple<T...>&) the actual tuple supplies
                        // its elements, not a single argument of tuple type.
                        Id actual = Decay(w, w.Tree[supplied].TypeId);
                        Id instance = w.Shapes[actual].Generic;
                        const auto& applied = w.Instances[instance];
                        const auto& model = w.Patterns[applied.PatternId];
                        if (!model.Pack) return Fail(w, "expected a variadic specialization");
                        Id start = PackOffset(model, applied.Keys, model.Pack - 1);
                        n = static_cast<Id>(applied.Keys[model.Pack - 1]);
                        if (n + pattern.Count > KeyLimit) return Limit(w, "too many inferred template arguments");
                        for (Id j = 0; j < n; ++j) keys[pattern.Count + j] = applied.Keys[start + j];
                        supplied = 0;
                    }
                    while (at < end && supplied)
                    {
                        if (pattern.Count + n >= KeyLimit)
                            return Limit(w, "too many inferred template arguments");
                        Id item = w.Tree[supplied].TypeId;
                        if (w.Stream[at + 1].Kind == Both && Stable(w, supplied))
                            item = ReferenceTo(w, item);
                        keys[pattern.Count + n++] = item;
                        supplied = w.Tree[supplied].Next;
                    }
                }
                keys[i] = n;
                break;
            }
            bool omitted = reflected || Kind(w) == '>' || Kind(w) == ShiftRight;
            Id pos = w.Position;
            Id scope = w.ScopeId;
            Id module = w.File;
            Id half = w.HalfAngle;
            if (omitted)
            {
                if (!pattern.Defaults[i] && supplied && pattern.Arguments)
                {
                    Id arg = supplied;
                    Id posArg = pattern.Arguments + 1;
                    Id endArg = w.Stream[pattern.Arguments].Link;
                    Id depth = 0;
                    Id nested = 0;
                    while (arg && posArg < endArg && w.Stream[posArg].Link != pattern.Names[i])
                    {
                        Id op = w.Stream[posArg].Kind;
                        if (op == '<' && !depth++) nested = posArg - 1;
                        if (op == '>' && depth) --depth;
                        if (op == ShiftRight && depth >= 2) depth -= 2;
                        if (op == ',' && !depth) arg = w.Tree[arg].Next;
                        ++posArg;
                    }
                    if (arg && posArg < endArg)
                    {
                        if (depth == 1)
                        {
                            Id actual = Plain(w, w.Tree[arg].TypeId);
                            Complete(w, actual);
                            Id matches = 0;
                            keys[i] = BaseArgument(w, actual, nested, pattern, keys, i, matches);
                            if (matches != 1) return 0;
                            continue;
                        }
                        keys[i] = w.Tree[arg].TypeId;
                        if (w.Stream[posArg + 1].Kind == Both && Stable(w, arg))
                            keys[i] = ReferenceTo(w, w.Tree[arg].TypeId);
                        if (w.Stream[posArg + 1].Kind == '*')
                            keys[i] = w.Shapes[Decay(w, static_cast<Id>(keys[i]))].Base;
                        if (keys[i]) continue;
                    }
                }
                if (!pattern.Defaults[i]) return probe ? 0 : Fail(w, "missing template argument");
                // Default arguments are resolved at the declaration and
                // can depend on arguments which precede them.
                const auto& generic = w.Names[pattern.SymbolId];
                w.ScopeId = NewScope(w, generic.Scope);
                w.File = generic.ModuleId;
                w.HalfAngle = 0;
                for (Id j = 0; j < i; ++j)
                {
                    Id type = pattern.Types[j];
                    if (type >= TypeLimit) type = static_cast<Id>(keys[type - TypeLimit]);
                    if (pattern.Templates[j])
                    {
                        Id source = static_cast<Id>(keys[j]);
                        Id bound = Declare(w, w.ScopeId, pattern.Names[j], w.Names[source].Kind,
                            w.Names[source].TypeId, 0);
                        w.Names[bound].Offset = w.Names[source].Offset;
                    }
                    else if (!type) Declare(w, w.ScopeId, pattern.Names[j], Alias,
                        static_cast<Id>(keys[j]), 0);
                    else
                    {
                        BindValueKey(w, pattern.Names[j], type, keys[j]);
                    }
                }
                w.Position = pattern.Defaults[i];
            }
            else if (i) Need(w, ',');
            if (pattern.Types[i] < TypeLimit && w.Shapes[pattern.Types[i]].Kind == ReferenceType)
            {
                Id target = Qualified(w);
                if (w.Names[target].Kind != Global && w.Names[target].Kind != Constant)
                    return Fail(w, "reference argument must name a static object");
                keys[i] = target;
            }
            else if (pattern.Templates[i])
            {
                keys[i] = Qualified(w);
                if (!keys[i] || !TemplateMatches(pattern.Templates[i], w.Names[static_cast<Id>(keys[i])].Kind))
                    return Fail(w, "invalid template template argument");
            }
            else if (pattern.Types[i]) keys[i] = ValueKey(w, pattern.Types[i]);
            else
            {
                keys[i] = TypeName(w, true);
                if (!keys[i]) return Fail(w, "invalid type argument");
                if (Kind(w) == '(') keys[i] = SignatureType(w, static_cast<Id>(keys[i]));
            }
            if (omitted)
            {
                w.Position = pos;
                w.ScopeId = scope;
                w.File = module;
                w.HalfAngle = half;
            }
        }
        // A trailing empty expansion does not supply an argument, even
        // when the destination template has only fixed parameters.
        while (!reflected && Kind(w) == ',' && w.Stream[w.Position + 1].Kind == Identifier &&
               w.Stream[w.Position + 2].Kind == Dots && w.Stream[w.Position + 3].Kind != '[')
        {
            Id pack = Lookup(w, w.ScopeId, w.Stream[w.Position + 1].Link);
            if (w.Names[pack].Kind != PackArgument || w.Names[pack].Value) break;
            w.Position += 3;
        }
        if (!reflected)
        {
            if (Kind(w) == ShiftRight) w.HalfAngle = w.Position;
            else if (!Need(w, '>')) return 0;
        }
        Id best = 0;
        Id rank = 0;
        Word* selected = frame.Selected;
        // A dependent alias may be defined in a lower-level module.
        // Include partial specializations exported with an argument type.
        Id bucket = w.Buckets[Hash(entry.Scope, entry.Name)];
        for (Id id = bucket; id; id = w.Names[id].Next)
        {
            const auto& item = w.Names[id];
            if (item.Name != entry.Name || item.Scope != entry.Scope || item.Kind != entry.Kind
                || !w.Patterns[item.Offset].Partial) continue;
            if (id > symbol && !Visible(w, id))
            {
                bool associated = false;
                for (Id j = 0; j < pattern.Count && !associated; ++j)
                {
                    if (pattern.Types[j] || pattern.Templates[j] || pattern.Packs[j] || keys[j] > w.Types) continue;
                    Id declaration = w.Shapes[Unqualified(w, static_cast<Id>(keys[j]))].Declaration;
                    if (declaration && w.Names[declaration].ModuleId == item.ModuleId &&
                        (item.Flags & Exported)) associated = true;
                }
                if (!associated) continue;
            }
            Word* deduced = frame.Deduced;
            Word* flat = frame.Flat;
            for (Id j = 0; j < w.Patterns[item.Offset].Count; ++j) deduced[j] = 0;
            Id count = pattern.Count;
            for (Id j = 0; j < count; ++j) flat[j] = keys[j];
            if (pattern.Pack)
            {
                Id length = static_cast<Id>(keys[pattern.Pack - 1]);
                for (Id j = 0; j < length; ++j)
                    flat[pattern.Pack - 1 + j] = keys[pattern.Count + j];
                count = pattern.Count - 1 + length;
            }
            Id specificity = 0;
            if (PatternMatch(w, item.Offset, index, count, flat, deduced, specificity)
                && (!best || specificity > rank ||
                    (specificity == rank && w.Patterns[best].Pack && !w.Patterns[item.Offset].Pack)))
            {
                best = item.Offset;
                rank = specificity;
                const auto& match = w.Patterns[best];
                Id length = PackOffset(match, deduced, match.Count);
                if (length > KeyLimit) return Limit(w, "template argument list too long");
                for (Id j = 0; j < length; ++j) selected[j] = deduced[j];
            }
        }
        if (best) return Instantiate(w, best, selected, probe, KeyLimit);
        return Instantiate(w, index, keys, probe, KeyLimit);
    }

    auto Specialize(Workspace& w, Id symbol, Id supplied, const ReflectedArguments* reflected) noexcept -> Id
    {
        if (w.SpecializationDepth == SpecializationLimit) return Limit(w, "template argument nesting too deep");
        auto& frame = w.Specializations[w.SpecializationDepth++];
        Id result = ReadSpecialization(w, symbol, supplied, reflected, frame);
        --w.SpecializationDepth;
        return result;
    }

    auto ObjectMethod(Workspace& w, Id type, Id id) noexcept -> Id
    {
        if (w.Names[id].Kind != GenericFunction) return id;
        const auto& pattern = w.Patterns[w.Names[id].Offset];
        if (!pattern.Owner || pattern.Count != 1 || !Is(w, pattern.Arguments + 1, "this"))
            return id;
        Word keys[GenericLimit]{};
        keys[0] = type;
        return Instantiate(w, w.Names[id].Offset, keys);
    }

    auto RequiredCall(Workspace& w, Id type, Id symbol, bool* safe) noexcept -> Id
    {
        Id name = w.Names[symbol].Name;
        if (!symbol)
        {
            name = Name(w);
            Complete(w, type);
            symbol = Find(w, w.Shapes[type].Scope, name);
            if (!symbol && Kind(w) == '(')
            {
                // Failed lookup makes the requirement false. The arguments
                // may themselves contain an uninstantiated pack expansion.
                Group(w);
                return 0;
            }
        }
        if (Take(w, '='))
        {
            Id source = Decay(w, w.Names[Qualified(w)].TypeId);
            Id target = Plain(w, w.Names[symbol].TypeId);
            if (!source || w.Names[symbol].Kind != Field) return 0;
            if (w.Shapes[source].Kind == PointerType && w.Shapes[source].Base == VoidType &&
                target != source) return 0;
            return Constructible(w, target, &source, 1, false, false) ? target : 0;
        }
        Id choices[ArgumentLimit]{};
        Id size = 0;
        bool explicitArgs = w.Names[symbol].Kind == GenericFunction && Kind(w) == '<';
        if (explicitArgs)
        {
            Id start = w.Position;
            const auto& first = w.Patterns[w.Names[symbol].Offset];
            for (Id id = symbol; id && !w.Status; id = w.Names[id].Next)
            {
                const auto& other = w.Names[id];
                if (other.Kind != GenericFunction || other.Name != name || other.Scope != w.Names[symbol].Scope)
                    continue;
                const auto& pattern = w.Patterns[other.Offset];
                if (pattern.Count != first.Count || pattern.Pack != first.Pack) continue;
                if (size == ArgumentLimit) return Limit(w, "too many candidate functions");
                w.Position = start;
                Id match = Specialize(w, id);
                if (match) choices[size++] = match;
            }
        }
        if (Kind(w) != '(') return w.Names[symbol].TypeId;
        if (!explicitArgs) symbol = ObjectMethod(w, type, symbol);
        Id types[ArgumentLimit]{};
        Id count = 0;
        Need(w, '(');
        while (Kind(w) && Kind(w) != ')')
        {
            if (count == ArgumentLimit) return Limit(w, "too many required arguments");
            if (Eat(w, "static_cast"))
            {
                Need(w, '<');
                Id result = TypeName(w);
                Need(w, '>');
                Need(w, '(');
                Id source = w.Names[Qualified(w)].TypeId;
                Need(w, ')');
                if (Plain(w, result) != Plain(w, source) &&
                    !Constructible(w, result, &source, 1, false, false)) result = 0;
                types[count++] = Decay(w, result);
            }
            else
            {
                Id argument = RequiredSource(w);
                if (!argument) return Fail(w, "unknown required argument");
                types[count++] = Decay(w, argument);
            }
            if (!Take(w, ',')) break;
        }
        Need(w, ')');
        if (!explicitArgs && w.Names[symbol].Kind == GenericFunction)
        {
            const auto& pattern = w.Patterns[w.Names[symbol].Offset];
            if (Is(w, pattern.Arguments + 1, "this") && pattern.Count == count + 1)
            {
                Word keys[GenericLimit]{};
                keys[0] = type;
                for (Id i = 0; i < count; ++i) keys[i + 1] = types[i];
                symbol = Instantiate(w, w.Names[symbol].Offset, keys);
            }
        }
        bool generic = false;
        for (Id id = explicitArgs ? 0 : symbol; id; id = w.Names[id].Next)
        {
            const auto& item = w.Names[id];
            if (item.Name != name || item.Scope != w.Names[symbol].Scope) continue;
            if (item.Kind == GenericFunction) generic = true;
            if (item.Kind != Routine) continue;
            if (size == ArgumentLimit) return Limit(w, "too many candidate functions");
            choices[size++] = id;
        }
        Id selected = 0;
        Id score = 0xffffffffu;
        for (Id candidate = 0; candidate < size; ++candidate)
        {
            Id id = choices[candidate];
            const auto& item = w.Names[id];
            const auto& fn = w.Routines[item.Offset];
            if ((count > fn.Count && !(fn.Flags & Variadic)) ||
                (count < fn.Count && !w.Arguments[fn.First + count].Init)) continue;
            Id rank = count > fn.Count ? 1024 : 0;
            for (Id i = 0; i < count && i < fn.Count; ++i)
            {
                Id expected = Decay(w, w.Arguments[fn.First + i].TypeId);
                if (types[i] == expected) continue;
                if (types[i] >= Boolean && types[i] <= Double && expected >= Boolean && expected <= Double)
                    rank += types[i] < Int && expected == Int ? 2 : 4;
                else
                {
                    rank = 0xffffffffu;
                    break;
                }
            }
            if (rank >= score) continue;
            score = rank;
            selected = id;
        }
        if (generic && score && !w.Status)
        {
            Id deduced = ConstDeduce(w, symbol, types, count);
            if (deduced) selected = deduced;
        }
        if (!selected) return 0;
        const auto& target = w.Routines[w.Names[selected].Offset];
        if (safe && !(target.Flags & NoThrow)) *safe = false;
        if (target.Flags & Deleted) return 0;
        return w.Names[selected].TypeId;
    }

    auto RequiredSource(Workspace& w) noexcept -> Id
    {
        if (Eat(w, "declval")) return DeclvalType(w);
        if (Kind(w) == Literal || Kind(w) == Character)
        {
            Id type = 0;
            Number(w, type);
            Id literal = LiteralSuffix(w, type);
            return literal ? w.Names[literal].TypeId : type;
        }
        if (Eat(w, "true") || Eat(w, "false")) return Boolean;
        Id id = Qualified(w);
        if (w.Names[id].Kind == Alias && (Kind(w) == '{' || Kind(w) == '(')) Group(w);
        return w.Names[id].TypeId;
    }

    auto RequiredBinary(Workspace& w, Id op, Id left, Id right, bool* safe) noexcept -> Id
    {
        Id a = Underlying(w, Decay(w, left));
        Id b = Underlying(w, Decay(w, right));
        if (!a || !b || a == VoidType || b == VoidType) return 0;
        Id level = Precedence(op);
        bool compare = level == 8 || level == 9;
        if (w.Shapes[a].Kind == RecordType || w.Shapes[b].Kind == RecordType)
        {
            Id owner = w.Shapes[a].Kind == RecordType ? a : b;
            Complete(w, owner);
            Id scope = w.Shapes[owner].Scope;
            Id name = OperatorBase + op;
            for (Id count = 1; count <= 2; ++count)
            {
                if (count == 1 && owner != a) continue;
                Id region = count == 1 ? scope : w.Regions[scope].Parent;
                for (Id id = Find(w, region, name); id; id = w.Names[id].Next)
                {
                    const auto& item = w.Names[id];
                    if (item.Name != name || item.Scope != region || item.Kind != Routine) continue;
                    const auto& fn = w.Routines[item.Offset];
                    if (fn.Count != count || (fn.Flags & Deleted)) continue;
                    if (count == 2 && Unqualified(w, Decay(w, w.Arguments[fn.First].TypeId)) != a) continue;
                    if (Unqualified(w, Decay(w, w.Arguments[fn.First + count - 1].TypeId)) == b)
                    {
                        if (safe && !(fn.Flags & NoThrow)) *safe = false;
                        return item.TypeId;
                    }
                }
            }
            return 0;
        }
        bool pa = w.Shapes[a].Kind == PointerType;
        bool pb = w.Shapes[b].Kind == PointerType;
        if (pa && pb)
        {
            if (a != b) return 0;
            if (compare) return Boolean;
            return op == '-' && w.Shapes[a].Base != VoidType ? Long : 0;
        }
        if (pa || pb)
        {
            Id pointer = pa ? a : b;
            Id offset = pa ? b : a;
            if (offset > ULong || w.Shapes[pointer].Base == VoidType) return 0;
            return op == '+' || (op == '-' && pa) ? pointer : 0;
        }
        if ((a > Double && a != LongDouble) || (b > Double && b != LongDouble)) return 0;
        if (compare || op == Both || op == Either) return Boolean;
        if ((op == '%' || level == 10 || (level >= 5 && level <= 7))
            && (Floating(a) || Floating(b))) return 0;
        return Common(w, a, level == 10 ? Int : b);
    }

    auto RequiredCast(Workspace& w) noexcept -> Id
    {
        Need(w, '<');
        Id result = TypeName(w);
        Need(w, '>');
        Need(w, '(');
        Id source = RequiredSource(w);
        Need(w, ')');
        if (result == VoidType || Plain(w, source) == Plain(w, result)) return result;
        return Constructible(w, result, &source, 1, false, false) ? result : 0;
    }

    // Resolve requirement parameters without allocating runtime objects.
    // Check both argument types and the trailing return-type constraint.
    auto Requirements(Workspace& w) noexcept -> bool
    {
        Id outer = w.ScopeId;
        w.ScopeId = NewScope(w, outer);
        Function parameters{};
        if (Kind(w) == '(') Parameters(w, parameters);
        for (Id i = 0; i < parameters.Count; ++i)
        {
            const auto& arg = w.Arguments[parameters.First + i];
            Declare(w, w.ScopeId, arg.Name, Local, arg.TypeId, 0);
        }
        bool satisfied = true;
        Need(w, '{');
        while (Kind(w) && Kind(w) != '}')
        {
            if (Eat(w, "requires"))
            {
                if (!ConstExpr(w, 2)) satisfied = false;
                Need(w, ';');
                continue;
            }
            if (Eat(w, "typename"))
            {
                if (!TypeName(w))
                {
                    satisfied = false;
                    while (Kind(w) && Kind(w) != ';' && Kind(w) != '}') Group(w);
                }
                Need(w, ';');
                continue;
            }
            if (Kind(w) == Qualify && Is(w, w.Position + 1, "new"))
            {
                w.Position += 2;
                if (Kind(w) == '(') Group(w);
                Id object = TypeName(w);
                if (!Constructible(w, object, nullptr, 0, false, false)) satisfied = false;
                Need(w, ';');
                continue;
            }
            bool compound = Take(w, '{');
            bool safe = true;
            bool negate = Take(w, '!');
            bool indirect = Take(w, '*');
            bool prefix = Take(w, PlusPlus) || Take(w, MinusMinus);
            bool cast = Eat(w, "static_cast");
            bool declval = !cast && Eat(w, "declval");
            Id operand = cast || declval ? 0 : Qualified(w);
            Id source = declval ? DeclvalType(w) : w.Names[operand].TypeId;
            Id type = cast ? RequiredCast(w) : Plain(w, source);
            Id target = 0;
            if (cast)
            {
                if (Take(w, '.')) type = RequiredCall(w, Plain(w, type), 0, &safe);
            }
            else if (Take(w, '='))
            {
                target = ReferenceTo(w, type);
                Id rhs = Eat(w, "static_cast") ? RequiredCast(w) : RequiredSource(w);
                bool lvalue = !declval || (w.Shapes[source].Kind == ReferenceType &&
                    !RValueReference(w, source));
                if (!type || type == VoidType || (w.Shapes[type].Cv & 1) ||
                    (!lvalue && w.Shapes[type].Kind != RecordType) ||
                    (Plain(w, rhs) != type && !Constructible(w, type, &rhs, 1, false, false)))
                    type = 0;
                else type = target;
            }
            else if (indirect)
            {
                type = Decay(w, type);
                if (w.Shapes[type].Kind == PointerType && w.Shapes[type].Base != VoidType)
                    type = ReferenceTo(w, w.Shapes[type].Base);
                else
                {
                    Id method = Find(w, w.Shapes[type].Scope, OperatorBase + '*');
                    type = w.Names[method].TypeId;
                }
            }
            else if (prefix || Take(w, PlusPlus) || Take(w, MinusMinus))
            {
                if (w.Shapes[type].Kind != PointerType && (type < Char || type > ULong))
                    type = 0;
                else if (prefix) type = ReferenceTo(w, type);
            }
            else if (Precedence(Kind(w)) >= 5)
            {
                Id op = Kind(w);
                ++w.Position;
                type = RequiredBinary(w, op, type, RequiredSource(w), &safe);
            }
            else if (w.Names[operand].Kind == Alias && Kind(w) == '{')
            {
                Need(w, '{');
                Need(w, '}');
                if (!Constructible(w, type, nullptr, 0, false, false)) type = 0;
            }
            else if (w.Names[operand].Kind == Alias && Kind(w) == '(')
            {
                Id types[GenericLimit]{};
                if (parameters.Count > GenericLimit)
                    return Limit(w, "too many constructor requirement arguments");
                for (Id i = 0; i < parameters.Count; ++i)
                    types[i] = Plain(w, w.Arguments[parameters.First + i].TypeId);
                if (!Constructible(w, type, types, parameters.Count, false, false))
                    satisfied = false;
                Group(w);
            }
            else if (w.Names[operand].Kind == Routine && Kind(w) == '(')
                type = RequiredCall(w, 0, operand, &safe);
            else if (Kind(w) == '(' && (w.Names[operand].Kind == Local ||
                w.Names[operand].Kind == Global || w.Names[operand].Kind == Constant))
            {
                Complete(w, type);
                Id call = Find(w, w.Shapes[type].Scope, OperatorBase + '(');
                if (call) type = RequiredCall(w, type, call, &safe);
                else
                {
                    Group(w);
                    type = 0;
                }
            }
            else if (w.Names[operand].Kind == GenericFunction && Kind(w) == '(')
            {
                const auto& pattern = w.Patterns[w.Names[operand].Offset];
                Id end = w.Stream[w.Position].Link;
                ++w.Position;
                Id count = 0;
                while (w.Position < end && !w.Status)
                {
                    if (Kind(w) == '[')
                    {
                        Group(w);
                        if (Kind(w) == '(') Group(w);
                        if (Take(w, Arrow) && !TypeName(w)) satisfied = false;
                        if (Kind(w) != '{') return Fail(w, "invalid lambda requirement");
                        Group(w);
                    }
                    else if (!Qualified(w))
                        return Fail(w, "unknown argument in required call");
                    ++count;
                    if (!Take(w, ',')) break;
                }
                Need(w, ')');
                Id expected = 0;
                Id pos = pattern.Arguments + 1;
                while (pos < w.Stream[pattern.Arguments].Link)
                {
                    if (pos == pattern.Arguments + 1 || w.Stream[pos].Kind == ',') ++expected;
                    ++pos;
                }
                if (!pattern.Pack && count != expected) satisfied = false;
                type = w.Names[operand].TypeId;
                if (!type) type = Auto;
            }
            else if (Take(w, Arrow))
            {
                if (w.Shapes[type].Kind != PointerType) satisfied = false;
                type = RequiredCall(w, w.Shapes[type].Base, 0, &safe);
            }
            else if (Take(w, '.')) type = RequiredCall(w, type, 0, &safe);
            else Fail(w, "unsupported requirement expression");
            if (negate && type)
            {
                if (Constructible(w, Boolean, &type, 1, false, false)) type = Boolean;
                else type = 0;
            }
            if (!type || (target && type != target)) satisfied = false;
            if (compound) Need(w, '}');
            if (compound && Eat(w, "noexcept"))
            {
                bool required = true;
                if (Kind(w) == '(')
                {
                    if (!archives.Draft) return Fail(w, "conditional noexcept requirement needs C++29");
                    Id end = w.Stream[w.Position].Link;
                    Id start = ++w.Position;
                    bool qualified = Kind(w) == Identifier && w.Stream[start + 1].Kind == Qualify;
                    if (qualified && !Qualified(w))
                    {
                        satisfied = false;
                        w.Position = end;
                    }
                    else
                    {
                        w.Position = start;
                        required = ConstCondition(w);
                    }
                    Need(w, ')');
                }
                if (required && !safe) satisfied = false;
            }
            if (Take(w, Arrow))
            {
                Id conceptId = Lookup(w, w.ScopeId, Name(w));
                while (Take(w, Qualify)) conceptId = Find(w, Region(w, conceptId), Name(w));
                if (w.Names[conceptId].Kind != Concept) Fail(w, "unknown result concept");
                Word keys[GenericLimit]{};
                keys[0] = type;
                Id count = 1;
                if (Take(w, '<'))
                {
                    do
                    {
                        if (count == GenericLimit) return Limit(w, "too many result constraints");
                        keys[count++] = TypeName(w);
                    }
                    while (Take(w, ','));
                    if (Kind(w) == ShiftRight) w.HalfAngle = w.Position;
                    else Need(w, '>');
                }
                if (type && count == w.Patterns[w.Names[conceptId].Offset].Count && !w.Status)
                {
                    Id test = Instantiate(w, w.Names[conceptId].Offset, keys);
                    if (!w.Names[test].Value) satisfied = false;
                }
                else satisfied = false;
            }
            Need(w, ';');
        }
        Need(w, '}');
        w.ScopeId = outer;
        return satisfied;
    }

    auto Index(Workspace& w, Id first = 0) noexcept -> bool
    {
        if (!first) InitializeTypes(w);
        for (Id i = first; i < w.Sorted && !w.Status; ++i)
        {
            w.File = w.Order[i];
            w.Position = w.Files[w.File].Body;
            Declarations(w, 0, 0);
            if (!(i & 15u)) Cooperate(w);
            if (w.Position != w.Files[w.File].Last) Fail(w, "unexpected declaration boundary");
        }
        return !w.Status;
    }
}
