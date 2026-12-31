/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Initialization;

export namespace luna::sema
{
    // Each complete class owns one entry per shared base. The direct
    // edges retain their access specifiers for route-sensitive lookup.
    auto ShareBase(Store& s, Id edge) noexcept -> void
    {
        auto& scope = s.scopes[s.current];
        Id target = s.symbols[edge].members;
        Id last = none;
        for (Id i = scope.first_virtual; i != none && s.Step(); i = s.symbols[i].next_base)
        {
            if (s.symbols[i].members == target) return;
            last = i;
        }
        if (!s.Step()) return;
        Declaration part{};
        part.kind = NameKind::Base;
        part.is_virtual = true;
        part.type = s.symbols[edge].type;
        part.members = target;
        part.point = s.symbols[edge].point;
        Id id = Insert(s, part);
        if (last == none) scope.first_virtual = id;
        else s.symbols[last].next_base = id;
    }

    auto Bases(Expressions& e, Cursor c, bool hidden) noexcept -> bool
    {
        auto& s = e.store;
        if (!s.Step()) return false;
        Id n = e.tree.nodes[c.id].count;
        if (e.GetKind(c) == Kind::BaseSpecifierList)
        {
            for (Id i = 0; i < n; i += 2)
                if (!Bases(e, e.Child(c, i), hidden)) return false;
            return true;
        }
        if (e.GetKind(c) != Kind::BaseSpecifier || !n || n > 3) return false;
        Declaration edge{};
        edge.hidden = hidden;
        for (Id i = 0; i + 1 < n; ++i)
        {
            auto access = e.Child(c, i);
            if (e.Is(access, text("virtual")))
            {
                edge.is_virtual = true;
                continue;
            }
            if (e.GetKind(access) != Kind::AccessSpecifier) return false;
            edge.hidden = !e.Is(access, text("public"));
            edge.restricted = e.Is(access, text("protected"));
        }
        auto name = e.Child(c, n - 1);
        if (e.GetKind(name) != Kind::ClassOrDecltype) return false;
        auto& scope = s.scopes[s.current];
        Id qualifier = none;
        if (e.tree.nodes[name.id].count == 2)
        {
            qualifier = QualifierScope(e, e.Child(name, 0));
            if (qualifier == none) return false;
            name = e.Child(name, 1);
        }
        auto spelling = e.tree.Spelling(name);
        Id id = ClassBinding(s, name, e.End(name));
        if (id == none) id = qualifier == none ? s.Lookup(spelling, scope.parent, name.begin) : s.Local(spelling, qualifier, name.begin);
        if (id == none || s.symbols[id].kind != NameKind::Type || !GetRecord(s.symbols[id].type) || Indirect(s.symbols[id].type) || GetReference(s.symbols[id].type))
        {
            e.Problem(Code::InheritanceInvalidBaseType, name);
            return true;
        }
        s.Refer(name.begin, e.End(name), id);
        Id base_id = RecordId(s.symbols[id].type);
        edge.members = s.symbols[base_id].members;
        if (base_id == scope.owner) e.Problem(Code::InheritanceInheritanceCycle, name);
        else if (edge.members == none) e.Problem(Code::InheritanceIncompleteBase, name);
        else if (s.symbols[base_id].is_final) s.Report(Code::InheritanceFinalBase, name.begin, e.End(name), base_id);
        else
        {
            for (Id i = scope.first_base; i != none; i = s.symbols[i].next_base)
                if (s.symbols[i].members == edge.members)
                {
                    s.Report(Code::InheritanceDuplicateBase, name.begin, e.End(name), base_id);
                    return true;
                }
            edge.type = RecordType(base_id);
            edge.point = name.begin;
            edge.kind = NameKind::Base;
            edge.next_base = scope.first_base;
            scope.first_base = Insert(s, edge);
            if (scope.first_base == none) return false;
            for (Id i = s.scopes[edge.members].first_virtual; i != none && s.Step(); i = s.symbols[i].next_base)
                ShareBase(s, i);
            if (edge.is_virtual) ShareBase(s, scope.first_base);
        }
        return true;
    }

