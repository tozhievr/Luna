// Streaming compilation AST. No persistent PartialNode objects, no path
// copying.
export module light.ast.streaming;
import std;
export import light.ast.types;
import light.lexer.types;

export namespace light::ast::stream
{
    enum class Facet : std::uint8_t
    {
        Range,
        Name,
        Token,
        Child,
        SyntaxClosed,
        ScopeClosed,
        ExportsClosed,
        Type,
        Binding,
        Constraints,
        Layout,
        Constant,
        IR,
        Custom,
        Count
    };

    struct FieldKey
    {
        Facet                 facet   = Facet::Custom;
        Role                  role    = Role::Unspecified;
        std::uint32_t         ordinal = 0;
        friend constexpr auto operator<=>(FieldKey, FieldKey) = default;
    };

    constexpr FieldKey Field(Facet facet, std::uint32_t ordinal = 0) noexcept
    {
        return {facet, Role::Unspecified, ordinal};
    }

    constexpr FieldKey Child(Role role, std::uint32_t ordinal = 0) noexcept
    {
        return {Facet::Child, role, ordinal};
    }

    inline constexpr FieldKey ProductionSymbol = Field(Facet::Custom, 0x4c510001u);
    inline constexpr FieldKey ProductionRule = Field(Facet::Custom, 0x4c510002u);

    struct Address
    {
        NodeId                node;
        FieldKey              field;
        friend constexpr auto operator<=>(Address, Address) = default;
    };

    struct FileId
    {
        std::uint64_t session = 0, slot = 0;

        explicit constexpr operator bool() const noexcept
        {
            return session && slot;
        }

        friend constexpr auto operator<=>(FileId, FileId) = default;
    };

    struct SourceSpan
    {
        FileId                file;
        ByteRange             range;
        friend constexpr bool operator==(SourceSpan, SourceSpan) = default;
    };

    struct Absent
    {
        friend constexpr bool operator==(Absent, Absent) = default;
    };

    // Values own everything or identify session-owned data. No borrowed views
    // in messages. Text allocation is immutable from birth, and copies of Value
    // copy only a handle.
    class Value final
    {
      public:

        using Text = std::shared_ptr<std::string const>;
        using Data = std::variant<
            Absent,
            bool,
            std::uint64_t,
            std::int64_t,
            double,
            NodeId,
            SourceSpan,
            TokenKind,
            Text>;

      private:

        Data data_;

        explicit Value(Data d) noexcept
            : data_(std::move(d))
        {}

      public:

        Value() noexcept = default;

        // All variant alternatives have nonthrowing copy/move operations.
        Value(Value const& other) noexcept
            : data_(other.data_)
        {}

        Value& operator=(Value const& other) noexcept
        {
            data_ = other.data_;
            return *this;
        }

        Value(Value&&) noexcept            = default;
        Value& operator=(Value&&) noexcept = default;

        static Value boolean(bool v) noexcept
        {
            return Value{Data{v}};
        }

        static Value u64(std::uint64_t v) noexcept
        {
            return Value{Data{v}};
        }

        static Value i64(std::int64_t v) noexcept
        {
            return Value{Data{v}};
        }

        static Value real(double v) noexcept
        {
            return Value{Data{v}};
        }

        static Value node(NodeId v) noexcept
        {
            return Value{Data{v}};
        }

        static Value source(SourceSpan v) noexcept
        {
            return Value{Data{v}};
        }

        static Value token(TokenKind v) noexcept
        {
            return Value{Data{v}};
        }

        static Value text(std::string v)
        {
            return Value{
                Data{std::make_shared<std::string const>(std::move(v))}
            };
        }

        template <class T>
        [[nodiscard]] T const* get() const& noexcept
        {
            return std::get_if<T>(&data_);
        }
        template <class T>
        T const* get() const&& = delete;

        [[nodiscard]] std::size_t text_bytes() const noexcept
        {
            auto p = get<Text>();
            return p && *p ? (*p)->size() : 0;
        }

        [[nodiscard]] bool absent() const noexcept
        {
            return std::holds_alternative<Absent>(data_);
        }
    };

    static_assert(std::is_nothrow_copy_assignable_v<Value>);
    static_assert(std::is_nothrow_move_assignable_v<Value>);
    enum class Readiness : std::uint8_t
    {
        Missing,
        Available,
        Final
    };

    struct Read
    {
        Address       address;
        std::uint64_t version = 0;
        Readiness     state   = Readiness::Missing;
        Value         value;

        [[nodiscard]] bool ready() const noexcept
        {
            return state != Readiness::Missing;
        }

        [[nodiscard]] bool final() const noexcept
        {
            return state == Readiness::Final;
        }
    };

    struct Patch
    {
        Address       address;
        std::uint64_t expected = 0;
        Value         value;
        bool          final = false;
    };

    struct FinalSyntaxField
    {
        FieldKey key;
        Value    value;
    };
    class CompilationGraph;

    // Move-only transport envelope. Once apply/commit returns (or throws), the
    // envelope is destroyed. Only the installed values survive, not the
    // envelope.
    class PartialNode final
    {
        friend class CompilationGraph;
        std::vector<Patch> patches_;

      public:

        PartialNode()                                  = default;
        PartialNode(PartialNode&&) noexcept            = default;
        PartialNode& operator=(PartialNode&&) noexcept = default;
        PartialNode(PartialNode const&)                = delete;
        PartialNode& operator=(PartialNode const&)     = delete;

        void add(Patch p)
        {
            patches_.push_back(std::move(p));
        }

        void set(
            Address       a,
            Value         v,
            std::uint64_t expected = 0,
            bool          final    = false
        )
        {
            add({a, expected, std::move(v), final});
        }

        [[nodiscard]] std::size_t size() const noexcept
        {
            return patches_.size();
        }
    };
    enum class Requirement : std::uint8_t
    {
        Available,
        Final
    };

    struct Dependency
    {
        Address     address;
        Requirement required = Requirement::Final;
    };

    struct TaskId
    {
        std::uint64_t         session = 0, slot = 0;
        friend constexpr auto operator<=>(TaskId, TaskId) = default;
    };

    struct Lease
    {
        TaskId                task;
        std::uint64_t         attempt                  = 0;
        friend constexpr bool operator==(Lease, Lease) = default;
    };
    enum class TaskState : std::uint8_t
    {
        Waiting,
        Queued,
        Running,
        Done,
        Failed,
        Cancelled
    };

    struct Work
    {
        Lease         lease;
        std::uint64_t operation =
            0;  // application-defined handler ID; never a function pointer
        std::vector<Read> inputs, outputs;
        bool              final_inputs = false;

        [[nodiscard]] PartialNode result(std::span<Value const> values) const
        {
            if (values.size() != outputs.size())
            {
                throw std::invalid_argument(
                    "Light streaming AST: result arity"
                );
            }
            PartialNode p;
            for (std::size_t i = 0; i < values.size(); ++i)
            {
                p.set(
                    outputs[i].address,
                    values[i],
                    outputs[i].version,
                    final_inputs
                );
            }
            return p;
        }
    };
    enum class Delivery : std::uint8_t
    {
        Applied,
        Stale,
        Cancelled,
        Closed,
        InvalidLease
    };

    struct Limits
    {
        std::size_t   max_files = 100'000, max_nodes = 5'000'000,
                      max_fields          = 20'000'000;
        std::size_t   max_fields_per_node = 262'144, max_tasks = 2'000'000,
                      max_dependencies = 10'000'000;
        std::size_t   max_task_inputs = 4096, max_task_outputs = 4096,
                      max_batch = 8192, max_walk = 1'000'000;
        std::size_t   max_text_value = 16u << 20, max_live_text = 512u << 20;
        std::uint64_t max_source_bytes = 1ull << 34, max_attempts = 1'000'000;
    };

    struct Stats
    {
        std::size_t files = 0, nodes = 0, fields = 0, tasks = 0,
                    dependencies = 0, live_text = 0;
        std::size_t waiting = 0, queued = 0, running = 0, done = 0, failed = 0,
                    cancelled      = 0;
        std::uint64_t source_bytes = 0, commits = 0, changed_fields = 0,
                      stale_results = 0, invalidated_fields = 0;
    };

    struct NodeInfo
    {
        NodeId      id;
        NodeKind    kind;
        FileId      file;
        bool        syntax_closed;
        std::size_t fields;
    };

    struct PendingTask
    {
        TaskId               id;
        TaskState            state;
        std::vector<Address> missing;
    };

    struct InvalidationReport
    {
        std::size_t         invalidated_fields = 0;
        std::size_t         rescheduled_tasks  = 0;
        std::vector<NodeId> affected_nodes;
        std::vector<NodeId> affected_regions;
        std::vector<NodeId> preserved_regions;
    };

    struct Audit
    {
        std::size_t          missing_fields = 0, provisional_fields = 0,
                             unfinished_tasks = 0, open_syntax_nodes = 0;
        std::vector<Address> unfinished_fields;

        [[nodiscard]] bool settled() const noexcept
        {
            return !missing_fields && !provisional_fields && !unfinished_tasks
                   && !open_syntax_nodes;
        }
    };

    namespace streaming_detail
    {
        inline bool syntax(Facet f) noexcept
        {
            return f == Facet::Range || f == Facet::Name || f == Facet::Token
                   || f == Facet::Child || f == Facet::SyntaxClosed;
        }

        inline bool valid(FieldKey k) noexcept
        {
            if (k.facet >= Facet::Count || k.role >= Role::Count)
            {
                return false;
            }
            if (k.facet == Facet::Child)
            {
                return k.role != Role::Unspecified;
            }
            return k.role == Role::Unspecified
                   && (k.facet == Facet::Custom || k.ordinal == 0);
        }

        inline void count(std::uint64_t& c, std::uint64_t by = 1) noexcept
        {
            c += std::min(by, std::numeric_limits<std::uint64_t>::max() - c);
        }
    }  // namespace streaming_detail

    class CompilationGraph final
    {
        struct Task;
        enum class SyntaxState
        {
            Unclaimed,
            Parsing,
            Accepted,
            Rejected
        };

        struct SourceFile
        {
            SourceText  text;
            SyntaxState syntax = SyntaxState::Unclaimed;
            NodeId      root{};
        };

        struct Cell
        {
            Read               current;
            Task*              producer = nullptr;
            std::vector<Task*> watchers;
        };

        // A validated child always belongs to this graph. Source ranges
        // normally refer to the enclosing file. Keep just the local payload
        // in those cases and reconstruct the public Value on demand.
        struct FrozenField
        {
            struct ChildSlot
            {
                std::uint64_t slot;
            };

