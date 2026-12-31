/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Types;
export import Core.Visibility;

export namespace luna::sema
{
    struct Scope
    {
        Id parent = none;
        Id head = none;
        Id begin = 0;
        Id end = 0;
        bool named = false;
        Id owner = none;
        Id first_base = none;
        Id first_virtual = none;
        Id destructor = none;
        Id assignment = none;
        Id first_conversion = none;
    };

    struct Declaration
    {
        Text name;
        NameKind kind = NameKind::Variable;
        Type type = Type::Invalid;
        Id point = 0;
        Id scope = none;
        Id previous = none;
        Id overload = none;
        Id signature = none;
        Id definition = none;
        Id members = none;
        Id body_scope = none;
        Id initialized_by = none;
        Id referent = none;
        Id pointee_origin = none;
        Id ended_at = none;
        bool temporary = false;
        Id pattern = none;
        Id instances = none;
        Type argument = Type::Invalid;
        ast::Cursor body;
        ast::Cursor template_head;
        ast::Cursor constraint;
        ast::Cursor trailing;
        bool nonthrowing = false;
        bool implicit_nonthrowing = false;
        bool exception_specified = false;
        bool constexpr_function = false;
        Text specialization_name;
        bool checked = false;
        bool hidden = false;
        bool restricted = false;
        Text deletion_reason;
        bool deleted = false;
        bool defaulted = false;
        bool explicit_specifier = false;
        bool is_virtual = false;
        bool is_final = false;
        bool pure = false;
        bool abstract = false;
        Id next_base = none;
        Id first_field = none;
        Id next_field = none;
        Id next_conversion = none;
        bool conversion_function = false;
        Id rank = 0;
        Id dimensions[8];
        Id extent = 0;
        bool has_constant = false;
        long long constant_value = 0;
        Type element_type = Type::Invalid;
        Type placeholder = Type::Invalid;
        bool readonly = false;
    };

    struct Reference
    {
        Id begin;
        Id end;
        Id symbol;
        Type type;
        bool throwing_default = false;
    };

    struct Issue
    {
        Code code;
        Id begin;
        Id end;
        Id previous;
        Type from;
        Type to;
    };

    // Only complete declarations survive a module pass. Slot zero is
    // always the translation unit, including after a fresh arena reset.
    struct Interface
    {
        Id symbols = 0;
        Id signatures = 0;
        Id scopes = 1;
        Id head = none;
    };

    struct Store
    {
        Visibility visibility;
        slice<Scope> scopes;
        slice<Declaration> symbols;
        slice<Signature> signatures;
        slice<Reference> references;
        slice<Issue> issues;
        Id scope_count = 0;
        Id symbol_count = 0;
        Id signature_count = 0;
        Id value_head = none;
        Id probing = 0;
        // Sparse undo log shared by nested branches. Only changed objects
        // occupy slots. No per-branch copies of the declaration table.
        Id flow_start = none;
        Id flow_size = 0;
        Id flow_keys[256];
        Id flow_before[256];
        Id flow_first[256];
        Id reference_count = 0;
        Id issue_count = 0;
        Id current = none;
        Id active_class = none;
        bool const_method = false;
        Status status = Status::Valid;
        bool stopped = false;
        Text limitation;
        Id remaining = 0;

        template <class S, class D, class F, class R, class I>
        auto Bind(S& contexts, D& names, F& functions, R& uses, I& errors) noexcept -> void
        {
            scopes.bind(contexts);
            symbols.bind(names);
            signatures.bind(functions);
            references.bind(uses);
            issues.bind(errors);
        }

        auto Reset(Id budget = 1000000) noexcept -> void
        {
            scope_count = 0;
            symbol_count = 0;
            signature_count = 0;
            value_head = none;
            probing = 0;
            flow_start = none;
            flow_size = 0;
            reference_count = 0;
            issue_count = 0;
            current = none;
            active_class = none;
            const_method = false;
            status = Status::Valid;
            stopped = false;
            limitation = Text{};
            remaining = budget;
        }

        auto Step() noexcept -> bool
        {
            if (stopped) return false;
            if (!remaining || status == Status::Limit)
            {
                status = Status::Limit;
                return false;
            }
            --remaining;
            return true;
        }

        auto Unsupported(Text reason = Text{}) noexcept -> void
        {
            if (!stopped) limitation = reason;
            stopped = true;
            if (status == Status::Valid) status = Status::Unsupported;
        }

