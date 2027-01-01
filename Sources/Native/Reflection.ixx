/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.Constants;

export namespace luna::native
{
    // Reflections are values, independent of a particular token position.
    // Zero is invalid, one denotes the global namespace. The remaining
    // ranges distinguish types from named declarations in the workspace.
    constexpr Id ReflectedName = 0x10000000;
    constexpr Id ReflectedBase = 0x20000000;
    constexpr Id ReflectedSecondary = 0x21000000;
    constexpr Id ReflectedParameter = 0x30000000;
    constexpr Id ReflectedConstant = 0x40000000;
    constexpr Id ReflectedAnnotation = 0x41000000;

    // Anonymous constant symbols carry both bits and type. Interning keeps
    // repeated reflection and template specialization identities stable.
    auto ConstantSymbol(Workspace& w, Id type, Word value) noexcept -> Id
    {
        for (Id i = w.Buckets[Hash(0, 0)]; i; i = w.Names[i].Next)
        {
            const auto& item = w.Names[i];
            if (!item.Name && !item.Scope && item.Kind == Constant && item.TypeId == type &&
                item.Value == value) return i;
        }
        Id id = Declare(w, 0, 0, Constant, type, Immediate);
        w.Names[id].Value = value;
        return id;
    }

    auto ReflectedValue(Workspace& w, Word info) noexcept -> Id
    {
        Id tag = info >= ReflectedAnnotation ? ReflectedAnnotation : ReflectedConstant;
        if (info <= tag || info - tag > w.Symbols) return 0;
        Id id = static_cast<Id>(info - tag);
        const auto& item = w.Names[id];
        return !item.Name && !item.Scope && item.Kind == Constant ? id : 0;
    }

    // A deduced non-type argument must distinguish equal bit patterns
    // of different types, including std::meta::info and ordinary integers.
    auto TypedKey(Workspace& w, Id type, Word value) noexcept -> Id
    {
        return ReflectedConstant + ConstantSymbol(w, Unqualified(w, type), value);
    }

    auto ArgumentValue(Workspace& w, Id& type, Word key) noexcept -> Word
    {
        if (type != Auto) return key;
        Id symbol = ReflectedValue(w, key);
        if (!symbol) return Fail(w, "missing type of deduced template argument");
        type = w.Names[symbol].TypeId;
        return w.Names[symbol].Value;
    }

    auto ReflectedType(Workspace& w, Word info) noexcept -> Id
    {
        if (info > 1 && info - 1 <= w.Types) return static_cast<Id>(info - 1);
        if (info > ReflectedName && info - ReflectedName <= w.Symbols)
        {
            const auto& item = w.Names[info - ReflectedName];
            if (item.Kind == Alias) return item.TypeId;
        }
        return 0;
    }

    auto ReflectType(Workspace& w, Id type) noexcept -> Id
    {
        if (!type) return 0;
        const auto& item = w.Shapes[type];
        if (item.Kind == ArrayType)
        {
            // Array declarations keep distinct storage layouts. Equivalent
            // array types must still compare equal when reflected.
            for (Id id = 1; id < type; ++id)
            {
                Id a = id;
                Id b = type;
                while (a != b && w.Shapes[a].Kind == ArrayType && w.Shapes[b].Kind == ArrayType &&
                       w.Shapes[a].Count == w.Shapes[b].Count && w.Shapes[a].Cv == w.Shapes[b].Cv)
                {
                    a = w.Shapes[a].Base;
                    b = w.Shapes[b].Base;
                }
                if (a == b) return id + 1;
            }
        }
        return type + 1;
    }

    auto ReflectDeclaration(Workspace& w, Id id) noexcept -> Id
    {
        if (!id) return 0;
        const auto& item = w.Names[id];
        if (item.Kind == Alias && w.Shapes[item.TypeId].Declaration == id)
            return ReflectType(w, item.TypeId);
        if (item.Kind == Routine)
        {
            for (Id prior = item.Next; prior; prior = w.Names[prior].Next)
            {
                const auto& other = w.Names[prior];
                if (other.Scope == item.Scope && other.Name == item.Name &&
                    other.Kind == Routine && other.Offset != item.Offset)
                    return Fail(w, "reflection of an overload set is ambiguous");
            }
        }
        return ReflectedName + id;
    }

