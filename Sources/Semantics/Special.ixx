/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Indirection;

export namespace luna::sema
{
    auto NonthrowingDestructor(const Store& s, Type type) noexcept -> bool
    {
        if (!GetRecord(type) || Pointer(type) || GetReference(type)) return true;
        Id id = RecordId(type);
        if (id >= s.symbol_count || s.symbols[id].members >= s.scope_count) return false;
        Id dtor = s.scopes[s.symbols[id].members].destructor;
        return dtor == none ? s.symbols[id].implicit_nonthrowing : s.symbols[dtor].nonthrowing;
    }

    auto NonthrowingCalls(Store& s, Id start) noexcept -> bool
    {
        for (Id i = start; i < s.reference_count && s.Step(); ++i)
        {
            const auto& ref = s.references[i];
            const auto& fn = s.symbols[ref.symbol];
            if (fn.kind != NameKind::Function) continue;
            if (ref.throwing_default || !fn.nonthrowing || !NonthrowingDestructor(s, ref.type)) return false;
        }
        return true;
    }

    auto Subobjects(Store& s, Id scope, bool base_part) noexcept -> Id
    {
        const auto& item = s.scopes[scope];
        if (!base_part && item.first_virtual != none) return item.first_virtual;
        return s.symbols[item.owner].first_field;
    }

    auto SelfParameter(const Signature& sig, Type type) noexcept -> bool
    {
        return sig.AcceptsCount(1) && GetReference(sig.types[0]) && GetObject(sig.types[0]) == type;
    }

    auto SpecialOverload(Store& s, Id head, Type type, bool move) noexcept -> Id
    {
        for (Id i = head; i != none && s.Step(); i = s.symbols[i].overload)
        {
            if (s.symbols[i].kind != NameKind::Function) continue;
            const auto& sig = s.signatures[s.symbols[i].signature];
            if (SelfParameter(sig, type) && Rref(sig.types[0]) == move) return i;
            if (!move && sig.count == 1 && sig.types[0] == type && head == s.scopes[s.symbols[i].scope].assignment)
                return i;
        }
        return none;
    }

    template <class Context>
    auto MarkDeleted(Context& e, Declaration& entry, Cursor body) noexcept -> void
    {
        entry.deleted = true;
        Cursor clause = e.Child(body, 0);
        if (e.tree.nodes[clause.id].count == 6)
            entry.deletion_reason = e.tree.Spelling(e.Child(clause, 3));
    }

    auto DeletedMember(Store& s, Type type, Id begin, Id end, Id previous) noexcept -> void
    {
        s.Report(Code::ClassDeletedSpecialMember, begin, end, previous, type);
    }

    // Ordinary constructors do not suppress the implicitly declared copy constructor.
    auto CopyObject(Store& s, Type type, Type argument, Id begin, Id end, bool assign, Id level = 0, bool base_part = false) noexcept -> Value
    {
        if (!s.Step()) return Value{};
        if (level == 64)
        {
            s.status = Status::Limit;
            return Value{};
        }
        Id owner = RecordId(type);
        const auto& item = s.symbols[owner];
        Id scope = item.members;
        Id ctor = s.Local(item.name, scope, none);
        Id op = s.scopes[scope].assignment;
        Id head = assign ? op : ctor;
        Id copy = SpecialOverload(s, head, type, false);
        Id move = SpecialOverload(s, head, type, true);
        Value result{type, none, assign};
        bool moving = !Lref(argument) && !Constant(argument);
        Id uses = s.reference_count;
        Id issues = s.issue_count;
        Status initial = s.status;
        if (copy != none || (moving && move != none))
        {
            Signature args{};
            args.types[args.count++] = argument;
            auto call = ResolveCall(s, head, begin, end, args);
            if (call.symbol == none || !s.symbols[call.symbol].defaulted) return call;
            result = call;
            const auto& selected = s.signatures[s.symbols[call.symbol].signature];
            moving = Rref(selected.types[0]);
            argument = selected.types[0];
        }
        else
        {
            if (move == none) move = SpecialOverload(s, assign ? ctor : op, type, true);
            if (move != none)
            {
                DeletedMember(s, type, begin, end, move);
                return Value{};
            }
            if (s.scopes[scope].destructor != none || SpecialOverload(s, assign ? ctor : op, type, false) != none)
                moving = false;
        }
        for (Id i = Subobjects(s, scope, base_part); i != none && s.Step(); i = s.symbols[i].next_field)
        {
            const auto& field = s.symbols[i];
            Type part = field.rank ? field.element_type : field.type;
            if ((assign && (field.readonly || GetReference(part))) || (!moving && Rref(part)))
            {
                DeletedMember(s, type, begin, end, i);
                return Value{};
            }
            if (!GetRecord(part) || Pointer(part) || GetReference(part)) continue;
            Id saved = s.active_class;
            s.active_class = scope;
            CopyObject(s, part, BindType(part, !moving, field.readonly || Constant(argument)), begin, end, assign, level + 1, field.kind == NameKind::Base);
            s.active_class = saved;
            if (s.status != Status::Valid)
            {
                // A defaulted move deleted by a subobject is ignored by overload
                // resolution. An explicitly deleted move was rejected above.
                if (moving && initial == Status::Valid && s.status == Status::Invalid && !s.stopped)
                {
                    s.reference_count = uses;
                    s.issue_count = issues;
                    s.status = initial;
                    return CopyObject(s, type, BindType(type, true, true), begin, end, assign, level + 1, base_part);
                }
                return Value{};
            }
        }
        return result;
    }

    auto DestroyObject(Store& s, Type type, Id begin, Id end, bool base_part = false, Id level = 0) noexcept -> bool
    {
        if (!GetRecord(type) || Pointer(type) || GetReference(type)) return true;
        if (!s.Step()) return false;
        if (level == 64)
        {
            s.status = Status::Limit;
            return false;
        }
        const auto& owner = s.symbols[RecordId(type)];
        Id scope = owner.members;
        Id destructor = s.scopes[scope].destructor;
        if (destructor != none)
        {
            if (s.symbols[destructor].deleted)
            {
                DeletedMember(s, type, begin, end, destructor);
                return false;
            }
            if (!s.Accessible(destructor, base_part ? s.active_class : scope, begin, end)) return false;
        }
        for (Id i = Subobjects(s, scope, base_part); i != none && s.Step(); i = s.symbols[i].next_field)
        {
            const auto& part = s.symbols[i];
            Id saved = s.active_class;
            s.active_class = scope;
            bool ok = DestroyObject(s, part.rank ? part.element_type : part.type, begin, end,
                                     part.kind == NameKind::Base, level + 1);
            s.active_class = saved;
            if (!ok) return false;
        }
        return true;
    }

    auto Invoke(Store& s, Id head, Id begin, Id end, const Signature& args, Type supplied, Id receiver, const Candidates& candidates) noexcept -> Value
    {
        auto value = SelectCall(s, head, begin, end, args, supplied, receiver, false, candidates);
        if (value.symbol == none) return value;
        const auto& sig = s.signatures[s.symbols[value.symbol].signature];
        for (Id i = 0; i < args.count && s.Step(); ++i)
        {
            Type type = sig.types[i];
            if (!GetRecord(type) || Pointer(type) || GetReference(type)) continue;
            if (!DestroyObject(s, type, begin, end)) return Value{};
            if (!GetReference(args.types[i])) continue;
            if (GetObject(args.types[i]) == type)
                CopyObject(s, type, args.types[i], begin, end, false);
        }
        return value;
    }
}
