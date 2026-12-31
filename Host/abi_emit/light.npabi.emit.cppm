// NPABI vtable / RTTI / VTT emitter (RFC-NPABI-0001 sections 11 and 12).
//
// Pure data-in/data-out: a Model describes classes the way sema knows them
// (bases with physical offsets, declared virtual functions, the complete-object
// offsets of virtual bases); the emitter returns byte images with relocations,
// thunk descriptors and diagnostics. It never touches an object file, so the
// same code serves the lowering, the linker checks and the tests.
//
// Relocation convention: every Reloc patches an i32 at `at` with
//     S + addend - P        (P = address of the patched field itself)
// which is exactly the relative-entry rule [V.1] and also what PC32 does.
export module light.npabi.emit;

import std;
import light.npabi;

export namespace light::npabi::emit
{
    inline constexpr std::uint32_t kNone =
        std::numeric_limits<std::uint32_t>::max();

    // ---- input model ------------------------------------------------------
    struct Virtual
    {
        std::string key;  // signature identity (name, parameter types, cv, ref)
        std::string symbol;           // implementation; for destructors the
                                      // complete-object dtor (D1)
        std::string deleting_symbol;  // destructors only: deleting dtor (D2)
        bool        is_destructor = false, is_pure = false, is_deleted = false,
                    is_inline = false;
    };

    struct Base
    {
        std::uint32_t cls = 0;
        std::uint64_t offset =
            0;  // physical offset for non-virtual bases (from LayoutClass)
        bool is_virtual = false, is_public = true;
    };

    struct Class
    {
        std::string
            mangled;  // NPABI mangled class name, e.g. "M3app4calcE3Vec"
        std::vector<Base> bases;  // direct bases in declaration order
        // Every virtual base (direct and indirect), in vtable order, with its
        // offset in this class's complete-object layout.
        std::vector<std::pair<std::uint32_t, std::int64_t>>
            virtual_base_offsets;
        // Virtual functions declared here (new or overriding). Implicit virtual
        // destructors of derived classes MUST be listed (the producer knows
        // them).
        std::vector<Virtual> virtuals;
        bool                 is_final = false, relocatable = false;
    };

    struct Model
    {
        std::vector<Class> classes;

        [[nodiscard]] Class const& at(std::uint32_t c) const
        {
            if (c >= classes.size())
            {
                throw std::out_of_range("npabi.emit: unknown class");
            }
            return classes[c];
        }
    };

    // ---- output model -----------------------------------------------------
    struct Reloc
    {
        std::uint32_t at = 0;
        std::string   symbol;
        std::int64_t  addend = 0;
    };
    enum class Linkage : std::uint8_t
    {
        Strong,
        Comdat,
        External
    };  // External = emitted elsewhere

    struct Image
    {
        std::string               symbol;
        std::vector<std::uint8_t> bytes;
        std::vector<Reloc>        relocs;
        std::uint32_t             align     = 8;
        Linkage                   linkage   = Linkage::Comdat;
        bool                      read_only = true;
        std::vector<std::uint32_t>
            address_points;  // byte offset of each table's address point
    };

    struct Thunk
    {
        std::string  symbol;
        std::int64_t delta = 0;  // add to `this` before jumping to target
        std::string  target;
    };

    // Where the vptr of every dynamic subobject of a complete object of the
    // emitted class must point.
    struct VptrInit
    {
        std::int64_t offset =
            0;  // subobject offset from the start of the complete object
        std::string   symbol;  // vtable group image
        std::uint32_t address_point =
            0;  // byte offset of the address point inside that image
    };

    struct Output
    {
        std::vector<VptrInit>    vptrs;
        std::vector<Image>       images;
        std::vector<Thunk>       thunks;
        std::vector<std::string> diagnostics;

        [[nodiscard]] Image const* find(std::string_view symbol) const
        {
            for (auto const& i : images)
            {
                if (i.symbol == symbol)
                {
                    return &i;
                }
            }
            return nullptr;
        }
    };

    // ---- symbols (RFC section 14.2 N.12) ----------------------------------
    [[nodiscard]] inline std::string VTableSym(Class const& c)
    {
        return "_NV" + c.mangled;
    }