    auto VirtualMatch(Store& s, Id scope, const Declaration& method) noexcept -> Id
    {
        if (method.name.size() && method.name[0] == '~')
        {
            Id id = s.scopes[scope].destructor;
            if (id != none && s.symbols[id].is_virtual) return id;
            return none;
        }
        Id head = s.Local(method.name, scope, none);
        for (Id i = head; i != none && s.Step(); i = s.symbols[i].overload)
        {
            const auto& other = s.symbols[i];
            if (other.is_virtual && s.signatures[method.signature].Same(s.signatures[other.signature])) return i;
        }
        return none;
    }

    auto Covariant(Store& s, Type result, Type original) noexcept -> bool
    {
        if (result == original) return true;
        if (!GetRecord(result) || !GetRecord(original) || Depth(result) != Depth(original)
            || Lref(result) != Lref(original) || Rref(result) != Rref(original)) return false;
        if (GetReference(result) ? Pointer(result) : Depth(result) != 1) return false;
        return s.Convert(result, original) != Rank::Impossible;
    }

    auto Overrides(Store& s, Id scope, Declaration& method, Id level = 0) noexcept -> bool
    {
        if (!s.Step()) return false;
        if (level == 64)
        {
            s.status = Status::Limit;
            return false;
        }
        bool found = false;
        for (Id i = s.scopes[scope].first_base; i != none; i = s.symbols[i].next_base)
        {
            Id parent = s.symbols[i].members;
            Id id = VirtualMatch(s, parent, method);
            if (id == none)
            {
                if (Overrides(s, parent, method, level + 1)) found = true;
                continue;
            }
            found = true;
            const auto& other = s.symbols[id];
            Id end = method.point + method.name.size();
            if (other.is_final) s.Report(Code::InheritanceOverridesFinal, method.point, end, id);
            else if (method.deleted != other.deleted)
                s.Report(Code::FunctionInvalidDeletedFunction, method.point, end, id);
            else if (other.nonthrowing && !method.nonthrowing && (!method.name.size() || method.name[0] != '~'))
                s.Report(Code::ExceptionOverrideExceptionSpec, method.point, end, id);
            else if (!Covariant(s, method.type, other.type))
                s.Report(Code::InheritanceInvalidCovariantReturn, method.point, end, id);
        }
        return found;
    }

    // An implicit destructor can override a virtual destructor even if no
    // declaration is present in the intermediate classes.
    auto VirtualDestructor(Store& s, Id scope, Id level = 0) noexcept -> Id
    {
        if (level >= 64) s.status = Status::Limit;
        if (!s.Step()) return none;
        Id id = s.scopes[scope].destructor;
        if (id != none && s.symbols[id].is_virtual) return id;
        for (Id i = s.scopes[scope].first_base; i != none && s.Step(); i = s.symbols[i].next_base)
        {
            Id inherited = VirtualDestructor(s, s.symbols[i].members, level + 1);
            if (inherited != none) return inherited;
        }
        return none;
    }

    auto CheckDestructorException(Store& s, Id scope) noexcept -> void
    {
        auto& owner = s.symbols[s.scopes[scope].owner];
        Id dtor = s.scopes[scope].destructor;
        Id point = dtor == none ? owner.point : s.symbols[dtor].point;
        Id end = point + (dtor == none ? owner.name.size() : s.symbols[dtor].name.size());
        bool safe = true;
        for (Id i = Subobjects(s, scope, owner.abstract); i != none && s.Step(); i = s.symbols[i].next_field)
        {
            const auto& part = s.symbols[i];
            if (!NonthrowingDestructor(s, part.rank ? part.element_type : part.type)) safe = false;
        }
        owner.implicit_nonthrowing = safe;
        if (dtor != none)
        {
            auto& fn = s.symbols[dtor];
            if (!fn.exception_specified) fn.nonthrowing = safe;
            if (fn.nonthrowing || fn.deleted) return;
        }
        else if (safe) return;
        for (Id i = s.scopes[scope].first_base; i != none && s.Step(); i = s.symbols[i].next_base)
        {
            Id parent = s.symbols[i].members;
            if (!NonthrowingDestructor(s, s.symbols[i].type)) continue;
            Id previous = VirtualDestructor(s, parent);
            if (previous != none)
            {
                s.Report(Code::ExceptionOverrideExceptionSpec, point, end, previous);
                return;
            }
        }
    }

