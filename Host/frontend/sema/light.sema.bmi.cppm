// Binary Module Interface (BMI) format, validation/versioning, semantic graph
// serialization, cross-module ODR checking, linkage/visibility, incremental
// rebuild cache with early-cutoff, and parallel module DAG builder.
export module light.sema.bmi;
import std;
import light.ast.types;
export import light.sema.types;
export import light.sema.vm;
export import light.sema.store;

export namespace light::sema::bmi
{
    inline constexpr std::array<std::uint8_t, 4> kBmiMagic{'L', 'B', 'M', 'I'};
    inline constexpr std::uint16_t               kBmiMajor = 1;
    inline constexpr std::uint16_t               kBmiMinor = 0;

    enum class Linkage : std::uint8_t
    {
        None     = 0,
        Internal = 1,
        Module   = 2,
        External = 3
    };
    enum class Visibility : std::uint8_t
    {
        Default   = 0,
        Hidden    = 1,
        Protected = 2
    };

    enum class BmiTypeKind : std::uint8_t
    {
        Builtin  = 0,
        Pointer  = 1,
        LRef     = 2,
        RRef     = 3,
        Array    = 4,
        Function = 5,
        Record   = 6,
        Enum     = 7,
        MetaInfo = 8
    };

    enum class BmiSymbolKind : std::uint8_t
    {
        Function  = 0,
        Variable  = 1,
        Type      = 2,
        Namespace = 3,
        TypeAlias = 4
    };

    struct BmiField
    {
        std::string   name;
        std::uint32_t type_index = 0;
        Access        access     = Access::Public;
        std::uint64_t offset     = 0;
    };

    struct BmiEnumerator
    {
        std::string   name;
        std::uint64_t value = 0;
    };

    struct BmiType
    {
        BmiTypeKind                kind        = BmiTypeKind::Builtin;
        Builtin                    builtin     = Builtin::Int;
        CV                         cv          = CV::None;
        std::uint32_t              element     = 0;
        std::uint64_t              extent      = 0;
        bool                       is_union    = false;
        bool                       scoped_enum = false;
        std::string                name;
        std::vector<std::uint32_t> params;
        std::vector<BmiField>      fields;
        std::vector<BmiEnumerator> enumerators;
    };

    struct BmiSymbol
    {
        std::string   name;
        std::string   qualified_name;
        BmiSymbolKind kind              = BmiSymbolKind::Function;
        Linkage       linkage           = Linkage::External;
        Visibility    visibility        = Visibility::Default;
        std::uint32_t type_index        = 0;
        std::uint32_t vm_function_index = vm::invalid;
        bool          has_constant      = false;
        Integer       constant_value{};
        std::uint64_t odr_hash         = 0;
        std::uint64_t stable_meta_hash = 0;
    };

    struct BmiDependency
    {
        std::string   name;
        std::string   partition;
        std::uint64_t interface_hash = 0;
        bool          reexported     = false;
    };

    struct BmiHeader
    {
        std::uint16_t major          = kBmiMajor;
        std::uint16_t minor          = kBmiMinor;
        std::uint64_t abi_hash       = 0;
        std::uint64_t profile_hash   = 0;
        std::uint64_t source_hash    = 0;
        std::uint64_t interface_hash = 0;
        std::uint64_t checksum       = 0;
    };

    struct BmiModule
    {
        BmiHeader                  header{};
        std::string                name;
        std::string                partition;
        bool                       interface_unit = true;
        std::vector<BmiDependency> dependencies;
        std::vector<BmiType>       types;
        std::vector<BmiSymbol>     symbols;
        compute::Bytes vm_bitcode;  // encoded vm::Program for exported
                                    // constexpr/inline functions
    };

    struct BmiValidation
    {
        bool        ok    = false;
        Error       error = Error::None;
        std::string reason;
        BmiHeader   header{};
    };

    [[nodiscard]] inline std::uint64_t fnv1a_64(
        std::span<std::uint8_t const> data,
        std::uint64_t                 seed = 14'695'981'039'346'656'037ull
    ) noexcept
    {
        std::uint64_t h = seed;
        for (auto b : data)
        {
            h ^= b;
            h *= 1'099'511'628'211ull;
        }
        return h;
    }