    [[nodiscard]] inline std::string TypeInfoSym(Class const& c)
    {
        return "_NT" + c.mangled;
    }

    [[nodiscard]] inline std::string TypeNameSym(Class const& c)
    {
        return "_NS" + c.mangled;
    }

    [[nodiscard]] inline std::string VttSym(Class const& c)
    {
        return "_NW" + c.mangled;
    }

    [[nodiscard]] inline std::string ConstructionSym(
        Class const& base,
        Class const& derived,
        std::int64_t offset
    )
    {
        return "_NVC" + base.mangled + "-in-" + derived.mangled + "@"
               + std::to_string(offset);
    }

    [[nodiscard]] inline std::string ThunkSym(
        std::int64_t     delta,
        std::string_view target
    )
    {
        return std::string("_NTn") + (delta < 0 ? "m" : "")
               + std::to_string(delta < 0 ? -delta : delta) + "_"
               + std::string(target);
    }

    // ---- hierarchy queries -------------------------------------------------
    namespace detail
    {
        inline constexpr unsigned kDepth = 256;

        inline void Guard(unsigned d)
        {
            if (d > kDepth)
            {
                throw std::logic_error(
                    "npabi.emit: cyclic or too deep hierarchy"
                );
            }
        }

        inline void PutI32(
            std::vector<std::uint8_t>& b,
            std::size_t                at,
            std::int32_t               v
        )
        {
            auto u = static_cast<std::uint32_t>(v);
            for (int i = 0; i < 4; ++i)
            {
                b[at + i] = static_cast<std::uint8_t>(u >> (8 * i));
            }
        }

        inline void PutU64(
            std::vector<std::uint8_t>& b,
            std::size_t                at,
            std::uint64_t              u
        )
        {
            for (int i = 0; i < 8; ++i)
            {
                b[at + i] = static_cast<std::uint8_t>(u >> (8 * i));
            }
        }

        inline std::int32_t ToI32(std::int64_t v, std::string const& what)
        {
            if (v < std::numeric_limits<std::int32_t>::min()
                || v > std::numeric_limits<std::int32_t>::max())
            {
                throw std::overflow_error(
                    "npabi.emit: " + what + " does not fit in i32"
                );
            }
            return static_cast<std::int32_t>(v);
        }
    }  // namespace detail

    [[nodiscard]] inline bool IsDynamic(
        Model const&  m,
        std::uint32_t c,
        unsigned      depth = 0
    )
    {
        detail::Guard(depth);
        auto const& k = m.at(c);
        if (!k.virtuals.empty())
        {
            return true;
        }
        for (auto const& b : k.bases)
        {
            if (b.is_virtual || IsDynamic(m, b.cls, depth + 1))
            {
                return true;
            }
        }
        return false;
    }

    // [L.4] primary base: first non-virtual dynamic base (it shares the vptr at
    // offset 0).
    [[nodiscard]] inline std::optional<std::size_t> PrimaryBase(
        Model const&  m,
        std::uint32_t c
    )
    {
        auto const& k = m.at(c);
        for (std::size_t i = 0; i < k.bases.size(); ++i)
        {
            if (!k.bases[i].is_virtual && IsDynamic(m, k.bases[i].cls))
            {
                return i;
            }
        }
        return std::nullopt;
    }

    struct Slot
    {
        std::string  key;
        std::uint8_t half =
            0;  // destructors: 0 = D1 complete, 1 = D2 deleting [V.2]
        std::uint32_t introduced_by = 0;
    };

    // Slot numbering of the class's own (primary) vtable: primary chain first,
    // then newly introduced virtuals in declaration order [V.2]. Destructors
    // take two slots.
    [[nodiscard]] inline std::vector<Slot> SlotTable(
        Model const&  m,
        std::uint32_t c,
        unsigned      depth = 0
    )
    {
        detail::Guard(depth);
        std::vector<Slot> t;
        if (auto p = PrimaryBase(m, c))
        {
            t = SlotTable(m, m.at(c).bases[*p].cls, depth + 1);
        }
        auto has = [&](std::string const& key, std::uint8_t half)
        {
            return std::ranges::any_of(
                t,
                [&](Slot const& s)
                {
                    return s.key == key && s.half == half;
                }
            );
        };
        for (auto const& v : m.at(c).virtuals)
        {
            std::string key = v.is_destructor ? std::string("~") : v.key;
            if (v.is_destructor)
            {
                if (!has(key, 0))
                {
                    t.push_back({key, 0, c});
                    t.push_back({key, 1, c});
                }
            }
            else if (!has(key, 0))
            {
                t.push_back({key, 0, c});
            }
        }
        return t;
    }

