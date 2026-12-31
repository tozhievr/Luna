// Point-of-declaration lookup with explicit readiness barriers.
export module light.sema.scope;
import std;
export import light.sema.rules;
import light.ast.streaming;

export namespace light::sema
{
    enum class NameKind : std::uint8_t
    {
        Variable,
        Function,
        Type,
        Namespace,
        Template,
        Concept,
        Enumerator
    };

    struct ScopeId
    {
        std::uint64_t owner = 0, slot = 0;

        explicit operator bool() const noexcept
        {
            return owner && slot;
        }

        friend auto operator<=>(ScopeId, ScopeId) = default;
    };

    struct SymbolId
    {
        std::uint64_t owner = 0, slot = 0;

        explicit operator bool() const noexcept
        {
            return owner && slot;
        }

        friend auto operator<=>(SymbolId, SymbolId) = default;
    };

    struct Declaration
    {
        std::string             name;
        NameKind                kind = NameKind::Variable;
        TypeId                  type{};
        NodeId                  syntax{};
        ast::stream::FileId     file{};
        ast::ByteOffset         point = 0;
        ScopeId                 member_scope{};
        bool                    exported = false;
        std::optional<Integer>  constant;
        ScopeId                 declaring_scope{};
        bool                    function_template = false;
        std::optional<Floating> floating_constant;
    };

    struct Lookup
    {
        Status                status = Status::Invalid;
        std::vector<SymbolId> symbols;
    };

    struct ScopeLimits
    {
        std::size_t scopes = 100'000, symbols = 1'000'000,
                    name_bytes = 64u << 20, name_length = 4096, depth = 512,
                    lookup_results = 4096;
    };

    class Scopes final
    {
        struct Binding
        {
            SymbolId        symbol;
            ast::ByteOffset point;
        };

        struct Directive
        {
            ScopeId         target;
            ast::ByteOffset point;
        };

        struct Scope
        {
            ScopeId             parent;
            ast::stream::FileId file;
            ast::ByteOffset     watermark = 0;
            bool                closed = false, complete_class = false,
                                allow_late_decl = false;
            std::map<std::string, std::vector<Binding>, std::less<>> names;
            std::vector<Directive>                                   directives;
            bool native_namespace = false, is_namespace = false;
        };

        std::uint64_t           owner_ = ast::identity_detail::allocate_store();
        Types&                  types_;
        ScopeLimits             l_;
        std::deque<Scope>       scopes_;
        std::deque<Declaration> symbols_;
        std::size_t name_bytes_ = 0, bindings_ = 0, directive_count_ = 0;

        Scope& scope(ScopeId id)
        {
            return const_cast<Scope&>(std::as_const(*this).scope(id));
        }

        Scope const& scope(ScopeId id) const
        {
            if (id.owner != owner_ || !id.slot || id.slot > scopes_.size())
            {
                fail(Error::Type, "foreign scope ID");
            }
            return scopes_[std::size_t(id.slot - 1)];
        }

      public:

        explicit Scopes(Types& t, ScopeLimits l = {})
            : types_(t)
            , l_(l)
        {
            if (!l.scopes || !l.symbols || !l.name_bytes || !l.name_length
                || !l.depth || !l.lookup_results)
            {
                throw std::invalid_argument("invalid scope budget");
            }
        }

        Scopes(Scopes const&)            = delete;
        Scopes& operator=(Scopes const&) = delete;

        ScopeId create(
            ast::stream::FileId file,
            ScopeId             parent         = {},
            bool                complete_class = false
        )
        {
            if (!file)
            {
                fail(Error::Type, "invalid scope file");
            }
            if (parent)
            {
                auto& s = scope(parent);
                if (s.file != file)
                {
                    fail(Error::Unsupported, "cross-file lexical parent");
                }
            }
            if (scopes_.size() >= l_.scopes)
            {
                fail(Error::Budget, "scope budget");
            }
            std::size_t n = 0;
            for (auto p = parent; p; p = scope(p).parent)
            {
                if (++n >= l_.depth)
                {
                    fail(Error::Budget, "lexical depth budget");
                }
            }
            scopes_.push_back({parent, file, 0, false, complete_class, {}});
            return {owner_, scopes_.size()};
        }