    [[nodiscard]] inline std::uint64_t fnv1a_64_str(
        std::string_view s,
        std::uint64_t    seed = 14'695'981'039'346'656'037ull
    ) noexcept
    {
        std::uint64_t h = seed;
        for (unsigned char c : s)
        {
            h ^= c;
            h *= 1'099'511'628'211ull;
        }
        return h;
    }

    [[nodiscard]] inline std::uint64_t target_abi_hash(Target const& t) noexcept
    {
        std::uint64_t h   = 14'695'981'039'346'656'037ull;
        auto          mix = [&](std::uint64_t v)
        {
            h ^= v;
            h *= 1'099'511'628'211ull;
        };
        mix(t.pointer_bits);
        mix(t.pointer_align);
        mix(t.int_bits);
        mix(t.int_align);
        mix(t.long_bits);
        mix(t.long_align);
        mix(t.wchar_bits);
        mix(t.char_signed ? 1u : 0u);
        return h;
    }

    [[nodiscard]] inline std::uint64_t compute_interface_hash(
        BmiModule const& m
    ) noexcept
    {
        std::uint64_t h       = 14'695'981'039'346'656'037ull;
        auto          mix_u64 = [&](std::uint64_t v)
        {
            h ^= v;
            h *= 1'099'511'628'211ull;
        };
        auto mix_str = [&](std::string_view s)
        {
            h = fnv1a_64_str(s, h);
            mix_u64(0xffu);
        };
        mix_str(m.name);
        mix_str(m.partition);
        mix_u64(m.interface_unit ? 1u : 0u);
        for (auto& d : m.dependencies)
        {
            if (d.reexported)
            {
                mix_str(d.name);
                mix_str(d.partition);
                mix_u64(d.interface_hash);
            }
        }
        for (auto& sym : m.symbols)
        {
            if (sym.linkage == Linkage::External)
            {
                mix_str(sym.qualified_name);
                mix_u64(static_cast<std::uint64_t>(sym.kind));
                mix_u64(sym.odr_hash);
                mix_u64(sym.has_constant ? sym.constant_value.bits : 0u);
            }
        }
        return h;
    }

    namespace detail
    {
        struct Writer
        {
            compute::Bytes buf;

            void u8(std::uint8_t v)
            {
                buf.push_back(v);
            }

            void u16(std::uint16_t v)
            {
                u8(std::uint8_t(v & 0xffu));
                u8(std::uint8_t((v >> 8) & 0xffu));
            }

            void u32(std::uint32_t v)
            {
                for (int i = 0; i < 4; ++i)
                {
                    u8(std::uint8_t((v >> (8 * i)) & 0xffu));
                }
            }

            void u64(std::uint64_t v)
            {
                for (int i = 0; i < 8; ++i)
                {
                    u8(std::uint8_t((v >> (8 * i)) & 0xffu));
                }
            }

            void str(std::string_view s)
            {
                u32(std::uint32_t(s.size()));
                buf.insert(buf.end(), s.begin(), s.end());
            }

            void bytes(std::span<std::uint8_t const> b)
            {
                u32(std::uint32_t(b.size()));
                buf.insert(buf.end(), b.begin(), b.end());
            }
        };

        struct Reader
        {
            std::span<std::uint8_t const> data;
            std::size_t                   pos = 0;

            void need(std::size_t n) const
            {
                if (n > data.size() - pos)
                {
                    fail(Error::InvalidBytecode, "truncated BMI stream");
                }
            }

            std::uint8_t u8()
            {
                need(1);
                return data[pos++];
            }

            std::uint16_t u16()
            {
                need(2);
                std::uint16_t v = std::uint16_t(data[pos])
                                  | (std::uint16_t(data[pos + 1]) << 8);
                pos += 2;
                return v;
            }

            std::uint32_t u32()
            {
                need(4);
                std::uint32_t v = 0;
                for (int i = 0; i < 4; ++i)
                {
                    v |= std::uint32_t(data[pos++]) << (8 * i);
                }
                return v;
            }