    auto MetaFunction(Workspace& w, Id id) noexcept -> bool
    {
        const auto& item = w.Names[id];
        const auto& scope = w.Regions[item.Scope];
        if (item.Kind != GenericFunction && (item.Kind != Routine || w.Routines[item.Offset].Body)) return false;
        if (scope.Parent == 1 && Is(w, scope.Owner, "std"))
            return Is(w, item.Name, "define_static_array") || Is(w, item.Name, "define_static_string") ||
                Is(w, item.Name, "define_static_object");
        if (item.Kind == GenericFunction && !Is(w, item.Name, "reflect_constant") &&
            !Is(w, item.Name, "extract")) return false;
        const auto& parent = w.Regions[scope.Parent];
        return parent.Parent == 1 && Is(w, parent.Owner, "std") && Is(w, scope.Owner, "meta");
    }

    auto IdentifierText(Workspace& w, Id name) noexcept -> Word
    {
        if (!name || name >= TokenLimit) return Fail(w, "reflection has no identifier");
        const auto& word = w.Stream[name];
        Id first = StaticWords(w, word.Length + 1);
        for (Id i = 0; i < word.Length && !w.Status; ++i)
            w.StaticData[first + i] = static_cast<Byte>(w.Source[word.Begin + i]);
        if (w.Status) return 0;
        w.StaticData[first + word.Length] = 0;
        return StaticPointer(w, Char, first, word.Length + 1);
    }

    auto MetaTransform(Workspace& w, Id name, Id type) noexcept -> Id
    {
        const auto& shape = w.Shapes[type];
        Id plain = Unqualified(w, type);
        if (!type) return Fail(w, "type transformation requires a reflected type");
        if (Is(w, name, "dealias")) return type;
        if (Is(w, name, "remove_const")) return WithQualifiers(w, plain, shape.Cv & 2);
        if (Is(w, name, "remove_volatile")) return WithQualifiers(w, plain, shape.Cv & 1);
        if (Is(w, name, "remove_cv")) return plain;
        if (Is(w, name, "add_const")) return WithQualifiers(w, type, 1);
        if (Is(w, name, "add_volatile")) return WithQualifiers(w, type, 2);
        if (Is(w, name, "add_cv")) return WithQualifiers(w, type, 3);
        if (Is(w, name, "remove_reference")) return Plain(w, type);
        if (Is(w, name, "remove_cvref")) return Unqualified(w, Plain(w, type));
        if (Is(w, name, "add_lvalue_reference"))
            return plain == VoidType ? type : ReferenceTo(w, type);
        if (Is(w, name, "add_rvalue_reference"))
            return plain == VoidType ? type : ReferenceTo(w, type, true);
        if (Is(w, name, "remove_extent")) return shape.Kind == ArrayType ? shape.Base : type;
        if (Is(w, name, "remove_all_extents"))
        {
            while (w.Shapes[type].Kind == ArrayType) type = w.Shapes[type].Base;
            return type;
        }
        if (Is(w, name, "remove_pointer"))
            return shape.Kind == PointerType && plain != NullPointer ? shape.Base : type;
        if (Is(w, name, "add_pointer")) return PointerTo(w, Plain(w, type));
        if (Is(w, name, "decay"))
        {
            type = Plain(w, type);
            if (w.Shapes[type].Kind == FunctionType) return PointerTo(w, type);
            return Unqualified(w, Decay(w, type));
        }
        if (Is(w, name, "underlying_type") && shape.Kind == EnumType) return shape.Base;
        if (Is(w, name, "make_signed") || Is(w, name, "make_unsigned"))
        {
            Id integer = Underlying(w, type);
            if (integer < Char || integer > ULong) return Fail(w, "expected integer or enum type");
            if (!IsSigned(w, integer)) --integer;
            if (Is(w, name, "make_unsigned")) ++integer;
            return WithQualifiers(w, integer, shape.Cv);
        }
        return Fail(w, "invalid reflection transformation");
    }

