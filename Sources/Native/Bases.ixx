/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.ConstantMemory;

export namespace luna::native
{
    // A base subobject contributes only its non-virtual prefix. The
    // complete object owns one instance of each distinct virtual base.
    auto BaseExtent(const Type& shape) noexcept -> Id
    {
        return shape.VirtualBases ? shape.BaseBytes : shape.Size;
    }

    auto SharedSlot(Workspace& w, Id type, Id base) noexcept -> Id
    {
        for (Id i = w.Shapes[type].VirtualBases; i; i = w.Names[i].Member)
            if (w.Names[i].TypeId == base) return i;
        return 0;
    }

    auto VirtualPosition(Workspace& w, Id type, Id base) noexcept -> Id
    {
        Id slot = SharedSlot(w, type, base);
        return slot ? w.Names[slot].Offset : 0xffffffffu;
    }

    // The parent has already collected its bases in depth-first order.
    // Entries never appear among the user-visible fields of a record.
    auto RememberBase(Workspace& w, Id type, Id base) noexcept -> void
    {
        auto& shape = w.Shapes[type];
        if (SharedSlot(w, type, base)) return;
        Id slot = Declare(w, w.ScopeId, 0, Field, base, 0);
        w.Names[slot].Previous = shape.VirtualTail;
        if (shape.VirtualTail) w.Names[shape.VirtualTail].Member = slot;
        else shape.VirtualBases = slot;
        shape.VirtualTail = slot;
    }

    auto FinishBases(Workspace& w, Type& shape) noexcept -> void
    {
        if (!shape.VirtualBases) return;
        if (shape.DispatchCount)
        {
            Fail(w, "virtual inheritance with virtual methods requires multiple dispatch tables");
            return;
        }
        if (shape.Size > 0x7ffffff7u)
        {
            Fail(w, "virtual base layout overflow");
            return;
        }
        // A constructor can be reached as a complete object or as a
        // subobject. Only the former evaluates virtual initializers.
        shape.RootMarker = shape.Size;
        if (shape.Align < 4) shape.Align = 4;
        shape.Size = Align(shape.Size + 1, 4);
        for (Id i = shape.VirtualBases; i; i = w.Names[i].Member)
        {
            if (shape.Size > 0x7ffffffbu)
            {
                Fail(w, "virtual base layout overflow");
                return;
            }
            // The displacement slot is relative to this subobject, so
            // it also works for a base inside another most-derived type.
            w.Names[i].Value = shape.Size;
            shape.Size += 4;
        }
        shape.BaseBytes = Align(shape.Size, shape.Align);
        shape.Size = shape.BaseBytes;
        for (Id i = shape.VirtualBases; i; i = w.Names[i].Member)
        {
            auto& entry = w.Names[i];
            const auto& base = w.Shapes[entry.TypeId];
            entry.Offset = Align(shape.Size, base.Align);
            if (entry.Offset > 0x7fffffffu - BaseExtent(base))
            {
                Fail(w, "virtual base layout overflow");
                return;
            }
            shape.Size = entry.Offset + BaseExtent(base);
        }
    }

    struct BasePaths
    {
        Id Root;
        Id Target;
        Id Matches;
        Id Offset;
        Id Shared;
        bool Visible;
        bool Contextual;
    };

    auto VisitBases(Workspace& w, BasePaths& paths, Id type, Id position, Id shared, bool visible) noexcept -> void
    {
        if (paths.Matches > 1 || !type || w.Shapes[type].Kind != RecordType) return;
        if (type == paths.Target)
        {
            // Distinct paths into the same virtual subobject name one base.
            if (!paths.Matches || !shared || shared != paths.Shared || paths.Offset != position) ++paths.Matches;
            paths.Shared = shared;
            paths.Offset = position;
            paths.Visible = paths.Visible || visible;
            return;
        }
        const auto& shape = w.Shapes[type];
        if (shape.Base)
        {
            Id access = shape.ProtectedBase ? ProtectedMember : PrivateMember;
            bool path = shape.PublicBase || (paths.Contextual && AccessScope(w, shape.Scope, access));
            Id offset = shape.VirtualBase ? VirtualPosition(w, paths.Root, shape.Base) : position;
            VisitBases(w, paths, shape.Base, offset, shape.VirtualBase ? shape.Base : shared, visible && path);
        }
        for (Id i = shape.First; i && (w.Names[i].Flags & SecondaryBase); i = w.Names[i].Member)
        {
            const auto& field = w.Names[i];
            bool path = !(field.Flags & (PrivateMember | ProtectedMember)) ||
                (paths.Contextual && AccessScope(w, shape.Scope, field.Flags));
            Id offset = field.VirtualBase ? VirtualPosition(w, paths.Root, field.TypeId) : position + field.Offset;
            VisitBases(w, paths, field.TypeId, offset, field.VirtualBase ? field.TypeId : shared, visible && path);
        }
    }

    auto LocateBase(Workspace& w, Id actual, Id expected) noexcept -> BasePaths
    {
        BasePaths paths{};
        paths.Root = Unqualified(w, actual);
        paths.Target = Unqualified(w, expected);
        VisitBases(w, paths, paths.Root, 0, 0, true);
        return paths;
    }

    auto BasePosition(Workspace& w, Id actual, Id expected) noexcept -> Id
    {
        auto path = LocateBase(w, actual, expected);
        return path.Matches ? path.Offset : 0xffffffffu;
    }

    auto PublicBasePosition(Workspace& w, Id actual, Id expected, bool visible, Id& matches,
        bool contextual = false) noexcept -> Id
    {
        BasePaths paths{};
        paths.Root = actual;
        paths.Target = expected;
        paths.Contextual = contextual;
        VisitBases(w, paths, actual, 0, 0, visible);
        matches = paths.Matches;
        return paths.Visible ? paths.Offset : 0xffffffffu;
    }
}
