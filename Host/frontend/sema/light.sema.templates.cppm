// Demand-driven, resumable template instantiation plan interpreter.
// Plans are semantic lowering artifacts, not C++ source parsers.
export module light.sema.templates;
import std;
import light.ast.types;
export import light.sema.rules;
export import light.sema.vm;
export import light.sema.store;

export namespace light::sema::templates
{
    enum class ArgKind : std::uint8_t
    {
        Type,
        Value,
        Template,
        Meta
    };

    struct Argument
    {
        ArgKind       kind = ArgKind::Type;
        TypeId        type{};
        Integer       value{};
        std::uint64_t entity = 0;
        vm::MetaValue meta{};
        Floating      float_value{};

        static Argument type_arg(TypeId t)
        {
            return {.kind = ArgKind::Type, .type = t};
        }

        static Argument value_arg(TypeId t, Integer v)
        {
            return {.kind = ArgKind::Value, .type = t, .value = v};
        }

        static Argument float_arg(TypeId t, Floating v)
        {
            return {
                .kind        = ArgKind::Value,
                .type        = t,
                .value       = Integer::make({64, false, false}, v.bits),
                .float_value = v
            };
        }

        static Argument template_arg(std::uint64_t id)
        {
            return {.kind = ArgKind::Template, .entity = id};
        }

        static Argument meta_arg(TypeId t, vm::MetaValue v)
        {
            return {.kind = ArgKind::Meta, .type = t, .meta = v};
        }

        friend auto operator<=>(Argument const&, Argument const&) = default;
    };

    struct Pack
    {
        std::span<Argument const> values;
    };

    using Slot = std::variant<std::monostate, Argument, Pack>;

    struct Parameter
    {
        ArgKind                 kind;
        std::optional<Argument> default_value;
        bool                    pack = false;
        TypeId                  value_type{};
    };
    enum class Op : std::uint8_t
    {
        Copy,
        Constant,
        Qualify,
        Pointer,
        LRef,
        RRef,
        Array,
        Function,
        PackSize,
        PackAt,
        Same,
        Require,
        Eval,
        Await,
        Instantiate,
        Branch,
        Jump,
        Emit,
        Complete,
        InstantiateUnaryAlias,
        Count
    };

    struct Instruction
    {
        Op            op  = Op::Complete;
        std::uint32_t dst = 0, a = 0, b = 0, aux = 0;
        std::uint64_t immediate = 0;
    };

    struct Definition
    {
        std::uint64_t            entity = 0, revision = 0;
        std::uint32_t            slots = 1;
        std::vector<Parameter>   parameters;
        std::vector<Argument>    constants;
        std::vector<Instruction> code;
        std::vector<std::shared_ptr<vm::Program const>> programs;
        std::vector<TypeId>                             program_results;
        // Rebuilt by Engine::define, never trusted from the caller.
        std::vector<compute::ProgramId>                     stored_programs;
        compute::PlanId                                     plan_id{};
        std::uint32_t                                       logical_slots = 0;
        bool                                                colored = false;
        std::map<std::uint32_t, std::vector<std::uint32_t>> suspension;
    };
    enum class Context : std::uint8_t
    {
        Immediate,
        Required
    };
    enum class State : std::uint8_t
    {
        Queued,
        Binding,
        Substitution,
        WaitingFact,
        WaitingInstance,
        Complete,
        Sfinae,
        Failed,
        Cancelled
    };

    struct Key
    {
        std::uint64_t         entity = 0, revision = 0, environment = 0;
        std::vector<Argument> args;
        Context               context = Context::Required;
        std::vector<compute::Dependency> dependencies;
        friend auto operator<=>(Key const&, Key const&) = default;
    };

    struct InstanceId
    {
        std::uint64_t owner = 0, slot = 0;

        explicit operator bool() const noexcept
        {
            return owner && slot;
        }

        friend auto operator<=>(InstanceId, InstanceId) = default;
    };

    struct Ticket
    {
        InstanceId    instance;
        std::uint64_t serial                      = 0;
        std::uint32_t slot                        = 0;
        std::uint64_t fact                        = 0;
        friend auto   operator<=>(Ticket, Ticket) = default;
    };

    struct Limits
    {
        std::size_t      definitions = 10'000, instances = 100'000,
                         slots = 2'000'000, slots_per_instance = 4096,
                         arguments = 4096, code = 100'000, depth = 512,
                         results = 4096, edges = 100'000;
        std::uint64_t    steps = 10'000'000;
        vm::Limits       evaluation{};
        coloring::Limits coloring_budget{};
        bool             color_slots = true;

        void validate() const
        {
            if (!definitions || !instances || !slots || !slots_per_instance
                || !arguments || !code || !depth || !results || !edges
                || !steps)
            {
                throw std::invalid_argument("invalid template limits");
            }
            evaluation.validate();
        }
    };

    struct Snapshot
    {
        State                 state;
        Error                 error;
        std::uint32_t         pc;
        std::optional<Ticket> ticket;
        std::vector<Argument> results;
    };

    struct Stats
    {
        std::uint64_t requests = 0, cache_hits = 0, global_cache_hits = 0,
                      steps     = 0;
        std::size_t   instances = 0, live_slots = 0, peak_slots = 0,
                      logical_slots = 0, physical_slots = 0, saved_slots = 0,
                      peak_saved_slots = 0, suspended_instances = 0;
    };

    struct GlobalCacheKey
    {
        compute::PlanId       plan_id{};
        std::uint64_t         profile = 1, environment = 1;
        std::vector<Argument> args;
        Context               context = Context::Required;
        friend auto operator<=>(GlobalCacheKey const&, GlobalCacheKey const&) =
            default;
    };

    struct GlobalCacheEntry
    {
        State                 state = State::Complete;
        Error                 error = Error::None;
        std::vector<Argument> results;
    };

    struct GlobalCacheStats
    {
        std::uint64_t lookups = 0, hits = 0, stores = 0;
        std::size_t   entries = 0;
    };

    // Thread-safe cross-engine global instantiation cache keyed by interned
    // PlanId + canonical args.
    class GlobalInstantiationCache final
    {
        mutable std::shared_mutex                  mutex_;
        std::map<GlobalCacheKey, GlobalCacheEntry> entries_;
        std::uint64_t lookups_ = 0, hits_ = 0, stores_ = 0;
        std::size_t   max_entries_;

      public:

        explicit GlobalInstantiationCache(std::size_t max_entries = 262'144)
            : max_entries_(max_entries)
        {}

        [[nodiscard]] std::optional<GlobalCacheEntry> lookup(
            GlobalCacheKey const& k
        )
        {
            std::shared_lock lock(mutex_);
            auto             it = entries_.find(k);
            if (it == entries_.end())
            {
                return std::nullopt;
            }
            return it->second;
        }

        void record_lookup(bool hit)
        {
            std::unique_lock lock(mutex_);
            ++lookups_;
            if (hit)
            {
                ++hits_;
            }
        }

        void store(GlobalCacheKey k, GlobalCacheEntry e)
        {
            std::unique_lock lock(mutex_);
            if (entries_.size() >= max_entries_ && !entries_.contains(k))
            {
                return;
            }
            entries_.insert_or_assign(std::move(k), std::move(e));
            ++stores_;
        }

        void invalidate_plan(compute::PlanId plan_id)
        {
            std::unique_lock lock(mutex_);
            std::erase_if(
                entries_,
                [&](auto const& kv)
                {
                    return kv.first.plan_id == plan_id;
                }
            );
        }

        void clear()
        {
            std::unique_lock lock(mutex_);
            entries_.clear();
        }

        [[nodiscard]] GlobalCacheStats stats() const
        {
            std::shared_lock lock(mutex_);
            return {lookups_, hits_, stores_, entries_.size()};
        }
    };

    [[nodiscard]] constexpr bool is_sfinae_error(Error e) noexcept
    {
        return e == Error::Substitution || e == Error::Type
               || e == Error::Conversion || e == Error::NonConstant
               || e == Error::Bounds || e == Error::DivisionByZero
               || e == Error::Overflow || e == Error::Shift
               || e == Error::NoCandidate || e == Error::Ambiguous
               || e == Error::Deleted;
    }

    // Single-owner scheduling; no callback or recursive C++ instantiation
    // stack. Keys include revision and visibility environment, and separate
    // SFINAE from hard failure.
    class Engine final
    {
        struct Instance
        {
            Key const*                                  key;
            std::shared_ptr<Definition const>           definition;
            State                                       state = State::Queued;
            Error                                       error = Error::None;
            std::uint32_t                               pc    = 0;
            std::size_t                                 depth = 1;
            std::vector<Slot>                           slots;
            std::vector<Argument>                       results;
            std::optional<Ticket>                       ticket;
            InstanceId                                  waiting{};
            std::uint32_t                               destination = 0;
            std::vector<InstanceId>                     waiters;
            std::vector<std::pair<std::uint32_t, Slot>> saved;
            bool                                        compacted = false;
        };

        Types&                                    types_;
        Limits                                    l_;
        std::shared_ptr<compute::Store>           store_;
        std::shared_ptr<GlobalInstantiationCache> global_cache_;
        std::uint64_t owner_  = ast::identity_detail::allocate_store(),
                      serial_ = 0, profile_ = 1, meta_owner_ = 0;
        std::map<
            std::pair<std::uint64_t, std::uint64_t>,
            std::shared_ptr<Definition const>>
            definitions_;
        std::map<compute::PlanId, std::shared_ptr<Definition const>>
                                  interned_plans_;
        std::map<Key, InstanceId> cache_;
        std::deque<Instance>      instances_;
        std::deque<InstanceId>    ready_;
        Stats                     stats_;
        std::size_t               edges_    = 0;
        bool                      poisoned_ = false;

        static bool finished(State s) noexcept
        {
            return s >= State::Complete;
        }

        Instance& instance(InstanceId id)
        {
            if (id.owner != owner_ || !id.slot || id.slot > instances_.size())
            {
                fail(Error::Missing, "foreign template instance");
            }
            return instances_[std::size_t(id.slot - 1)];
        }

        Instance const& instance(InstanceId id) const
        {
            return const_cast<Engine*>(this)->instance(id);
        }

        void validate(Argument a)
        {
            if (a.kind != ArgKind::Meta && a.meta != vm::MetaValue{})
            {
                fail(Error::Type, "unexpected reflection payload");
            }
            if (a.kind == ArgKind::Type)
            {
                if (!types_.owns(a.type) || a.entity || a.value != Integer{})
                {
                    fail(Error::Type, "invalid type argument");
                }
            }
            else if (a.kind == ArgKind::Value)
            {
                auto f = types_.owns(a.type) ? types_.integral(a.type)
                                             : std::nullopt;
                if (!f || !a.value.valid() || a.value.format != f->format
                    || a.entity)
                {
                    fail(Error::Type, "invalid integral NTTP");
                }
            }
            else if (a.kind == ArgKind::Template)
            {
                if (!a.entity || a.type != TypeId{} || a.value != Integer{})
                {
                    fail(Error::Type, "invalid template argument");
                }
            }
            else if (a.kind == ArgKind::Meta)
            {
                if (!types_.owns(a.type) || a.type != types_.meta_info()
                    || a.entity || a.value != Integer{} || !a.meta.valid()
                    || a.meta.owner != meta_owner_)
                {
                    fail(Error::Type, "invalid reflection NTTP");
                }
            }
            else
            {
                fail(Error::Type, "unknown argument kind");
            }
        }