    auto AggregateType(Workspace& w, Id type) noexcept -> bool
    {
        const auto& shape = w.Shapes[Unqualified(w, type)];
        if (shape.Kind == ArrayType) return true;
        if (shape.Kind != RecordType || shape.Constructor || shape.Inherited ||
            shape.DispatchCount || shape.VirtualBases || (shape.Base && !shape.PublicBase)) return false;
        for (Id i = shape.First; i; i = w.Names[i].Member)
            if (w.Names[i].Flags & (PrivateMember | ProtectedMember)) return false;
        return true;
    }

    auto EmptyClass(Workspace& w, Id type) noexcept -> bool
    {
        const auto& shape = w.Shapes[Unqualified(w, type)];
        if (shape.Kind != RecordType || (shape.Flags & UnionType) ||
            shape.DispatchCount || shape.VirtualBases) return false;
        if (shape.Base && !EmptyClass(w, shape.Base)) return false;
        for (Id i = shape.First; i; i = w.Names[i].Member)
        {
            const auto& field = w.Names[i];
            if (!(field.Flags & SecondaryBase) || !EmptyClass(w, field.TypeId)) return false;
        }
        return true;
    }

    auto MetaPredicate(Workspace& w, Id name, Id type) noexcept -> bool
    {
        Id plain = Unqualified(w, type);
        const auto& shape = w.Shapes[plain];
        Id kind = shape.Kind;
        bool integer = plain >= Boolean && plain <= ULong;
        bool real = Floating(plain);
        bool numeric = integer || real;
        bool fundamental = numeric || plain == VoidType || plain == NullPointer;
        bool object = type && plain != VoidType && kind != ReferenceType && kind != FunctionType;
        bool record = kind == RecordType;
        bool array = kind == ArrayType;
        bool member = kind == MemberPointerType;
        if (Is(w, name, "is_void_type")) return plain == VoidType;
        if (Is(w, name, "is_null_pointer_type")) return plain == NullPointer;
        if (Is(w, name, "is_integral_type")) return integer;
        if (Is(w, name, "is_floating_point_type")) return real;
        if (Is(w, name, "is_pointer_type")) return kind == PointerType && plain != NullPointer;
        if (Is(w, name, "is_array_type")) return array;
        if (Is(w, name, "is_lvalue_reference_type"))
            return kind == ReferenceType && !RValueReference(w, type);
        if (Is(w, name, "is_rvalue_reference_type")) return RValueReference(w, type);
        if (Is(w, name, "is_member_object_pointer_type"))
            return member && w.Shapes[shape.Base].Kind != FunctionType;
        if (Is(w, name, "is_member_function_pointer_type"))
            return member && w.Shapes[shape.Base].Kind == FunctionType;
        if (Is(w, name, "is_enum_type")) return kind == EnumType;
        if (Is(w, name, "is_scoped_enum_type")) return kind == EnumType && (shape.Flags & ScopedEnum);
        if (Is(w, name, "is_union_type")) return record && (shape.Flags & UnionType);
        if (Is(w, name, "is_class_type")) return record && !(shape.Flags & UnionType);
        if (Is(w, name, "is_function_type")) return kind == FunctionType;
        if (Is(w, name, "is_reflection_type")) return kind == ReflectionType;
        if (Is(w, name, "is_reference_type")) return kind == ReferenceType;
        if (Is(w, name, "is_arithmetic_type")) return numeric;
        if (Is(w, name, "is_fundamental_type")) return fundamental;
        if (Is(w, name, "is_object_type")) return object;
        if (Is(w, name, "is_scalar_type")) return numeric || kind == PointerType || member || kind == EnumType;
        if (Is(w, name, "is_compound_type")) return type && !fundamental;
        if (Is(w, name, "is_member_pointer_type")) return member;
        if (Is(w, name, "is_const_type")) return w.Shapes[type].Cv & 1;
        if (Is(w, name, "is_volatile_type")) return w.Shapes[type].Cv & 2;
        if (Is(w, name, "is_signed_type")) return real || (integer && IsSigned(w, plain));
        if (Is(w, name, "is_unsigned_type")) return integer && !IsSigned(w, plain);
        if (Is(w, name, "is_bounded_array_type")) return array && shape.Count;
        if (Is(w, name, "is_unbounded_array_type")) return array && !shape.Count;
        if (Is(w, name, "is_complete_type")) return shape.Size != 0;
        if (Is(w, name, "is_empty_type")) return EmptyClass(w, type);
        if (Is(w, name, "is_polymorphic_type")) return record && shape.DispatchCount;
        if (Is(w, name, "is_aggregate_type")) return AggregateType(w, type);
        if (Is(w, name, "has_virtual_destructor"))
            return record && shape.Destructor && (w.Routines[shape.Destructor].Flags & Virtual);
        return Fail(w, "unsupported reflection query");
    }

