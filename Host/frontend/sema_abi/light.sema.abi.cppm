// NPABI adapter: turns a completed semantic session into the emitter's class
// model and asks light.npabi.emit for vtables, type_info, thunks, construction
// vtables and VTTs. Lives in its own module so that changing the adapter never
// rebuilds light.sema or its tests.
export module light.sema.abi;

import std;
import light.sema;
import light.ast.streaming;
import light.npabi;
import light.npabi.emit;

export namespace light::sema::abi
{
    namespace ne = light::npabi::emit;

    // ---- name mangling (RFC-NPABI-0001 section 14.2, the subset sema can
    // produce) ----------------
    namespace detail
    {
        inline std::string SourceName(std::string_view id)
        {
            std::string clean;
            for (char c : id)
            {
                bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z')
                          || (c >= 'A' && c <= 'Z') || c == '_';
                if (ok)
                {
                    clean += c;
                }
                else
                {
                    clean += '$';
                    clean += "0123456789abcdef"[(unsigned char)c >> 4];
                    clean += "0123456789abcdef"[(unsigned char)c & 15];
                }
            }
            return std::to_string(clean.size()) + clean;
        }

        // 'N' prefix+ 'E' for nested names, a bare source-name otherwise.
        inline std::string QualifiedName(std::span<std::string const> path)
        {
            if (path.size() == 1)
            {
                return SourceName(path[0]);
            }
            std::string s = "N";
            for (auto const& p : path)
            {
                s += SourceName(p);
            }
            return s + "E";
        }
    }  // namespace detail

    // Class name part of a symbol: main module 'ME' followed by the qualified
    // name.
    [[nodiscard]] inline std::string MangleScope(
        std::span<std::string const> path
    )
    {
        return "ME" + detail::QualifiedName(path);
    }

    struct Model
    {
        ne::Model           model;
        std::vector<TypeId> types;  // class index -> record type
        std::vector<std::vector<std::string>>
                                        paths;  // class index -> qualified name
        std::map<NodeId, std::uint32_t> index;  // record entity -> class index
        std::vector<std::string>        problems;
        std::vector<std::vector<std::uint32_t>>
            function_ids;  // class index -> VM function of each non-destructor
                           // virtual (parallel to model.classes[i].virtuals)
        std::vector<std::vector<std::uint32_t>>
            dispatch_ids;  // same shape: the VM dispatch thunk of each virtual

        [[nodiscard]] std::optional<std::uint32_t> ClassOf(
            Types const& t,
            TypeId       id
        ) const
        {
            auto it = index.find(t.get(id).entity);
            if (it == index.end())
            {
                return std::nullopt;
            }
            return it->second;
        }

        [[nodiscard]] std::optional<std::uint32_t> Find(
            std::string_view qualified
        ) const
        {
            for (std::uint32_t i = 0; i < paths.size(); ++i)
            {
                std::string joined;
                for (std::size_t k = 0; k < paths[i].size(); ++k)
                {
                    joined += (k ? "::" : "") + paths[i][k];
                }
                if (joined == qualified)
                {
                    return i;
                }
            }
            return std::nullopt;
        }
    };

    namespace detail
    {
        inline std::string_view BuiltinCode(Builtin b)
        {
            switch (b)
            {
                case Builtin::Void:
                    return "v";
                case Builtin::Bool:
                    return "b";
                case Builtin::Char:
                    return "c";
                case Builtin::SChar:
                    return "a";
                case Builtin::UChar:
                    return "h";
                case Builtin::Char8:
                    return "Du";
                case Builtin::Char16:
                    return "Ds";
                case Builtin::Char32:
                    return "Di";
                case Builtin::WChar:
                    return "w";
                case Builtin::Short:
                    return "s";
                case Builtin::UShort:
                    return "t";
                case Builtin::Int:
                    return "i";
                case Builtin::UInt:
                    return "j";
                case Builtin::Long:
                    return "l";
                case Builtin::ULong:
                    return "m";
                case Builtin::LongLong:
                    return "x";
                case Builtin::ULongLong:
                    return "y";
                case Builtin::Float:
                    return "f";
                case Builtin::Double:
                    return "d";
                case Builtin::LongDouble:
                    return "e";
                case Builtin::Nullptr:
                    return "Dn";
                default:
                    return "?";
            }
        }