        void validate_definition(Definition const& d)
        {
            if (!d.entity || !d.revision || !d.slots
                || d.slots > l_.slots_per_instance
                || d.parameters.size() > d.slots
                || d.parameters.size() > l_.arguments || d.code.empty()
                || d.code.size() > l_.code || d.constants.size() > l_.arguments
                || d.programs.size() > l_.arguments)
            {
                fail(Error::Type, "invalid template definition shape");
            }
            for (std::size_t i = 0; i < d.parameters.size(); ++i)
            {
                auto& p = d.parameters[i];
                if (p.kind > ArgKind::Meta
                    || (p.pack
                        && (i + 1 != d.parameters.size() || p.default_value)))
                {
                    fail(Error::Type, "unsupported pack position");
                }
                if ((p.kind == ArgKind::Meta
                     && p.value_type != types_.meta_info())
                    || (p.value_type && p.kind != ArgKind::Meta
                        && (!types_.owns(p.value_type)
                            || p.kind != ArgKind::Value
                            || !types_.integral(p.value_type))))
                {
                    fail(Error::Type, "invalid value parameter type");
                }
                if (p.default_value)
                {
                    validate(*p.default_value);
                    if (p.default_value->kind != p.kind)
                    {
                        fail(Error::Type, "default argument kind");
                    }
                }
            }
            for (auto a : d.constants)
            {
                validate(a);
            }
            if (d.program_results.size() != d.programs.size())
            {
                fail(Error::Type, "VM result type arity");
            }
            for (std::size_t i = 0; i < d.programs.size(); ++i)
            {
                if (!d.programs[i] || !types_.owns(d.program_results[i])
                    || (!types_.integral(d.program_results[i])
                        && d.program_results[i] != types_.meta_info()))
                {
                    fail(
                        Error::Type,
                        "invalid constant evaluation program or result type"
                    );
                }
            }
            auto slot = [&](std::uint32_t s)
            {
                if (s >= d.slots)
                {
                    fail(Error::Type, "invalid slot index");
                }
            };
            auto pc = [&](std::uint32_t s)
            {
                if (s >= d.code.size())
                {
                    fail(Error::Type, "invalid FSM jump");
                }
            };
            auto window = [&](std::uint32_t a, std::uint32_t b)
            {
                if (a > d.slots || b > d.slots - a)
                {
                    fail(Error::Type, "invalid slot window");
                }
            };
            for (auto i : d.code)
            {
                if (i.op >= Op::Count)
                {
                    fail(Error::Type, "unknown template opcode");
                }
                switch (i.op)
                {
                    case Op::Copy:
                    case Op::Qualify:
                    case Op::Pointer:
                    case Op::LRef:
                    case Op::RRef:
                    case Op::PackSize:
                        slot(i.dst);
                        slot(i.a);
                        break;
                    case Op::Constant:
                        slot(i.dst);
                        if (i.aux >= d.constants.size())
                        {
                            fail(Error::Type, "invalid argument constant");
                        }
                        break;
                    case Op::Array:
                    case Op::PackAt:
                    case Op::Same:
                        slot(i.dst);
                        slot(i.a);
                        slot(i.b);
                        break;
                    case Op::Function:
                        slot(i.dst);
                        slot(i.a);
                        window(i.b, i.aux);
                        break;
                    case Op::Require:
                    case Op::Emit:
                        slot(i.a);
                        break;
                    case Op::Eval:
                        slot(i.dst);
                        window(i.a, i.b);
                        if (i.aux >= d.programs.size()
                            || i.immediate >= d.programs[i.aux]->size())
                        {
                            fail(Error::Type, "invalid VM entry");
                        }
                        if (d.programs[i.aux]
                                ->function(std::uint32_t(i.immediate))
                                .parameters
                            != i.b)
                        {
                            fail(Error::Type, "VM slot arity");
                        }
                        break;
                    case Op::Await:
                        slot(i.dst);
                        if (!i.immediate)
                        {
                            fail(Error::Type, "invalid external fact");
                        }
                        break;
                    case Op::InstantiateUnaryAlias:
                        slot(i.dst);
                        slot(i.a);
                        slot(i.b);
                        if (i.aux || i.immediate)
                        {
                            fail(Error::Type, "dynamic alias opcode payload");
                        }
                        break;
                    case Op::Instantiate:
                        slot(i.dst);
                        window(i.a, i.b);
                        if (!i.immediate || !i.aux)
                        {
                            fail(Error::Type, "invalid nested template key");
                        }
                        break;
                    case Op::Branch:
                        slot(i.a);
                        pc(i.b);
                        pc(i.aux);
                        break;
                    case Op::Jump:
                        pc(i.aux);
                        break;
                    case Op::Complete:
                        break;
                    default:
                        fail(Error::Type, "invalid template plan");
                }
            }
        }

        static void optimize_definition(Definition& d, Limits const& limits)
        {
            d.logical_slots = d.slots;
            d.colored       = false;
            d.suspension.clear();
            if (!limits.color_slots)
            {
                return;
            }
            auto        pinned  = std::uint32_t(d.parameters.size());
            std::size_t windows = 0;
            for (auto i : d.code)
            {
                std::uint32_t a = 0, n = 0;
                if (i.op == Op::Function)
                {
                    a = i.b;
                    n = i.aux;
                }
                else if (i.op == Op::Eval || i.op == Op::Instantiate)
                {
                    a = i.a;
                    n = i.b;
                }
                if (n)
                {
                    if (n > limits.coloring_budget.work - windows)
                    {
                        return;
                    }
                    windows += n;
                    pinned = std::max(pinned, a + n);
                }
            }
            if (d.code.size() > limits.coloring_budget.work)
            {
                return;
            }
            std::vector<coloring::Flow> flows(d.code.size());
            auto visit = [&](auto& i, auto& f, auto use, auto def, auto window)
            {
                switch (i.op)
                {
                    case Op::Copy:
                    case Op::Qualify:
                    case Op::Pointer:
                    case Op::LRef:
                    case Op::RRef:
                    case Op::PackSize:
                        use(i.a);
                        def(i.dst);
                        break;
                    case Op::Constant:
                        def(i.dst);
                        break;
                    case Op::Array:
                    case Op::PackAt:
                    case Op::Same:
                        use(i.a);
                        use(i.b);
                        def(i.dst);
                        break;
                    case Op::Function:
                        use(i.a);
                        window(i.b, i.aux, false);
                        def(i.dst);
                        break;
                    case Op::Require:
                    case Op::Emit:
                        use(i.a);
                        break;
                    case Op::Eval:
                        window(i.a, i.b, true);
                        def(i.dst);
                        break;
                    case Op::Instantiate:
                        window(i.a, i.b, true);
                        def(i.dst);
                        f.suspend = 1;
                        break;
                    case Op::InstantiateUnaryAlias:
                        use(i.a);
                        use(i.b);
                        def(i.dst);
                        f.suspend = 1;
                        break;
                    case Op::Await:
                        def(i.dst);
                        f.suspend = 2;
                        break;
                    case Op::Branch:
                        use(i.a);
                        f.first  = i.b;
                        f.second = i.aux;
                        break;
                    case Op::Jump:
                        f.first = i.aux;
                        break;
                    case Op::Complete:
                        f.first = coloring::none;
                        break;
                    default:
                        break;
                }
            };
            for (std::uint32_t pc = 0; pc < d.code.size(); ++pc)
            {
                auto& f = flows[pc];
                f.first = pc + 1 < d.code.size() ? pc + 1 : coloring::none;
                visit(
                    d.code[pc],
                    f,
                    [&](auto& r)
                    {
                        f.uses.push_back(r);
                    },
                    [&](auto& r)
                    {
                        f.def = r;
                    },
                    [&](auto a, auto n, bool)
                    {
                        for (std::uint32_t j = 0; j < n; ++j)
                        {
                            f.uses.push_back(a + j);
                        }
                    }
                );
            }
            auto p =
                coloring::color(d.slots, pinned, flows, limits.coloring_budget);
            if (!p.analyzed)
            {
                return;
            }
            for (auto& i : d.code)
            {
                coloring::Flow dummy;
                auto           remap = [&](auto& r)
                {
                    r = p.colors[r];
                };
                visit(
                    i,
                    dummy,
                    remap,
                    remap,
                    [&](auto, auto n, bool a)
                    {
                        if (!n)
                        {
                            if (a)
                            {
                                i.a = 0;
                            }
                            else
                            {
                                i.b = 0;
                            }
                        }
                    }
                );
            }
            d.slots      = p.physical;
            d.colored    = true;
            d.suspension = std::move(p.saved);
        }