    auto StandardLayout(Workspace& w, Id type) noexcept -> bool
    {
        const auto& shape = w.Shapes[Unqualified(w, type)];
        if (shape.Kind == ArrayType) return StandardLayout(w, shape.Base);
        if (shape.Kind != RecordType)
            return shape.Kind != VoidType && shape.Kind != FunctionType && shape.Kind != ReferenceType;
        if (shape.DispatchCount || shape.VirtualBases || !shape.Size) return false;
        bool data = false;
        bool inherited = false;
        Id access = 0;
        for (Id base = shape.Base; base; base = w.Shapes[base].Base)
        {
            if (w.Shapes[base].First) inherited = true;
        }
        if (shape.Base && !StandardLayout(w, shape.Base)) return false;
        for (Id id = shape.First; id; id = w.Names[id].Member)
        {
            const auto& field = w.Names[id];
            if (!StandardLayout(w, field.TypeId)) return false;
            if (field.Flags & SecondaryBase)
            {
                if (w.Shapes[field.TypeId].First)
                {
                    if (inherited) return false;
                    inherited = true;
                }
                continue;
            }
            Id flags = field.Flags & (PrivateMember | ProtectedMember);
            if (data && flags != access) return false;
            if (!data && shape.Base && Unqualified(w, field.TypeId) == shape.Base) return false;
            access = flags;
            data = true;
        }
        return !inherited || !data;
    }

    auto ReflectedSymbol(Workspace& w, Word info) noexcept -> Id
    {
        if (info > ReflectedName && info - ReflectedName <= w.Symbols)
            return static_cast<Id>(info - ReflectedName);
        return w.Shapes[Unqualified(w, ReflectedType(w, info))].Declaration;
    }

    auto ReflectScope(Workspace& w, Id scope) noexcept -> Id
    {
        if (scope == 1) return 1;
        const auto& region = w.Regions[scope];
        if (region.Record) return ReflectType(w, region.Record);
        if (!region.Owner || !region.Parent) return 0;
        return ReflectDeclaration(w, Find(w, region.Parent, region.Owner));
    }

    auto StructuralType(Workspace& w, Id type) noexcept -> bool
    {
        const auto& shape = w.Shapes[Unqualified(w, type)];
        if (shape.Kind == ArrayType) return StructuralType(w, shape.Base);
        if (shape.Kind == ReferenceType) return !RValueReference(w, type);
        if (shape.Kind != RecordType) return shape.Kind != FunctionType && shape.Kind != VoidType;
        if (!shape.Size || shape.DispatchCount) return false;
        if (shape.Base && (!shape.PublicBase || !StructuralType(w, shape.Base))) return false;
        for (Id id = shape.First; id; id = w.Names[id].Member)
        {
            const auto& member = w.Names[id];
            if (member.Flags & (MutableMember | PrivateMember | ProtectedMember)) return false;
            if (!StructuralType(w, member.TypeId)) return false;
        }
        return true;
    }