        [[nodiscard]] ast::stream::FileId file_of(ScopeId id) const
        {
            return scope(id).file;
        }

        [[nodiscard]] bool is_closed(ScopeId id) const
        {
            return scope(id).closed;
        }

        void mark_namespace(ScopeId id)
        {
            scope(id).is_namespace = true;
        }

        void mark_native_namespace(ScopeId id)
        {
            auto& s = scope(id);
            if (s.closed || !s.names.empty() || s.native_namespace)
            {
                fail(Error::Conflict, "native namespace initialization order");
            }
            s.native_namespace = true;
            s.is_namespace     = true;
        }

        void reopen_native(ScopeId id)
        {
            auto& s = scope(id);
            if (!s.native_namespace)
            {
                fail(Error::Conflict, "only native namespaces may be reopened");
            }
            s.closed = false;
        }

        [[nodiscard]] Declaration const& get(SymbolId id) const&
        {
            if (id.owner != owner_ || !id.slot || id.slot > symbols_.size())
            {
                fail(Error::Type, "foreign symbol ID");
            }
            return symbols_[std::size_t(id.slot - 1)];
        }

        [[nodiscard]] SymbolId declare(ScopeId scope_id, Declaration d)
        {
            auto& s = scope(scope_id);
            if (s.closed && !s.allow_late_decl)
            {
                fail(Error::Type, "declaration in closed scope");
            }
            if (d.file != s.file)
            {
                fail(Error::Type, "cross-file declaration in scope");
            }
            if (!s.allow_late_decl && d.point < s.watermark)
            {
                auto msg = "retroactive declaration point for '" + d.name
                           + "' (" + std::to_string(d.point) + " < "
                           + std::to_string(s.watermark) + ")";
                fail(Error::Type, msg.c_str());
            }
            if (d.name.empty() || d.name.size() > l_.name_length
                || d.kind > NameKind::Enumerator || !d.syntax)
            {
                fail(Error::Type, "invalid declaration metadata");
            }
            if (d.function_template && d.kind != NameKind::Template)
            {
                fail(Error::Type, "invalid function template declaration flag");
            }
            if (d.kind != NameKind::Namespace && !types_.owns(d.type))
            {
                fail(Error::Type, "foreign declaration type");
            }
            if (d.member_scope)
            {
                (void)scope(d.member_scope);
            }
            if (d.constant)
            {
                auto f = types_.representation(d.type);
                if (!f || !d.constant->valid()
                    || d.constant->format != f->format)
                {
                    fail(Error::Type, "constant declaration type mismatch");
                }
            }
            if (d.floating_constant && !types_.floating(d.type))
            {
                fail(Error::Type, "floating constant must have floating type");
            }
            auto it = s.names.find(d.name);
            if (it != s.names.end())
            {
                bool ok_placeholder =
                    (d.name == "_" && d.kind == NameKind::Variable && s.parent
                     && !s.is_namespace);
                for (auto binding : it->second)
                {
                    auto& old = get(binding.symbol);
                    if (ok_placeholder && old.kind == NameKind::Variable)
                    {
                        continue;
                    }
                    if (binding.point == d.point)
                    {
                        fail(Error::Conflict, "duplicate declaration point");
                    }
                    auto fn_like = [](Declaration const& x)
                    {
                        return x.kind == NameKind::Function
                               || (x.kind == NameKind::Template
                                   && x.function_template);
                    };
                    if (fn_like(old) && fn_like(d)
                        && (old.kind == NameKind::Template
                            || d.kind == NameKind::Template))
                    {
                        continue;
                    }
                    if (old.kind != NameKind::Function
                        || d.kind != NameKind::Function)
                    {
                        fail(
                            Error::Unsupported,
                            "redeclaration/namespace merging requires a "
                            "declaration equivalence policy"
                        );
                    }
                    if (old.type == d.type)
                    {
                        fail(
                            Error::Unsupported,
                            "function redeclaration policy required"
                        );
                    }
                    auto& a = types_.get(old.type);
                    auto& b = types_.get(d.type);
                    if (a.kind == TypeKind::Function
                        && b.kind == TypeKind::Function
                        && a.parameters == b.parameters
                        && a.variadic == b.variadic)
                    {
                        fail(
                            Error::Type,
                            "overloads cannot differ only in return type or "
                            "exception specification"
                        );
                    }
                }
            }
            if (symbols_.size() >= l_.symbols || bindings_ >= l_.symbols
                || d.name.size() > l_.name_bytes - name_bytes_)
            {
                fail(Error::Budget, "symbol budget");
            }
            auto id           = SymbolId{owner_, symbols_.size() + 1};
            d.declaring_scope = scope_id;
            symbols_.push_back(std::move(d));
            bool inserted = false;
            try
            {
                auto pair = s.names.try_emplace(symbols_.back().name);
                it        = pair.first;
                inserted  = pair.second;
                it->second.push_back({id, symbols_.back().point});
            }
            catch (...)
            {
                if (inserted)
                {
                    s.names.erase(it);
                }
                symbols_.pop_back();
                throw;
            }
            name_bytes_ += symbols_.back().name.size();
            ++bindings_;
            return id;
        }