            struct LocalRange
            {
                std::uint32_t begin;
                std::uint32_t length;
            };

            FieldKey key;
            std::variant<
                Absent, bool, std::uint64_t, TokenKind, ChildSlot, LocalRange,
                std::unique_ptr<Value>
            > payload;

            FrozenField(FieldKey k, Value const& value, FileId file)
                : key(k)
            {
                if (auto number = value.get<std::uint64_t>())
                    payload = *number;
                else if (auto child = value.get<NodeId>())
                    payload = ChildSlot{child->slot};
                else if (auto flag = value.get<bool>())
                    payload = *flag;
                else if (auto token = value.get<TokenKind>())
                    payload = *token;
                else if (auto span = value.get<SourceSpan>(); span
                    && span->file == file
                    && std::in_range<std::uint32_t>(span->range.begin)
                    && std::in_range<std::uint32_t>(span->range.length))
                {
                    payload = LocalRange{
                        static_cast<std::uint32_t>(span->range.begin),
                        static_cast<std::uint32_t>(span->range.length)
                    };
                }
                else if (!value.absent())
                {
                    // Preserve wide offsets, foreign source references and
                    // uncommon extension values without truncation.
                    payload = std::make_unique<Value>(value);
                }
            }

            Value expand(FileId file) const noexcept
            {
                if (auto number = std::get_if<std::uint64_t>(&payload))
                    return Value::u64(*number);
                if (auto child = std::get_if<ChildSlot>(&payload))
                    return Value::node({file.session, child->slot});
                if (auto flag = std::get_if<bool>(&payload))
                    return Value::boolean(*flag);
                if (auto range = std::get_if<LocalRange>(&payload))
                    return Value::source({file, {range->begin, range->length}});
                if (auto token = std::get_if<TokenKind>(&payload))
                    return Value::token(*token);
                if (auto other = std::get_if<std::unique_ptr<Value>>(&payload))
                    return **other;
                return {};
            }
        };

        static_assert(sizeof(FrozenField) <= 24);

        struct Storage
        {
            explicit Storage(std::pmr::memory_resource* pool) : fields(pool) {}

            // Only expanded nodes can have an unfinished syntax transaction.
            bool closed = true;

            std::pmr::map<FieldKey, Cell> fields;

            // The parser publishes these fields once, at version one. Their
            // address follows from the containing node and key. Only tasks
            // need stable Cell pointers, so ordinary reads never allocate one.
            std::pmr::vector<FrozenField> frozen{fields.get_allocator().resource()};

            std::size_t size() const noexcept
            {
                return fields.size() + frozen.size();
            }

            auto find_frozen(FieldKey key) const
            {
                auto it = std::ranges::lower_bound(
                    frozen, key, {}, &FrozenField::key
                );
                return it != frozen.end() && it->key == key ? it : frozen.end();
            }

            std::optional<Read> lookup(Address a, FileId file) const
            {
                if (auto it = find_frozen(a.field); it != frozen.end())
                {
                    return Read{a, 1, Readiness::Final, it->expand(file)};
                }
                if (auto it = fields.find(a.field); it != fields.end())
                {
                    return it->second.current;
                }
                return std::nullopt;
            }

            // Preserve the ordering of the public fields() API when semantic
            // declarations and promoted task inputs interleave with syntax.
            std::vector<Read> snapshot(NodeId id, FileId file) const
            {
                std::vector<Read> result;
                result.reserve(size());
                auto next = fields.begin();
                for (auto const& f : frozen)
                {
                    while (next != fields.end() && next->first < f.key)
                    {
                        result.push_back(next++->second.current);
                    }
                    result.push_back({{id, f.key}, 1, Readiness::Final, f.expand(file)});
                }
                while (next != fields.end())
                {
                    result.push_back(next++->second.current);
                }
                return result;
            }
        };

        // A selected production is immutable. Most such nodes never acquire
        // semantic fields, so allocate the general map only on first mutation.
        // Ordinals are implicit in the child array. The graph owns its arena.
        struct Edge
        {
            std::uint32_t slot;
            Role role;
        };

        // Most expressions publish two or three immutable facts. Keep their
        // version-one values together with the syntax and create stable Cells
        // only when a subscriber, producer or incremental edit needs them.
        struct Fact
        {
            enum class Tag : std::uint8_t { Missing, Flag, Number, Reference };

            Fact const* previous;
            std::uint64_t data{};
            std::uint32_t ordinal;
            Facet facet;
            Tag tag = Tag::Missing;
            std::uint8_t count;

            // Validation guarantees a local session and no role for non-child
            // keys. Keep the entire slot and ordinal, including high bits.
            Fact(FieldKey key, Value const& value, Fact const* head)
                : previous(head), ordinal(key.ordinal), facet(key.facet),
                  count(head ? head->count + 1 : 1)
            {
                if (auto ref = value.get<NodeId>())
                {
                    tag = Tag::Reference;
                    data = ref->slot;
                }
                else if (auto number = value.get<std::uint64_t>())
                {
                    tag = Tag::Number;
                    data = *number;
                }
                else if (auto flag = value.get<bool>())
                {
                    tag = Tag::Flag;
                    data = *flag;
                }
                else if (!value.absent())
                    throw std::logic_error("unsupported compact fact");
            }

            friend bool operator==(Fact const&, Fact const&) = default;

            std::size_t hash() const noexcept
            {
                // Include the entire prefix. Equal values after different
                // earlier publications must never inherit each other's fields.
                auto h = std::hash<Fact const*>{}(previous);
                h ^= data + (h << 6) + (h >> 2);
                h ^= ordinal + (h << 6) + (h >> 2);
                h ^= (unsigned(facet) * 4 + unsigned(tag)) + (h << 6) + (h >> 2);
                return (h * 11400714819323198485ull) >> 48;
            }

            FieldKey key() const noexcept
            {
                return Field(facet, ordinal);
            }

            Value expand(FileId file) const
            {
                switch (tag)
                {
                    case Tag::Reference: return Value::node({file.session, data});
                    case Tag::Number: return Value::u64(data);
                    case Tag::Flag: return Value::boolean(data != 0);
                    case Tag::Missing: return {};
                }
                std::unreachable();
            }
        };

        struct Node
        {
            // The graph owns every node. Reuse its session when expanding
            // references, even for a synthetic node without a source file.
            std::uint64_t file_slot;
            // A unary reduction needs no arena allocation. Once expanded,
            // frozen fields already contain the children, so the same word
            // can own the mutable storage. Only that alternative is owned.
            static constexpr auto expanded = std::numeric_limits<std::uint16_t>::max();
            union Links
            {
                Edge* many{};
                Edge one;
                Storage* fields;
            } links{};
            Fact const* facts{};
            std::uint32_t begin{}, length{};
            std::uint16_t symbol{}, rule{}, count{};
            NodeKind kind;

            Node(NodeKind type, FileId source)
                : file_slot(source.slot), kind(type)
            {}

            Node(Node&& other) noexcept
                : file_slot(other.file_slot), links(other.links), facts(other.facts),
                  begin(other.begin), length(other.length), symbol(other.symbol),
                  rule(other.rule), count(std::exchange(other.count, 0)), kind(other.kind)
            {
                other.links.many = nullptr;
            }

            ~Node()
            {
                delete storage();
            }

            Storage* storage() const noexcept
            {
                return count == expanded ? links.fields : nullptr;
            }

            // Commit only after allocation and unpacking succeed. Until then
            // reads and exception cleanup still see the original compact node.
            void install(std::unique_ptr<Storage> data) noexcept
            {
                links.fields = data.release();
                count = expanded;
                facts = nullptr;
            }

            Edge const& edge(std::size_t index) const noexcept
            {
                return count == 1 ? links.one : links.many[index];
            }

            bool closed() const noexcept
            {
                return !storage() || storage()->closed;
            }

            FileId context(std::uint64_t session) const noexcept
            {
                return {session, file_slot};
            }

            std::size_t size() const noexcept
            {
                if (auto data = storage()) return data->size();
                auto syntax = !file_slot ? 1 : kind == NodeKind::Token ? 3 : 4 + std::size_t(count);
                return syntax + (facts ? facts->count : 0);
            }

            SourceSpan span(std::uint64_t session) const noexcept
            {
                return {context(session), {begin, length}};
            }

            bool local(SourceSpan const& source) noexcept
            {
                if (source.file.slot != file_slot
                    || !std::in_range<std::uint32_t>(source.range.begin)
                    || !std::in_range<std::uint32_t>(source.range.length))
                    return false;
                begin = static_cast<std::uint32_t>(source.range.begin);
                length = static_cast<std::uint32_t>(source.range.length);
                return true;
            }

            // Only take the dense path for the exact parser schema. Recovery
            // records, sparse keys and wide identifiers retain their full values.
            bool pack(std::span<FinalSyntaxField const> input,
                      std::pmr::memory_resource& arena)
            {
                if (input.size() < 4 || input[0].key != Field(Facet::Range)
                    || input[1].key != Field(Facet::SyntaxClosed)
                    || input[2].key != ProductionSymbol
                    || input[3].key != ProductionRule)
                    return false;
                auto s = input[2].value.get<std::uint64_t>();
                auto r = input[3].value.get<std::uint64_t>();
                if (!s || !r || !std::in_range<std::uint16_t>(*s)
                    || !std::in_range<std::uint16_t>(*r)
                    || !local(*input[0].value.get<SourceSpan>()))
                    return false;

                auto children = input.subspan(4);
                if (children.size() >= expanded) return false;
                for (std::size_t i = 0; i < children.size(); ++i)
                {
                    auto const& child = children[i];
                    auto id = child.value.get<NodeId>();
                    if (!id || child.key.facet != Facet::Child
                        || child.key.ordinal != i
                        || !std::in_range<std::uint32_t>(id->slot))
                        return false;
                }
                symbol = static_cast<std::uint16_t>(*s);
                rule = static_cast<std::uint16_t>(*r);
                count = static_cast<std::uint16_t>(children.size());
                if (count == 1)
                {
                    auto const& child = children.front();
                    links.one = Edge{
                        static_cast<std::uint32_t>(child.value.get<NodeId>()->slot),
                        child.key.role
                    };
                }
                else if (count)
                {
                    std::pmr::polymorphic_allocator<Edge> allocator{&arena};
                    links.many = allocator.allocate(count);
                    for (std::size_t i = 0; i < count; ++i)
                    {
                        auto id = children[i].value.get<NodeId>();
                        std::construct_at(links.many + i, Edge{
                            static_cast<std::uint32_t>(id->slot), children[i].key.role
                        });
                    }
                }
                return true;
            }

