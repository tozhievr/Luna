// Low-copy access to the selected grammatical AST, and register-code
// construction.
export module light.sema.lowering;
import std;
import light.ast.streaming;
export import light.sema.scope;
export import light.sema.vm;
import light.parser.generalized;
import light.lexer.rules.unicode;
import light.diagnostics.broker;
import light.lexer.types;

export namespace light::sema::lowering
{
    namespace st  = light::ast::stream;
    namespace pg  = light::parser::generalized;
    namespace cfg = light::parser::cfg;

    struct Syntax
    {
        NodeId              id;
        std::string_view    symbol;
        st::SourceSpan      span;
        Token               token = Token::Invalid;
        std::vector<NodeId> children;

        [[nodiscard]] bool leaf() const noexcept
        {
            return symbol == "Token";
        }
    };

    // Borrow the canonical graph, cache a single selected region only. No AST
    // copy.
    class Tree final
    {
        st::CompilationGraph const& g_;
        st::FileId                  file_;
        ast::SourceText             source_;
        std::size_t                 budget_;
        std::unordered_map<NodeId, Syntax, ast::NodeIdHash> cache_;

      public:

        Tree(
            st::CompilationGraph const& g,
            st::FileId                  f,
            std::size_t                 budget = 100'000
        )
            : g_(g)
            , file_(f)
            , source_(g.source(f))
            , budget_(budget)
        {
            if (!budget)
            {
                fail(Error::Budget, "syntax view budget");
            }
        }

        [[nodiscard]] Syntax const& get(NodeId n)
        {
            if (auto it = cache_.find(n); it != cache_.end())
            {
                return it->second;
            }
            if (cache_.size() >= budget_)
            {
                fail(Error::Budget, "semantic region node budget");
            }
            Syntax packed{n, "Token", {}};
            std::uint32_t symbol{};
            if (auto kind = g_.read_production(
                    n, file_, packed.span, symbol, packed.token, packed.children))
            {
                if (*kind != ast::NodeKind::Token)
                {
                    if (symbol >= std::size(cfg::symbols))
                        fail(Error::Conflict, "invalid grammar symbol");
                    packed.symbol = cfg::symbols[symbol].name;
                }
                return cache_.emplace(n, std::move(packed)).first->second;
            }
            auto info = g_.info(n);
            if (info.file != file_ || !info.syntax_closed)
            {
                fail(Error::Missing, "syntax node not ready");
            }
            Syntax s{n, ast::NodeKindName(info.kind), {}};
            std::vector<std::pair<std::uint32_t, NodeId>> order;
            bool                                          range = false;
            for (auto& r : g_.fields(n))
            {
                auto k = r.address.field;
                if (k == st::Field(st::Facet::Range))
                {
                    auto p = r.value.get<st::SourceSpan>();
                    if (!r.final() || !p || p->file != file_
                        || !p->range.fits(source_.size()))
                    {
                        fail(Error::Conflict, "invalid syntax span");
                    }
                    s.span = *p;
                    range  = true;
                }
                else if (k == pg::GrammarSymbol)
                {
                    auto p = r.value.get<std::uint64_t>();
                    if (!r.final() || !p || *p >= std::size(cfg::symbols))
                    {
                        fail(Error::Conflict, "invalid grammar symbol");
                    }
                    s.symbol = cfg::symbols[*p].name;
                }
                else if (k == st::Field(st::Facet::Token))
                {
                    auto p = r.value.get<Token>();
                    if (!r.final() || !p)
                    {
                        fail(Error::Conflict, "invalid syntax token");
                    }
                    s.token = *p;
                }
                else if (k.facet == st::Facet::Child)
                {
                    auto p = r.value.get<NodeId>();
                    if (!r.final() || !p)
                    {
                        fail(Error::Missing, "unresolved syntax edge");
                    }
                    order.emplace_back(k.ordinal, *p);
                }
            }
            if (!range)
            {
                fail(Error::Conflict, "syntax node has no span");
            }
            std::ranges::sort(order);
            for (std::size_t i = 0; i < order.size(); ++i)
            {
                if (i && order[i - 1].first == order[i].first)
                {
                    fail(Error::Conflict, "ambiguous child ordinal");
                }
                s.children.push_back(order[i].second);
            }
            return cache_.emplace(n, std::move(s)).first->second;
        }