        // Read an existing binding without claiming completeness of the scope.
        // Used by the single-owner declaration coordinator for redeclarations
        // only.
        [[nodiscard]] std::vector<SymbolId> existing(
            ScopeId          id,
            std::string_view name
        ) const
        {
            auto&                 s  = scope(id);
            auto                  it = s.names.find(name);
            std::vector<SymbolId> out;
            if (it != s.names.end())
            {
                for (auto b : it->second)
                {
                    out.push_back(b.symbol);
                }
            }
            return out;
        }

        // Introduce an already declared entity (unscoped enumerator injection).
        // Do not use for using-directives, which have different lookup
        // semantics.
        void inject(ScopeId id, SymbolId sym)
        {
            auto& s = scope(id);
            auto& d = get(sym);
            if (s.closed || s.file != d.file || d.point < s.watermark
                || s.names.contains(d.name))
            {
                fail(Error::Conflict, "invalid injected declaration");
            }
            if (bindings_ >= l_.symbols
                || d.name.size() > l_.name_bytes - name_bytes_)
            {
                fail(Error::Budget, "scope name budget");
            }
            auto [it, ok] = s.names.try_emplace(d.name);
            try
            {
                it->second.push_back({sym, d.point});
            }
            catch (...)
            {
                s.names.erase(it);
                throw;
            }
            name_bytes_ += d.name.size();
            ++bindings_;
        }

        // A using-declaration creates a new binding, not a new entity. Preserve
        // the canonical SymbolId and its original definition/constant/function
        // slot.
        void introduce(ScopeId id, SymbolId sym, ast::ByteOffset point)
        {
            auto fn_like = [](Declaration const& x)
            {
                return x.kind == NameKind::Function
                       || (x.kind == NameKind::Template && x.function_template);
            };
            auto& s = scope(id);
            auto& d = get(sym);
            if (s.closed
                || (s.file != d.file && !scope(d.declaring_scope).closed)
                || point < s.watermark || (s.file == d.file && d.point > point)
                || d.kind == NameKind::Namespace)
            {
                fail(Error::Conflict, "invalid using binding");
            }
            auto existing = s.names.find(d.name);
            if (existing != s.names.end())
            {
                for (auto b : existing->second)
                {
                    if (b.symbol == sym)
                    {
                        return;
                    }
                    auto& other = get(b.symbol);
                    if (!fn_like(d) || !fn_like(other)
                        || (d.kind == NameKind::Function
                            && other.kind == NameKind::Function
                            && d.type == other.type))
                    {
                        fail(Error::Type, "conflicting using declaration");
                    }
                }
                if (bindings_ >= l_.symbols
                    || existing->second.size() >= l_.lookup_results)
                {
                    fail(Error::Budget, "using overload budget");
                }
                existing->second.push_back({sym, point});
                ++bindings_;
                return;
            }
            if (bindings_ >= l_.symbols
                || d.name.size() > l_.name_bytes - name_bytes_)
            {
                fail(Error::Budget, "scope name budget");
            }
            auto [it, ok] = s.names.try_emplace(d.name);
            try
            {
                it->second.push_back({sym, point});
            }
            catch (...)
            {
                s.names.erase(it);
                throw;
            }
            name_bytes_ += d.name.size();
            ++bindings_;
        }

