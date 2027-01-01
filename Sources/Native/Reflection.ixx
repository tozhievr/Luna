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
        if (item.Kind != Routine || w.Routines[item.Offset].Body) return false;
        const auto& scope = w.Regions[item.Scope];
        const auto& parent = w.Regions[scope.Parent];
        return parent.Parent == 1 && Is(w, parent.Owner, "std") && Is(w, scope.Owner, "meta");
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
        if (Is(w, name, "is_empty_type"))
            return record && !(shape.Flags & UnionType) && !shape.First && !shape.Base && !shape.DispatchCount;
        if (Is(w, name, "is_polymorphic_type")) return record && shape.DispatchCount;
        if (Is(w, name, "is_aggregate_type"))
            return array || (record && !(shape.Flags & NonPublic) && !shape.Constructor && !shape.DispatchCount);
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
        if (shape.DispatchCount || !shape.Size) return false;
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
}