            std::uint64_t u64()
            {
                need(8);
                std::uint64_t v = 0;
                for (int i = 0; i < 8; ++i)
                {
                    v |= std::uint64_t(data[pos++]) << (8 * i);
                }
                return v;
            }

            std::string str()
            {
                auto n = u32();
                need(n);
                std::string s(
                    reinterpret_cast<char const*>(data.data() + pos),
                    n
                );
                pos += n;
                return s;
            }

            compute::Bytes bytes()
            {
                auto n = u32();
                need(n);
                compute::Bytes b(
                    data.begin() + std::ptrdiff_t(pos),
                    data.begin() + std::ptrdiff_t(pos + n)
                );
                pos += n;
                return b;
            }
        };
    }  // namespace detail

    inline constexpr std::size_t kBmiHeaderBytes =
        4 + 2 + 2 + 8 * 5;  // 48 bytes

    [[nodiscard]] inline compute::Bytes encode_bmi(BmiModule m)
    {
        if (m.header.interface_hash == 0)
        {
            m.header.interface_hash = compute_interface_hash(m);
        }
        detail::Writer payload;
        payload.str(m.name);
        payload.str(m.partition);
        payload.u8(m.interface_unit ? 1u : 0u);

        payload.u32(std::uint32_t(m.dependencies.size()));
        for (auto& d : m.dependencies)
        {
            payload.str(d.name);
            payload.str(d.partition);
            payload.u64(d.interface_hash);
            payload.u8(d.reexported ? 1u : 0u);
        }

        payload.u32(std::uint32_t(m.types.size()));
        for (auto& t : m.types)
        {
            payload.u8(std::uint8_t(t.kind));
            payload.u8(std::uint8_t(t.builtin));
            payload.u8(std::uint8_t(t.cv));
            payload.u32(t.element);
            payload.u64(t.extent);
            payload.u8(t.is_union ? 1u : 0u);
            payload.u8(t.scoped_enum ? 1u : 0u);
            payload.str(t.name);
            payload.u32(std::uint32_t(t.params.size()));
            for (auto p : t.params)
            {
                payload.u32(p);
            }
            payload.u32(std::uint32_t(t.fields.size()));
            for (auto& f : t.fields)
            {
                payload.str(f.name);
                payload.u32(f.type_index);
                payload.u8(std::uint8_t(f.access));
                payload.u64(f.offset);
            }
            payload.u32(std::uint32_t(t.enumerators.size()));
            for (auto& e : t.enumerators)
            {
                payload.str(e.name);
                payload.u64(e.value);
            }
        }

        payload.u32(std::uint32_t(m.symbols.size()));
        for (auto& s : m.symbols)
        {
            payload.str(s.name);
            payload.str(s.qualified_name);
            payload.u8(std::uint8_t(s.kind));
            payload.u8(std::uint8_t(s.linkage));
            payload.u8(std::uint8_t(s.visibility));
            payload.u32(s.type_index);
            payload.u32(s.vm_function_index);
            payload.u8(s.has_constant ? 1u : 0u);
            payload.u64(s.constant_value.bits);
            payload.u8(s.constant_value.format.width);
            payload.u8(s.constant_value.format.sign ? 1u : 0u);
            payload.u8(s.constant_value.format.boolean ? 1u : 0u);
            payload.u64(s.odr_hash);
            payload.u64(s.stable_meta_hash);
        }

        payload.bytes(m.vm_bitcode);

        m.header.checksum = fnv1a_64(payload.buf);

        detail::Writer out;
        out.buf.reserve(kBmiHeaderBytes + payload.buf.size());
        for (auto b : kBmiMagic)
        {
            out.u8(b);
        }
        out.u16(m.header.major);
        out.u16(m.header.minor);
        out.u64(m.header.abi_hash);
        out.u64(m.header.profile_hash);
        out.u64(m.header.source_hash);
        out.u64(m.header.interface_hash);
        out.u64(m.header.checksum);
        out.buf.insert(out.buf.end(), payload.buf.begin(), payload.buf.end());
        return std::move(out.buf);
    }