        static compute::Bytes encode_plan(Definition const& d)
        {
            compute::Bytes        b{'L', 'S', 'P', 2};
            constexpr std::size_t max = 64u << 20;
            auto                  put = [&](std::uint64_t x, unsigned n)
            {
                if (n > max - b.size())
                {
                    fail(Error::Budget, "template plan bytes");
                }
                for (unsigned j = 0; j < n; ++j)
                {
                    b.push_back(std::uint8_t(x >> (j * 8)));
                }
            };
            auto type = [&](TypeId t)
            {
                put(t.owner, 8);
                put(t.slot, 4);
            };
            auto arg = [&](Argument a)
            {
                put(unsigned(a.kind), 1);
                type(a.type);
                put(a.value.format.width, 1);
                put(a.value.format.sign, 1);
                put(a.value.format.boolean, 1);
                put(a.value.bits, 8);
                put(a.entity, 8);
                put(a.meta.owner, 8);
                put(a.meta.slot, 4);
            };
            put(d.logical_slots, 4);
            put(d.slots, 4);
            put(d.colored, 1);
            put(d.parameters.size(), 8);
            for (auto p : d.parameters)
            {
                put(unsigned(p.kind), 1);
                put(p.pack, 1);
                type(p.value_type);
                put(bool(p.default_value), 1);
                if (p.default_value)
                {
                    arg(*p.default_value);
                }
            }
            put(d.constants.size(), 8);
            for (auto a : d.constants)
            {
                arg(a);
            }
            put(d.code.size(), 8);
            for (auto i : d.code)
            {
                put(unsigned(i.op), 1);
                put(i.dst, 4);
                put(i.a, 4);
                put(i.b, 4);
                put(i.aux, 4);
                put(i.immediate, 8);
            }
            put(d.stored_programs.size(), 8);
            for (std::size_t i = 0; i < d.stored_programs.size(); ++i)
            {
                auto id = d.stored_programs[i];
                put(id.owner, 8);
                put(id.slot, 8);
                type(d.program_results[i]);
            }
            put(d.suspension.size(), 8);
            for (auto& [pc, slots] : d.suspension)
            {
                put(pc, 4);
                put(slots.size(), 8);
                for (auto v : slots)
                {
                    put(v, 4);
                }
            }
            return b;
        }

        void suspend(Instance& x)
        {
            if (!x.definition->colored)
            {
                return;
            }
            auto it = x.definition->suspension.find(x.pc);
            if (it == x.definition->suspension.end())
            {
                fail(Error::Conflict, "missing suspension liveness");
            }
            std::vector<std::pair<std::uint32_t, Slot>> saved;
            saved.reserve(it->second.size());
            for (auto r : it->second)
            {
                if (!std::holds_alternative<std::monostate>(x.slots[r]))
                {
                    saved.emplace_back(r, x.slots[r]);
                }
            }
            x.saved = std::move(saved);
            std::vector<Slot>{}.swap(x.slots);
            x.compacted = true;
            ++stats_.suspended_instances;
            stats_.saved_slots += x.saved.size();
            stats_.peak_saved_slots =
                std::max(stats_.peak_saved_slots, stats_.saved_slots);
        }

        void restore(Instance& x)
        {
            if (!x.compacted)
            {
                return;
            }
            std::vector<Slot> slots(x.definition->slots);
            for (auto& [r, v] : x.saved)
            {
                slots[r] = v;
            }
            x.slots = std::move(slots);
            stats_.saved_slots -= x.saved.size();
            --stats_.suspended_instances;
            std::vector<std::pair<std::uint32_t, Slot>>{}.swap(x.saved);
            x.compacted = false;
        }

        Argument arg(Instance const& x, std::uint32_t i) const
        {
            auto p = std::get_if<Argument>(&x.slots[i]);
            if (!p)
            {
                fail(Error::Substitution, "unbound or pack-valued slot");
            }
            return *p;
        }

        TypeId type(Instance const& x, std::uint32_t i) const
        {
            auto a = arg(x, i);
            if (a.kind != ArgKind::Type)
            {
                fail(Error::Substitution, "expected type slot");
            }
            return a.type;
        }

        Integer number(Instance const& x, std::uint32_t i) const
        {
            auto a = arg(x, i);
            if (a.kind != ArgKind::Value)
            {
                fail(Error::Substitution, "expected integral slot");
            }
            return a.value;
        }

        std::span<Argument const> pack(Instance const& x, std::uint32_t i) const
        {
            auto p = std::get_if<Pack>(&x.slots[i]);
            if (!p)
            {
                fail(Error::Substitution, "expected pack slot");
            }
            return p->values;
        }

        Argument boolean(bool b)
        {
            return Argument::value_arg(
                types_.builtin(Builtin::Bool),
                Integer::truth(b)
            );
        }

        Argument size_value(std::uint64_t n)
        {
            auto t  = types_.target();
            auto b  = t.pointer_bits == t.int_bits    ? Builtin::UInt
                      : t.pointer_bits == t.long_bits ? Builtin::ULong
                                                      : Builtin::ULongLong;
            auto id = types_.builtin(b);
            auto f  = types_.integral(id)->format;
            if (n > mask(f.width))
            {
                fail(Error::Budget, "size value exceeds target size_t");
            }
            return Argument::value_arg(id, Integer::make(f, n));
        }

        Argument canonical(Parameter p, Argument a)
        {
            if (a.kind != p.kind)
            {
                fail(Error::Substitution, "wrong template argument kind");
            }
            if (p.kind == ArgKind::Meta)
            {
                if (p.value_type != a.type)
                {
                    fail(Error::Substitution, "reflection NTTP type mismatch");
                }
                return a;
            }
            if (p.value_type && p.value_type != a.type)
            {
                auto f = types_.integral(p.value_type)->format;
                auto v = a.value.cast(f);
                if (v.negative() != a.value.negative()
                    || v.magnitude() != a.value.magnitude())
                {
                    fail(Error::Substitution, "narrowing NTTP conversion");
                }
                a = Argument::value_arg(p.value_type, v);
            }
            return a;
        }

        std::vector<Argument> canonical_arguments(
            Definition const&         d,
            std::span<Argument const> args
        )
        {
            std::vector<Argument> result;
            std::size_t           pos = 0;
            for (auto p : d.parameters)
            {
                if (p.pack)
                {
                    while (pos < args.size())
                    {
                        result.push_back(canonical(p, args[pos++]));
                    }
                    break;
                }
                if (pos < args.size())
                {
                    result.push_back(canonical(p, args[pos++]));
                }
                else if (p.default_value)
                {
                    result.push_back(canonical(p, *p.default_value));
                }
                else
                {
                    fail(Error::Substitution, "missing template argument");
                }
            }
            if (pos != args.size())
            {
                fail(Error::Substitution, "surplus template argument");
            }
            return result;
        }

        void bind(Instance& x)
        {
            std::size_t p = 0;
            for (std::size_t i = 0; i < x.definition->parameters.size(); ++i)
            {
                auto spec = x.definition->parameters[i];
                if (spec.pack)
                {
                    x.slots[i] =
                        Pack{std::span<Argument const>(x.key->args).subspan(p)};
                    p = x.key->args.size();
                }
                else
                {
                    x.slots[i] = x.key->args[p++];
                }
            }
            x.state = State::Substitution;
        }