            std::optional<Read> lookup(Address a) const
            {
                auto file = context(a.node.store);
                if (auto data = storage()) return data->lookup(a, file);
                auto k = a.field;
                Value v;
                if (file_slot && k == Field(Facet::Range)) v = Value::source(span(file.session));
                else if (k == Field(Facet::SyntaxClosed)) v = Value::boolean(true);
                else if (kind == NodeKind::Token && k == Field(Facet::Token))
                    v = Value::token(static_cast<TokenKind>(symbol));
                else if (file_slot && kind != NodeKind::Token && k == ProductionSymbol) v = Value::u64(symbol);
                else if (file_slot && kind != NodeKind::Token && k == ProductionRule) v = Value::u64(rule);
                else if (k.facet == Facet::Child && k.ordinal < count
                         && edge(k.ordinal).role == k.role)
                    v = Value::node({file.session, edge(k.ordinal).slot});
                else
                {
                    for (auto f = facts; f; f = f->previous)
                        if (f->key() == k)
                            return Read{a, 1, Readiness::Final, f->expand(file)};
                    return std::nullopt;
                }
                return Read{a, 1, Readiness::Final, std::move(v)};
            }

            template<class Emit>
            void unpack(FileId file, Emit emit) const
            {
                if (file_slot) emit(Field(Facet::Range), Value::source(span(file.session)));
                if (kind == NodeKind::Token)
                    emit(Field(Facet::Token), Value::token(static_cast<TokenKind>(symbol)));
                else if (file_slot)
                {
                    for (std::uint32_t i = 0; i < count; ++i)
                        emit(Child(edge(i).role, i), Value::node({file.session, edge(i).slot}));
                    emit(ProductionSymbol, Value::u64(symbol));
                    emit(ProductionRule, Value::u64(rule));
                }
                emit(Field(Facet::SyntaxClosed), Value::boolean(true));
                for (auto f = facts; f; f = f->previous)
                    emit(f->key(), f->expand(file));
            }

            std::vector<Read> snapshot(NodeId id) const
            {
                auto file = context(id.store);
                if (auto data = storage()) return data->snapshot(id, file);
                std::vector<Read> result;
                result.reserve(size());
                unpack(file, [&](FieldKey key, Value value)
                {
                    result.push_back({{id, key}, 1, Readiness::Final, std::move(value)});
                });
                std::ranges::sort(result, {}, [](Read const& r){ return r.address.field; });
                return result;
            }

            Storage& expand(std::pmr::memory_resource& pool, std::uint64_t session)
            {
                if (!storage())
                {
                    auto file = context(session);
                    auto data = std::make_unique<Storage>(&pool);
                    data->frozen.reserve(size());
                    unpack(file, [&](FieldKey key, Value value)
                    {
                        data->frozen.emplace_back(key, value, file);
                    });
                    std::ranges::sort(data->frozen, {}, &FrozenField::key);
                    install(std::move(data));
                }
                return *storage();
            }
        };

        struct Input
        {
            Cell*       cell;
            Requirement required;
        };

        struct Task
        {
            TaskId                     id;
            std::uint64_t              operation;
            std::vector<Input>         inputs;
            std::vector<Cell*>         outputs;
            std::vector<std::uint64_t> versions;
            TaskState                  state   = TaskState::Waiting;
            std::uint64_t              attempt = 0;
            Task*                      next    = nullptr;
            Task*                      prev    = nullptr;
        };

        struct Prepared
        {
            Cell*        cell;
            Patch const* patch;
        };

        using Overlay = std::map<Cell const*, Patch const*, std::less<>>;
        std::uint64_t const         id_ = identity_detail::allocate_store();
        LanguageProfile const       profile_;
        Limits const                limits_;
        mutable std::mutex          mutex_;
        std::condition_variable_any cv_;
        // The pool is only accessed under mutex_. Pin the upstream before the
        // pool; nodes are destroyed before the pool, which is destroyed before
        // upstream.
        std::shared_ptr<std::pmr::memory_resource> const upstream_;
        std::pmr::unsynchronized_pool_resource           field_pool_;
        std::pmr::monotonic_buffer_resource edges_{field_pool_.upstream_resource()};
        std::deque<SourceFile>                           files_;
        std::deque<Fact>                                 facts_;
        // This is an index, not an owner. Eviction cannot invalidate a node
        // or a subscriber. Small graphs skip the table entirely.
        std::vector<Fact const*>                         recent_facts_;
        std::deque<Node>                                 nodes_;
        std::deque<Task>                                 tasks_;
        Task*                                            head_ = nullptr;
        Task*                                            tail_ = nullptr;
        Stats                                            stats_;
        bool                                             closed_   = false;
        bool                                             poisoned_ = false;
        bool                                             sealed_   = false;
        bool semantics_active_                                     = false;
        bool semantic_sealed_                                      = false;

        void open() const
        {
            if (closed_)
            {
                throw std::logic_error("Light streaming AST: session closed");
            }
            if (poisoned_ || sealed_)
            {
                throw std::logic_error(
                    "Light streaming AST: session poisoned or sealed"
                );
            }
        }

        Node& node(NodeId id)
        {
            return const_cast<Node&>(std::as_const(*this).node(id));
        }

        Node const& node(NodeId id) const
        {
            if (id.store != id_ || !id.slot || id.slot > nodes_.size())
            {
                throw std::out_of_range(
                    "Light streaming AST: foreign/unknown node"
                );
            }
            return nodes_[static_cast<std::size_t>(id.slot - 1)];
        }

        SourceText const& file(FileId id) const
        {
            if (id.session != id_ || !id.slot || id.slot > files_.size())
            {
                throw std::out_of_range(
                    "Light streaming AST: foreign/unknown source"
                );
            }
            return files_[static_cast<std::size_t>(id.slot - 1)].text;
        }

        bool syntax_ready_locked() const
        {
            if (closed_ || poisoned_ || files_.empty())
            {
                return false;
            }
            for (auto const& source : files_)
            {
                if (source.syntax != SyntaxState::Accepted)
                {
                    return false;
                }
            }
            for (auto const& n : nodes_)
            {
                if (!n.closed())
                {
                    return false;
                }
            }
            return true;
        }

        bool settled_locked() const
        {
            if (!syntax_ready_locked())
            {
                return false;
            }
            for (auto const& n : nodes_)
            {
                if (!n.storage()) continue;
                for (auto const& entry : n.storage()->fields)
                {
                    if (!entry.second.current.final())
                    {
                        return false;
                    }
                }
            }
            return std::ranges::all_of(
                tasks_,
                [](Task const& t)
                {
                    return t.state == TaskState::Done;
                }
            );
        }

        Read read_locked(Address a) const
        {
            if (auto r = node(a.node).lookup(a))
            {
                return *r;
            }
            throw std::out_of_range("Light streaming AST: undeclared field");
        }

        Cell& cell(Address a)
        {
            auto& owner = node(a.node);
            auto& n = owner.expand(field_pool_, id_);
            if (auto it = n.fields.find(a.field); it != n.fields.end())
            {
                return it->second;
            }
            auto f = n.find_frozen(a.field);
            if (f == n.frozen.end())
            {
                throw std::out_of_range("Light streaming AST: undeclared field");
            }
            // Publish only after allocation succeeds. No pointer into the
            // compact array escapes the lock. Map cells never move.
            auto entry = n.fields.emplace(
                a.field, Cell{Read{a, 1, Readiness::Final, f->expand(owner.context(id_))}, nullptr, {}}
            );
            n.frozen.erase(f);
            return entry.first->second;
        }

        Task& task(TaskId id)
        {
            if (id.session != id_ || !id.slot || id.slot > tasks_.size())
            {
                throw std::out_of_range(
                    "Light streaming AST: foreign/unknown task"
                );
            }
            return tasks_[static_cast<std::size_t>(id.slot - 1)];
        }

        static bool ready(Input const& i) noexcept
        {
            return i.cell->current.ready()
                   && (i.required == Requirement::Available
                       || i.cell->current.final());
        }

        void schedule(Task& t) noexcept
        {
            if (t.state != TaskState::Waiting || closed_ || poisoned_
                || !std::ranges::all_of(
                    t.inputs,
                    [](auto const& i)
                    {
                        return ready(i);
                    }
                ))
            {
                return;
            }
            t.state = TaskState::Queued;
            t.next  = nullptr;
            t.prev  = tail_;
            if (tail_)
            {
                tail_->next = &t;
            }
            else
            {
                head_ = &t;
            }
            tail_ = &t;
            cv_.notify_one();
        }

        void unlink(Task& t) noexcept
        {
            if (t.prev)
            {
                t.prev->next = t.next;
            }
            else
            {
                head_ = t.next;
            }
            if (t.next)
            {
                t.next->prev = t.prev;
            }
            else
            {
                tail_ = t.prev;
            }
            t.prev = t.next = nullptr;
        }

        void unlink_front() noexcept
        {
            unlink(*head_);
        }

        void clean_queue() noexcept
        {
            while (head_ && head_->state != TaskState::Queued)
            {
                unlink_front();
            }
        }

        void remove_queued(Task& t) noexcept
        {
            if (t.state == TaskState::Queued)
            {
                unlink(t);
            }
        }

        void reschedule_watchers(Cell& c) noexcept
        {
            for (auto* t : c.watchers)
            {
                if (t->state == TaskState::Queued
                    && !std::ranges::all_of(
                        t->inputs,
                        [](auto const& i)
                        {
                            return ready(i);
                        }
                    ))
                {
                    remove_queued(*t);
                    t->state = TaskState::Waiting;
                }
                schedule(*t);
            }
            // Final fields cannot change again; no reverse notification is
            // needed.
            if (c.current.final())
            {
                std::vector<Task*>{}.swap(c.watchers);
            }
        }

        // Preflight invalidation of provisional outputs, transitively. A fresh
        // reader must never see a previously computed value as current once one
        // of its upstream dependencies changes. Missing fields retain a
        // version.
        std::vector<Cell*> invalidations(
            std::span<Cell* const> roots,
            bool                   include_roots
        ) const
        {
            std::vector<Cell*> stack(roots.begin(), roots.end()), out;
            std::set<Cell*>    seen;
            std::size_t        steps = 0;
            if (!include_roots)
            {
                stack.clear();
                for (auto* root : roots)
                {
                    for (auto* t : root->watchers)
                    {
                        tick(steps);
                        for (auto* c : t->outputs)
                        {
                            tick(steps);
                            stack.push_back(c);
                        }
                    }
                }
            }
            while (!stack.empty())
            {
                tick(steps);
                auto* c = stack.back();
                stack.pop_back();
                if (!seen.insert(c).second || !c->current.ready())
                {
                    continue;
                }
                if (c->current.final())
                {
                    throw std::logic_error(
                        "Light streaming AST: final dependency invariant"
                    );
                }
                if (c->current.version
                    == std::numeric_limits<std::uint64_t>::max())
                {
                    throw std::overflow_error(
                        "Light streaming AST: version exhausted"
                    );
                }
                out.push_back(c);
                for (auto* t : c->watchers)
                {
                    tick(steps);
                    for (auto* next : t->outputs)
                    {
                        tick(steps);
                        stack.push_back(next);
                    }
                }
            }
            return out;
        }