        // Type codes (N.4, N.5). Records/enums are written as their qualified
        // source-names.
        inline std::string MangleType(
            Types const& t,
            Model const& m,
            TypeId       id,
            unsigned     depth = 0
        )
        {
            if (depth > 64)
            {
                throw std::logic_error(
                    "npabi: type nesting too deep to mangle"
                );
            }
            auto const& ty = t.get(id);
            std::string pre;
            if (static_cast<unsigned>(ty.cv) & 2)
            {
                pre += 'V';
            }
            if (static_cast<unsigned>(ty.cv) & 1)
            {
                pre += 'K';
            }
            switch (ty.kind)
            {
                case TypeKind::Builtin:
                    return pre + std::string(BuiltinCode(ty.builtin));
                case TypeKind::Pointer:
                    return pre + "P" + MangleType(t, m, ty.element, depth + 1);
                case TypeKind::LReference:
                    return "R" + MangleType(t, m, ty.element, depth + 1);
                case TypeKind::RReference:
                    return "O" + MangleType(t, m, ty.element, depth + 1);
                case TypeKind::Array:
                    return pre + "A" + std::to_string(ty.extent) + "_"
                           + MangleType(t, m, ty.element, depth + 1);
                case TypeKind::Function:
                {
                    std::string s = ty.noexcept_ ? "DoF" : "F";
                    s += MangleType(t, m, ty.element, depth + 1);
                    for (auto p : ty.parameters)
                    {
                        s += MangleType(t, m, p, depth + 1);
                    }
                    if (ty.variadic)
                    {
                        s += 'z';
                    }
                    return pre + s + "E";
                }
                case TypeKind::Record:
                case TypeKind::Enum:
                {
                    auto it = m.index.find(ty.entity);
                    if (it != m.index.end())
                    {
                        return pre + QualifiedName(m.paths[it->second]);
                    }
                    return pre + "Ut" + std::to_string(id.slot)
                           + "_";  // unnamed/unregistered: stable per type
                }
                default:
                    return pre + "?";
            }
        }
    }  // namespace detail