        void release(Instance& x)
        {
            stats_.live_slots -= x.definition->slots;
            if (x.compacted)
            {
                stats_.saved_slots -= x.saved.size();
                --stats_.suspended_instances;
                x.compacted = false;
            }
            std::vector<std::pair<std::uint32_t, Slot>>{}.swap(x.saved);
            std::vector<Slot>{}.swap(x.slots);
            x.ticket.reset();
            x.waiting = {};
        }

        void end(InstanceId id, State s, Error e)
        {
            auto& x = instance(id);
            if (finished(x.state))
            {
                return;
            }
            x.state = s;
            x.error = e;
            if (s != State::Complete)
            {
                x.results.clear();
            }
            if (global_cache_ && (s == State::Complete || s == State::Sfinae)
                && x.key->dependencies.empty())
            {
                global_cache_->store(
                    {x.definition->plan_id,
                     profile_,
                     x.key->environment,
                     x.key->args,
                     x.key->context},
                    {s, e, x.results}
                );
            }
            release(x);
            auto waiters = std::move(x.waiters);
            edges_ -= waiters.size();
            for (auto w : waiters)
            {
                auto& parent = instance(w);
                if (parent.state == State::WaitingInstance
                    && parent.waiting == id)
                {
                    ready_.push_back(w);
                    parent.state = State::Substitution;
                }
            }
        }

        void fail_instance(InstanceId id, Error e)
        {
            auto& x = instance(id);
            bool  sfinae =
                x.key->context == Context::Immediate && is_sfinae_error(e);
            end(id, sfinae ? State::Sfinae : State::Failed, e);
        }

        InstanceId request_inner(Key key, std::size_t depth)
        {
            if (poisoned_)
            {
                fail(Error::Conflict, "template engine poisoned");
            }
            if (!key.environment || key.context > Context::Required
                || key.args.size() > l_.arguments || depth > l_.depth)
            {
                fail(Error::Budget, "invalid request or instantiation depth");
            }
            if (key.dependencies.size() > l_.arguments)
            {
                fail(Error::Budget, "template dependency key budget");
            }
            std::ranges::sort(key.dependencies);
            for (std::size_t j = 0; j < key.dependencies.size(); ++j)
            {
                auto dep = key.dependencies[j];
                if (!dep.fact || !dep.version
                    || (j && key.dependencies[j - 1].fact == dep.fact))
                {
                    fail(Error::Type, "invalid template dependency key");
                }
            }
            if (!store_->current(key.dependencies))
            {
                fail(Error::Conflict, "stale instantiation inputs");
            }
            for (auto a : key.args)
            {
                validate(a);
            }
            auto d = definitions_.find({key.entity, key.revision});
            if (d == definitions_.end())
            {
                fail(Error::Missing, "undefined template revision");
            }
            key.args = canonical_arguments(*d->second, key.args);
            if (key.args.size() > l_.arguments)
            {
                fail(Error::Budget, "canonical argument budget");
            }
            ++stats_.requests;
            if (auto i = cache_.find(key); i != cache_.end())
            {
                ++stats_.cache_hits;
                return i->second;
            }
            if (global_cache_ && key.dependencies.empty())
            {
                GlobalCacheKey gk{
                    d->second->plan_id,
                    profile_,
                    key.environment,
                    key.args,
                    key.context
                };
                if (auto hit = global_cache_->lookup(gk))
                {
                    global_cache_->record_lookup(true);
                    ++stats_.cache_hits;
                    ++stats_.global_cache_hits;
                    if (instances_.size() >= l_.instances)
                    {
                        fail(Error::Budget, "template instance budget");
                    }
                    InstanceId id{owner_, instances_.size() + 1};
                    auto       it = cache_.emplace(std::move(key), id).first;
                    try
                    {
                        Instance inst{
                            &it->first,
                            d->second,
                            hit->state,
                            hit->error,
                            0,
                            depth,
                            {},
                            hit->results
                        };
                        instances_.push_back(std::move(inst));
                    }
                    catch (...)
                    {
                        cache_.erase(it);
                        throw;
                    }
                    stats_.instances = instances_.size();
                    return id;
                }
                global_cache_->record_lookup(false);
            }
            if (instances_.size() >= l_.instances
                || d->second->slots > l_.slots - stats_.live_slots)
            {
                fail(Error::Budget, "template instance/slot budget");
            }
            InstanceId id{owner_, instances_.size() + 1};
            auto       count = d->second->slots;
            auto       it    = cache_.emplace(std::move(key), id).first;
            try
            {
                instances_.push_back(
                    Instance{
                        &it->first,
                        d->second,
                        State::Queued,
                        Error::None,
                        0,
                        depth,
                        std::vector<Slot>(count)
                    }
                );
                try
                {
                    ready_.push_back(id);
                }
                catch (...)
                {
                    instances_.pop_back();
                    throw;
                }
            }
            catch (...)
            {
                cache_.erase(it);
                throw;
            }
            stats_.instances = instances_.size();
            stats_.live_slots += count;
            stats_.peak_slots = std::max(stats_.peak_slots, stats_.live_slots);
            return id;
        }

        bool cycle(InstanceId parent, InstanceId child)
        {
            for (std::size_t n = 0; child; ++n)
            {
                if (child == parent)
                {
                    return true;
                }
                if (n >= l_.depth)
                {
                    fail(Error::Budget, "template dependency depth");
                }
                child = instance(child).waiting;
            }
            return false;
        }