    [[nodiscard]] inline BmiValidation validate_bmi(
        std::span<std::uint8_t const> data,
        std::uint64_t                 expected_abi_hash     = 0,
        std::uint64_t                 expected_profile_hash = 0
    ) noexcept
    {
        BmiValidation v{};
        if (data.size() < kBmiHeaderBytes)
        {
            v.error  = Error::InvalidBytecode;
            v.reason = "BMI smaller than header";
            return v;
        }
        for (std::size_t i = 0; i < 4; ++i)
        {
            if (data[i] != kBmiMagic[i])
            {
                v.error  = Error::InvalidBytecode;
                v.reason = "invalid BMI magic";
                return v;
            }
        }
        detail::Reader r{data, 4};
        v.header.major          = r.u16();
        v.header.minor          = r.u16();
        v.header.abi_hash       = r.u64();
        v.header.profile_hash   = r.u64();
        v.header.source_hash    = r.u64();
        v.header.interface_hash = r.u64();
        v.header.checksum       = r.u64();
        if (v.header.major != kBmiMajor)
        {
            v.error  = Error::InvalidBytecode;
            v.reason = "incompatible BMI major version";
            return v;
        }
        if (expected_abi_hash && v.header.abi_hash
            && v.header.abi_hash != expected_abi_hash)
        {
            v.error  = Error::Conflict;
            v.reason = "BMI target ABI mismatch";
            return v;
        }
        if (expected_profile_hash && v.header.profile_hash
            && v.header.profile_hash != expected_profile_hash)
        {
            v.error  = Error::Conflict;
            v.reason = "BMI language profile mismatch";
            return v;
        }
        auto actual = fnv1a_64(data.subspan(kBmiHeaderBytes));
        if (actual != v.header.checksum)
        {
            v.error  = Error::InvalidBytecode;
            v.reason = "BMI checksum mismatch (corrupted payload)";
            return v;
        }
        v.ok = true;
        return v;
    }

    [[nodiscard]] inline BmiModule decode_bmi(
        std::span<std::uint8_t const> data,
        std::uint64_t                 expected_abi_hash     = 0,
        std::uint64_t                 expected_profile_hash = 0
    )
    {
        auto v = validate_bmi(data, expected_abi_hash, expected_profile_hash);
        if (!v.ok)
        {
            fail(v.error, v.reason.c_str());
        }

        BmiModule m{};
        m.header = v.header;
        detail::Reader r{data, kBmiHeaderBytes};
        m.name           = r.str();
        m.partition      = r.str();
        m.interface_unit = r.u8() != 0;

        auto dep_count = r.u32();
        m.dependencies.reserve(dep_count);
        for (std::uint32_t i = 0; i < dep_count; ++i)
        {
            BmiDependency d;
            d.name           = r.str();
            d.partition      = r.str();
            d.interface_hash = r.u64();
            d.reexported     = r.u8() != 0;
            m.dependencies.push_back(std::move(d));
        }

        auto type_count = r.u32();
        m.types.reserve(type_count);
        for (std::uint32_t i = 0; i < type_count; ++i)
        {
            BmiType t;
            t.kind        = BmiTypeKind(r.u8());
            t.builtin     = Builtin(r.u8());
            t.cv          = CV(r.u8());
            t.element     = r.u32();
            t.extent      = r.u64();
            t.is_union    = r.u8() != 0;
            t.scoped_enum = r.u8() != 0;
            t.name        = r.str();
            auto pcount   = r.u32();
            t.params.reserve(pcount);
            for (std::uint32_t j = 0; j < pcount; ++j)
            {
                t.params.push_back(r.u32());
            }
            auto fcount = r.u32();
            t.fields.reserve(fcount);
            for (std::uint32_t j = 0; j < fcount; ++j)
            {
                BmiField f;
                f.name       = r.str();
                f.type_index = r.u32();
                f.access     = Access(r.u8());
                f.offset     = r.u64();
                t.fields.push_back(std::move(f));
            }
            auto ecount = r.u32();
            t.enumerators.reserve(ecount);
            for (std::uint32_t j = 0; j < ecount; ++j)
            {
                BmiEnumerator e;
                e.name  = r.str();
                e.value = r.u64();
                t.enumerators.push_back(std::move(e));
            }
            m.types.push_back(std::move(t));
        }

        auto sym_count = r.u32();
        m.symbols.reserve(sym_count);
        for (std::uint32_t i = 0; i < sym_count; ++i)
        {
            BmiSymbol s;
            s.name                          = r.str();
            s.qualified_name                = r.str();
            s.kind                          = BmiSymbolKind(r.u8());
            s.linkage                       = Linkage(r.u8());
            s.visibility                    = Visibility(r.u8());
            s.type_index                    = r.u32();
            s.vm_function_index             = r.u32();
            s.has_constant                  = r.u8() != 0;
            s.constant_value.bits           = r.u64();
            s.constant_value.format.width   = r.u8();
            s.constant_value.format.sign    = r.u8() != 0;
            s.constant_value.format.boolean = r.u8() != 0;
            s.odr_hash                      = r.u64();
            s.stable_meta_hash              = r.u64();
            m.symbols.push_back(std::move(s));
        }

        m.vm_bitcode = r.bytes();
        if (r.pos != data.size())
        {
            fail(Error::InvalidBytecode, "trailing bytes in BMI");
        }
        return m;
    }