    // Collects every named record reachable from the file's scopes, then
    // describes each for the emitter.
    [[nodiscard]] inline Model BuildModelFromScopes(
        Session const&              s,
        std::vector<ScopeId> const& roots
    )
    {
        Model       out;
        auto const& types  = s.types();
        auto const& scopes = s.scopes();
        auto        add    = [&](TypeId t, std::vector<std::string> path)
        {
            auto const& ty = types.get(t);
            if (ty.kind != TypeKind::Record || out.index.contains(ty.entity)
                || !types.record(t))
            {
                return;
            }
            out.index[ty.entity] = static_cast<std::uint32_t>(out.types.size());
            out.types.push_back(t);
            out.paths.push_back(std::move(path));
        };
        auto walk = [&](auto&&                    self,
                        ScopeId                   scope,
                        std::vector<std::string>& prefix,
                        unsigned                  depth) -> void
        {
            if (depth > 64)
            {
                throw std::logic_error("npabi: namespace nesting too deep");
            }
            scopes.visit_abi_members(scope, [&](auto const& d)
            {
                prefix.push_back(d.name);
                if (d.kind == NameKind::Type)
                {
                    add(d.type, prefix);
                }
                else if (d.kind == NameKind::Namespace && d.member_scope)
                {
                    self(self, d.member_scope, prefix, depth + 1);
                }
                prefix.pop_back();
            });
        };
        std::vector<std::string> prefix;
        for (auto root : roots)
        {
            walk(walk, root, prefix, 0);
        }
        // Records the scopes cannot reach (local classes) still need a model if
        // they are polymorphic.
        for (auto t : s.abi_polymorphic_records())
        {
            add(t, {"$local" + std::to_string(t.slot)});
        }

        // Bases are always part of the model, even when declared outside the
        // walked scopes.
        for (std::size_t i = 0; i < out.types.size(); ++i)
        {
            for (auto const& b : types.record(out.types[i])->bases)
            {
                add(b.type, {"$base" + std::to_string(b.type.slot)});
            }
        }

        auto virtual_dtor = [&](auto&& self, TypeId t, unsigned depth) -> bool
        {
            if (depth > 256)
            {
                throw std::logic_error("npabi: hierarchy too deep");
            }
            if (s.abi_has_virtual_destructor(t))
            {
                return true;
            }
            for (auto const& b : types.record(t)->bases)
            {
                if (self(self, b.type, depth + 1))
                {
                    return true;
                }
            }
            return false;
        };

        out.model.classes.resize(out.types.size());
        out.function_ids.resize(out.types.size());
        out.dispatch_ids.resize(out.types.size());
        for (std::uint32_t i = 0; i < out.types.size(); ++i)
        {
            auto&       c   = out.model.classes[i];
            auto        t   = out.types[i];
            auto const* rec = types.record(t);
            c.mangled       = MangleScope(out.paths[i]);
        }
        for (std::uint32_t i = 0; i < out.types.size(); ++i)
        {
            auto&       c   = out.model.classes[i];
            auto        t   = out.types[i];
            auto const* rec = types.record(t);
            for (auto const& b : rec->bases)
            {
                c.bases.push_back(
                    {out.index.at(types.get(b.type).entity),
                     b.offset,
                     b.is_virtual,
                     b.access == Access::Public}
                );
            }
            for (auto v : rec->virtual_bases)
            {
                std::optional<std::int64_t> off;
                for (auto const& b : rec->bases)
                {
                    if (b.is_virtual && b.type == v)
                    {
                        off = static_cast<std::int64_t>(b.offset);
                    }
                }
                if (!off)
                {
                    for (auto const& [x, o] : rec->virtual_base_offsets)
                    {
                        if (x == v)
                        {
                            off = static_cast<std::int64_t>(o);
                        }
                    }
                }
                if (!off)
                {
                    out.problems.push_back(
                        "virtual base without offset in " + c.mangled
                    );
                    continue;
                }
                c.virtual_base_offsets.emplace_back(
                    out.index.at(types.get(v).entity),
                    *off
                );
            }
            // virtual functions in declaration order
            for (auto const& m : s.abi_virtual_methods(t))
            {
                ne::Virtual v;
                std::string params;
                auto const& sig = types.get(m.signature);
                for (auto p : sig.parameters)
                {
                    params += detail::MangleType(types, out, p);
                }
                v.key = m.name + "(" + params + ")"
                        + ((static_cast<unsigned>(m.cv) & 1) ? "K" : "")
                        + (m.ref ? std::string(1, m.ref) : "");
                std::string sym =
                    "_N" + c.mangled.substr(0, 2) + "N"
                    + ((static_cast<unsigned>(m.cv) & 1) ? "K" : "")
                    + (m.ref == '&' ? "R"
                       : m.ref      ? "O"
                                    : "");
                for (auto const& p : out.paths[i])
                {
                    sym += detail::SourceName(p);
                }
                sym += detail::SourceName(m.name) + "E"
                       + (params.empty() ? "v" : params);
                v.symbol     = sym;
                v.is_pure    = m.pure;
                v.is_deleted = m.deleted;
                v.is_inline =
                    !m.pure;  // sema only accepts in-class definitions
                c.virtuals.push_back(std::move(v));
                out.function_ids[i].push_back(m.function);
                out.dispatch_ids[i].push_back(m.dispatch);
            }
            if (virtual_dtor(virtual_dtor, t, 0))
            {
                ne::Virtual v;
                v.key            = "~";
                v.is_destructor  = true;
                std::string base = "_N" + c.mangled.substr(0, 2) + "N";
                for (auto const& p : out.paths[i])
                {
                    base += detail::SourceName(p);
                }
                v.symbol = base + "D0E";  // complete-object destructor (10.4)
                v.deleting_symbol = base + "D2E";  // deleting destructor
                v.is_inline       = true;
                c.virtuals.push_back(std::move(v));
                out.function_ids[i].push_back(vm::invalid);
                out.dispatch_ids[i].push_back(vm::invalid);
            }
            c.is_final = false;
        }
        return out;
    }

    [[nodiscard]] inline Model BuildModel(
        Session const&             s,
        light::ast::stream::FileId file
    )
    {
        return BuildModelFromScopes(s, {s.file_scope(file)});
    }

    [[nodiscard]] inline Model BuildModel(Session const& s)
    {
        return BuildModelFromScopes(s, s.abi_file_scopes());
    }

    // Emit everything for one record, addressed by its qualified name
    // ("ns::Name").
    [[nodiscard]] inline ne::Output EmitRecord(
        Session const&             s,
        light::ast::stream::FileId file,
        std::string_view           qualified,
        ne::Policy                 policy = {}
    )
    {
        auto m = BuildModel(s, file);
        auto c = m.Find(qualified);
        if (!c)
        {
            throw std::invalid_argument(
                "npabi: unknown record " + std::string(qualified)
            );
        }
        auto out = ne::EmitClass(m.model, *c, policy);
        for (auto const& p : m.problems)
        {
            out.diagnostics.push_back(p);
        }
        return out;
    }
}  // namespace light::sema::abi