    auto MetaDeclaration(Workspace& w, Id name, Word info, Id type, bool& handled) noexcept -> Word
    {
        Id id = ReflectedSymbol(w, info);
        const auto& item = w.Names[id];
        Id kind = item.Kind;
        Id owner = w.Regions[item.Scope].Record;
        bool member = w.Shapes[owner].Kind == RecordType;
        bool method = kind == Routine;
        bool enumerator = kind == Constant && w.Shapes[owner].Kind == EnumType;
        bool variable = kind == Global || kind == Local || (kind == Constant && !enumerator);
        bool generic = kind == GenericAlias || kind == GenericRecord || kind == GenericValue ||
                       kind == GenericFunction || kind == Concept;
        Id flags = method ? w.Routines[item.Offset].Flags : item.Flags;
        Id genericId = w.Shapes[Unqualified(w, type)].Generic;
        handled = true;
        Id constant = ReflectedValue(w, info);
        if (Is(w, name, "is_value")) return constant && info < ReflectedAnnotation;
        if (Is(w, name, "is_annotation")) return constant && info > ReflectedAnnotation;
        if (Is(w, name, "is_object")) return variable && w.Shapes[item.TypeId].Kind != ReferenceType;
        if (constant && Is(w, name, "type_of")) return ReflectType(w, w.Names[constant].TypeId);
        if (info > ReflectedParameter && info - ReflectedParameter <= w.Parameters)
        {
            const auto& parameter = w.Arguments[info - ReflectedParameter];
            if (Is(w, name, "type_of")) return ReflectType(w, parameter.TypeId);
            if (Is(w, name, "has_identifier")) return parameter.Name != 0;
            if (Is(w, name, "has_default_argument")) return parameter.Init != 0;
        }
        bool primary = info > ReflectedBase && info - ReflectedBase <= w.Types;
        bool secondary = info > ReflectedSecondary && info - ReflectedSecondary <= w.Symbols;
        if (Is(w, name, "is_base")) return primary || secondary;
        if (Is(w, name, "type_of") && primary) return ReflectType(w, w.Shapes[info - ReflectedBase].Base);
        if (Is(w, name, "type_of") && secondary)
            return ReflectType(w, w.Names[info - ReflectedSecondary].TypeId);
        if (Is(w, name, "is_namespace_alias")) return kind == Namespace && item.Previous;
        if (Is(w, name, "is_namespace")) return info == 1 || kind == Namespace;
        if (Is(w, name, "is_variable")) return variable;
        if (Is(w, name, "is_function")) return method;
        if (Is(w, name, "is_template")) return generic;
        if (Is(w, name, "is_class_template")) return kind == GenericRecord;
        if (Is(w, name, "is_function_template")) return kind == GenericFunction;
        if (Is(w, name, "is_variable_template")) return kind == GenericValue;
        if (Is(w, name, "is_alias_template")) return kind == GenericAlias;
        if (Is(w, name, "is_concept")) return kind == Concept;
        if (Is(w, name, "is_enumerator")) return enumerator;
        if (Is(w, name, "is_nonstatic_data_member")) return kind == Field;
        if (Is(w, name, "is_static_member")) return member && (flags & Static);
        if (Is(w, name, "is_mutable_member")) return kind == Field && (flags & MutableMember);
        if (Is(w, name, "is_class_member")) return member;
        if (Is(w, name, "is_namespace_member")) return !owner && ReflectScope(w, item.Scope);
        if (Is(w, name, "is_special_member_function"))
        {
            if (!method || !member) return false;
            if (flags & Destructor) return true;
            const auto& fn = w.Routines[item.Offset];
            if ((flags & Constructor) && (!fn.Count || w.Arguments[fn.First].Init)) return true;
            if (!(flags & Constructor) && item.Name != TokenLimit + 1 + '=') return false;
            return fn.Count && Unqualified(w, Plain(w, w.Arguments[fn.First].TypeId)) == owner &&
                   (fn.Count == 1 || w.Arguments[fn.First + 1].Init);
        }
        if (Is(w, name, "is_constructor")) return method && (flags & Constructor);
        if (Is(w, name, "is_destructor")) return method && (flags & Destructor);
        if (Is(w, name, "is_conversion_function")) return method && item.Name > TokenLimit + 4096 &&
            item.Name < TokenLimit + 4097 + TypeLimit;
        if (Is(w, name, "is_operator_function"))
            return method && item.Name > TokenLimit && item.Name <= TokenLimit + 4096 &&
                   !(flags & (Constructor | Destructor));
        if (Is(w, name, "is_virtual")) return method && (flags & Virtual);
        if (Is(w, name, "is_pure_virtual")) return method && (flags & Pure);
        if (Is(w, name, "is_override")) return method && (flags & Override);
        if (Is(w, name, "is_final")) return (flags & FinalMember) != 0;
        if (Is(w, name, "is_deleted")) return method && (flags & Deleted);
        if (Is(w, name, "is_defaulted")) return method && (flags & Defaulted);
        if (Is(w, name, "is_explicit")) return method && (flags & ExplicitMember);
        if (Is(w, name, "is_noexcept")) return method && (flags & NoThrow);
        if (Is(w, name, "is_vararg_function")) return method && (flags & Variadic);
        if (Is(w, name, "is_const")) return (flags & ReadOnly) != 0;
        if (Is(w, name, "is_volatile")) return (flags & VolatileMember) != 0;
        if (Is(w, name, "is_public")) return member && !(flags & (PrivateMember | ProtectedMember));
        if (Is(w, name, "is_private")) return member && (flags & PrivateMember);
        if (Is(w, name, "is_protected")) return member && (flags & ProtectedMember);
        if (Is(w, name, "has_default_member_initializer")) return kind == Field && item.Init;
        if (Is(w, name, "has_identifier")) return item.Name && item.Name < TokenLimit;
        if (Is(w, name, "has_template_arguments")) return genericId != 0;
        if (Is(w, name, "has_parent")) return ReflectScope(w, item.Scope) != 0;
        if (Is(w, name, "parent_of"))
        {
            Id parent = ReflectScope(w, item.Scope);
            if (!parent) return Fail(w, "reflection has no parent");
            return parent;
        }
        if (Is(w, name, "template_of"))
        {
            if (!genericId) return Fail(w, "expected a template specialization");
            return ReflectDeclaration(w, w.Patterns[w.Instances[genericId].PatternId].SymbolId);
        }
        if (Is(w, name, "return_type_of"))
        {
            if (!method) return Fail(w, "expected a reflected function");
            return ReflectType(w, item.TypeId);
        }
        if (Is(w, name, "type_of") && (kind == Field || enumerator || variable))
            return ReflectType(w, item.TypeId);
        if (Is(w, name, "dealias") && kind == Namespace)
        {
            while (w.Names[id].Previous) id = w.Names[id].Previous;
            return ReflectedName + id;
        }
        handled = false;
        return 0;
    }