    // Cross-module One Definition Rule (ODR) verifier.
    struct OdrRecord
    {
        std::string   owning_module;
        BmiSymbolKind kind     = BmiSymbolKind::Function;
        std::uint64_t odr_hash = 0;
    };

    struct OdrDiagnostic
    {
        bool        ok = true;
        std::string symbol;
        std::string first_module;
        std::string second_module;
        std::string reason;
    };

    class OdrTable final
    {
        mutable std::shared_mutex        mutex_;
        std::map<std::string, OdrRecord> entries_;

      public:

        [[nodiscard]] OdrDiagnostic merge_module(BmiModule const& m)
        {
            std::unique_lock lock(mutex_);
            std::string      mod_id =
                m.partition.empty() ? m.name : (m.name + ":" + m.partition);
            for (auto& sym : m.symbols)
            {
                if (sym.linkage != Linkage::External)
                {
                    continue;
                }
                auto it = entries_.find(sym.qualified_name);
                if (it == entries_.end())
                {
                    entries_.emplace(
                        sym.qualified_name,
                        OdrRecord{mod_id, sym.kind, sym.odr_hash}
                    );
                    continue;
                }
                if (it->second.owning_module == mod_id)
                {
                    continue;
                }
                if (it->second.kind != sym.kind
                    || it->second.odr_hash != sym.odr_hash)
                {
                    return {
                        false,
                        sym.qualified_name,
                        it->second.owning_module,
                        mod_id,
                        "cross-module ODR violation: incompatible definition "
                        "for '"
                            + sym.qualified_name + "'"
                    };
                }
                if (sym.kind == BmiSymbolKind::Function
                    || sym.kind == BmiSymbolKind::Variable)
                {
                    return {
                        false,
                        sym.qualified_name,
                        it->second.owning_module,
                        mod_id,
                        "cross-module ODR violation: duplicate external "
                        "definition of '"
                            + sym.qualified_name + "'"
                    };
                }
            }
            return {true};
        }

        void clear()
        {
            std::unique_lock lock(mutex_);
            entries_.clear();
        }

        [[nodiscard]] std::size_t size() const
        {
            std::shared_lock lock(mutex_);
            return entries_.size();
        }
    };

    // Incremental module rebuild cache with early-cutoff interface hashing.
    struct ModuleId
    {
        std::string name;
        std::string partition;
        friend auto operator<=>(ModuleId const&, ModuleId const&) = default;
    };

    struct CachedBmiEntry
    {
        std::uint64_t                     source_hash    = 0;
        std::uint64_t                     interface_hash = 0;
        std::map<ModuleId, std::uint64_t> dep_interface_hashes;
        compute::Bytes                    bmi_bytes;
    };

    struct ModuleBuildStats
    {
        std::uint64_t built         = 0;
        std::uint64_t cache_hits    = 0;
        std::uint64_t early_cutoffs = 0;
    };

    class ModuleBuildCache final
    {
        mutable std::shared_mutex          mutex_;
        std::map<ModuleId, CachedBmiEntry> entries_;

      public:

        [[nodiscard]] std::optional<CachedBmiEntry> lookup_valid(
            ModuleId const&                          id,
            std::uint64_t                            source_hash,
            std::map<ModuleId, std::uint64_t> const& dep_interface_hashes
        ) const
        {
            std::shared_lock lock(mutex_);
            auto             it = entries_.find(id);
            if (it == entries_.end())
            {
                return std::nullopt;
            }
            if (it->second.source_hash != source_hash)
            {
                return std::nullopt;
            }
            if (it->second.dep_interface_hashes != dep_interface_hashes)
            {
                return std::nullopt;
            }
            return it->second;
        }

        // Returns true if interface_hash was unchanged compared to previous
        // cached version (early cutoff!).
        bool update(ModuleId const& id, CachedBmiEntry entry)
        {
            std::unique_lock lock(mutex_);
            bool             same_interface = false;
            if (auto it = entries_.find(id); it != entries_.end())
            {
                same_interface =
                    (it->second.interface_hash == entry.interface_hash);
            }
            entries_[id] = std::move(entry);
            return same_interface;
        }

        void invalidate(ModuleId const& id)
        {
            std::unique_lock lock(mutex_);
            entries_.erase(id);
        }

        void clear()
        {
            std::unique_lock lock(mutex_);
            entries_.clear();
        }

        [[nodiscard]] std::size_t size() const
        {
            std::shared_lock lock(mutex_);
            return entries_.size();
        }
    };

    // Parallel module DAG builder with topological level scheduling,
    // incremental caching, early cutoff, and cross-module ODR verification.
    struct ModuleGraphNode
    {
        ModuleId              id;
        std::string           source;
        std::vector<ModuleId> imports;
    };

    struct ModuleGraphResult
    {
        Status                             status = Status::Valid;
        Error                              error  = Error::None;
        std::string                        message;
        std::map<ModuleId, compute::Bytes> bmis;
        std::vector<std::vector<ModuleId>> levels;
        ModuleBuildStats                   stats{};
    };

    class ModuleGraphBuilder final
    {
      public:

        using CompileFn = std::function<BmiModule(
            ModuleGraphNode const&,
            std::map<ModuleId, BmiModule> const&
        )>;