        // Canonical compiler-owned module namespace, never clone its
        // declarations.
        void import_namespace(ScopeId id, SymbolId sym, ast::ByteOffset point)
        {
            auto& s = scope(id);
            auto& d = get(sym);
            if (s.closed || s.parent || point < s.watermark
                || d.kind != NameKind::Namespace || !d.member_scope
                || (!scope(d.member_scope).closed
                    || !scope(d.member_scope).native_namespace))
            {
                fail(
                    Error::Conflict,
                    "invalid native module namespace binding"
                );
            }
            auto it = s.names.find(d.name);
            if (it != s.names.end())
            {
                if (it->second.size() == 1 && it->second.front().symbol == sym)
                {
                    return;
                }
                fail(
                    Error::Type,
                    "native module namespace conflicts with existing "
                    "declaration"
                );
            }
            if (bindings_ >= l_.symbols
                || d.name.size() > l_.name_bytes - name_bytes_)
            {
                fail(Error::Budget, "native module binding budget");
            }
            auto [at, inserted] = s.names.try_emplace(d.name);
            try
            {
                at->second.push_back({sym, point});
            }
            catch (...)
            {
                if (inserted)
                {
                    s.names.erase(at);
                }
                throw;
            }
            name_bytes_ += d.name.size();
            ++bindings_;
        }

        // Cross-file import binding, not a redeclaration or using-directive.
        void import_function(ScopeId id, SymbolId sym, ast::ByteOffset point)
        {
            auto fn_like = [](Declaration const& x)
            {
                return x.kind == NameKind::Function
                       || (x.kind == NameKind::Template && x.function_template);
            };
            auto& s = scope(id);
            auto& d = get(sym);
            if (s.closed || s.complete_class || s.file == d.file
                || point < s.watermark || !fn_like(d)
                || !scope(d.declaring_scope).closed)
            {
                fail(Error::Conflict, "invalid module import binding");
            }
            auto it = s.names.find(d.name);
            if (it != s.names.end())
            {
                for (auto b : it->second)
                {
                    if (b.symbol == sym)
                    {
                        return;
                    }
                    auto& other = get(b.symbol);
                    if (!fn_like(other))
                    {
                        fail(
                            Error::Type,
                            "import conflicts with existing declaration"
                        );
                    }
                    if (d.kind == NameKind::Function
                        && other.kind == NameKind::Function)
                    {
                        auto& a = types_.get(d.type);
                        auto& z = types_.get(other.type);
                        if (a.parameters == z.parameters
                            && a.variadic == z.variadic)
                        {
                            fail(
                                Error::Unsupported,
                                "imported function redeclaration or ODR "
                                "conflict"
                            );
                        }
                    }
                }
                if (bindings_ >= l_.symbols
                    || it->second.size() >= l_.lookup_results)
                {
                    fail(Error::Budget, "import overload budget");
                }
                it->second.push_back({sym, point});
                ++bindings_;
                return;
            }
            if (bindings_ >= l_.symbols
                || d.name.size() > l_.name_bytes - name_bytes_)
            {
                fail(Error::Budget, "import name budget");
            }
            auto [at, inserted] = s.names.try_emplace(d.name);
            try
            {
                at->second.push_back({sym, point});
            }
            catch (...)
            {
                if (inserted)
                {
                    s.names.erase(at);
                }
                throw;
            }
            name_bytes_ += d.name.size();
            ++bindings_;
        }