        [[nodiscard]] std::string text(NodeId n)
        {
            return source_.copy(get(n).span.range);
        }

        [[nodiscard]] std::string text(ast::ByteRange r)
        {
            return source_.copy(r);
        }

        [[nodiscard]] std::string spelling(NodeId n)
        {
            auto& s = get(n);
            if (s.leaf())
            {
                if (auto v = lexer::TokenSpelling(s.token))
                {
                    return std::string(*v);
                }
            }
            return text(n);
        }

        [[nodiscard]] std::string identifier(NodeId n)
        {
            auto& s = get(n);
            if (!s.leaf() || s.token != Token::Identifier)
            {
                fail(Error::Unsupported, "expected simple identifier");
            }
            auto pin = source_.slice(s.span.range);
            auto o   = pg::SyntaxLexerProfile(g_.profile());
            auto id = lexer::rules_detail::scan_identifier(pin.view(), o, true);
            if (id.code != diagnostics::ErrorCode::Unknown
                || id.length != pin.view().size())
            {
                fail(Error::Conflict, "invalid identifier in selected AST");
            }
            return std::move(id.decoded);
        }

        [[nodiscard]] std::vector<NodeId> kids(NodeId n)
        {
            std::vector<NodeId> out;
            for (auto x : get(n).children)
            {
                if (get(x).span.range.length)
                {
                    out.push_back(x);
                }
            }
            return out;
        }

        [[nodiscard]] NodeId unwrap_optional(NodeId n)
        {
            std::size_t budget = 128;
            while (n && get(n).symbol.starts_with("$?"))
            {
                if (!budget--)
                {
                    fail(Error::Budget, "optional wrapper depth");
                }
                auto k = kids(n);
                if (k.empty())
                {
                    return {};
                }
                if (k.size() != 1)
                {
                    fail(Error::Conflict, "invalid optional wrapper");
                }
                n = k.front();
            }
            return n;
        }

        [[nodiscard]] NodeId direct(NodeId n, std::string_view symbol)
        {
            for (auto c : kids(n))
            {
                c = unwrap_optional(c);
                if (c && get(c).symbol == symbol)
                {
                    return c;
                }
            }
            return {};
        }

        [[nodiscard]] std::vector<NodeId> collect(
            NodeId           root,
            std::string_view target,
            std::size_t      max = 65'536
        )
        {
            std::vector<NodeId> out, stack{root};
            std::size_t         steps = 0;
            while (!stack.empty())
            {
                if (++steps > budget_)
                {
                    fail(Error::Budget, "syntax traversal budget");
                }
                auto n = stack.back();
                stack.pop_back();
                if (!n)
                {
                    continue;
                }
                auto& v = get(n);
                if (v.symbol == target)
                {
                    if (out.size() >= max)
                    {
                        fail(Error::Budget, "syntax list budget");
                    }
                    out.push_back(n);
                    continue;
                }
                for (auto i = v.children.rbegin(); i != v.children.rend(); ++i)
                {
                    if (get(*i).span.range.length)
                    {
                        stack.push_back(*i);
                    }
                }
            }
            return out;
        }

        [[nodiscard]] std::vector<NodeId> tokens(
            NodeId      n,
            std::size_t max = 65'536
        )
        {
            return collect(n, "Token", max);
        }

        [[nodiscard]] NodeId simple_identifier(NodeId n)
        {
            auto ts = tokens(n, 64);
            if (ts.size() != 1 || get(ts[0]).token != Token::Identifier)
            {
                fail(
                    Error::Unsupported,
                    "qualified/dependent name requires full lookup"
                );
            }
            return ts[0];
        }

        [[nodiscard]] std::string single_spelling(NodeId n)
        {
            auto ts = tokens(n, 2);
            if (ts.size() != 1)
            {
                fail(Error::Unsupported, "expected one token");
            }
            return spelling(ts[0]);
        }
    };

    struct CodeLimits
    {
        std::uint32_t registers    = 8192;
        std::size_t   instructions = 100'000;
    };

    class Builder final
    {
        CodeLimits    l_;
        std::uint32_t count_ = 0;

      public:

        // Local object projections are metadata, not host addresses. Each
        // scalar/array leaf has a separate VM allocation; aggregate nodes
        // have a root identity linked to their child identities in the VM.
        struct Object
        {
            TypeId                     type;
            std::uint32_t              address = vm::invalid;
            std::vector<std::uint32_t> children;
            bool                       owned = false;
            std::vector<std::uint32_t> virtual_bases;
            bool                       is_base_subobject = false;
        };