    [[nodiscard]] inline std::optional<std::size_t> SlotIndex(
        Model const&     m,
        std::uint32_t    c,
        std::string_view key,
        std::uint8_t     half = 0
    )
    {
        auto t = SlotTable(m, c);
        for (std::size_t i = 0; i < t.size(); ++i)
        {
            if (t[i].key == key && t[i].half == half)
            {
                return i;
            }
        }
        return std::nullopt;
    }

    // [V.6] key function: first non-inline, non-pure virtual function.
    [[nodiscard]] inline std::optional<std::size_t> KeyFunction(
        Model const&  m,
        std::uint32_t c
    )
    {
        auto const& v = m.at(c).virtuals;
        for (std::size_t i = 0; i < v.size(); ++i)
        {
            if (!v[i].is_inline && !v[i].is_pure)
            {
                return i;
            }
        }
        return std::nullopt;
    }

    [[nodiscard]] inline bool NeedsVtt(Model const& m, std::uint32_t c)
    {
        (void)m;
        return !m.at(c).virtual_base_offsets.empty();
    }

    // ---- subobject graph of a (possibly construction-context) complete object
    // ----
    struct Node
    {
        std::uint32_t cls    = 0;
        std::int64_t  offset = 0;  // from the start of the graph's root object
        int           parent = -1;
        bool          is_virtual = false;
        std::vector<int> children;  // aligned with the class's `bases`
        int              table =
            -1;  // vtable this node's vptr points into (-1: not dynamic)
        int owner = -1;  // node that owns that table
    };

    struct Graph
    {
        std::vector<Node>            nodes;
        std::vector<int>             table_owner;  // table index -> owner node
        std::map<std::uint32_t, int> vnode;        // virtual base class -> node
        std::vector<std::vector<char>>
            reach;  // reach[u][w]: w is u or a base subobject of u
    };

    [[nodiscard]] inline Graph BuildGraph(
        Model const&                                            m,
        std::uint32_t                                           root,
        std::span<std::pair<std::uint32_t, std::int64_t> const> vbases
    )
    {
        Graph g;
        auto  make = [&](auto&&        self,
                         std::uint32_t cls,
                         std::int64_t  off,
                         int           parent,
                         bool          virt,
                         unsigned      depth) -> int
        {
            detail::Guard(depth);
            int id = static_cast<int>(g.nodes.size());
            g.nodes.push_back(
                {.cls        = cls,
                 .offset     = off,
                 .parent     = parent,
                 .is_virtual = virt}
            );
            auto const& bases = m.at(cls).bases;
            g.nodes[id].children.assign(bases.size(), -1);
            for (std::size_t i = 0; i < bases.size(); ++i)
            {
                if (!bases[i].is_virtual)
                {
                    int c = self(
                        self,
                        bases[i].cls,
                        off + static_cast<std::int64_t>(bases[i].offset),
                        id,
                        false,
                        depth + 1
                    );
                    g.nodes[id].children[i] = c;
                }
            }
            return id;
        };
        make(make, root, 0, -1, false, 0);
        for (auto const& [cls, off] : vbases)
        {
            g.vnode[cls] = make(make, cls, off, -1, true, 0);
        }
        for (auto& n : g.nodes)
        {
            auto const& bases = m.at(n.cls).bases;
            for (std::size_t i = 0; i < bases.size(); ++i)
            {
                if (bases[i].is_virtual)
                {
                    auto it = g.vnode.find(bases[i].cls);
                    if (it == g.vnode.end())
                    {
                        throw std::logic_error(
                            "npabi.emit: virtual base offset missing for "
                            + m.at(bases[i].cls).mangled
                        );
                    }
                    n.children[i] = it->second;
                }
            }
        }
        // table ownership: a primary non-virtual base shares its parent's
        // vtable.
        for (std::size_t i = 0; i < g.nodes.size(); ++i)
        {
            auto& n = g.nodes[i];
            if (!IsDynamic(m, n.cls))
            {
                continue;
            }
            bool shares = false;
            if (n.parent >= 0 && !n.is_virtual)
            {
                auto p = PrimaryBase(m, g.nodes[n.parent].cls);
                shares =
                    p && g.nodes[n.parent].children[*p] == static_cast<int>(i);
            }
            if (shares)
            {
                n.table = g.nodes[n.parent].table;
                n.owner = g.nodes[n.parent].owner;
            }
            else
            {
                n.table = static_cast<int>(g.table_owner.size());
                n.owner = static_cast<int>(i);
                g.table_owner.push_back(static_cast<int>(i));
            }
        }
        // reachability (node -> all base subobjects)
        std::size_t N = g.nodes.size();
        g.reach.assign(N, std::vector<char>(N, 0));
        for (std::size_t u = 0; u < N; ++u)
        {
            std::vector<int> st{static_cast<int>(u)};
            while (!st.empty())
            {
                int x = st.back();
                st.pop_back();
                if (g.reach[u][x])
                {
                    continue;
                }
                g.reach[u][x] = 1;
                for (int c : g.nodes[x].children)
                {
                    if (c >= 0)
                    {
                        st.push_back(c);
                    }
                }
            }
        }
        return g;
    }