    auto CompleteExceptions(Expressions& e, Id scope) noexcept -> void
    {
        auto& s = e.store;
        CheckDestructorException(s, scope);
        const auto& owner = s.symbols[s.scopes[scope].owner];
        for (Id i = s.scopes[scope].head; i != none && s.Step(); i = s.symbols[i].previous)
        {
            auto& fn = s.symbols[i];
            if (fn.kind != NameKind::Function || !fn.defaulted || fn.exception_specified
                || i == s.scopes[scope].destructor) continue;
            const auto& sig = s.signatures[fn.signature];
            bool ctor = Equal(fn.name, owner.name);
            fn.nonthrowing = e.DefaultedException(scope, ctor, sig.count != 0, sig.count && Rref(sig.types[0]));
        }
    }

    // A shared slot can have several incoming paths, but it must have
    // exactly one final overrider in the complete object.
    struct FinalOverrider
    {
        Id root;
        Id winner;
        Id conflict;

        auto Contains(Store& s, Id scope) noexcept -> bool
        {
            for (Id i = s.scopes[scope].first_virtual; i != none && s.Step(); i = s.symbols[i].next_base)
                if (s.symbols[i].members == root) return true;
            return false;
        }

        auto GetSearch(Store& s, Id scope, const Declaration& method, Id level = 0) noexcept -> void
        {
            if (!s.Step() || conflict != none) return;
            if (level == 64)
            {
                s.status = Status::Limit;
                return;
            }
            Id id = VirtualMatch(s, scope, method);
            if (id != none)
            {
                if (id == winner) return;
                Id other = s.symbols[winner].scope;
                if (s.Paths(scope, other, false)) winner = id;
                else if (!s.Paths(other, scope, false)) conflict = id;
                return;
            }
            if (scope == root) return;
            for (Id i = s.scopes[scope].first_base; i != none && s.Step(); i = s.symbols[i].next_base)
            {
                const auto& base = s.symbols[i];
                if ((base.is_virtual && base.members == root) || Contains(s, base.members))
                    GetSearch(s, base.members, method, level + 1);
            }
        }
    };

    // A pure declaration must be implemented on its own subobject path.
    struct AbstractCheck
    {
        Id path[64];
        Id complete = none;
        Id shared = none;

        auto Analyze(Store& s, Id scope) noexcept -> bool
        {
            complete = scope;
            bool abstract = Visit(s, scope);
            for (Id i = s.scopes[scope].first_virtual; i != none && s.Step(); i = s.symbols[i].next_base)
            {
                shared = s.symbols[i].members;
                if (Visit(s, shared)) abstract = true;
            }
            return abstract;
        }

        auto Visit(Store& s, Id scope, Id level = 0) noexcept -> bool
        {
            if (!s.Step()) return false;
            if (level == 64)
            {
                s.status = Status::Limit;
                return false;
            }
            path[level] = scope;
            bool abstract = false;
            for (Id i = s.scopes[scope].head; i != none && s.Step(); i = s.symbols[i].previous)
            {
                const auto& method = s.symbols[i];
                if (method.kind != NameKind::Function || !method.is_virtual) continue;
                if (shared == none && !method.pure) continue;
                // Every derived class declares a destructor, even implicitly.
                if ((level || shared != none) && i == s.scopes[scope].destructor) continue;
                Id match = none;
                for (Id j = 0; j < level && match == none; ++j) match = VirtualMatch(s, path[j], method);
                if (match != none) continue;
                if (shared == none)
                {
                    if (method.pure) abstract = true;
                    continue;
                }
                FinalOverrider slot{shared, i, none};
                slot.GetSearch(s, complete, method);
                // The same overriding declaration can belong to two distinct
                // non-virtual subobjects of the most-derived class.
                if (slot.winner != i && s.Paths(complete, s.symbols[slot.winner].scope, false) > 1)
                    slot.conflict = slot.winner;
                if (slot.conflict != none)
                {
                    const auto& owner = s.symbols[s.scopes[complete].owner];
                    s.Report(Code::InheritanceMultipleFinalOverriders, owner.point, owner.point + owner.name.size(), slot.conflict);
                }
                if (s.symbols[slot.winner].pure) abstract = true;
            }
            for (Id i = s.scopes[scope].first_base; i != none; i = s.symbols[i].next_base)
            {
                if (s.symbols[i].is_virtual) continue;
                Id parent = s.symbols[i].members;
                if ((shared != none || s.symbols[s.scopes[parent].owner].abstract) && Visit(s, parent, level + 1))
                    abstract = true;
            }
            return abstract;
        }
    };
}