        std::vector<Object>               objects;
        std::uint32_t                     this_object = vm::invalid;
        std::map<SymbolId, std::uint32_t> record_locals, member_objects;
        std::set<SymbolId>                lambda_outer_locals;

        struct Cleanup
        {
            std::uint32_t id;
            bool          record = false;

            Cleanup(std::uint32_t v, bool r = false)
                : id(v)
                , record(r)
            {}
        };

        std::vector<vm::Instruction>      code;
        std::map<SymbolId, std::uint32_t> locals,
            reference_locals; /* reference_locals: address-backed aliases and
                                 scalar locals */
        std::map<std::uint32_t, std::uint32_t> meta_seq_objects;
        std::set<std::uint32_t>                nonconstant_ptr_regs;
        std::vector<std::vector<Cleanup>>      object_scopes;
        std::set<std::size_t>                  try_scopes;

        struct Caught
        {
            std::uint32_t value, address = vm::invalid;
        };

        std::vector<Caught>        caught;
        std::vector<std::uint32_t> temporaries;
        bool                       temporary_context = false;
        bool                       runtime_body = false;
        bool                       calls = false, immediate_context = false,
                                   contract_predicate = false, may_throw = false,
                                   suppress_cleanup = false;
        NodeId                     assignment_target{};
        std::uint32_t              parameters = 0;

        explicit Builder(CodeLimits l = {})
            : l_(l)
        {
            if (!l.registers || !l.instructions
                || l.instructions >= vm::invalid)
            {
                fail(Error::Budget, "invalid lowering budget");
            }
        }

        [[nodiscard]] std::uint32_t reg()
        {
            if (count_ >= l_.registers)
            {
                fail(Error::Budget, "lowered register budget");
            }
            return count_++;
        }

        [[nodiscard]] std::uint32_t object(TypeId t)
        {
            if (objects.size() >= l_.registers)
            {
                fail(Error::Budget, "object projection budget");
            }
            auto id = std::uint32_t(objects.size());
            objects.push_back({t});
            return id;
        }

        [[nodiscard]] std::uint32_t pc() const noexcept
        {
            return std::uint32_t(code.size());
        }

        std::uint32_t emit(vm::Instruction i)
        {
            if (code.size() >= l_.instructions)
            {
                fail(Error::Budget, "lowered instruction budget");
            }
            auto at = pc();
            code.push_back(i);
            return at;
        }

        [[nodiscard]] std::uint32_t integer(Integer v)
        {
            auto r = reg();
            emit(
                {.op        = vm::Op::Const,
                 .dst       = r,
                 .immediate = v.bits,
                 .format    = v.format}
            );
            return r;
        }

        [[nodiscard]] std::uint32_t floating(Floating v)
        {
            auto r = reg();
            emit(
                {.op        = vm::Op::FloatConst,
                 .dst       = r,
                 .aux       = v.width,
                 .immediate = v.bits}
            );
            return r;
        }

        [[nodiscard]] std::uint32_t float_cast(
            std::uint32_t from,
            unsigned      width
        )
        {
            if (from == vm::invalid)
            {
                fail(Error::Unsupported, "expression has no VM value");
            }
            auto r = reg();
            emit({.op = vm::Op::FloatCast, .dst = r, .a = from, .aux = width});
            return r;
        }

        [[nodiscard]] std::uint32_t trap(bool unsupported = false)
        {
            auto r = reg();
            emit(
                {.op = unsupported ? vm::Op::Unsupported : vm::Op::NonConstant}
            );
            return r;
        }

        [[nodiscard]] std::uint32_t cast(std::uint32_t from, IntFormat f)
        {
            if (from == vm::invalid)
            {
                fail(Error::Unsupported, "expression has no VM value");
            }
            auto r = reg();
            emit({.op = vm::Op::Cast, .dst = r, .a = from, .format = f});
            return r;
        }

        [[nodiscard]] std::uint32_t ptr_cast(
            std::uint32_t from,
            TypeId        to,
            std::uint32_t kind = 0,
            IntFormat     f    = {}
        )
        {
            if (from == vm::invalid)
            {
                fail(Error::Unsupported, "expression has no VM value");
            }
            auto r = reg();
            emit(
                {.op        = vm::Op::PtrCast,
                 .dst       = r,
                 .a         = from,
                 .aux       = kind,
                 .immediate = to.slot,
                 .format    = f}
            );
            return r;
        }