        void invalidate(std::span<Cell* const> cells) noexcept
        {
            for (auto* c : cells)
            {
                stats_.live_text -= c->current.value.text_bytes();
                c->current.value = Value{};
                ++c->current.version;
                c->current.state = Readiness::Missing;
            }
            streaming_detail::count(stats_.invalidated_fields, cells.size());
        }

        void terminate(Task& t, TaskState state)
        {
            auto invalid = invalidations(t.outputs, true);
            remove_queued(t);
            t.state = state;
            invalidate(invalid);
            for (auto* c : invalid)
            {
                reschedule_watchers(*c);
            }
        }

        void validate_token(TokenKind k) const
        {
            using T = TokenKind;
            using F = Feature;
            if (light::lexer::TokenTypeName(k).empty() || k == T::EndOfFile)
            {
                throw std::invalid_argument(
                    "Light streaming AST: bad physical token kind"
                );
            }
            if (k == T::IntegerLiteralOctalExplicit
                && profile_.version != LanguageVersion::Cpp29Draft)
            {
                throw std::invalid_argument(
                    "Light streaming AST: C++29 octal disabled"
                );
            }
            if ((k == T::ExperimentalContextualMatch
                 && !profile_.enabled(F::PatternMatching))
                || (k == T::ExperimentalFatArrow
                    && !profile_.enabled(F::PatternMatching)
                    && !profile_.enabled(F::Implication))
                || (k == T::ExperimentalUnicodeOperator
                    && !profile_.enabled(F::UnicodeOperators))
                || (k == T::ExperimentalBacktick
                    && !profile_.enabled(F::Backtick))
                || (k >= T::ExperimentalTemplateStringBegin
                    && !profile_.enabled(F::TemplateStrings)))
            {
                throw std::invalid_argument(
                    "Light streaming AST: token feature disabled"
                );
            }
        }

        void validate(Node const& n, Patch const& p) const
        {
            auto  f = p.address.field.facet;
            auto& v = p.value;
            if (auto ref = v.get<NodeId>(); ref)
            {
                auto& other = node(*ref);
                if (f == Facet::Child && n.file_slot && other.file_slot
                    && n.file_slot != other.file_slot)
                {
                    throw std::invalid_argument(
                        "Light streaming AST: child crosses source files"
                    );
                }
            }
            if (auto s = v.get<SourceSpan>(); s)
            {
                if (!s->range.fits(file(s->file).size()))
                {
                    throw std::out_of_range(
                        "Light streaming AST: source range"
                    );
                }
                if (streaming_detail::syntax(f) && n.file_slot && s->file != n.context(id_))
                {
                    throw std::invalid_argument(
                        "Light streaming AST: syntax crosses source files"
                    );
                }
            }
            if (auto k = v.get<TokenKind>(); k)
            {
                if (f == Facet::Token)
                {
                    check_physical_kind(*k);
                }
                else
                {
                    validate_token(*k);
                }
            }
            if (v.text_bytes() > limits_.max_text_value)
            {
                throw std::length_error(
                    "Light streaming AST: text value limit"
                );
            }
            if (auto t = v.get<Value::Text>(); t && !*t)
            {
                throw std::invalid_argument(
                    "Light streaming AST: moved-from text"
                );
            }
            if (v.absent())
            {
                if (!p.final || f == Facet::SyntaxClosed
                    || f == Facet::ScopeClosed || f == Facet::ExportsClosed
                    || f == Facet::Range || f == Facet::Token)
                {
                    throw std::invalid_argument(
                        "Light streaming AST: invalid absence"
                    );
                }
                return;
            }
            bool ok = true;
            switch (f)
            {
                case Facet::Range:
                    ok = v.get<SourceSpan>();
                    break;
                case Facet::Name:
                    ok = v.get<SourceSpan>() || v.get<Value::Text>();
                    break;
                case Facet::Token:
                    ok = v.get<TokenKind>();
                    break;
                case Facet::Child:
                case Facet::Type:
                case Facet::Binding:
                    ok = v.get<NodeId>();
                    break;
                case Facet::SyntaxClosed:
                case Facet::ScopeClosed:
                case Facet::ExportsClosed:
                    ok = p.final && v.get<bool>() && *v.get<bool>();
                    break;
                case Facet::Constraints:
                    ok = v.get<bool>();
                    break;
                case Facet::Layout:
                    ok = v.get<std::uint64_t>();
                    break;
                case Facet::IR:
                    ok = v.get<Value::Text>() || v.get<std::uint64_t>();
                    break;
                case Facet::Constant:
                case Facet::Custom:
                    break;
                default:
                    ok = false;
                    break;
            }
            if (!ok)
            {
                throw std::invalid_argument(
                    "Light streaming AST: field payload type"
                );
            }
        }

        void validate(Patch const& p) const
        {
            validate(node(p.address.node), p);
        }

        static Patch const* proposed(Overlay const& o, Cell const& c) noexcept
        {
            auto i = o.find(&c);
            return i == o.end() ? nullptr : i->second;
        }

        static Value const& value(Overlay const& o, Cell const& c) noexcept
        {
            auto p = proposed(o, c);
            return p ? p->value : c.current.value;
        }

        static bool final(Overlay const& o, Cell const& c) noexcept
        {
            auto p = proposed(o, c);
            return p ? p->final : c.current.final();
        }

        void tick(std::size_t& steps) const
        {
            if (steps >= limits_.max_walk)
            {
                throw std::length_error(
                    "Light streaming AST: graph walk budget"
                );
            }
            ++steps;
        }

        void validate_syntax(
            std::vector<Prepared> const& changes,
            Overlay const&               o
        ) const
        {
            std::size_t steps = 0;
            // All edges see the same overlay. Visit a shared subtree once
            // per transaction and keep active nodes distinct from finished
            // nodes so a back edge still rejects the whole publication.
            std::map<NodeId, bool> finished;
            std::vector<std::pair<NodeId, bool>> stack;
            for (auto& change : changes)
            {
                auto& p = *change.patch;
                auto  f = p.address.field.facet;
                if (f == Facet::Child)
                {
                    if (auto child = p.value.get<NodeId>(); child)
                    {
                        stack.emplace_back(*child, false);
                        while (!stack.empty())
                        {
                            auto [id, exit] = stack.back();
                            stack.pop_back();
                            if (exit)
                            {
                                finished.at(id) = true;
                                continue;
                            }
                            tick(steps);
                            auto [it, first] = finished.emplace(id, false);
                            if (!first)
                            {
                                if (!it->second)
                                    throw std::invalid_argument(
                                        "Light streaming AST: syntax cycle"
                                    );
                                continue;
                            }
                            stack.emplace_back(id, true);
                            auto const& current = node(id);
                            if (!current.storage())
                            {
                                for (std::size_t j = 0; j < current.size(); ++j) tick(steps);
                                for (std::size_t j = 0; j < current.count; ++j)
                                    stack.emplace_back(NodeId{id_, current.edge(j).slot}, false);
                                continue;
                            }
                            for (auto const& f : current.storage()->frozen)
                            {
                                tick(steps);
                                if (f.key.facet == Facet::Child)
                                {
                                    if (auto next = std::get_if<FrozenField::ChildSlot>(&f.payload))
                                        stack.emplace_back(NodeId{id_, next->slot}, false);
                                }
                            }
                            for (auto& [key, c] : current.storage()->fields)
                            {
                                tick(steps);
                                if (key.facet == Facet::Child)
                                {
                                    if (auto next = value(o, c).get<NodeId>();
                                        next)
                                        stack.emplace_back(*next, false);
                                }
                            }
                        }
                    }
                }
                else if (f == Facet::SyntaxClosed)
                {
                    auto&               n        = node(p.address.node);
                    auto                required = RequiredRoles(n.kind);
                    std::array<bool, 3> found{};
                    for (auto& [key, c] : n.storage()->fields)
                    {
                        tick(steps);
                        if (streaming_detail::syntax(key.facet) && !final(o, c))
                        {
                            throw std::logic_error(
                                "Light streaming AST: pending syntax field at "
                                "close"
                            );
                        }
                        if (key.facet == Facet::Child
                            && value(o, c).get<NodeId>())
                        {
                            for (std::size_t i = 0; i < required.size(); ++i)
                            {
                                if (required[i] == key.role)
                                {
                                    found[i] = true;
                                }
                            }
                        }
                    }
                    for (std::size_t i = 0; i < required.size(); ++i)
                    {
                        if (required[i] != Role::Unspecified && !found[i])
                        {
                            throw std::logic_error(
                                "Light streaming AST: missing required syntax "
                                "role"
                            );
                        }
                    }
                    if (n.kind == NodeKind::Token
                        || n.kind == NodeKind::MissingToken)
                    {
                        auto r = n.storage()->fields.find(Field(Facet::Range)),
                             k = n.storage()->fields.find(Field(Facet::Token));
                        if (r == n.storage()->fields.end() || k == n.storage()->fields.end()
                            || !final(o, r->second) || !final(o, k->second))
                        {
                            throw std::logic_error(
                                "Light streaming AST: token incomplete"
                            );
                        }
                        auto span = value(o, r->second).get<SourceSpan>();
                        if (!span
                            || (n.kind == NodeKind::Token
                                    ? span->range.length == 0
                                    : span->range.length != 0))
                        {
                            throw std::logic_error(
                                "Light streaming AST: token width"
                            );
                        }
                    }
                }
            }
        }