        // Cross-file import binding for any exported declaration kind (types,
        // variables, namespaces, templates, functions).
        void import_symbol(ScopeId id, SymbolId sym, ast::ByteOffset point)
        {
            auto& d = get(sym);
            if (d.kind == NameKind::Function
                || (d.kind == NameKind::Template && d.function_template))
            {
                import_function(id, sym, point);
                return;
            }
            auto& s = scope(id);
            if (s.closed || s.complete_class || s.file == d.file
                || point < s.watermark || !scope(d.declaring_scope).closed)
            {
                fail(Error::Conflict, "invalid module symbol import binding");
            }
            auto it = s.names.find(d.name);
            if (it != s.names.end())
            {
                for (auto b : it->second)
                {
                    if (b.symbol == sym)
                    {
                        return;
                    }
                }
                fail(
                    Error::Type,
                    "imported symbol conflicts with existing declaration"
                );
            }
            if (bindings_ >= l_.symbols
                || d.name.size() > l_.name_bytes - name_bytes_)
            {
                fail(Error::Budget, "import name budget");
            }
            auto [at, inserted] = s.names.try_emplace(d.name);
            try
            {
                at->second.push_back({sym, point});
            }
            catch (...)
            {
                if (inserted)
                {
                    s.names.erase(at);
                }
                throw;
            }
            name_bytes_ += d.name.size();
            ++bindings_;
        }

        // Rebind an imported namespace name in this scope to a local merged
        // namespace symbol without mutating the source module's symbol.
        [[nodiscard]] SymbolId rebind_namespace(
            ScopeId     id,
            SymbolId    old_sym,
            Declaration d
        )
        {
            auto& s = scope(id);
            if (s.closed || s.complete_class || d.file != s.file
                || d.kind != NameKind::Namespace || !d.member_scope
                || !d.syntax)
            {
                fail(Error::Conflict, "invalid namespace rebind");
            }
            (void)scope(d.member_scope);
            auto it = s.names.find(d.name);
            if (it == s.names.end() || it->second.size() != 1
                || it->second.front().symbol != old_sym)
            {
                fail(Error::Conflict, "missing namespace binding for rebind");
            }
            if (symbols_.size() >= l_.symbols)
            {
                fail(Error::Budget, "symbol budget");
            }
            auto sym_id       = SymbolId{owner_, symbols_.size() + 1};
            d.declaring_scope = id;
            symbols_.push_back(std::move(d));
            it->second.front().symbol = sym_id;
            return sym_id;
        }

        // ABI discovery visits every type and nested namespace. A scope may
        // contain far more names than the overload limit for a single lookup.
        // Walk the existing bindings without copying them into a result set.
        template<class Visitor>
        void visit_abi_members(ScopeId id, Visitor&& visit) const
        {
            for (auto const& [_, bindings] : scope(id).names)
            {
                for (auto const& binding : bindings)
                {
                    auto const& decl = get(binding.symbol);
                    if (decl.kind == NameKind::Type
                        || (decl.kind == NameKind::Namespace && decl.member_scope))
                    {
                        visit(decl);
                    }
                }
            }
        }

        [[nodiscard]] std::vector<SymbolId> members(ScopeId id) const
        {
            std::vector<SymbolId> result;
            for (auto& [_, bindings] : scope(id).names)
            {
                for (auto b : bindings)
                {
                    if (result.size() >= l_.lookup_results)
                    {
                        fail(Error::Budget, "scope member result budget");
                    }
                    result.push_back(b.symbol);
                }
            }
            return result;
        }

        void finish_enumerator(SymbolId id, TypeId type)
        {
            auto& d = const_cast<Declaration&>(get(id));
            auto& t = types_.get(type);
            if (d.kind != NameKind::Enumerator || t.kind != TypeKind::Enum
                || d.type != t.element || !d.constant
                || types_.representation(type)->format != d.constant->format)
            {
                fail(Error::Conflict, "invalid enumerator completion");
            }
            d.type = type;
        }