        [[nodiscard]] static ModuleGraphResult build(
            std::span<ModuleGraphNode const> nodes,
            CompileFn const&                 compile_fn,
            ModuleBuildCache*                cache       = nullptr,
            std::size_t                      max_threads = 4
        )
        {
            ModuleGraphResult               out{};
            std::map<ModuleId, std::size_t> index;
            for (std::size_t i = 0; i < nodes.size(); ++i)
            {
                if (!index.emplace(nodes[i].id, i).second)
                {
                    return {
                        Status::Invalid,
                        Error::Conflict,
                        "duplicate module node in build graph"
                    };
                }
            }

            // Kahn's topological layering.
            std::vector<std::size_t>              indegree(nodes.size(), 0);
            std::vector<std::vector<std::size_t>> dependents(nodes.size());
            for (std::size_t i = 0; i < nodes.size(); ++i)
            {
                for (auto& dep : nodes[i].imports)
                {
                    auto it = index.find(dep);
                    if (it == index.end())
                    {
                        return {
                            Status::Invalid,
                            Error::Missing,
                            "unresolved module import: " + dep.name
                        };
                    }
                    dependents[it->second].push_back(i);
                    ++indegree[i];
                }
            }

            std::vector<std::size_t> ready;
            for (std::size_t i = 0; i < nodes.size(); ++i)
            {
                if (indegree[i] == 0)
                {
                    ready.push_back(i);
                }
            }

            std::size_t                           scheduled = 0;
            std::vector<std::vector<std::size_t>> index_levels;
            while (!ready.empty())
            {
                index_levels.push_back(ready);
                scheduled += ready.size();
                std::vector<std::size_t> next;
                for (auto u : ready)
                {
                    for (auto v : dependents[u])
                    {
                        if (--indegree[v] == 0)
                        {
                            next.push_back(v);
                        }
                    }
                }
                ready = std::move(next);
            }
            if (scheduled != nodes.size())
            {
                return {
                    Status::Invalid,
                    Error::Cycle,
                    "cyclic module import graph"
                };
            }

            std::map<ModuleId, BmiModule> decoded_bmis;
            OdrTable                      odr;
            std::size_t threads = std::max<std::size_t>(1, max_threads);

            for (auto& lvl : index_levels)
            {
                std::vector<ModuleId> level_ids;
                level_ids.reserve(lvl.size());
                for (auto idx : lvl)
                {
                    level_ids.push_back(nodes[idx].id);
                }
                out.levels.push_back(std::move(level_ids));

                struct ItemResult
                {
                    ModuleId       id;
                    BmiModule      mod;
                    compute::Bytes bytes;
                    bool           from_cache   = false;
                    bool           early_cutoff = false;
                    std::string    error_msg;
                    Error          error_code = Error::None;
                };

                auto run_one = [&](std::size_t idx) -> ItemResult
                {
                    auto& node     = nodes[idx];
                    auto  src_hash = fnv1a_64_str(node.source);
                    std::map<ModuleId, std::uint64_t> dep_hashes;
                    std::map<ModuleId, BmiModule>     dep_mods;
                    for (auto& dep : node.imports)
                    {
                        auto& dm        = decoded_bmis.at(dep);
                        dep_hashes[dep] = dm.header.interface_hash;
                        dep_mods[dep]   = dm;
                    }
                    if (cache)
                    {
                        if (auto hit = cache->lookup_valid(
                                node.id,
                                src_hash,
                                dep_hashes
                            ))
                        {
                            auto mod = decode_bmi(hit->bmi_bytes);
                            return {
                                node.id,
                                std::move(mod),
                                std::move(hit->bmi_bytes),
                                true,
                                false
                            };
                        }
                    }
                    try
                    {
                        auto mod                  = compile_fn(node, dep_mods);
                        mod.header.source_hash    = src_hash;
                        mod.header.interface_hash = compute_interface_hash(mod);
                        auto bytes                = encode_bmi(mod);
                        bool cutoff               = false;
                        if (cache)
                        {
                            cutoff = cache->update(
                                node.id,
                                {src_hash,
                                 mod.header.interface_hash,
                                 std::move(dep_hashes),
                                 bytes}
                            );
                        }
                        return {
                            node.id,
                            std::move(mod),
                            std::move(bytes),
                            false,
                            cutoff
                        };
                    }
                    catch (Failure const& f)
                    {
                        return {
                            node.id,
                            {},
                            {},
                            false,
                            false,
                            f.what(),
                            f.code()
                        };
                    }
                    catch (std::exception const& e)
                    {
                        return {
                            node.id,
                            {},
                            {},
                            false,
                            false,
                            e.what(),
                            Error::Conflict
                        };
                    }
                };

                std::vector<ItemResult> results(lvl.size());
                if (threads == 1 || lvl.size() <= 1)
                {
                    for (std::size_t k = 0; k < lvl.size(); ++k)
                    {
                        results[k] = run_one(lvl[k]);
                    }
                }
                else
                {
                    std::vector<std::future<ItemResult>> futs;
                    futs.reserve(lvl.size());
                    for (std::size_t k = 0; k < lvl.size(); ++k)
                    {
                        futs.push_back(
                            std::async(std::launch::async, run_one, lvl[k])
                        );
                    }
                    for (std::size_t k = 0; k < lvl.size(); ++k)
                    {
                        results[k] = futs[k].get();
                    }
                }

                for (auto& res : results)
                {
                    if (res.error_code != Error::None)
                    {
                        return {Status::Invalid, res.error_code, res.error_msg};
                    }
                    auto diag = odr.merge_module(res.mod);
                    if (!diag.ok)
                    {
                        return {Status::Invalid, Error::Conflict, diag.reason};
                    }
                    if (res.from_cache)
                    {
                        ++out.stats.cache_hits;
                    }
                    else
                    {
                        ++out.stats.built;
                    }
                    if (res.early_cutoff)
                    {
                        ++out.stats.early_cutoffs;
                    }
                    decoded_bmis[res.id] = std::move(res.mod);
                    out.bmis[res.id]     = std::move(res.bytes);
                }
            }
            return out;
        }
    };
}  // namespace light::sema::bmi