    // ---- linkage policy [V.6] -----------------------------------------------
    struct Policy
    {
        // Does this translation unit define the given function symbol?
        std::function<bool(std::string_view)> defines = [](std::string_view)
        {
            return true;
        };
        bool rtti = true;  // abi-rtti=on
    };

    [[nodiscard]] inline Linkage DecideLinkage(
        Model const&  m,
        std::uint32_t c,
        Policy const& p
    )
    {
        auto key = KeyFunction(m, c);
        if (!key)
        {
            return Linkage::Comdat;
        }
        return p.defines(m.at(c).virtuals[*key].symbol) ? Linkage::Strong
                                                        : Linkage::External;
    }

    // ---- vtable group
    // -----------------------------------------------------------
    namespace detail
    {
        struct Resolved
        {
            std::string target;
            bool        special = false;
        };

        // Final overrider of (key, half) for the table owned by `owner`, as
        // seen in graph g.
        inline Resolved FinalOverrider(
            Model const&       m,
            Graph const&       g,
            int                owner,
            std::string const& key,
            std::uint8_t       half,
            std::int64_t&      this_delta,
            Output&            out
        )
        {
            std::vector<int> chain{owner};
            for (;;)
            {
                auto const& n = g.nodes[chain.back()];
                auto        p = PrimaryBase(m, n.cls);
                if (!p || n.children[*p] < 0)
                {
                    break;
                }
                chain.push_back(n.children[*p]);
            }
            auto declares = [&](std::uint32_t cls) -> Virtual const*
            {
                for (auto const& v : m.at(cls).virtuals)
                {
                    if ((v.is_destructor && key == "~")
                        || (!v.is_destructor && v.key == key))
                    {
                        return &v;
                    }
                }
                return nullptr;
            };
            auto in_table = [&](std::uint32_t cls)
            {
                for (auto const& s : SlotTable(m, cls))
                {
                    if (s.key == key && s.half == half)
                    {
                        return true;
                    }
                }
                return false;
            };
            std::vector<int> cand;
            for (std::size_t u = 0; u < g.nodes.size(); ++u)
            {
                if (!declares(g.nodes[u].cls))
                {
                    continue;
                }
                for (int w : chain)
                {
                    if (in_table(g.nodes[w].cls) && g.reach[u][w])
                    {
                        cand.push_back(static_cast<int>(u));
                        break;
                    }
                }
            }
            std::vector<int> maximal;
            for (int u : cand)
            {
                bool dominated = std::ranges::any_of(
                    cand,
                    [&](int v)
                    {
                        return v != u && g.reach[v][u] && !g.reach[u][v];
                    }
                );
                if (!dominated)
                {
                    maximal.push_back(u);
                }
            }
            if (maximal.empty())
            {
                out.diagnostics.push_back(
                    "no final overrider for '" + key + "' in "
                    + m.at(g.nodes[owner].cls).mangled
                );
                return {std::string(kPureVirtual), true};
            }
            if (maximal.size() > 1)
            {
                out.diagnostics.push_back(
                    "ambiguous final overrider for '" + key + "' in "
                    + m.at(g.nodes[owner].cls).mangled
                );
            }
            int         u = maximal.front();
            auto const* v = declares(g.nodes[u].cls);
            this_delta    = g.nodes[u].offset - g.nodes[owner].offset;
            if (v->is_pure)
            {
                return {std::string(kPureVirtual), true};
            }
            if (v->is_deleted)
            {
                return {std::string(kDeletedVirtual), true};
            }
            if (v->is_destructor && half == 1)
            {
                if (v->deleting_symbol.empty())
                {
                    throw std::logic_error(
                        "npabi.emit: destructor without deleting symbol"
                    );
                }
                return {v->deleting_symbol, false};
            }
            return {v->symbol, false};
        }