        [[nodiscard]] std::uint32_t func_addr(std::uint32_t fn_id)
        {
            auto r = reg();
            emit({.op = vm::Op::FuncAddr, .dst = r, .aux = fn_id});
            return r;
        }

        [[nodiscard]] std::uint32_t global_addr(
            std::uint32_t gid,
            IntFormat     f = {}
        )
        {
            auto r = reg();
            emit(
                {.op        = vm::Op::GlobalAddr,
                 .dst       = r,
                 .immediate = gid,
                 .format    = f}
            );
            return r;
        }

        void fence()
        {
            emit({.op = vm::Op::Fence});
        }

        [[nodiscard]] std::uint32_t atomic_rmw(
            vm::Op        op,
            std::uint32_t ptr,
            std::uint32_t val,
            IntFormat     f
        )
        {
            auto r = reg();
            emit({.op = op, .dst = r, .a = ptr, .b = val, .format = f});
            return r;
        }

        [[nodiscard]] std::uint32_t atomic_cas(
            std::uint32_t ptr,
            std::uint32_t expected,
            std::uint32_t desired,
            IntFormat     f
        )
        {
            auto r = reg();
            emit(
                {.op     = vm::Op::AtomicCas,
                 .dst    = r,
                 .a      = ptr,
                 .b      = expected,
                 .aux    = desired,
                 .format = f}
            );
            return r;
        }

        [[nodiscard]] std::uint32_t unary(vm::Op op, std::uint32_t a)
        {
            if (a == vm::invalid)
            {
                fail(Error::Unsupported, "expression has no VM value");
            }
            auto r = reg();
            emit({.op = op, .dst = r, .a = a});
            return r;
        }

        [[nodiscard]] std::uint32_t binary(
            vm::Op        op,
            std::uint32_t a,
            std::uint32_t b,
            std::uint32_t aux = 0
        )
        {
            if (a == vm::invalid || b == vm::invalid)
            {
                fail(Error::Unsupported, "expression has no VM value");
            }
            auto r = reg();
            emit({.op = op, .dst = r, .a = a, .b = b, .aux = aux});
            return r;
        }

        void move(std::uint32_t dst, std::uint32_t src)
        {
            if (dst == vm::invalid || src == vm::invalid)
            {
                fail(Error::Unsupported, "missing VM register");
            }
            emit({.op = vm::Op::Move, .dst = dst, .a = src});
        }

        // Relocate a just-generated conversion to the end of its argument's
        // evaluation. Existing branch targets at the insertion boundary must
        // enter the conversion, not skip it. The moved chunk is self-contained.
        void relocate_tail(std::uint32_t start, std::uint32_t at)
        {
            auto end = pc();
            if (at > start || start > end)
            {
                fail(Error::Conflict, "invalid conversion relocation");
            }
            if (at == start || start == end)
            {
                return;
            }
            auto count   = end - start;
            auto targets = [&](vm::Instruction& i, auto map)
            {
                if (i.op == vm::Op::Jump || i.op == vm::Op::BeginTry)
                {
                    i.aux = map(i.aux);
                }
                else if (i.op == vm::Op::Branch)
                {
                    i.b   = map(i.b);
                    i.aux = map(i.aux);
                }
            };
            for (std::uint32_t j = 0; j < start; ++j)
            {
                targets(
                    code[j],
                    [&](auto pc)
                    {
                        return ((pc > at || (pc == at && j >= at))
                                && pc <= start)
                                   ? pc + count
                                   : pc;
                    }
                );
            }
            for (std::uint32_t j = start; j < end; ++j)
            {
                targets(
                    code[j],
                    [&](auto pc)
                    {
                        if (pc < start || pc > end)
                        {
                            fail(
                                Error::Conflict,
                                "conversion has external control-flow edge"
                            );
                        }
                        return at + (pc - start);
                    }
                );
            }
            std::rotate(code.begin() + at, code.begin() + start, code.end());
        }

        [[nodiscard]] vm::Function finish(bool constant = true) &&
        {
            return {
                std::max(count_, 1u),
                parameters,
                constant,
                std::move(code)
            };
        }
    };
}  // namespace light::sema::lowering