        auto Report(Code code, Id begin, Id end, Id previous = none,
                    Type from = Type::Invalid, Type to = Type::Invalid) noexcept -> void
        {
            if (status == Status::Limit || stopped) return;
            if (issue_count == issues.size())
            {
                status = Status::Limit;
                return;
            }
            issues[issue_count++] = Issue{code, begin, end, previous, from, to};
            if (code != Code::MemoryOutOfBounds && code != Code::ControlFlowMissingReturn && code != Code::LifetimeReturnAddressOfLocal
                && code != Code::LifetimeReturnReferenceToLocal && code != Code::LifetimeUseAfterLifetime) status = Status::Invalid;
        }

        auto Refer(Id begin, Id end, Id symbol) noexcept -> void
        {
            if (reference_count == references.size()) status = Status::Limit;
            else references[reference_count++] = Reference{begin, end, symbol, symbols[symbol].type};
        }

        // Template arguments share a signature slot with type arguments.
        // Intern the canonical (type, value) pair outside lexical scopes.
        auto InternValue(Type type, long long value) noexcept -> Type
        {
            Id id = value_head;
            while (id != none)
            {
                if (!Step()) return Type::Invalid;
                const auto& item = symbols[id];
                if (item.type == type && item.constant_value == value) break;
                id = item.previous;
            }
            if (id == none)
            {
                if (symbol_count == symbols.size())
                {
                    status = Status::Limit;
                    return Type::Invalid;
                }
                Declaration item{};
                item.kind = NameKind::TemplateValue;
                item.type = type;
                item.has_constant = true;
                item.constant_value = value;
                item.previous = value_head;
                id = symbol_count++;
                symbols[id] = item;
                value_head = id;
            }
            return static_cast<Type>((static_cast<unsigned long long>(id) << 32) | Bits(Type::TemplateValue));
        }

        auto Enter(Id begin, Id end) noexcept -> bool
        {
            if (scope_count == scopes.size())
            {
                status = Status::Limit;
                return false;
            }
            scopes[scope_count] = Scope{current, none, begin, end};
            current = scope_count++;
            return true;
        }

        auto Leave() noexcept -> void
        {
            if (current != none) current = scopes[current].parent;
        }

        // Overload chains are built in the declaring file. Sibling
        // imports can add candidates or hide a transitive dependency,
        // so resolve global overloads from the caller's view instead.
        auto NextCandidate(Id id, Id point) noexcept -> Id
        {
            const auto& item = symbols[id];
            if ((item.scope && !scopes[item.scope].named) || visibility.scopes.empty() || point == none) return item.overload;
            for (Id i = item.previous; i != none; i = symbols[i].previous)
            {
                if (!Step()) return none;
                const auto& candidate = symbols[i];
                if (candidate.kind == NameKind::Function && candidate.point <= point
                    && Equal(item.name, candidate.name) && visibility.Allows(point, candidate.point)) return i;
            }
            return none;
        }

        auto Local(Text name, Id scope, Id point) noexcept -> Id
        {
            if (scope >= scope_count) return none;
            Id found = none;
            for (Id i = scopes[scope].head; i != none; i = symbols[i].previous)
            {
                if (!Step()) return none;
                const auto& item = symbols[i];
                if (item.point > point && (active_class == none || scope != active_class)) continue;
                if (!Equal(name, item.name)) continue;
                if ((scope && !scopes[scope].named) || point == none || visibility.scopes.empty()) return i;
                if (!visibility.Allows(point, item.point)) continue;
                if (found == none)
                {
                    found = i;
                    if (item.kind == NameKind::Function) return i;
                }
                else if (visibility.Owner(item.point) != visibility.Owner(symbols[found].point))
                {
                    if (item.kind == NameKind::Namespace && symbols[found].kind == NameKind::Namespace
                        && item.members == symbols[found].members) continue;
                    Report(Code::NameLookupAmbiguousName, point, point + name.size());
                    return none;
                }
            }
            return found;
        }

        // Counting follows only non-virtual edges. Access needs any one
        // accessible route to the unique subobject, including virtual edges.
        auto Routes(Id scope, Id target, bool access, Id level = 0) noexcept -> Id
        {
            if (scope >= scope_count || target >= scope_count || !Step()) return 0;
            if (scope == target) return 1;
            if (level == 64)
            {
                status = Status::Limit;
                return 0;
            }
            Id total = 0;
            for (Id i = scopes[scope].first_base; i != none; i = symbols[i].next_base)
            {
                const auto& edge = symbols[i];
                if (!access && edge.is_virtual) continue;
                if (access && edge.hidden && active_class != scope
                    && (!edge.restricted || !Paths(active_class, scope, false))) continue;
                total += Routes(edge.members, target, access, level + 1);
                if (total > 1 || (access && total)) break;
            }
            return total;
        }