        void execute(InstanceId id, std::stop_token stop)
        {
            auto& x = instance(id);
            if (finished(x.state) || x.state == State::WaitingFact
                || x.state == State::WaitingInstance)
            {
                return;
            }
            if (!store_->current(x.key->dependencies))
            {
                fail(Error::Conflict, "stale instantiation inputs");
            }
            restore(x);
            if (x.state == State::Queued)
            {
                x.state = State::Binding;
                bind(x);
                return;
            }
            if (x.pc >= x.definition->code.size())
            {
                fail(Error::Substitution, "fell off instantiation plan");
            }
            auto i     = x.definition->code[x.pc];
            auto store = [&](Argument a)
            {
                x.slots[i.dst] = a;
            };
            switch (i.op)
            {
                case Op::Copy:
                    if (std::holds_alternative<std::monostate>(x.slots[i.a]))
                    {
                        fail(Error::Substitution, "copy of unbound slot");
                    }
                    x.slots[i.dst] = x.slots[i.a];
                    break;
                case Op::Constant:
                    store(x.definition->constants[i.aux]);
                    break;
                case Op::Qualify:
                    if (i.immediate > unsigned(CV::ConstVolatile))
                    {
                        fail(Error::Type, "invalid cv operand");
                    }
                    store(
                        Argument::type_arg(
                            types_.qualify(type(x, i.a), CV(i.immediate))
                        )
                    );
                    break;
                case Op::Pointer:
                    store(Argument::type_arg(types_.pointer(type(x, i.a))));
                    break;
                case Op::LRef:
                case Op::RRef:
                    store(
                        Argument::type_arg(
                            types_.ref(type(x, i.a), i.op == Op::LRef)
                        )
                    );
                    break;
                case Op::Array:
                {
                    auto n = number(x, i.b);
                    if (n.negative() || !n.bits)
                    {
                        fail(Error::Substitution, "invalid array bound");
                    }
                    store(
                        Argument::type_arg(types_.array(type(x, i.a), n.bits))
                    );
                    break;
                }
                case Op::Function:
                {
                    std::vector<TypeId> args;
                    args.reserve(i.aux);
                    for (std::uint32_t j = 0; j < i.aux; ++j)
                    {
                        args.push_back(type(x, i.b + j));
                    }
                    store(
                        Argument::type_arg(
                            types_.function(type(x, i.a), std::move(args))
                        )
                    );
                    break;
                }
                case Op::PackSize:
                    store(size_value(pack(x, i.a).size()));
                    break;
                case Op::PackAt:
                {
                    auto n = number(x, i.b);
                    auto p = pack(x, i.a);
                    if (n.negative() || n.bits >= p.size())
                    {
                        fail(Error::Substitution, "pack index out of bounds");
                    }
                    store(p[std::size_t(n.bits)]);
                    break;
                }
                case Op::Same:
                    store(boolean(arg(x, i.a) == arg(x, i.b)));
                    break;
                case Op::Require:
                {
                    auto v = number(x, i.a);
                    if (!v.format.boolean)
                    {
                        fail(Error::Substitution, "constraint must be bool");
                    }
                    if (!v.truth())
                    {
                        fail(Error::Substitution, "unsatisfied constraint");
                    }
                    break;
                }
                case Op::Eval:
                {
                    std::vector<vm::Value> args;
                    args.reserve(i.b);
                    for (std::uint32_t j = 0; j < i.b; ++j)
                    {
                        auto a = arg(x, i.a + j);
                        if (a.kind == ArgKind::Meta)
                        {
                            args.emplace_back(a.meta);
                        }
                        else
                        {
                            args.emplace_back(number(x, i.a + j));
                        }
                    }
                    auto r = store_->evaluate(
                        x.definition->stored_programs[i.aux],
                        std::uint32_t(i.immediate),
                        args,
                        {.profile      = profile_,
                         .environment  = x.key->environment,
                         .dependencies = x.key->dependencies},
                        l_.evaluation,
                        stop
                    );
                    if (r.status != Status::Valid)
                    {
                        fail(
                            r.status == Status::Limit
                                    || r.status == Status::Unsupported
                                ? r.error
                                : Error::NonConstant,
                            "constant template evaluation failed"
                        );
                    }
                    auto ty = x.definition->program_results[i.aux];
                    if (ty == types_.meta_info())
                    {
                        auto m = std::get_if<vm::MetaValue>(&r.value);
                        if (!m)
                        {
                            fail(Error::Type, "expected VM reflection result");
                        }
                        auto a = Argument::meta_arg(ty, *m);
                        validate(a);
                        store(a);
                        break;
                    }
                    auto v = std::get_if<Integer>(&r.value);
                    if (!v)
                    {
                        fail(
                            Error::Unsupported,
                            "non-integral constant template result"
                        );
                    }
                    if (types_.integral(ty)->format != v->format)
                    {
                        fail(Error::Type, "VM result format mismatch");
                    }
                    store(Argument::value_arg(ty, *v));
                    break;
                }
                case Op::Await:
                    if (!x.key->dependencies.empty()
                        && std::ranges::find(
                               x.key->dependencies,
                               i.immediate,
                               &compute::Dependency::fact
                           ) == x.key->dependencies.end())
                    {
                        fail(
                            Error::Missing,
                            "awaited fact is not in the declared revision set"
                        );
                    }
                    if (serial_ == std::numeric_limits<std::uint64_t>::max())
                    {
                        fail(Error::Budget, "fact ticket exhausted");
                    }
                    x.ticket = Ticket{id, ++serial_, i.dst, i.immediate};
                    x.state  = State::WaitingFact;
                    suspend(x);
                    return;
                case Op::InstantiateUnaryAlias:
                case Op::Instantiate:
                {
                    std::vector<Argument> args;
                    auto                  entity   = i.immediate;
                    auto                  revision = i.aux;
                    if (i.op == Op::InstantiateUnaryAlias)
                    {
                        auto target = arg(x, i.a);
                        if (target.kind != ArgKind::Template)
                        {
                            fail(
                                Error::Substitution,
                                "expected template identity"
                            );
                        }
                        entity   = target.entity;
                        revision = 1;
                        auto it  = definitions_.find({entity, revision});
                        if (it == definitions_.end()
                            || it->second->parameters.size() != 1
                            || it->second->parameters[0].kind != ArgKind::Type
                            || it->second->parameters[0].pack)
                        {
                            fail(
                                Error::Substitution,
                                "template argument signature mismatch"
                            );
                        }
                        args.push_back(Argument::type_arg(type(x, i.b)));
                    }
                    else
                    {
                        args.reserve(i.b);
                        for (std::uint32_t j = 0; j < i.b; ++j)
                        {
                            args.push_back(arg(x, i.a + j));
                        }
                    }
                    auto child_ctx = x.key->context == Context::Immediate
                                         ? Context::Immediate
                                         : Context::Required;
                    auto child     = request_inner(
                        {entity,
                         revision,
                         x.key->environment,
                         std::move(args),
                         child_ctx,
                         x.key->dependencies},
                        x.depth + 1
                    );
                    auto& c = instance(child);
                    if (c.state == State::Complete)
                    {
                        if (c.results.size() != 1)
                        {
                            fail(Error::Substitution, "nested result arity");
                        }
                        store(c.results[0]);
                        x.waiting = {};
                        break;
                    }
                    if (finished(c.state))
                    {
                        if (c.state == State::Sfinae
                            && x.key->context == Context::Immediate)
                        {
                            end(id, State::Sfinae, c.error);
                        }
                        else
                        {
                            end(id, State::Failed, c.error);
                        }
                        return;
                    }
                    if (cycle(id, child))
                    {
                        fail(Error::Cycle, "recursive completeness demand");
                    }
                    if (edges_ >= l_.edges)
                    {
                        fail(Error::Budget, "template dependency budget");
                    }
                    c.waiters.push_back(id);
                    ++edges_;
                    x.waiting     = child;
                    x.destination = i.dst;
                    x.state       = State::WaitingInstance;
                    suspend(x);
                    return;
                }
                case Op::Branch:
                {
                    auto v = number(x, i.a);
                    if (!v.format.boolean)
                    {
                        fail(Error::Substitution, "FSM branch requires bool");
                    }
                    x.pc = v.truth() ? i.b : i.aux;
                    return;
                }
                case Op::Jump:
                    x.pc = i.aux;
                    return;
                case Op::Emit:
                    if (x.results.size() >= l_.results)
                    {
                        fail(Error::Budget, "template result budget");
                    }
                    x.results.push_back(arg(x, i.a));
                    break;
                case Op::Complete:
                    end(id, State::Complete, Error::None);
                    return;
                default:
                    fail(Error::Unsupported, "unsupported template operation");
            }
            ++x.pc;
        }