        // Preflight can allocate and throw. Publication below is
        // allocation-free with no user callbacks. The graph mutex is the
        // transaction boundary.
        void apply_locked(
            PartialNode const& batch,
            Task*              owner,
            bool               task_final
        )
        {
            if (batch.patches_.empty()
                || batch.patches_.size() > limits_.max_batch)
            {
                throw std::length_error(
                    "Light streaming AST: invalid batch size"
                );
            }
            if (owner && batch.patches_.size() != owner->outputs.size())
            {
                throw std::invalid_argument(
                    "Light streaming AST: task output arity"
                );
            }
            std::vector<Prepared> changes;
            changes.reserve(batch.patches_.size());
            Overlay     overlay;
            std::size_t removed = 0, added = 0;
            for (auto& p : batch.patches_)
            {
                auto& c = cell(p.address);
                auto& n = node(p.address.node);
                if (c.producer != owner)
                {
                    throw std::logic_error(
                        "Light streaming AST: field owned by another producer"
                    );
                }
                if (c.current.final() || c.current.version != p.expected)
                {
                    throw std::logic_error(
                        "Light streaming AST: stale/sealed field"
                    );
                }
                if (c.current.version
                    == std::numeric_limits<std::uint64_t>::max())
                {
                    throw std::overflow_error(
                        "Light streaming AST: version exhausted"
                    );
                }
                if (n.closed() && streaming_detail::syntax(p.address.field.facet))
                {
                    throw std::logic_error(
                        "Light streaming AST: syntax closed"
                    );
                }
                if (owner && p.final != task_final)
                {
                    throw std::logic_error(
                        "Light streaming AST: result readiness mismatch"
                    );
                }
                if (!overlay.emplace(&c, &p).second)
                {
                    throw std::invalid_argument(
                        "Light streaming AST: duplicate field in batch"
                    );
                }
                validate(p);
                removed += c.current.value.text_bytes();
                auto bytes = p.value.text_bytes();
                if (bytes > limits_.max_live_text - added)
                {
                    throw std::length_error(
                        "Light streaming AST: payload budget"
                    );
                }
                added += bytes;
                changes.push_back({&c, &p});
            }
            auto               direct_removed = removed;
            std::vector<Cell*> roots;
            roots.reserve(changes.size());
            for (auto& x : changes)
            {
                roots.push_back(x.cell);
            }
            auto invalid = invalidations(roots, false);
            // A transaction cannot both write and invalidate a derived output:
            // output ownership and the acyclic task graph prohibit it.
            for (auto* c : invalid)
            {
                if (overlay.contains(c))
                {
                    throw std::logic_error(
                        "Light streaming AST: dependent field in producer batch"
                    );
                }
                removed += c->current.value.text_bytes();
            }
            if (added > limits_.max_live_text - (stats_.live_text - removed))
            {
                throw std::length_error(
                    "Light streaming AST: live text budget"
                );
            }
            validate_syntax(changes, overlay);
            // Syntax fields produced provisionally can be invalidated; closure
            // requires final syntax, so no closed node can lose a child.
            invalidate(invalid);
            for (auto& change : changes)
            {
                auto& c         = *change.cell;
                auto& p         = *change.patch;
                c.current.value = p.value;
                ++c.current.version;
                c.current.state =
                    p.final ? Readiness::Final : Readiness::Available;
                if (p.address.field.facet == Facet::SyntaxClosed)
                {
                    node(p.address.node).storage()->closed = true;
                }
            }
            stats_.live_text = stats_.live_text - direct_removed + added;
            streaming_detail::count(stats_.commits);
            streaming_detail::count(stats_.changed_fields, changes.size());
            for (auto* c : invalid)
            {
                reschedule_watchers(*c);
            }
            for (auto& change : changes)
            {
                reschedule_watchers(*change.cell);
            }
        }

        // Detect cycles even if downstream producers are registered before
        // upstream ones.
        void check_dependency_cycle(
            std::vector<Input> const& inputs,
            std::vector<Cell*> const& outputs
        ) const
        {
            std::set<Cell const*> targets, seen;
            for (auto& i : inputs)
            {
                targets.insert(i.cell);
            }
            std::vector<Cell const*> stack(outputs.begin(), outputs.end());
            std::size_t              steps = 0;
            while (!stack.empty())
            {
                tick(steps);
                auto* c = stack.back();
                stack.pop_back();
                if (targets.contains(c))
                {
                    throw std::invalid_argument(
                        "Light streaming AST: dependency cycle"
                    );
                }
                if (!seen.insert(c).second)
                {
                    continue;
                }
                for (auto* t : c->watchers)
                {
                    tick(steps);
                    for (auto* out : t->outputs)
                    {
                        tick(steps);
                        stack.push_back(out);
                    }
                }
            }
        }

        Work snapshot_work_locked(Task const& t, Lease lease) const
        {
            Work work;
            work.lease        = lease;
            work.operation    = t.operation;
            work.final_inputs = true;
            work.inputs.reserve(t.inputs.size());
            work.outputs.reserve(t.outputs.size());
            for (auto const& input : t.inputs)
            {
                work.inputs.push_back(input.cell->current);
                work.final_inputs =
                    work.final_inputs && work.inputs.back().final();
            }
            for (auto const* output : t.outputs)
            {
                work.outputs.push_back(output->current);
            }
            return work;
        }

        std::optional<Work> take_locked()
        {
            while (true)
            {
                clean_queue();
                if (closed_ || poisoned_ || !head_)
                {
                    return std::nullopt;
                }
                auto& t = *head_;
                if (t.attempt >= limits_.max_attempts)
                {
                    terminate(t, TaskState::Failed);
                    continue;
                }
                if (!std::ranges::all_of(
                        t.inputs,
                        [](auto const& i)
                        {
                            return ready(i);
                        }
                    ))
                {
                    unlink_front();
                    t.state = TaskState::Waiting;
                    continue;
                }
                auto w = snapshot_work_locked(t, {t.id, t.attempt + 1});
                // No changes until all allocations for the work item succeed.
                for (std::size_t i = 0; i < t.inputs.size(); ++i)
                {
                    t.versions[i] = w.inputs[i].version;
                }
                ++t.attempt;
                t.state = TaskState::Running;
                unlink_front();
                return w;
            }
        }

        bool lease_matches(Task const& t, Lease l) const noexcept
        {
            return t.state == TaskState::Running && l.attempt == t.attempt;
        }

        Delivery validate_lease_locked(Lease lease, Task*& out, bool& all_final)
        {
            if (lease.task.session != id_ || !lease.task.slot
                || lease.task.slot > tasks_.size())
            {
                return Delivery::InvalidLease;
            }
            if (closed_ || poisoned_)
            {
                return Delivery::Closed;
            }
            auto& t = task(lease.task);
            if (t.state == TaskState::Cancelled)
            {
                return Delivery::Cancelled;
            }
            if (!lease_matches(t, lease))
            {
                return Delivery::InvalidLease;
            }
            all_final = true;
            for (std::size_t i = 0; i < t.inputs.size(); ++i)
            {
                auto& c = t.inputs[i].cell->current;
                if (c.version != t.versions[i])
                {
                    t.state = TaskState::Waiting;
                    streaming_detail::count(stats_.stale_results);
                    schedule(t);
                    return Delivery::Stale;
                }
                all_final = all_final && c.final();
            }
            out = &t;
            return Delivery::Applied;
        }

        void publish_result_locked(
            Task&              t,
            PartialNode const& result,
            bool               all_final
        )
        {
            apply_locked(result, &t, all_final);
            t.state = all_final ? TaskState::Done : TaskState::Waiting;
            if (all_final)
            {
                std::vector<Input>{}.swap(t.inputs);
                std::vector<Cell*>{}.swap(t.outputs);
                std::vector<std::uint64_t>{}.swap(t.versions);
            }
        }

      public:

        explicit CompilationGraph(
            LanguageProfile                            p        = {},
            Limits                                     l        = {},
            std::shared_ptr<std::pmr::memory_resource> upstream = {}
        )
            : profile_(p)
            , limits_(l)
            , upstream_(std::move(upstream))
            , field_pool_(
                  upstream_ ? upstream_.get() : std::pmr::new_delete_resource()
              )
        {
            if (!p.valid() || !l.max_nodes || !l.max_fields || !l.max_batch
                || !l.max_walk || !l.max_attempts)
            {
                throw std::invalid_argument(
                    "Light streaming AST: invalid profile/limits"
                );
            }
        }

        CompilationGraph(CompilationGraph const&)            = delete;
        CompilationGraph& operator=(CompilationGraph const&) = delete;

        [[nodiscard]] std::uint64_t session() const noexcept
        {
            return id_;
        }

        [[nodiscard]] LanguageProfile profile() const noexcept
        {
            return profile_;
        }

        void check_physical_kind(TokenKind kind) const
        {
            validate_token(kind);
            if (kind >= TokenKind::ExperimentalTemplateStringEnd)
            {
                throw std::invalid_argument(
                    "Light streaming AST: virtual token"
                );
            }
        }

        [[nodiscard]] FileId add_source(SourceText source)
        {
            std::lock_guard lock(mutex_);
            open();
            if (files_.size() >= limits_.max_files
                || source.size()
                       > limits_.max_source_bytes - stats_.source_bytes)
            {
                throw std::length_error("Light streaming AST: source budget");
            }
            auto size = source.size();
            files_.push_back({std::move(source)});
            stats_.source_bytes += size;
            return {id_, files_.size()};
        }

        [[nodiscard]] SourceText source(FileId id) const
        {
            std::lock_guard lock(mutex_);
            return file(id);
        }

        void begin_syntax(FileId id)
        {
            std::lock_guard lock(mutex_);
            open();
            (void)file(id);
            auto& state = files_[id.slot - 1].syntax;
            if (state != SyntaxState::Unclaimed)
            {
                throw std::logic_error(
                    "Light streaming AST: source already has a syntax producer"
                );
            }
            state = SyntaxState::Parsing;
        }

        void finish_syntax(FileId id, bool accepted)
        {
            std::lock_guard lock(mutex_);
            open();
            (void)file(id);
            auto& source = files_[id.slot - 1];
            if (source.syntax != SyntaxState::Parsing || !source.root)
            {
                throw std::logic_error(
                    "Light streaming AST: syntax producer is not active"
                );
            }
            source.syntax =
                accepted ? SyntaxState::Accepted : SyntaxState::Rejected;
        }

        void register_syntax_root(FileId id, NodeId root)
        {
            std::lock_guard lock(mutex_);
            open();
            (void)file(id);
            auto&       source = files_[id.slot - 1];
            auto const& n      = node(root);
            if (source.syntax != SyntaxState::Parsing || source.root
                || n.context(id_) != id || n.kind != NodeKind::TranslationUnit)
            {
                throw std::logic_error(
                    "Light streaming AST: invalid syntax root registration"
                );
            }
            source.root = root;
        }

        [[nodiscard]] NodeId syntax_root(FileId id) const
        {
            std::lock_guard lock(mutex_);
            (void)file(id);
            return files_[id.slot - 1].root;
        }