    auto FriendTemplate(Workspace& w, const Symbol& grant, Id target) noexcept -> bool
    {
        const auto& item = w.Names[target];
        if (!target || grant.Kind != item.Kind || grant.TokenId != item.Name ||
            grant.Previous != item.Scope) return false;
        const auto& a = w.Patterns[grant.Offset];
        const auto& b = w.Patterns[item.Offset];
        if (a.Count != b.Count || a.Pack != b.Pack) return false;
        for (Id i = 0; i < a.Count; ++i)
            if (a.Types[i] != b.Types[i] || a.Templates[i] != b.Templates[i]) return false;
        if (grant.Kind == GenericRecord) return true;
        // Compare the parameter types modulo a renaming of template
        // parameters. A different overload of the same name is not a friend.
        Id left = a.Arguments + 1;
        Id right = b.Arguments + 1;
        Id end = w.Stream[a.Arguments].Link;
        Id limit = w.Stream[b.Arguments].Link;
        while (left < end && right < limit)
        {
            const auto& x = w.Stream[left++];
            const auto& y = w.Stream[right++];
            if (x.Kind != y.Kind) return false;
            if (x.Kind != Identifier || x.Link == y.Link) continue;
            Id i = 0;
            while (i < a.Count && a.Names[i] != x.Link) ++i;
            if (i < a.Count && b.Names[i] == y.Link) continue;
            if (left <= a.Arguments + 2 || w.Stream[left - 2].Kind == ',' ||
                (left < end && w.Stream[left].Kind != ',')) return false;
        }
        return left == end && right == limit;
    }