        // Build one table group for `root` described by `vbases`, appended to
        // `img`.
        inline void BuildGroup(
            Model const&                                            m,
            std::uint32_t                                           root,
            std::span<std::pair<std::uint32_t, std::int64_t> const> vbases,
            Image&                                                  img,
            Output&                                                 out,
            std::string const&                                      rtti_symbol,
            bool                                                    rtti,
            std::vector<int>* owners    = nullptr,
            Graph*            graph_out = nullptr
        )
        {
            Graph                 g = BuildGraph(m, root, vbases);
            std::set<std::string> thunk_done;
            for (auto const& t : out.thunks)
            {
                thunk_done.insert(t.symbol);
            }
            for (std::size_t t = 0; t < g.table_owner.size(); ++t)
            {
                int         owner = g.table_owner[t];
                auto const& on    = g.nodes[owner];
                auto const& K     = m.at(on.cls);
                std::size_t vb    = K.virtual_base_offsets.size();
                auto        slots = SlotTable(m, on.cls);
                std::size_t base  = img.bytes.size();
                img.bytes.resize(base + VTableBytes(vb, slots.size()), 0);
                auto ap = base + VTableAddressPoint(vb);
                img.address_points.push_back(static_cast<std::uint32_t>(ap));
                // vbase offsets: where each virtual base of K lives relative to
                // this subobject.
                for (std::size_t i = 0; i < vb; ++i)
                {
                    auto it = g.vnode.find(K.virtual_base_offsets[i].first);
                    if (it == g.vnode.end())
                    {
                        throw std::logic_error(
                            "npabi.emit: virtual base not in graph"
                        );
                    }
                    PutI32(
                        img.bytes,
                        base + VBaseOffsetField(vb, i),
                        ToI32(
                            g.nodes[it->second].offset - on.offset,
                            "vbase offset"
                        )
                    );
                }
                PutI32(
                    img.bytes,
                    base + OffsetToTopField(vb),
                    ToI32(-on.offset, "offset-to-top")
                );
                if (rtti)
                {
                    img.relocs.push_back(
                        {static_cast<std::uint32_t>(base + RttiField(vb)),
                         rtti_symbol,
                         0}
                    );
                }
                for (std::size_t s = 0; s < slots.size(); ++s)
                {
                    std::int64_t delta = 0;
                    auto         r     = FinalOverrider(
                        m,
                        g,
                        owner,
                        slots[s].key,
                        slots[s].half,
                        delta,
                        out
                    );
                    std::string target = r.target;
                    if (!r.special && delta != 0)
                    {
                        target = ThunkSym(delta, r.target);
                        if (thunk_done.insert(target).second)
                        {
                            out.thunks.push_back({target, delta, r.target});
                        }
                    }
                    img.relocs.push_back(
                        {static_cast<std::uint32_t>(base + SlotField(vb, s)),
                         target,
                         0}
                    );
                }
            }
            if (owners)
            {
                *owners = g.table_owner;
            }
            if (graph_out)
            {
                *graph_out = std::move(g);
            }
        }
    }  // namespace detail