        void deduced_type(SymbolId id, TypeId type)
        {
            auto& d    = const_cast<Declaration&>(get(id));
            auto  base = d.type;
            while (types_.get(base).kind == TypeKind::Pointer
                   || types_.get(base).kind == TypeKind::LReference
                   || types_.get(base).kind == TypeKind::RReference)
            {
                base = types_.get(base).element;
            }
            if (types_.get(base).kind != TypeKind::Dependent
                || !types_.owns(type)
                || types_.get(type).kind == TypeKind::Dependent)
            {
                fail(Error::Conflict, "invalid auto deduction publication");
            }
            d.type = type;
        }

        void set_constant(SymbolId id, Integer value)
        {
            auto& d   = const_cast<Declaration&>(get(id));
            auto  fmt = types_.representation(d.type);
            if (!fmt || !value.valid() || fmt->format != value.format
                || d.constant)
            {
                fail(Error::Conflict, "invalid or duplicate constant value");
            }
            d.constant = value;
        }

        void set_floating_constant(SymbolId id, Floating value)
        {
            auto& d      = const_cast<Declaration&>(get(id));
            auto  t      = types_.get(d.type);
            auto  target = types_.target();
            if (!value.valid() || d.constant || d.floating_constant
                || t.kind != TypeKind::Builtin
                || !(
                    (t.builtin == Builtin::Float && target.float_size == 4
                     && value.width == 32)
                    || (t.builtin == Builtin::Double && target.double_size == 8
                        && value.width == 64)
                    || (t.builtin == Builtin::LongDouble && value.width == 64)
                ))
            {
                fail(Error::Conflict, "invalid floating constant publication");
            }
            d.floating_constant = value;
        }

        void advance(ScopeId id, ast::ByteOffset through)
        {
            auto& s = scope(id);
            if (s.closed || through < s.watermark)
            {
                fail(Error::Conflict, "scope watermark regression");
            }
            s.watermark = through;
        }

        void advance_if_open(ScopeId id, ast::ByteOffset through)
        {
            auto& s = scope(id);
            if (!s.closed && s.watermark < through)
            {
                s.watermark = through;
            }
        }

        void close(ScopeId id)
        {
            auto& s  = scope(id);
            s.closed = true;
        }

        // Switch to complete-class lookup only after member declaration
        // collection.
        void complete_class(ScopeId id)
        {
            auto& s = scope(id);
            if (s.closed)
            {
                fail(Error::Conflict, "class scope already closed");
            }
            s.complete_class = true;
            s.closed         = true;
        }

        void set_allow_late_decl(ScopeId id, bool v)
        {
            scope(id).allow_late_decl = v;
        }

        // Query point is exclusive. Watermark proves that no earlier
        // declaration is still in flight. Complete-class contexts deliberately
        // await closure. Directives nominate a namespace, not a snapshot of its
        // declarations.
        void using_namespace(ScopeId id, ScopeId target, ast::ByteOffset point)
        {
            auto& s = scope(id);
            auto& t = scope(target);
            if (s.closed || s.complete_class || (s.file != t.file && !t.closed)
                || point < s.watermark)
            {
                fail(Error::Conflict, "invalid using directive");
            }
            if (bindings_ >= l_.symbols)
            {
                fail(Error::Budget, "using directive budget");
            }
            s.directives.push_back({target, point});
            ++bindings_;
            ++directive_count_;
        }