        void poison_syntax(FileId id) noexcept
        {
            std::lock_guard lock(mutex_);
            if (id.session != id_ || !id.slot || id.slot > files_.size()
                || sealed_)
            {
                return;
            }
            auto& state = files_[id.slot - 1].syntax;
            if (state == SyntaxState::Parsing)
            {
                state     = SyntaxState::Rejected;
                poisoned_ = true;
                cv_.notify_all();
            }
        }

        void abandon_syntax(FileId id) noexcept
        {
            poison_syntax(id);
        }

        [[nodiscard]] bool poisoned() const
        {
            std::lock_guard lock(mutex_);
            return poisoned_;
        }

        [[nodiscard]] bool syntax_ready() const
        {
            std::lock_guard lock(mutex_);
            return syntax_ready_locked();
        }

        [[nodiscard]] bool seal_syntax_only()
        {
            std::lock_guard lock(mutex_);
            if (semantics_active_ || !settled_locked())
            {
                return false;
            }
            sealed_ = true;
            return true;
        }

        void begin_semantics()
        {
            std::lock_guard lock(mutex_);
            open();
            if (semantics_active_)
            {
                throw std::logic_error(
                    "Light streaming AST: semantic producer already active"
                );
            }
            semantics_active_ = true;
        }

        void poison_semantics() noexcept
        {
            std::lock_guard lock(mutex_);
            if (!semantics_active_ || sealed_)
            {
                return;
            }
            semantics_active_ = false;
            poisoned_         = true;
            cv_.notify_all();
        }

        [[nodiscard]] bool finish_semantics_and_seal(std::size_t analyzed_files)
        {
            std::lock_guard lock(mutex_);
            if (!semantics_active_ || analyzed_files != files_.size()
                || !settled_locked())
            {
                return false;
            }
            semantics_active_ = false;
            sealed_           = true;
            semantic_sealed_  = true;
            return true;
        }

        [[nodiscard]] bool semantic_sealed() const
        {
            std::lock_guard lock(mutex_);
            return semantic_sealed_;
        }

        [[nodiscard]] bool codegen_ready() const
        {
            return semantic_sealed();
        }

        [[nodiscard]] bool seal_for_codegen() const
        {
            return semantic_sealed();
        }

        [[nodiscard]] SourceText::Slice spelling(SourceSpan s) const
        {
            auto src = source(s.file);
            return src.slice(s.range);
        }

        [[nodiscard]] NodeId create(
            NodeKind                  kind,
            FileId                    file_id = {},
            std::span<FieldKey const> keys    = {}
        )
        {
            std::lock_guard lock(mutex_);
            open();
            if (!IsEnabled(kind, profile_))
            {
                throw std::invalid_argument(
                    "Light streaming AST: node kind disabled/unknown"
                );
            }
            if (file_id)
            {
                (void)file(file_id);
            }
            else if (file_id.session || file_id.slot)
            {
                throw std::invalid_argument(
                    "Light streaming AST: malformed file ID"
                );
            }
            if (nodes_.size() >= limits_.max_nodes
                || keys.size() > limits_.max_fields_per_node
                || keys.size() > limits_.max_fields - stats_.fields)
            {
                throw std::length_error(
                    "Light streaming AST: node/field budget"
                );
            }
            NodeId id{id_, nodes_.size() + 1};
            Node n{kind, file_id};
            n.install(std::make_unique<Storage>(&field_pool_));
            n.storage()->closed = false;
            for (auto key : keys)
            {
                if (!streaming_detail::valid(key)
                    || !n.storage()->fields
                            .emplace(key, Cell{Read{{id, key}}, nullptr, {}})
                            .second)
                {
                    throw std::invalid_argument(
                        "Light streaming AST: invalid/duplicate field"
                    );
                }
            }
            nodes_.push_back(std::move(n));
            stats_.fields += keys.size();
            return id;
        }

        // A specialization annotation is an empty, closed SyntaxList. Its
        // provenance is a semantic field. It has no source range or children.
        [[nodiscard]] NodeId create_annotation()
        {
            std::lock_guard lock(mutex_);
            open();
            if (!IsEnabled(NodeKind::SyntaxList, profile_))
                throw std::invalid_argument("Light streaming AST: disabled annotation");
            if (nodes_.size() >= limits_.max_nodes || !limits_.max_fields_per_node
                || stats_.fields >= limits_.max_fields)
                throw std::length_error("Light streaming AST: annotation budget");
            nodes_.emplace_back(NodeKind::SyntaxList, FileId{});
            ++stats_.fields;
            streaming_detail::count(stats_.commits);
            streaming_detail::count(stats_.changed_fields);
            return {id_, nodes_.size()};
        }

        // Construct the node off-graph. Child edges can only point to already
        // published closed nodes, so closing a fresh node cannot create a
        // cycle.
        [[nodiscard]] NodeId create_closed_syntax(
            NodeKind                          kind,
            FileId                            file_id,
            std::span<FinalSyntaxField const> fields
        )
        {
            std::lock_guard lock(mutex_);
            open();
            (void)file(file_id);
            if (!IsEnabled(kind, profile_) || kind == NodeKind::Token
                || kind == NodeKind::MissingToken)
            {
                throw std::invalid_argument(
                    "Light streaming AST: invalid closed syntax kind"
                );
            }
            if (nodes_.size() >= limits_.max_nodes
                || fields.size() > limits_.max_fields_per_node
                || fields.size() > limits_.max_fields - stats_.fields)
            {
                throw std::length_error(
                    "Light streaming AST: node/field budget"
                );
            }
            NodeId id{id_, nodes_.size() + 1};
            Node n{kind, file_id};
            auto                required = RequiredRoles(kind);
            std::array<bool, 3> found{};
            std::size_t         text_bytes = 0;
            for (auto const& field : fields)
            {
                if (!streaming_detail::valid(field.key))
                {
                    throw std::invalid_argument(
                        "Light streaming AST: invalid field key"
                    );
                }
                Patch patch{{id, field.key}, 0, field.value, true};
                validate(n, patch);
                if (field.key.facet == Facet::Child)
                {
                    auto child = field.value.get<NodeId>();
                    if (child && !node(*child).closed())
                    {
                        throw std::logic_error(
                            "Light streaming AST: child syntax is still open"
                        );
                    }
                    if (child)
                    {
                        for (std::size_t i = 0; i < required.size(); ++i)
                        {
                            found[i] =
                                found[i] || required[i] == field.key.role;
                        }
                    }
                }
                auto bytes = field.value.text_bytes();
                if (bytes
                    > limits_.max_live_text - stats_.live_text - text_bytes)
                {
                    throw std::length_error(
                        "Light streaming AST: live text limit"
                    );
                }
                text_bytes += bytes;
            }
            if (!n.pack(fields, edges_))
            {
                n.install(std::make_unique<Storage>(&field_pool_));
                auto& data = *n.storage();
                data.frozen.reserve(fields.size());
                for (auto const& field : fields)
                    data.frozen.emplace_back(field.key, field.value, file_id);
                std::ranges::sort(data.frozen, {}, &FrozenField::key);
                if (std::ranges::adjacent_find(data.frozen, {}, &FrozenField::key)
                    != data.frozen.end())
                {
                    throw std::invalid_argument(
                        "Light streaming AST: duplicate syntax field"
                    );
                }
                if (data.find_frozen(Field(Facet::Range)) == data.frozen.end()
                    || data.find_frozen(Field(Facet::SyntaxClosed)) == data.frozen.end())
                {
                    throw std::invalid_argument(
                        "Light streaming AST: incomplete closed syntax"
                    );
                }
            }
            for (std::size_t i = 0; i < required.size(); ++i)
            {
                if (required[i] != Role::Unspecified && !found[i])
                {
                    throw std::logic_error(
                        "Light streaming AST: missing required syntax role"
                    );
                }
            }
            nodes_.push_back(std::move(n));
            stats_.fields += fields.size();
            stats_.live_text += text_bytes;
            streaming_detail::count(stats_.commits);
            streaming_detail::count(stats_.changed_fields, fields.size());
            return id;
        }

        [[nodiscard]] NodeId create_token(TokenKind kind, SourceSpan span)
        {
            std::lock_guard lock(mutex_);
            open();
            check_physical_kind(kind);
            if (!span.range.length || !span.range.fits(file(span.file).size()))
            {
                throw std::invalid_argument(
                    "Light streaming AST: invalid physical token span/kind"
                );
            }
            if (nodes_.size() >= limits_.max_nodes
                || limits_.max_fields_per_node < 3
                || limits_.max_fields - stats_.fields < 3)
            {
                throw std::length_error(
                    "Light streaming AST: physical token budget"
                );
            }
            NodeId id{id_, nodes_.size() + 1};
            Node n{NodeKind::Token, span.file};
            n.symbol = static_cast<std::uint16_t>(kind);
            if (!n.local(span))
            {
                n.install(std::make_unique<Storage>(&field_pool_));
                auto& frozen = n.storage()->frozen;
                frozen.reserve(3);
                frozen.emplace_back(Field(Facet::Range), Value::source(span), span.file);
                frozen.emplace_back(Field(Facet::Token), Value::token(kind), span.file);
                frozen.emplace_back(Field(Facet::SyntaxClosed), Value::boolean(true), span.file);
            }
            nodes_.push_back(std::move(n));
            stats_.fields += 3;
            streaming_detail::count(stats_.commits);
            streaming_detail::count(stats_.changed_fields, 3);
            return id;
        }

        // A previously undeclared address cannot have watchers, a producer
        // or a stale version. Publish it in one transaction. Existing fields
        // and general payloads use the regular versioned publication path.
        [[nodiscard]] bool try_publish_fact(NodeId id, FieldKey key, Value const& value)
        {
            std::lock_guard lock(mutex_);
            open();
            auto& n = node(id);
            if (!n.closed() || (n.facts && n.facts->count >= 8)
                || !streaming_detail::valid(key) || streaming_detail::syntax(key.facet)
                || (!value.get<NodeId>() && !value.get<std::uint64_t>()
                    && !value.get<bool>() && !value.absent())
                || n.lookup({id, key}))
                return false;
            if (stats_.fields >= limits_.max_fields
                || n.size() >= limits_.max_fields_per_node)
                throw std::length_error("Light streaming AST: field budget");
            validate(n, Patch{{id, key}, 0, value, true});
            if (auto data = n.storage())
            {
                // Specializations publish an ordered sequence of references.
                // Keep those final values contiguous. Subscribers promote
                // just their own entry to a stable Cell via cell().
                auto& frozen = data->frozen;
                if (!frozen.empty() && !(frozen.back().key < key)) return false;
                frozen.emplace_back(key, value, n.context(id_));
            }
            else
            {
                Fact candidate(key, value, n.facts);
                if (facts_.size() < 1024)
                {
                    n.facts = &facts_.emplace_back(candidate);
                }
                else
                {
                    if (recent_facts_.empty()) recent_facts_.resize(1u << 16);
                    auto& hit = recent_facts_[candidate.hash()];
                    if (!hit || *hit != candidate)
                        hit = &facts_.emplace_back(candidate);
                    n.facts = hit;
                }
            }
            ++stats_.fields;
            streaming_detail::count(stats_.commits);
            streaming_detail::count(stats_.changed_fields);
            return true;
        }