    // Kinds/flags for type_info (RFC 12.1).
    [[nodiscard]] inline TypeKind KindOf(Model const& m, std::uint32_t c)
    {
        auto const& k = m.at(c);
        if (k.bases.empty())
        {
            return TypeKind::Class;
        }
        if (k.bases.size() == 1 && !k.bases[0].is_virtual
            && k.bases[0].is_public && k.bases[0].offset == 0)
        {
            return TypeKind::SiClass;
        }
        return TypeKind::VmiClass;
    }

    [[nodiscard]] inline Image EmitTypeName(
        Model const&  m,
        std::uint32_t c,
        Linkage       l
    )
    {
        auto const& k = m.at(c);
        Image       n{.symbol = TypeNameSym(k), .align = 1, .linkage = l};
        n.bytes.assign(k.mangled.begin(), k.mangled.end());
        n.bytes.push_back(0);
        return n;
    }

    [[nodiscard]] inline Image EmitTypeInfo(
        Model const&  m,
        std::uint32_t c,
        Linkage       l
    )
    {
        using namespace detail;
        auto const& k    = m.at(c);
        auto        kind = KindOf(m, c);
        std::size_t n    = k.bases.size();
        Image       t{.symbol = TypeInfoSym(k), .align = 8, .linkage = l};
        t.bytes.assign(
            TypeInfoBytes(kind, kind == TypeKind::VmiClass ? n : 0),
            0
        );
        PutU64(t.bytes, kTiHash, TypeHash(k.mangled));
        t.relocs.push_back(
            {static_cast<std::uint32_t>(kTiNameOff), TypeNameSym(k), 0}
        );
        std::uint16_t flags =
            (k.is_final ? tiflags::IsFinal : 0)
            | (IsDynamic(m, c) ? tiflags::IsPolymorphic : 0)
            | (!k.virtual_base_offsets.empty() ? tiflags::HasVirtualBases : 0)
            | (k.relocatable ? tiflags::IsRelocatable : 0);
        auto k16              = static_cast<std::uint16_t>(kind);
        t.bytes[kTiKind]      = static_cast<std::uint8_t>(k16);
        t.bytes[kTiKind + 1]  = static_cast<std::uint8_t>(k16 >> 8);
        t.bytes[kTiFlags]     = static_cast<std::uint8_t>(flags);
        t.bytes[kTiFlags + 1] = static_cast<std::uint8_t>(flags >> 8);
        if (kind == TypeKind::SiClass)
        {
            t.relocs.push_back({16, TypeInfoSym(m.at(k.bases[0].cls)), 0});
        }
        else if (kind == TypeKind::VmiClass)
        {
            Graph g = BuildGraph(m, c, k.virtual_base_offsets);
            std::map<std::uint32_t, int> nonvirtual_count;
            std::map<std::uint32_t, int> virtual_parents;
            for (std::size_t i = 1; i < g.nodes.size(); ++i)
            {
                if (!g.nodes[i].is_virtual)
                {
                    ++nonvirtual_count[g.nodes[i].cls];
                }
            }
            for (auto const& nd : g.nodes)
            {
                auto const& bs = m.at(nd.cls).bases;
                for (std::size_t i = 0; i < bs.size(); ++i)
                {
                    if (bs[i].is_virtual)
                    {
                        ++virtual_parents[bs[i].cls];
                    }
                }
            }
            std::uint32_t vflags = 0;
            for (auto const& [cls, cnt] : nonvirtual_count)
            {
                if (cnt > 1)
                {
                    vflags |= 1;
                }
            }
            for (auto const& [cls, cnt] : virtual_parents)
            {
                if (cnt > 1 || nonvirtual_count.contains(cls))
                {
                    vflags |= 2;
                }
            }
            for (int i = 0; i < 4; ++i)
            {
                t.bytes[16 + i] = static_cast<std::uint8_t>(vflags >> (8 * i));
            }
            for (int i = 0; i < 4; ++i)
            {
                t.bytes[20 + i] = static_cast<std::uint8_t>(
                    static_cast<std::uint32_t>(n) >> (8 * i)
                );
            }
            for (std::size_t i = 0; i < n; ++i)
            {
                auto const& b  = k.bases[i];
                std::size_t at = 24 + 8 * i;
                t.relocs.push_back(
                    {static_cast<std::uint32_t>(at),
                     TypeInfoSym(m.at(b.cls)),
                     0}
                );
                std::int64_t off = static_cast<std::int64_t>(b.offset);
                if (b.is_virtual)
                {
                    std::size_t idx = 0;
                    while (idx < k.virtual_base_offsets.size()
                           && k.virtual_base_offsets[idx].first != b.cls)
                    {
                        ++idx;
                    }
                    off = -(
                        12 + 4 * static_cast<std::int64_t>(idx)
                    );  // vbase field relative to the address point
                }
                auto of =
                    (static_cast<std::uint32_t>(ToI32(off, "base offset")) << 8)
                    | (b.is_virtual ? 1u : 0u) | (b.is_public ? 2u : 0u);
                for (int j = 0; j < 4; ++j)
                {
                    t.bytes[at + 4 + j] =
                        static_cast<std::uint8_t>(of >> (8 * j));
                }
            }
        }
        return t;
    }