        void poison() noexcept
        {
            poisoned_ = true;
            ready_.clear();
            for (auto& x : instances_)
            {
                if (!finished(x.state))
                {
                    x.state = State::Failed;
                    x.error = Error::Conflict;
                    x.results.clear();
                    release(x);
                }
            }
            for (auto& x : instances_)
            {
                x.waiters.clear();
            }
            edges_ = 0;
        }

      public:

        explicit Engine(
            Types&                                    t,
            Limits                                    l            = {},
            std::shared_ptr<compute::Store>           store        = {},
            std::uint64_t                             profile      = 1,
            std::uint64_t                             meta_owner   = 0,
            std::shared_ptr<GlobalInstantiationCache> global_cache = {}
        )
            : types_(t)
            , l_(l)
            , store_(
                  store ? std::move(store)
                        : std::make_shared<compute::Store>(t.target())
              )
            , global_cache_(std::move(global_cache))
            , profile_(profile)
            , meta_owner_(meta_owner)
        {
            l_.validate();
            if (!profile_)
            {
                fail(Error::Type, "invalid instantiation profile");
            }
            auto a = t.target(), b = store_->target();
            if (a != b)
            {
                fail(Error::Type, "computation store target mismatch");
            }
        }

        Engine(Engine const&)            = delete;
        Engine& operator=(Engine const&) = delete;

        void set_global_cache(std::shared_ptr<GlobalInstantiationCache> cache)
        {
            global_cache_ = std::move(cache);
        }

        [[nodiscard]] std::shared_ptr<GlobalInstantiationCache>
        global_cache() const noexcept
        {
            return global_cache_;
        }

        void define(Definition d)
        {
            if (poisoned_)
            {
                fail(Error::Conflict, "template engine poisoned");
            }
            validate_definition(d);
            auto key = std::pair{d.entity, d.revision};
            if (definitions_.contains(key))
            {
                fail(Error::Conflict, "template revision already registered");
            }
            if (definitions_.size() >= l_.definitions)
            {
                fail(Error::Budget, "template definition budget");
            }
            d.stored_programs.clear();
            for (auto& p : d.programs)
            {
                d.stored_programs.push_back(store_->intern(*p));
            }
            optimize_definition(d, l_);
            validate_definition(d);
            auto logical = d.logical_slots, physical = d.slots;
            d.plan_id = store_->intern_plan(encode_plan(d));
            auto plan = d.plan_id;
            auto it   = interned_plans_.find(plan);
            if (it == interned_plans_.end())
            {
                std::vector<std::shared_ptr<vm::Program const>>{}.swap(
                    d.programs
                );
                it = interned_plans_
                         .emplace(
                             plan,
                             std::make_shared<Definition const>(std::move(d))
                         )
                         .first;
            }
            definitions_.emplace(key, it->second);
            stats_.logical_slots += logical;
            stats_.physical_slots += physical;
        }

        [[nodiscard]] bool has_definition(
            std::uint64_t entity,
            std::uint64_t revision
        ) const noexcept
        {
            return definitions_.contains({entity, revision});
        }

        [[nodiscard]] compute::PlanId plan_for(
            std::uint64_t entity,
            std::uint64_t revision
        ) const
        {
            auto i = definitions_.find({entity, revision});
            if (i == definitions_.end())
            {
                fail(Error::Missing, "undefined template revision");
            }
            return i->second->plan_id;
        }

        // Normalize a primary template's arguments without executing its plan.
        // Specialization selection must precede instantiation.
        [[nodiscard]] std::vector<Argument> normalize_arguments(
            std::uint64_t             entity,
            std::uint64_t             revision,
            std::span<Argument const> args
        )
        {
            if (poisoned_)
            {
                fail(Error::Conflict, "template engine poisoned");
            }
            if (args.size() > l_.arguments)
            {
                fail(Error::Budget, "template argument budget");
            }
            for (auto a : args)
            {
                validate(a);
            }
            auto it = definitions_.find({entity, revision});
            if (it == definitions_.end())
            {
                fail(Error::Missing, "undefined template revision");
            }
            auto out = canonical_arguments(*it->second, args);
            if (out.size() > l_.arguments)
            {
                fail(Error::Budget, "canonical argument budget");
            }
            return out;
        }

        [[nodiscard]] InstanceId request(Key k)
        {
            return request_inner(std::move(k), 1);
        }

        [[nodiscard]] Snapshot inspect(InstanceId id) const
        {
            auto& x = instance(id);
            if (!store_->current(x.key->dependencies))
            {
                return {State::Failed, Error::Conflict, x.pc, {}, {}};
            }
            return {x.state, x.error, x.pc, x.ticket, x.results};
        }

        [[nodiscard]] Stats stats() const noexcept
        {
            return stats_;
        }

        [[nodiscard]] compute::Store& computations() noexcept
        {
            return *store_;
        }

        [[nodiscard]] bool poisoned() const noexcept
        {
            return poisoned_;
        }

        [[nodiscard]] bool has_required_failures() const
        {
            for (auto& x : instances_)
            {
                if (x.key->context == Context::Required
                    && (x.state == State::Failed || x.state == State::Cancelled
                        || !store_->current(x.key->dependencies)))
                {
                    return true;
                }
            }
            return false;
        }

        // One instruction per ready instance, FIFO round robin. Waiting work
        // holds its slots; completed work retains only the canonical key and
        // result.
        std::size_t pump(
            std::size_t     budget = 100'000,
            std::stop_token stop   = {}
        )
        {
            if (poisoned_)
            {
                fail(Error::Conflict, "template engine poisoned");
            }
            std::size_t n = 0;
            try
            {
                while (n < budget && !ready_.empty())
                {
                    if (stop.stop_requested())
                    {
                        break;
                    }
                    auto id = ready_.front();
                    ready_.pop_front();
                    auto& x = instance(id);
                    if (finished(x.state))
                    {
                        continue;
                    }
                    ++n;
                    if (stats_.steps >= l_.steps)
                    {
                        fail_instance(id, Error::Budget);
                        continue;
                    }
                    ++stats_.steps;
                    try
                    {
                        execute(id, stop);
                    }
                    catch (Failure const& f)
                    {
                        fail_instance(id, f.code());
                    }
                    if (x.state == State::Substitution)
                    {
                        ready_.push_back(id);
                    }
                }
            }
            catch (...)
            {
                poison();
                throw;
            }
            return n;
        }