    auto AccessScope(Workspace& w, Id target, Id flags) noexcept -> bool
    {
        if (!(flags & (PrivateMember | ProtectedMember))) return true;
        const auto& owner = w.Regions[target];
        if (!owner.Record) return true;
        Id function = w.ConstantFunction ? w.ConstantFunction : w.Current;
        for (Id grant = owner.FirstFriend; grant; grant = w.Names[grant].Member)
            if (w.Names[grant].Kind == GenericFunction &&
                FriendTemplate(w, w.Names[grant], w.Routines[function].Origin)) return true;
        for (Id scope = w.ScopeId; scope; scope = w.Regions[scope].Parent)
        {
            Id record = w.Regions[scope].Record;
            if (!record) continue;
            if (record == owner.Record) return true;
            for (Id grant = owner.FirstFriend; grant; grant = w.Names[grant].Member)
            {
                const auto& permission = w.Names[grant];
                if (permission.TypeId == record) return true;
                Id instance = w.Shapes[record].Generic;
                if (permission.Kind == GenericRecord && instance &&
                    FriendTemplate(w, permission, w.Patterns[w.Instances[instance].PatternId].SymbolId))
                    return true;
            }
            if (flags & ProtectedMember)
                for (Id base = w.Shapes[record].Base; base; base = w.Shapes[base].Base)
                    if (base == owner.Record) return true;
        }
        return false;
    }

    auto CanAccess(Workspace& w, Id symbol) noexcept -> bool
    {
        const auto& member = w.Names[symbol];
        return AccessScope(w, member.Scope, member.Flags);
    }

    constexpr Id CurrentAccess = 0;
    constexpr Id UncheckedAccess = 1;
    constexpr Id PublicAccess = 2;

    auto MetaAccess(Workspace& w, Id id, Id access) noexcept -> bool
    {
        if (access == UncheckedAccess) return true;
        if (access == PublicAccess) return !(w.Names[id].Flags & (PrivateMember | ProtectedMember));
        return CanAccess(w, id);
    }

    auto MetaSpan(Workspace& w, Id type) noexcept -> bool
    {
        const auto& scope = w.Regions[w.Shapes[type].Scope];
        const auto& parent = w.Regions[scope.Parent];
        return Is(w, scope.Owner, "info_span") && Is(w, parent.Owner, "meta") &&
               Is(w, w.Regions[parent.Parent].Owner, "std");
    }

    auto AppendReflection(Workspace& w, Id value) noexcept -> void
    {
        if (w.ReflectionCount >= SymbolLimit)
        {
            Limit(w, "reflection range storage exhausted");
            return;
        }
        w.Reflections[w.ReflectionCount++] = value;
    }

    auto AppendAnnotation(Workspace& w, Word& annotations, Id type, Word value) noexcept -> void
    {
        Id count = static_cast<Id>(annotations);
        Id first = count ? static_cast<Id>(annotations >> 32) : w.ReflectionCount;
        // Nested queries can have allocated another span between attributes.
        if (first + count != w.ReflectionCount)
        {
            Id copy = w.ReflectionCount;
            for (Id i = 0; i < count && !w.Status; ++i) AppendReflection(w, w.Reflections[first + i]);
            first = copy;
        }
        AppendReflection(w, ReflectedAnnotation + ConstantSymbol(w, type, value));
        annotations = (static_cast<Word>(first) << 32) | (count + 1);
    }