        [[nodiscard]] Address declare(NodeId id, FieldKey key)
        {
            std::lock_guard lock(mutex_);
            open();
            auto& n = node(id);
            if (!streaming_detail::valid(key))
            {
                throw std::invalid_argument(
                    "Light streaming AST: invalid field key"
                );
            }
            Address a{id, key};
            if (n.lookup(a))
            {
                return a;
            }
            if (n.closed() && streaming_detail::syntax(key.facet))
            {
                throw std::logic_error("Light streaming AST: syntax closed");
            }
            if (stats_.fields >= limits_.max_fields
                || n.size() >= limits_.max_fields_per_node)
            {
                throw std::length_error("Light streaming AST: field budget");
            }
            n.expand(field_pool_, id_).fields.emplace(key, Cell{Read{a}, nullptr, {}});
            ++stats_.fields;
            return a;
        }

        [[nodiscard]] NodeInfo info(NodeId id) const
        {
            std::lock_guard lock(mutex_);
            auto&           n = node(id);
            return {id, n.kind, n.file_slot ? n.context(id_) : FileId{}, n.closed(), n.size()};
        }

        [[nodiscard]] Read read(Address a) const
        {
            std::lock_guard lock(mutex_);
            return read_locked(a);
        }

        [[nodiscard]] std::optional<Read> try_read(Address a) const
        {
            std::lock_guard lock(mutex_);
            return node(a.node).lookup(a);
        }

        [[nodiscard]] std::vector<Read> read_many(
            std::span<Address const> addresses
        ) const
        {
            std::lock_guard lock(mutex_);
            if (addresses.size() > limits_.max_batch)
            {
                throw std::length_error(
                    "Light streaming AST: read batch budget"
                );
            }
            std::vector<Read> r;
            r.reserve(addresses.size());
            for (auto a : addresses)
            {
                r.push_back(read_locked(a));
            }
            return r;
        }

        // Read the selected production under one lock. No address or arena
        // pointer escapes, and expanded nodes still use the full field API.
        std::optional<NodeKind> read_production(
            NodeId id, FileId file, SourceSpan& span,
            std::uint32_t& symbol, TokenKind& token,
            std::vector<NodeId>& children) const
        {
            std::lock_guard lock(mutex_);
            auto const& n = node(id);
            if (n.storage() || !n.file_slot || n.context(id_) != file || !n.closed()) return std::nullopt;
            span = n.span(id_);
            symbol = n.symbol;
            if (n.kind == NodeKind::Token) token = static_cast<TokenKind>(n.symbol);
            children.clear();
            children.reserve(n.count);
            for (std::size_t i = 0; i < n.count; ++i)
                children.push_back({id_, n.edge(i).slot});
            return n.kind;
        }

        [[nodiscard]] std::vector<Read> fields(NodeId id) const
        {
            std::lock_guard   lock(mutex_);
            return node(id).snapshot(id);
        }

        void apply(PartialNode batch)
        {
            std::lock_guard lock(mutex_);
            open();
            apply_locked(batch, nullptr, false);
        }

        [[nodiscard]] TaskId subscribe(
            std::uint64_t               operation,
            std::span<Dependency const> dependencies,
            std::span<Address const>    outputs
        )
        {
            std::lock_guard lock(mutex_);
            open();
            if (tasks_.size() >= limits_.max_tasks
                || dependencies.size() > limits_.max_task_inputs
                || outputs.empty() || outputs.size() > limits_.max_task_outputs
                || outputs.size() > limits_.max_batch
                || dependencies.size()
                       > limits_.max_dependencies - stats_.dependencies
                || outputs.size() > limits_.max_dependencies
                                        - stats_.dependencies
                                        - dependencies.size())
            {
                throw std::length_error(
                    "Light streaming AST: dependency budget"
                );
            }
            Task t{};
            t.id        = {id_, tasks_.size() + 1};
            t.operation = operation;
            t.inputs.reserve(dependencies.size());
            t.outputs.reserve(outputs.size());
            t.versions.resize(dependencies.size());
            std::set<Cell*> seen;
            for (auto d : dependencies)
            {
                auto& c = cell(d.address);
                if (d.required > Requirement::Final || !seen.insert(&c).second)
                {
                    throw std::invalid_argument(
                        "Light streaming AST: bad/duplicate dependency"
                    );
                }
                t.inputs.push_back({&c, d.required});
            }
            seen.clear();
            for (auto a : outputs)
            {
                auto& c = cell(a);
                if (!seen.insert(&c).second || c.producer || c.current.ready()
                    || (node(a.node).closed()
                        && streaming_detail::syntax(a.field.facet)))
                {
                    throw std::logic_error(
                        "Light streaming AST: output already owned/published"
                    );
                }
                t.outputs.push_back(&c);
            }
            check_dependency_cycle(t.inputs, t.outputs);
            // Reserve all reverse edges before publishing any producer
            // relationship.
            for (auto& i : t.inputs)
            {
                if (!i.cell->current.final())
                {
                    auto& w = i.cell->watchers;
                    if (w.size() == w.capacity())
                    {
                        w.reserve(
                            w.size()
                            + std::min(
                                w.size() + 1,
                                limits_.max_dependencies - w.size()
                            )
                        );
                    }
                }
            }
            tasks_.push_back(std::move(t));
            auto& saved = tasks_.back();
            for (auto& i : saved.inputs)
            {
                if (!i.cell->current.final())
                {
                    i.cell->watchers.push_back(&saved);
                }
            }
            for (auto* c : saved.outputs)
            {
                c->producer = &saved;
            }
            stats_.dependencies += dependencies.size() + outputs.size();
            schedule(saved);
            return saved.id;
        }

        [[nodiscard]] std::optional<Work> try_take()
        {
            std::lock_guard lock(mutex_);
            return take_locked();
        }

        [[nodiscard]] std::optional<Work> wait_take(std::stop_token stop = {})
        {
            std::unique_lock lock(mutex_);
            for (;;)
            {
                if (stop.stop_requested() || closed_ || poisoned_)
                {
                    return std::nullopt;
                }
                if (auto w = take_locked())
                {
                    return w;
                }
                if (!cv_.wait(
                        lock,
                        stop,
                        [&]
                        {
                            return head_ || closed_ || poisoned_;
                        }
                    ))
                {
                    return std::nullopt;
                }
            }
        }

        // Read the graph's own snapshot for an active lease, including its
        // input versions.
        [[nodiscard]] std::pair<Delivery, std::optional<Work>> leased_work(
            Lease lease
        )
        {
            std::lock_guard lock(mutex_);
            Task*           t         = nullptr;
            bool            all_final = false;
            auto            status = validate_lease_locked(lease, t, all_final);
            if (status != Delivery::Applied)
            {
                return {status, std::nullopt};
            }
            return {status, snapshot_work_locked(*t, lease)};
        }

        // A worker may fail an attempt only while its input versions are
        // current.
        [[nodiscard]] Delivery fail_current(Lease lease)
        {
            std::lock_guard lock(mutex_);
            Task*           t         = nullptr;
            bool            all_final = false;
            auto            status = validate_lease_locked(lease, t, all_final);
            if (status == Delivery::Applied)
            {
                terminate(*t, TaskState::Failed);
            }
            return status;
        }

        [[nodiscard]] Delivery commit(Lease lease, PartialNode result)
        {
            std::lock_guard lock(mutex_);
            Task*           t         = nullptr;
            bool            all_final = false;
            auto            status = validate_lease_locked(lease, t, all_final);
            if (status != Delivery::Applied)
            {
                return status;
            }
            publish_result_locked(*t, result, all_final);
            return Delivery::Applied;
        }

        // Remote results contain values in the originally issued output order.
        // The authority for output addresses and expected versions stays here.
        [[nodiscard]] Delivery commit_values(
            Lease                  lease,
            std::span<Value const> values
        )
        {
            std::lock_guard lock(mutex_);
            Task*           t         = nullptr;
            bool            all_final = false;
            auto            status = validate_lease_locked(lease, t, all_final);
            if (status != Delivery::Applied)
            {
                return status;
            }
            if (values.size() != t->outputs.size())
            {
                throw std::invalid_argument(
                    "Light streaming AST: remote result arity"
                );
            }
            PartialNode p;
            p.patches_.reserve(values.size());
            for (std::size_t i = 0; i < values.size(); ++i)
            {
                auto& r = t->outputs[i]->current;
                p.set(r.address, values[i], r.version, all_final);
            }
            publish_result_locked(*t, p, all_final);
            return Delivery::Applied;
        }

        [[nodiscard]] bool release(Lease lease)
        {
            std::lock_guard lock(mutex_);
            if (closed_ || lease.task.session != id_ || !lease.task.slot
                || lease.task.slot > tasks_.size())
            {
                return false;
            }
            auto& t = task(lease.task);
            if (!lease_matches(t, lease))
            {
                return false;
            }
            t.state = TaskState::Waiting;
            schedule(t);
            return true;
        }

        [[nodiscard]] bool fail(Lease lease)
        {
            std::lock_guard lock(mutex_);
            if (closed_ || lease.task.session != id_ || !lease.task.slot
                || lease.task.slot > tasks_.size())
            {
                return false;
            }
            auto& t = task(lease.task);
            if (!lease_matches(t, lease))
            {
                return false;
            }
            terminate(t, TaskState::Failed);
            return true;
        }

        [[nodiscard]] bool cancel(TaskId id)
        {
            std::lock_guard lock(mutex_);
            auto&           t = task(id);
            if (t.state == TaskState::Done || t.state == TaskState::Failed
                || t.state == TaskState::Cancelled)
            {
                return false;
            }
            terminate(t, TaskState::Cancelled);
            return true;
        }

        [[nodiscard]] TaskState state(TaskId id)
        {
            std::lock_guard lock(mutex_);
            return task(id).state;
        }