        [[nodiscard]] Lookup lookup(
            ScopeId          id,
            std::string_view name,
            ast::ByteOffset  point,
            bool             qualified         = false,
            bool             ignore_directives = false
        )
        {
            if (name.empty() || name.size() > l_.name_length)
            {
                return {Status::Invalid};
            }
            if (!directive_count_ || ignore_directives)
            {
                std::size_t depth = 0;
                for (auto current = id; current;
                     current = qualified ? ScopeId{} : scope(current).parent)
                {
                    if (++depth > l_.depth)
                    {
                        return {Status::Limit};
                    }
                    auto& s = scope(current);
                    if (!s.closed && (s.complete_class || s.watermark < point))
                    {
                        return {Status::Pending};
                    }
                    auto it = s.names.find(name);
                    if (it == s.names.end())
                    {
                        continue;
                    }
                    Lookup r;
                    for (auto binding : it->second)
                    {
                        if (s.closed || s.complete_class
                            || binding.point < point)
                        {
                            if (r.symbols.size() >= l_.lookup_results)
                            {
                                return {Status::Limit};
                            }
                            r.symbols.push_back(binding.symbol);
                        }
                    }
                    if (!r.symbols.empty())
                    {
                        r.status = Status::Valid;
                        return r;
                    }
                }
                return {Status::Invalid};
            }
            auto direct = [&](ScopeId current, Lookup& r)
            {
                auto& s  = scope(current);
                auto  it = s.names.find(name);
                if (it == s.names.end())
                {
                    return;
                }
                for (auto binding : it->second)
                {
                    if (s.closed || s.complete_class || binding.point < point)
                    {
                        if (std::ranges::none_of(
                                r.symbols,
                                [&](SymbolId sym)
                                {
                                    return sym == binding.symbol;
                                }
                            ))
                        {
                            if (r.symbols.size() >= l_.lookup_results)
                            {
                                fail(Error::Budget, "lookup result budget");
                            }
                            r.symbols.push_back(binding.symbol);
                        }
                    }
                }
            };
            auto ready = [&](ScopeId current)
            {
                auto& s = scope(current);
                return s.closed || (!s.complete_class && s.watermark >= point);
            };
            auto result = [](Lookup r)
            {
                r.status = r.symbols.empty() ? Status::Invalid : Status::Valid;
                return r;
            };
            std::size_t work   = 0;
            auto        budget = [&]
            {
                if (++work > l_.symbols || work > l_.depth * l_.lookup_results)
                {
                    fail(Error::Budget, "using directive traversal budget");
                }
            };
            if (qualified)
            {
                if (!ready(id))
                {
                    return {Status::Pending};
                }
                Lookup r;
                direct(id, r);
                if (ignore_directives || !r.symbols.empty())
                {
                    return result(std::move(r));
                }
                std::set<ScopeId>    seen{id};
                std::vector<ScopeId> todo;
                for (auto d : scope(id).directives)
                {
                    if (d.point < point)
                    {
                        todo.push_back(d.target);
                    }
                }
                while (!todo.empty())
                {
                    budget();
                    auto ns = todo.back();
                    todo.pop_back();
                    if (!seen.insert(ns).second)
                    {
                        continue;
                    }
                    if (!ready(ns))
                    {
                        return {Status::Pending};
                    }
                    Lookup local;
                    direct(ns, local);
                    if (local.symbols.empty())
                    {
                        for (auto d : scope(ns).directives)
                        {
                            if (d.point < point)
                            {
                                todo.push_back(d.target);
                            }
                        }
                    }
                    else
                    {
                        for (auto sym : local.symbols)
                        {
                            if (std::ranges::none_of(
                                    r.symbols,
                                    [sym](SymbolId old)
                                    {
                                        return old == sym;
                                    }
                                ))
                            {
                                if (r.symbols.size() >= l_.lookup_results)
                                {
                                    return {Status::Limit};
                                }
                                r.symbols.push_back(sym);
                            }
                        }
                    }
                }
                return result(std::move(r));
            }
            // At each lexical level, combine direct declarations with nominees
            // whose nearest common enclosing scope is that level. A nearer
            // block declaration hides candidates contributed at outer levels.
            std::vector<ScopeId> chain;
            for (auto p = id; p; p = scope(p).parent)
            {
                if (chain.size() >= l_.depth)
                {
                    return {Status::Limit};
                }
                chain.push_back(p);
            }
            std::map<ScopeId, std::set<ScopeId>> nominated;
            for (auto current : chain)
            {
                if (!ready(current))
                {
                    return {Status::Pending};
                }
                if (!ignore_directives)
                {
                    std::set<ScopeId>    seen;
                    std::vector<ScopeId> todo;
                    for (auto d : scope(current).directives)
                    {
                        if (d.point < point)
                        {
                            todo.push_back(d.target);
                        }
                    }
                    while (!todo.empty())
                    {
                        budget();
                        auto ns = todo.back();
                        todo.pop_back();
                        if (!seen.insert(ns).second)
                        {
                            continue;
                        }
                        if (!ready(ns))
                        {
                            return {Status::Pending};
                        }
                        std::set<ScopeId> ancestors;
                        for (auto p = ns; p; p = scope(p).parent)
                        {
                            ancestors.insert(p);
                        }
                        auto common = current;
                        while (common && !ancestors.contains(common))
                        {
                            common = scope(common).parent;
                        }
                        // Imported namespaces have a different translation-unit
                        // root. Their nearest shared namespace is global.
                        if (!common && scope(ns).closed
                            && (scope(ns).native_namespace
                                || scope(ns).file != scope(current).file))
                        {
                            common = chain.back();
                        }
                        if (!common)
                        {
                            fail(
                                Error::Conflict,
                                "using namespace without common ancestor"
                            );
                        }
                        nominated[common].insert(ns);
                        for (auto d : scope(ns).directives)
                        {
                            if (d.point < point)
                            {
                                todo.push_back(d.target);
                            }
                        }
                    }
                }
                Lookup r;
                direct(current, r);
                if (auto it = nominated.find(current); it != nominated.end())
                {
                    for (auto ns : it->second)
                    {
                        direct(ns, r);
                    }
                }
                if (!r.symbols.empty())
                {
                    return result(std::move(r));
                }
            }
            return {Status::Invalid};
        }