        auto Paths(Id scope, Id target, bool access) noexcept -> Id
        {
            if (scope >= scope_count || target >= scope_count) return 0;
            Id count = Routes(scope, target, access);
            if (access || scope == target) return count;
            for (Id i = scopes[scope].first_virtual; i != none && count < 2 && Step(); i = symbols[i].next_base)
                count += Routes(symbols[i].members, target, false);
            return count;
        }

        auto Accessible(Id id, Id receiver, Id begin, Id end) noexcept -> bool
        {
            const auto& item = symbols[id];
            if (receiver == none) receiver = item.scope;
            if (item.hidden && active_class != item.scope
                && (!item.restricted || !Paths(active_class, item.scope, false) || !Paths(receiver, active_class, false)))
            {
                Report(item.restricted ? Code::ClassProtectedMember : Code::ClassPrivateMember, begin, end, id);
                return false;
            }
            if (receiver != item.scope && !Paths(receiver, item.scope, true))
            {
                Report(Code::InheritanceInaccessibleBase, begin, end, scopes[item.scope].owner);
                return false;
            }
            return true;
        }

        auto Convert(Type source, Type target, bool check_access = true) noexcept -> Rank
        {
            Rank rank = GetConversion(source, target);
            if (rank != Rank::Impossible || !GetRecord(source) || !GetRecord(target) || Depth(source) > 1
                || Depth(source) != Depth(target) || (Pointer(source) && GetReference(target) && !Constant(target))
                || RecordId(source) >= symbol_count || RecordId(target) >= symbol_count) return rank;
            Id from = symbols[RecordId(source)].members;
            Id to = symbols[RecordId(target)].members;
            if (from == to) return rank;
            Id count = Paths(from, to, false);
            if (!count || (check_access && (count != 1 || !Paths(from, to, true)))) return rank;
            Type adjusted = static_cast<Type>((Bits(source) & 4294967295ull) | Bits(RecordType(RecordId(target))));
            return GetConversion(adjusted, target) == Rank::Impossible ? Rank::Impossible : Rank::Conversion;
        }

        auto CheckBase(Type source, Type target, Id begin, Id end) noexcept -> bool
        {
            if (!GetRecord(source) || !GetRecord(target) || RecordId(source) == RecordId(target)
                || RecordId(source) >= symbol_count || RecordId(target) >= symbol_count) return true;
            Id from = symbols[RecordId(source)].members;
            Id to = symbols[RecordId(target)].members;
            Id count = Paths(from, to, false);
            if (!count || (count == 1 && Paths(from, to, true))) return true;
            Report(count > 1 ? Code::InheritanceAmbiguousBase : Code::InheritanceInaccessibleBase,
                   begin, end, RecordId(target));
            return false;
        }

        auto Member(Text name, Id scope, Id point, Id level = 0) noexcept -> Id
        {
            if (scope >= scope_count || !Step()) return none;
            if (level == 64)
            {
                status = Status::Limit;
                return none;
            }
            // A dependent member may be used before its class definition in the source.
            Id found = Local(name, scope, scopes[scope].owner == none ? point : none);
            if (found != none) return found;
            Id before = issue_count;
            for (Id i = scopes[scope].first_base; i != none; i = symbols[i].next_base)
            {
                Id id = Member(name, symbols[i].members, point, level + 1);
                if (before != issue_count) return none;
                if (id == none) continue;
                if (found != none)
                {
                    Id left = symbols[found].scope;
                    Id right = symbols[id].scope;
                    if (Paths(scope, left, false) == 1 && Paths(right, left, false))
                    {
                        found = id;
                        continue;
                    }
                    if (Paths(scope, right, false) == 1 && Paths(left, right, false)) continue;
                    Report(Code::NameLookupAmbiguousMember, point, point + name.size(), found, RecordType(scopes[scope].owner));
                    return none;
                }
                found = id;
            }
            return found;
        }

        auto Lookup(Text name, Id scope, Id point) noexcept -> Id
        {
            while (scope < scope_count)
            {
                Id before = issue_count;
                Id id = Member(name, scope, point);
                if (before != issue_count) return none;
                if (id != none || stopped || status == Status::Limit) return id;
                scope = scopes[scope].parent;
            }
            return none;
        }
    };
}