        // Failed/cancelled tasks keep output ownership; fail-closed rather than
        // allowing a different producer to silently publish a conflicting
        // answer in this epoch.
        [[nodiscard]] std::vector<PendingTask> pending(
            std::size_t max = 1024
        ) const
        {
            std::lock_guard          lock(mutex_);
            std::vector<PendingTask> r;
            for (auto& t : tasks_)
            {
                if (r.size() >= max)
                {
                    break;
                }
                if (t.state == TaskState::Done)
                {
                    continue;
                }
                PendingTask p{t.id, t.state, {}};
                for (auto& i : t.inputs)
                {
                    if (!ready(i))
                    {
                        p.missing.push_back(i.cell->current.address);
                    }
                }
                r.push_back(std::move(p));
            }
            return r;
        }

        [[nodiscard]] Stats stats() const
        {
            std::lock_guard lock(mutex_);
            auto            s = stats_;
            s.nodes           = nodes_.size();
            s.files           = files_.size();
            s.tasks           = tasks_.size();
            for (auto& t : tasks_)
            {
                switch (t.state)
                {
                    case TaskState::Waiting:
                        ++s.waiting;
                        break;
                    case TaskState::Queued:
                        ++s.queued;
                        break;
                    case TaskState::Running:
                        ++s.running;
                        break;
                    case TaskState::Done:
                        ++s.done;
                        break;
                    case TaskState::Failed:
                        ++s.failed;
                        break;
                    case TaskState::Cancelled:
                        ++s.cancelled;
                        break;
                }
            }
            return s;
        }

        // This is a moment-in-time audit, not a producer barrier. Producers
        // must finish and workers must drain before using it as a compilation
        // result.
        [[nodiscard]] Audit audit(std::size_t sample_limit = 128) const
        {
            std::lock_guard lock(mutex_);
            Audit           a;
            for (auto& n : nodes_)
            {
                if (!n.closed())
                {
                    ++a.open_syntax_nodes;
                }
                if (!n.storage()) continue;
                for (auto& [key, c] : n.storage()->fields)
                {
                    if (c.current.final())
                    {
                        continue;
                    }
                    if (c.current.ready())
                    {
                        ++a.provisional_fields;
                    }
                    else
                    {
                        ++a.missing_fields;
                    }
                    if (a.unfinished_fields.size() < sample_limit)
                    {
                        a.unfinished_fields.push_back(c.current.address);
                    }
                }
            }
            for (auto& t : tasks_)
            {
                if (t.state != TaskState::Done)
                {
                    ++a.unfinished_tasks;
                }
            }
            return a;
        }

      private:

        [[nodiscard]] static bool ranges_overlap(
            ByteRange a,
            ByteRange b
        ) noexcept
        {
            if (b.length == 0)
            {
                return a.begin <= b.begin && b.begin <= a.end();
            }
            if (a.length == 0)
            {
                return b.begin <= a.begin && a.begin <= b.end();
            }
            return a.begin < b.end() && b.begin < a.end();
        }

        InvalidationReport invalidate_cells_locked(
            std::span<Cell* const> roots,
            std::vector<NodeId>    affected_nodes,
            std::vector<NodeId>    affected_regions  = {},
            std::vector<NodeId>    preserved_regions = {}
        )
        {
            auto cells = invalidations(roots, true);
            // Also collect any downstream cells reachable from roots that were
            // already Missing (since invalidations skips non-ready roots).
            std::set<Cell*> unique(cells.begin(), cells.end());
            auto            downstream = invalidations(roots, false);
            for (auto* c : downstream)
            {
                if (unique.insert(c).second)
                {
                    cells.push_back(c);
                }
            }

            std::set<Task*> touched_tasks;
            auto            touch_watchers = [&](Cell& c) noexcept
            {
                for (auto* t : c.watchers)
                {
                    if (t->state == TaskState::Done)
                    {
                        t->state = TaskState::Waiting;
                    }
                    if (touched_tasks.insert(t).second)
                    {
                        if (t->state == TaskState::Queued
                            && !std::ranges::all_of(
                                t->inputs,
                                [](auto const& i)
                                {
                                    return ready(i);
                                }
                            ))
                        {
                            remove_queued(*t);
                            t->state = TaskState::Waiting;
                        }
                        schedule(*t);
                    }
                }
            };

            invalidate(cells);
            for (auto* c : cells)
            {
                touch_watchers(*c);
            }
            for (auto* r : roots)
            {
                touch_watchers(*r);
            }

            InvalidationReport report{};
            report.invalidated_fields = cells.size();
            report.rescheduled_tasks  = touched_tasks.size();
            report.affected_nodes     = std::move(affected_nodes);
            report.affected_regions   = std::move(affected_regions);
            report.preserved_regions  = std::move(preserved_regions);
            return report;
        }

      public:

        // Incrementally invalidate a single non-final field and transitively
        // invalidate all derived provisional fields / reschedule dependent
        // tasks.
        [[nodiscard]] InvalidationReport invalidate_field(Address address)
        {
            std::lock_guard lock(mutex_);
            open();
            Cell& c = cell(address);
            if (c.current.final())
            {
                throw std::logic_error(
                    "Light streaming AST: cannot invalidate final field"
                );
            }
            std::array<Cell*, 1> roots{&c};
            return invalidate_cells_locked(roots, {address.node});
        }

        // Incrementally invalidate all non-final fields in the syntax subtree
        // rooted at `root` plus their transitive dependents.
        [[nodiscard]] InvalidationReport invalidate_subtree(NodeId root)
        {
            std::lock_guard lock(mutex_);
            open();
            (void)node(root);
            std::vector<NodeId> stack{root};
            std::set<NodeId>    visited;
            std::vector<NodeId> affected;
            std::vector<Cell*>  roots;
            std::size_t         steps = 0;

            while (!stack.empty())
            {
                tick(steps);
                NodeId const cur = stack.back();
                stack.pop_back();
                if (!visited.insert(cur).second)
                {
                    continue;
                }
                affected.push_back(cur);
                auto& n = node(cur);
                if (!n.storage())
                {
                    for (std::size_t j = 0; j < n.size(); ++j) tick(steps);
                    for (std::size_t j = 0; j < n.count; ++j)
                        stack.push_back({id_, n.edge(j).slot});
                    continue;
                }
                for (auto const& f : n.storage()->frozen)
                {
                    tick(steps);
                    if (f.key.facet == Facet::Child)
                    {
                        if (auto child = std::get_if<FrozenField::ChildSlot>(&f.payload))
                        {
                            stack.push_back({id_, child->slot});
                        }
                    }
                }
                for (auto& [key, c] : n.storage()->fields)
                {
                    tick(steps);
                    if (!c.current.final())
                    {
                        roots.push_back(&c);
                    }
                    if (key.facet == Facet::Child)
                    {
                        if (auto child = c.current.value.get<NodeId>())
                        {
                            if (*child && child->store == id_
                                && child->slot <= nodes_.size())
                            {
                                stack.push_back(*child);
                            }
                        }
                    }
                }
            }
            return invalidate_cells_locked(roots, std::move(affected));
        }

        // Incrementally invalidate all non-final fields of AST nodes in
        // `file_id` whose source range overlaps `edit_range`, and classify
        // top-level regions into affected vs preserved (untouched) regions.
        [[nodiscard]] InvalidationReport invalidate_range(
            FileId    file_id,
            ByteRange edit_range
        )
        {
            std::lock_guard lock(mutex_);
            open();
            (void)file(file_id);
            auto const& f = files_[file_id.slot - 1];

            std::vector<NodeId> affected_regions;
            std::vector<NodeId> preserved_regions;
            std::size_t         steps = 0;

            if (f.root)
            {
                auto const& root_node = node(f.root);
                for (auto const& field : root_node.snapshot(f.root))
                {
                    tick(steps);
                    if (field.address.field.facet != Facet::Child)
                    {
                        continue;
                    }
                    auto child_id = field.value.get<NodeId>();
                    if (!child_id || !*child_id)
                    {
                        continue;
                    }
                    auto const& rnode = node(*child_id);
                    auto rit = rnode.lookup({*child_id, Field(Facet::Range)});
                    bool        hit   = false;
                    if (rit)
                    {
                        if (auto sp =
                                rit->value.get<SourceSpan>())
                        {
                            hit = (sp->file == file_id)
                                  && ranges_overlap(sp->range, edit_range);
                        }
                    }
                    if (hit)
                    {
                        affected_regions.push_back(*child_id);
                    }
                    else
                    {
                        preserved_regions.push_back(*child_id);
                    }
                }
            }

            std::vector<NodeId> affected_nodes;
            std::vector<Cell*>  roots;
            for (std::size_t i = 0; i < nodes_.size(); ++i)
            {
                tick(steps);
                auto& n = nodes_[i];
                if (n.file_slot != file_id.slot)
                {
                    continue;
                }
                auto rit = n.lookup({{id_, i + 1}, Field(Facet::Range)});
                if (!rit)
                {
                    continue;
                }
                auto sp = rit->value.get<SourceSpan>();
                if (!sp || sp->file != file_id
                    || !ranges_overlap(sp->range, edit_range))
                {
                    continue;
                }
                NodeId const nid{id_, i + 1};
                affected_nodes.push_back(nid);
                auto count = n.storage() ? n.storage()->frozen.size() : n.size();
                for (std::size_t j = 0; j < count; ++j)
                {
                    tick(steps);
                }
                if (!n.storage()) continue;
                for (auto& [key, c] : n.storage()->fields)
                {
                    tick(steps);
                    if (!c.current.final())
                    {
                        roots.push_back(&c);
                    }
                }
            }

            return invalidate_cells_locked(
                roots,
                std::move(affected_nodes),
                std::move(affected_regions),
                std::move(preserved_regions)
            );
        }

        void close()
        {
            std::lock_guard lock(mutex_);
            closed_ = true;
            head_ = tail_ = nullptr;
            for (auto& t : tasks_)
            {
                t.next = t.prev = nullptr;
                if (t.state == TaskState::Waiting
                    || t.state == TaskState::Queued
                    || t.state == TaskState::Running)
                {
                    t.state = TaskState::Cancelled;
                }
            }
            cv_.notify_all();
        }
    };

    // External workers can own their own executor; no graph mutex is held while
    // invoking arbitrary computation. The handler returns the entire output
    // batch.
    template <class Handler>
    [[nodiscard]] Delivery Execute(
        CompilationGraph& graph,
        Work              work,
        Handler&&         handler
    )
    {
        try
        {
            return graph.commit(
                work.lease,
                std::invoke(std::forward<Handler>(handler), std::as_const(work))
            );
        }
        catch (...)
        {
            (void)graph.fail(work.lease);
            throw;
        }
    }
}  // namespace light::ast::stream
