/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Native.ConstantMemory;

export namespace luna::native
{
    auto BasePosition(Workspace& w, Id type, Id base) noexcept -> Id
    {
        type = Unqualified(w, type);
        base = Unqualified(w, base);
        while (w.Shapes[type].Kind == RecordType)
        {
            if (type == base) return 0;
            for (Id i = w.Shapes[type].First; i && (w.Names[i].Flags & SecondaryBase);
                i = w.Names[i].Member)
            {
                Id delta = BasePosition(w, w.Names[i].TypeId, base);
                if (delta != 0xffffffffu) return w.Names[i].Offset + delta;
            }
            type = w.Shapes[type].Base;
        }
        return 0xffffffffu;
    }

    // A virtual edge has a signed byte displacement relative to its
    // containing subobject. Relocating a complete object preserves the links.
    auto ReserveBaseLink(Type& type) noexcept -> Id
    {
        Id link = Align(type.Size, 4);
        type.Size = link + 4;
        if (type.Align < 4) type.Align = 4;
        return link;
    }

    auto VirtualPosition(Workspace& w, Id type, Id base) noexcept -> Id
    {
        const auto& shape = w.Shapes[type];
        if (!shape.VirtualBases) return 0xffffffffu;
        if (shape.BaseLink && shape.Base == base) return 0;
        Id primary = VirtualPosition(w, shape.Base, base);
        if (primary != 0xffffffffu) return primary;
        for (Id i = shape.First; i && (w.Names[i].Flags & SecondaryBase); i = w.Names[i].Member)
        {
            const auto& field = w.Names[i];
            if (field.BaseLink && field.TypeId == base) return field.Offset;
            Id position = VirtualPosition(w, field.TypeId, base);
            if (position != 0xffffffffu) return field.Offset + position;
        }
        return 0xffffffffu;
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
        if (paths.Matches > 1 || !type) return;
        if (type == paths.Target)
        {
            // Distinct paths into the same virtual subobject name one base.
            if (!shared || shared != paths.Shared || paths.Offset != position) ++paths.Matches;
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
            Id offset = shape.BaseLink ? VirtualPosition(w, paths.Root, shape.Base) : position;
            VisitBases(w, paths, shape.Base, offset, shape.BaseLink ? shape.Base : shared, visible && path);
        }
        for (Id i = shape.First; i && (w.Names[i].Flags & SecondaryBase); i = w.Names[i].Member)
        {
            const auto& field = w.Names[i];
            bool path = !(field.Flags & (PrivateMember | ProtectedMember)) ||
                (paths.Contextual && AccessScope(w, shape.Scope, field.Flags));
            Id offset = field.BaseLink ? VirtualPosition(w, paths.Root, field.TypeId) : position + field.Offset;
            VisitBases(w, paths, field.TypeId, offset, field.BaseLink ? field.TypeId : shared, visible && path);
        }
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