    // A span refers to a contiguous slice of the immutable reflection pool.
    // Nested queries may append more slices without moving previous ones.
    auto MetaRange(Workspace& w, Id name, Word info, Id type, Id access) noexcept -> Word
    {
        Id first = w.ReflectionCount;
        Id symbol = ReflectedSymbol(w, info);
        const auto& item = w.Names[symbol];
        const auto& shape = w.Shapes[type];
        if (Is(w, name, "annotations_of")) return item.Annotations;
        if (Is(w, name, "parameters_of"))
        {
            if (item.Kind != Routine) return Fail(w, "expected a reflected function");
            const auto& fn = w.Routines[item.Offset];
            for (Id i = 0; i < fn.Count; ++i) AppendReflection(w, ReflectedParameter + fn.First + i);
        }
        else if (Is(w, name, "enumerators_of"))
        {
            if (shape.Kind != EnumType) return Fail(w, "expected a reflected enum");
            for (Id id = shape.First; id; id = w.Names[id].Member)
                AppendReflection(w, ReflectedName + id);
        }
        else if (Is(w, name, "template_arguments_of"))
        {
            if (!shape.Generic) return Fail(w, "expected a template specialization");
            const auto& instance = w.Instances[shape.Generic];
            const auto& pattern = w.Patterns[instance.PatternId];
            Id next = pattern.Count;
            for (Id i = 0; i < pattern.Count; ++i)
            {
                Id n = pattern.Packs[i] ? static_cast<Id>(instance.Keys[i]) : 1;
                for (Id j = 0; j < n && !w.Status; ++j)
                {
                    Word key = instance.Keys[pattern.Packs[i] ? next++ : i];
                    Id argument = pattern.Types[i];
                    if (argument >= TypeLimit) argument = static_cast<Id>(instance.Keys[argument - TypeLimit]);
                    if (pattern.Templates[i] || w.Shapes[argument].Kind == ReferenceType)
                        AppendReflection(w, ReflectDeclaration(w, static_cast<Id>(key)));
                    else if (!argument) AppendReflection(w, ReflectType(w, static_cast<Id>(key)));
                    else if (argument == Auto) AppendReflection(w, static_cast<Id>(key));
                    else AppendReflection(w, TypedKey(w, argument, key));
                }
            }
        }
        else if (shape.Kind != RecordType) return Fail(w, "expected a reflected class");
        else if (Is(w, name, "bases_of"))
        {
            if (shape.Base && (shape.PublicBase || access == UncheckedAccess ||
                (access == CurrentAccess && w.Regions[w.ScopeId].Record == type)))
                AppendReflection(w, ReflectedBase + type);
            for (Id id = shape.First; id && (w.Names[id].Flags & SecondaryBase); id = w.Names[id].Member)
                if (MetaAccess(w, id, access)) AppendReflection(w, ReflectedSecondary + id);
        }
        else
        {
            bool all = Is(w, name, "members_of");
            bool fields = Is(w, name, "nonstatic_data_members_of");
            bool statics = Is(w, name, "static_data_members_of");
            bool methods = Is(w, name, "member_functions_of");
            for (Id id = 1; id <= w.Symbols && !w.Status; ++id)
            {
                const auto& entry = w.Names[id];
                if (entry.Scope != shape.Scope || !entry.Name || !MetaAccess(w, id, access)) continue;
                if (entry.Kind == Alias && entry.TypeId == type) continue;
                if (!all && !(fields && entry.Kind == Field) && !(methods && entry.Kind == Routine) &&
                    !(statics && (entry.Kind == Constant || entry.Kind == Global) && (entry.Flags & Static)))
                    continue;
                if (entry.Kind == Alias && w.Shapes[entry.TypeId].Declaration == id)
                    AppendReflection(w, ReflectType(w, entry.TypeId));
                else AppendReflection(w, ReflectedName + id);
            }
        }
        return (static_cast<Word>(first) << 32) | (w.ReflectionCount - first);
    }

    auto MetaElement(Workspace& w, Word range, Word index) noexcept -> Id
    {
        Word first = range >> 32;
        if (index >= static_cast<Id>(range) || first + index >= w.ReflectionCount)
            return Fail(w, "reflection index out of range");
        return w.Reflections[first + index];
    }
}