        [[nodiscard]] ScopeId parent(ScopeId id) const
        {
            return scope(id).parent;
        }

        [[nodiscard]] std::vector<SymbolId> declarations(ScopeId id) const
        {
            std::vector<SymbolId> out;
            auto&                 s = scope(id);
            for (auto& [_, list] : s.names)
            {
                for (auto& b : list)
                {
                    out.push_back(b.symbol);
                }
            }
            std::ranges::sort(out);
            out.erase(std::unique(out.begin(), out.end()), out.end());
            return out;
        }

        [[nodiscard]] ast::ByteOffset watermark_of(ScopeId id) const
        {
            return scope(id).watermark;
        }

        void advance_chain(ScopeId id, ast::ByteOffset through)
        {
            auto origin_file = scope(id).file;
            if (!directive_count_)
            {
                for (auto p = id; p; p = scope(p).parent)
                {
                    auto& s = scope(p);
                    if (!s.closed && s.file == origin_file
                        && s.watermark < through)
                    {
                        s.watermark = through;
                    }
                }
                return;
            }
            // Coordinator publishes a source watermark over lexical scopes and
            // currently reachable namespace nominees. Low-level lookup itself
            // never asserts that an unadvanced namespace is ready.
            std::set<ScopeId>    seen;
            std::vector<ScopeId> todo{id};
            std::size_t          work = 0;
            while (!todo.empty())
            {
                if (++work > l_.symbols)
                {
                    fail(Error::Budget, "namespace readiness budget");
                }
                auto p = todo.back();
                todo.pop_back();
                if (!p || !seen.insert(p).second)
                {
                    continue;
                }
                auto& s = scope(p);
                if (!s.closed && s.file == origin_file && s.watermark < through)
                {
                    s.watermark = through;
                }
                if (s.parent)
                {
                    todo.push_back(s.parent);
                }
                for (auto d : s.directives)
                {
                    if (d.point < through)
                    {
                        todo.push_back(d.target);
                    }
                }
            }
        }

        [[nodiscard]] std::size_t size() const noexcept
        {
            return symbols_.size();
        }
    };
}  // namespace light::sema