        bool deliver(Ticket ticket, Argument a)
        {
            validate(a);
            auto& x = instance(ticket.instance);
            if (x.state != State::WaitingFact || !x.ticket
                || *x.ticket != ticket)
            {
                return false;
            }
            if (!store_->current(x.key->dependencies))
            {
                cancel(ticket.instance);
                return false;
            }
            try
            {
                restore(x);
                ready_.push_back(ticket.instance);
                x.slots[ticket.slot] = a;
                x.ticket.reset();
                x.state = State::Substitution;
                ++x.pc;
            }
            catch (...)
            {
                poison();
                throw;
            }
            return true;
        }

        void cancel(InstanceId id)
        {
            auto& x = instance(id);
            if (finished(x.state))
            {
                return;
            }
            try
            {
                if (x.waiting)
                {
                    auto& wait = instance(x.waiting).waiters;
                    auto  i    = std::ranges::find_if(
                        wait,
                        [id](InstanceId waiter)
                        {
                            return waiter == id;
                        }
                    );
                    if (i != wait.end())
                    {
                        wait.erase(i);
                        --edges_;
                    }
                }
                end(id, State::Cancelled, Error::Cancelled);
            }
            catch (...)
            {
                poison();
                throw;
            }
        }
    };
    // Deduction primitive for normalized type patterns. Non-deduced contexts
    // are represented explicitly, and an inconsistent repeated slot fails
    // deduction.
    enum class PatternKind : std::uint8_t
    {
        Exact,
        Slot,
        Pointer,
        LRef,
        RRef,
        Array,
        NonDeduced
    };

    struct Pattern
    {
        PatternKind   kind = PatternKind::Exact;
        TypeId        exact{};
        std::uint32_t slot = 0, child = 0;
        std::uint64_t extent = 0;
    };

    inline Status deduce(
        Types&                           t,
        std::span<Pattern const>         patterns,
        std::uint32_t                    root,
        TypeId                           actual,
        std::span<std::optional<TypeId>> slots,
        std::size_t                      budget = 4096
    )
    {
        if (root >= patterns.size())
        {
            fail(Error::Type, "invalid deduction root");
        }
        if (slots.size() > budget)
        {
            return Status::Limit;
        }
        auto copy =
            std::vector<std::optional<TypeId>>(slots.begin(), slots.end());
        for (;;)
        {
            if (!budget--)
            {
                return Status::Limit;
            }
            auto  p = patterns[root];
            auto& a = t.get(actual);
            switch (p.kind)
            {
                case PatternKind::Exact:
                    if (p.exact != actual)
                    {
                        return Status::Invalid;
                    }
                    break;
                case PatternKind::NonDeduced:
                    if (p.slot >= copy.size())
                    {
                        fail(Error::Type, "invalid non-deduced slot");
                    }
                    if (!copy[p.slot])
                    {
                        return Status::Pending;
                    }
                    if (*copy[p.slot] != actual)
                    {
                        return Status::Invalid;
                    }
                    break;
                case PatternKind::Slot:
                    if (p.slot >= copy.size())
                    {
                        fail(Error::Type, "invalid deduction slot");
                    }
                    if (copy[p.slot] && *copy[p.slot] != actual)
                    {
                        return Status::Invalid;
                    }
                    copy[p.slot] = actual;
                    break;
                case PatternKind::Pointer:
                case PatternKind::LRef:
                case PatternKind::RRef:
                case PatternKind::Array:
                {
                    auto k =
                        p.kind == PatternKind::Pointer ? TypeKind::Pointer
                        : p.kind == PatternKind::LRef  ? TypeKind::LReference
                        : p.kind == PatternKind::RRef  ? TypeKind::RReference
                                                       : TypeKind::Array;
                    if (a.kind != k
                        || (k == TypeKind::Array && p.extent
                            && a.extent != p.extent))
                    {
                        return Status::Invalid;
                    }
                    if (p.child >= root)
                    {
                        fail(Error::Type, "non-topological deduction pattern");
                    }
                    root   = p.child;
                    actual = a.element;
                    continue;
                }
                default:
                    fail(Error::Type, "unknown deduction pattern");
            }
            std::ranges::copy(copy, slots.begin());
            return Status::Valid;
        }
    }

    // Parallel template instantiation coordinator: partitions independent
    // instantiation requests across worker threads, each running an isolated
    // Engine backed by a shared thread-safe GlobalInstantiationCache.
    struct ParallelWorkItem
    {
        std::vector<Definition> definitions;
        Key                     request;
        std::size_t             pump_budget = 100'000;
    };

    class ParallelInstantiator final
    {
        Target                                    target_;
        Limits                                    limits_;
        std::shared_ptr<GlobalInstantiationCache> cache_;
        std::uint32_t                             threads_;

      public:

        explicit ParallelInstantiator(
            Target                                    target  = {},
            Limits                                    limits  = {},
            std::shared_ptr<GlobalInstantiationCache> cache   = {},
            std::uint32_t                             threads = 0
        )
            : target_(target)
            , limits_(limits)
            , cache_(
                  cache ? std::move(cache)
                        : std::make_shared<GlobalInstantiationCache>()
              )
            , threads_(
                  threads ? threads
                          : std::max(1u, std::thread::hardware_concurrency())
              )
        {}

        [[nodiscard]] std::shared_ptr<GlobalInstantiationCache>
        cache() const noexcept
        {
            return cache_;
        }

        [[nodiscard]] std::vector<Snapshot> run_batch(
            std::span<ParallelWorkItem const> items,
            std::stop_token                   stop = {}
        )
        {
            std::vector<Snapshot> out(items.size());
            if (items.empty())
            {
                return out;
            }
            auto worker = [&](std::size_t idx) -> Snapshot
            {
                Types  local_types(target_);
                auto   local_store = std::make_shared<compute::Store>(target_);
                Engine eng(local_types, limits_, local_store, 1, 0, cache_);
                for (auto const& def : items[idx].definitions)
                {
                    eng.define(def);
                }
                auto id = eng.request(items[idx].request);
                (void)eng.pump(items[idx].pump_budget, stop);
                return eng.inspect(id);
            };
            if (threads_ <= 1 || items.size() == 1)
            {
                for (std::size_t i = 0; i < items.size(); ++i)
                {
                    out[i] = worker(i);
                }
                return out;
            }
            std::vector<std::future<Snapshot>> futures;
            futures.reserve(items.size());
            for (std::size_t i = 0; i < items.size(); ++i)
            {
                futures.push_back(std::async(std::launch::async, worker, i));
            }
            for (std::size_t i = 0; i < items.size(); ++i)
            {
                out[i] = futures[i].get();
            }
            return out;
        }
    };
}  // namespace light::sema::templates