    // ---- VTT (V.9)
    // ----------------------------------------------------------------- Layout
    // of VTT(C): the entries of the complete object's own non-virtual tables,
    // then for each direct non-virtual base that needs one the sub-VTT of that
    // base (its tables in the construction group), then (once) the sub-VTT of
    // each virtual base.
    struct VttEntry
    {
        int           node = -1;  // owning node in the complete object graph
        std::string   group;  // symbol of the table group the entry points into
        std::uint32_t address_point = 0;
        std::uint32_t depth = 0;  // nesting of the sub-VTT it belongs to
    };

    [[nodiscard]] inline Output EmitClass(
        Model const&  m,
        std::uint32_t c,
        Policy const& policy = {}
    )
    {
        using namespace detail;
        Output      out;
        auto const& K             = m.at(c);
        Linkage     link          = DecideLinkage(m, c, policy);
        auto        emit_rtti_for = [&](std::uint32_t x)
        {
            auto l = DecideLinkage(m, x, policy);
            if (l == Linkage::External)
            {
                return;
            }
            out.images.push_back(EmitTypeName(m, x, l));
            out.images.push_back(EmitTypeInfo(m, x, l));
        };
        if (link == Linkage::External)
        {
            return out;  // the key-function unit emits everything
        }

        // RTTI of the class and of every base it references (deduplicated).
        if (policy.rtti)
        {
            std::set<std::uint32_t> seen;
            auto walk = [&](auto&& self, std::uint32_t x, unsigned d) -> void
            {
                Guard(d);
                if (!seen.insert(x).second)
                {
                    return;
                }
                if (x == c)
                {
                    out.images.push_back(EmitTypeName(m, x, link));
                    out.images.push_back(EmitTypeInfo(m, x, link));
                }
                else
                {
                    emit_rtti_for(x);
                }
                for (auto const& b : m.at(x).bases)
                {
                    self(self, b.cls, d + 1);
                }
            };
            walk(walk, c, 0);
        }
        if (!IsDynamic(m, c))
        {
            return out;
        }

        Image group{.symbol = VTableSym(K), .align = 8, .linkage = link};
        Graph complete;
        BuildGroup(
            m,
            c,
            K.virtual_base_offsets,
            group,
            out,
            TypeInfoSym(K),
            policy.rtti,
            nullptr,
            &complete
        );
        std::string                gsym        = group.symbol;
        std::vector<std::uint32_t> complete_ap = group.address_points;
        for (auto const& nd : complete.nodes)
        {
            if (nd.table >= 0
                && static_cast<std::size_t>(nd.table) < complete_ap.size())
            {
                out.vptrs.push_back(
                    {nd.offset,
                     gsym,
                     complete_ap[static_cast<std::size_t>(nd.table)]}
                );
            }
        }
        out.images.push_back(std::move(group));

        if (!NeedsVtt(m, c))
        {
            return out;
        }

        // Construction vtables + VTT.
        std::vector<VttEntry> vtt;
        std::set<std::string> built;
        auto sub = [&](auto&& self, int node, std::uint32_t depth) -> void
        {
            auto const&                nd           = complete.nodes[node];
            std::string                group_symbol = gsym;
            std::vector<std::uint32_t> aps          = complete_ap;
            std::vector<int> table_nodes;  // owner nodes, in table order,
                                           // belonging to this (sub)object
            if (node == 0)
            {
                for (int o : complete.table_owner)
                {
                    if (!complete.nodes[o].is_virtual)
                    {
                        table_nodes.push_back(o);
                    }
                }
            }
            else
            {
                auto const& B = m.at(nd.cls);
                group_symbol  = ConstructionSym(B, K, nd.offset);
                // vbases of B relative to B-in-C, as laid out in C.
                std::vector<std::pair<std::uint32_t, std::int64_t>> rel;
                for (auto const& [v, off] : B.virtual_base_offsets)
                {
                    auto it = complete.vnode.find(v);
                    if (it == complete.vnode.end())
                    {
                        throw std::logic_error(
                            "npabi.emit: virtual base missing in complete "
                            "object"
                        );
                    }
                    rel.emplace_back(
                        v,
                        complete.nodes[it->second].offset - nd.offset
                    );
                }
                Image cg{.symbol = group_symbol, .align = 8, .linkage = link};
                std::vector<int> owners;
                Graph            bg;
                // B-in-C behaves as a complete B while it is being constructed:
                // its own RTTI and overriders.
                BuildGroup(
                    m,
                    nd.cls,
                    rel,
                    cg,
                    out,
                    TypeInfoSym(B),
                    policy.rtti,
                    &owners,
                    &bg
                );
                aps = cg.address_points;
                if (built.insert(group_symbol).second)
                {
                    out.images.push_back(std::move(cg));
                }
                for (std::size_t t = 0; t < owners.size(); ++t)
                {
                    if (!bg.nodes[owners[t]].is_virtual)
                    {
                        table_nodes.push_back(
                            static_cast<int>(t)
                        );  // table index within bg
                    }
                }
            }
            if (node == 0)
            {
                for (std::size_t i = 0; i < table_nodes.size(); ++i)
                {
                    // index of this owner's table in the complete group
                    std::size_t ti = std::find(
                                         complete.table_owner.begin(),
                                         complete.table_owner.end(),
                                         table_nodes[i]
                                     )
                                     - complete.table_owner.begin();
                    vtt.push_back(
                        {table_nodes[i], group_symbol, aps[ti], depth}
                    );
                }
            }
            else
            {
                for (int t : table_nodes)
                {
                    vtt.push_back(
                        {node,
                         group_symbol,
                         aps[static_cast<std::size_t>(t)],
                         depth}
                    );
                }
            }
            // nested sub-VTTs for direct non-virtual bases that need one
            for (std::size_t i = 0; i < nd.children.size(); ++i)
            {
                int ch = nd.children[i];
                if (ch < 0 || m.at(nd.cls).bases[i].is_virtual)
                {
                    continue;
                }
                if (NeedsVtt(m, complete.nodes[ch].cls))
                {
                    self(self, ch, depth + 1);
                }
            }
            if (node == 0)
            {
                for (auto const& [v, _] : K.virtual_base_offsets)
                {
                    int vn = complete.vnode.at(v);
                    if (NeedsVtt(m, complete.nodes[vn].cls))
                    {
                        self(self, vn, depth + 1);
                    }
                }
            }
        };
        sub(sub, 0, 0);
        Image w{.symbol = VttSym(K), .align = 8, .linkage = link};
        w.bytes.assign(vtt.size() * 4, 0);
        for (std::size_t i = 0; i < vtt.size(); ++i)
        {
            w.relocs.push_back(
                {static_cast<std::uint32_t>(i * 4),
                 vtt[i].group,
                 static_cast<std::int64_t>(vtt[i].address_point)}
            );
        }
        out.images.push_back(std::move(w));
        return out;
    }

    // Convenience for tests and the linker: resolve a relative entry stored in
    // an image given the symbol address map (S + addend - P).
    [[nodiscard]] inline std::optional<std::int32_t> ResolveReloc(
        Reloc const& r,
        std::int64_t image_base,
        std::int64_t symbol_address
    )
    {
        return RelativeEntry(symbol_address + r.addend, image_base + r.at);
    }
}  // namespace light::npabi::emit
