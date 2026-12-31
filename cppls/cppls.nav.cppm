// RFC-0001 §10, §11.2, §11.4: hover, definition, completion.
//
// Runs inside an analysis worker over the declaration skeleton
// (cppls.skeleton: compiler lexer tokens -> symbols). Cross-file facts come
// from a workspace index (mtime+size invalidation, §10.3); the open document is
// layered on top as an overlay that overrides the disk entry by file key
// (§10.1). Results are ready-to-send LSP JSON in the negotiated position
// encoding, so the front never needs another file's text.
export module cppls.nav;

import std;
import cppls.json;
import cppls.text;
import cppls.pal;
import cppls.query;
import cppls.skeleton;

export namespace cppls::nav
{

    namespace sk = skeleton;
    using text::ByteRange;
    using text::Encoding;
    using text::Position;

    struct Query
    {
        std::string              uri;
        std::string              text;
        std::int64_t             version = 0;
        std::uint32_t            line = 0, character = 0;
        Encoding                 enc         = Encoding::Utf16;
        bool                     russian     = false;
        bool                     auto_import = true;
        std::vector<std::string> roots;
        std::vector<std::string> open_uris;
        std::vector<std::string>
            readonly_roots;    // indexed for lookup but never edited (standard
                               // library)
        std::string new_name;  // rename
        bool        include_declaration   = true;  // references
        bool        edit_document_changes = false;
        bool        edit_annotations      = false;
    };

    // Outcome of a request that can be refused with a human-readable reason
    // (rename).
    struct NavResult
    {
        bool        ok = false;
        std::string json;   // result when ok
        std::string error;  // reason when !ok

        static NavResult success(std::string j)
        {
            return {true, std::move(j), {}};
        }

        static NavResult failure(std::string e)
        {
            return {false, {}, std::move(e)};
        }
    };

    // ── Documents and index ──────────────────────────────────────────────────

    struct Doc
    {
        std::string                         key, uri, text;
        std::int64_t                        version = 0;
        bool                                overlay = false;
        std::shared_ptr<sk::Skeleton const> sk;
        text::LineIndex                     lines;
    };

    struct SymRef
    {
        Doc const*        doc = nullptr;
        sk::Symbol const* sym = nullptr;
        int rank = 2;  // 0 same file, 1 visible module, 2 elsewhere
    };

    namespace detail
    {

        inline constexpr std::array<std::string_view, 8> kSkipDirs = {
            ".git",
            ".build",
            "build",
            "node_modules",
            ".vs",
            ".cache",
            "project_index",
            ".claude"
        };
        inline constexpr std::array<std::string_view, 5> kExts =
            {".cppm", ".ixx", ".ccm", ".cpp", ".hpp"};
        inline constexpr std::uintmax_t kMaxFileBytes = 2u * 1024 * 1024;
        inline constexpr std::size_t    kMaxFiles     = 20'000;

        [[nodiscard]] inline std::string key_of_uri(std::string_view uri)
        {
            if (auto p = pal::uri_to_path(uri))
            {
                return pal::path_key(*p);
            }
            return std::string(uri);
        }

        [[nodiscard]] inline std::shared_ptr<Doc const> make_doc(
            std::string  key,
            std::string  uri,
            std::string  text,
            std::int64_t version,
            bool         overlay
        )
        {
            auto d     = std::make_shared<Doc>();
            d->key     = std::move(key);
            d->uri     = std::move(uri);
            d->version = version;
            d->overlay = overlay;
            d->sk      = sk::analyze(text);
            d->lines   = text::LineIndex(text);
            d->text    = std::move(text);
            return d;
        }

    }  // namespace detail

    class Index
    {
      public:

        std::unordered_map<std::string, std::shared_ptr<Doc const>> docs;
        std::unordered_map<std::string, std::string> module_to_doc;
        std::unordered_map<std::string, std::vector<SymRef>>
            by_name;  // leaf name -> symbols
        std::unordered_map<std::string, std::vector<SymRef>> by_qualified;
        std::unordered_map<std::string, std::vector<SymRef>>
            members;  // parent qualified -> symbols

        void build(
            std::unordered_map<std::string, std::shared_ptr<Doc const>> d
        )
        {
            docs = std::move(d);
            for (auto const& [k, doc] : docs)
            {
                if (!doc->sk->module_name.empty())
                {
                    module_to_doc[doc->sk->module_name] = k;
                }
                for (auto const& s : doc->sk->symbols)
                {
                    if (s.kind == sk::Kind::Module)
                    {
                        continue;
                    }
                    SymRef r{doc.get(), &s, 2};
                    by_name[s.name].push_back(r);
                    by_qualified[s.qualified].push_back(r);
                    if (!s.parent.empty())
                    {
                        members[s.parent].push_back(r);
                    }
                }
            }
        }

        [[nodiscard]] Doc const* doc_for_module(std::string const& m) const
        {
            auto it = module_to_doc.find(m);
            if (it == module_to_doc.end())
            {
                return nullptr;
            }
            auto d = docs.find(it->second);
            return d == docs.end() ? nullptr : d->second.get();
        }

        // Modules visible from `cur`: its own module and the transitive
        // imports.
        [[nodiscard]] std::unordered_set<std::string> visible_modules(
            Doc const& cur
        ) const
        {
            std::unordered_set<std::string> seen;
            std::vector<std::string>        work;
            if (!cur.sk->module_name.empty())
            {
                seen.insert(cur.sk->module_name);
            }
            for (auto const& i : cur.sk->imports)
            {
                if (seen.insert(i.name).second)
                {
                    work.push_back(i.name);
                }
            }
            while (!work.empty())
            {
                auto m = std::move(work.back());
                work.pop_back();
                if (auto const* d = doc_for_module(m))
                {
                    for (auto const& i : d->sk->imports)
                    {
                        if (seen.insert(i.name).second)
                        {
                            work.push_back(i.name);
                        }
                    }
                }
            }
            return seen;
        }
    };

    // ── Workspace: disk layer + overlays (§10.1) ─────────────────────────────

    class Workspace
    {
      public:

        [[nodiscard]] std::size_t file_count() const noexcept
        {
            return disk_.size();
        }

        // Re-scans roots at most once per `min_interval` unless forced; only
        // changed files are re-analyzed.
        void refresh(
            std::vector<std::string> const& roots,
            bool                            force,
            std::chrono::milliseconds       min_interval =
                std::chrono::milliseconds(1500)
        )
        {
            std::string sig;
            for (auto const& r : roots)
            {
                sig += r;
                sig += '\n';
            }
            auto now = std::chrono::steady_clock::now();
            if (!force && sig == roots_sig_ && now - last_scan_ < min_interval)
            {
                return;
            }
            roots_sig_   = sig;
            last_scan_   = now;
            namespace fs = std::filesystem;

            std::unordered_set<std::string> seen;
            std::size_t                     budget = detail::kMaxFiles;
            std::uintmax_t remaining = 64u * 1024 * 1024;
            for (auto const& root : roots)
            {
                std::error_code ec;
                if (!fs::is_directory(root, ec))
                {
                    continue;
                }
                fs::recursive_directory_iterator it(
                    root,
                    fs::directory_options::skip_permission_denied,
                    ec
                ),
                    end;
                for (; !ec && it != end; it.increment(ec))
                {
                    auto const&     entry = *it;
                    std::error_code e2;
                    if (entry.is_directory(e2))
                    {
                        auto name = entry.path().filename().string();
                        if (std::find(
                                detail::kSkipDirs.begin(),
                                detail::kSkipDirs.end(),
                                name
                            )
                            != detail::kSkipDirs.end())
                        {
                            it.disable_recursion_pending();
                        }
                        continue;
                    }
                    auto ext = entry.path().extension().string();
                    if (std::find(
                            detail::kExts.begin(),
                            detail::kExts.end(),
                            ext
                        )
                        == detail::kExts.end())
                    {
                        continue;
                    }
                    if (budget == 0)
                    {
                        break;
                    }
                    auto size = entry.file_size(e2);
                    if (e2 || size > detail::kMaxFileBytes || size > remaining)
                    {
                        continue;
                    }
                    auto mtime = entry.last_write_time(e2);
                    if (e2)
                    {
                        continue;
                    }
                    std::string path = entry.path().string();
                    std::string key  = pal::path_key(path);
                    if (!seen.insert(key).second)
                    {
                        continue;
                    }
                    remaining -= size;
                    --budget;
                    auto found = disk_.find(key);
                    if (found != disk_.end() && found->second.mtime == mtime
                        && found->second.size == size)
                    {
                        continue;
                    }
                    auto mapped = pal::MappedFile::open_read(path);
                    if (!mapped)
                    {
                        continue;
                    }
                    disk_[key] = Entry{
                        mtime,
                        size,
                        detail::make_doc(
                            key,
                            pal::path_to_uri(path),
                            std::string(mapped->text()),
                            0,
                            false
                        )
                    };
                    dirty_ = true;
                }
            }
            for (auto it = disk_.begin(); it != disk_.end();)
            {
                if (!seen.contains(it->first))
                {
                    it     = disk_.erase(it);
                    dirty_ = true;
                }
                else
                {
                    ++it;
                }
            }
        }

        // Layers the open document; overlays of documents that are no longer
        // open are dropped.
        void set_overlay(
            std::string const&              uri,
            std::string const&              text,
            std::int64_t                    version,
            std::vector<std::string> const& open_uris
        )
        {
            std::unordered_set<std::string> open;
            for (auto const& u : open_uris)
            {
                open.insert(detail::key_of_uri(u));
            }
            std::string key = detail::key_of_uri(uri);
            open.insert(key);
            for (auto it = overlays_.begin(); it != overlays_.end();)
            {
                if (!open.contains(it->first))
                {
                    it     = overlays_.erase(it);
                    dirty_ = true;
                }
                else
                {
                    ++it;
                }
            }
            auto h     = query::fnv1a(text);
            auto found = overlays_.find(key);
            if (found != overlays_.end() && found->second.hash == h)
            {
                return;
            }
            overlays_[key] =
                Overlay{h, detail::make_doc(key, uri, text, version, true)};
            dirty_ = true;
        }

        [[nodiscard]] std::shared_ptr<Index const> snapshot()
        {
            if (dirty_ || !index_)
            {
                std::unordered_map<std::string, std::shared_ptr<Doc const>> all;
                for (auto const& [k, e] : disk_)
                {
                    all[k] = e.doc;
                }
                for (auto const& [k, o] : overlays_)
                {
                    all[k] = o.doc;  // overlay wins by file key
                }
                auto idx = std::make_shared<Index>();
                idx->build(std::move(all));
                index_ = std::move(idx);
                dirty_ = false;
            }
            return index_;
        }

      private:

        struct Entry
        {
            std::filesystem::file_time_type mtime{};
            std::uintmax_t                  size = 0;
            std::shared_ptr<Doc const>      doc;
        };

        struct Overlay
        {
            std::uint64_t              hash = 0;
            std::shared_ptr<Doc const> doc;
        };

        std::unordered_map<std::string, Entry>   disk_;
        std::unordered_map<std::string, Overlay> overlays_;
        std::shared_ptr<Index const>             index_;
        std::string                              roots_sig_;
        std::chrono::steady_clock::time_point    last_scan_{};
        bool                                     dirty_ = true;
    };

    // ── Text helpers ─────────────────────────────────────────────────────────

    namespace detail
    {

        [[nodiscard]] inline bool is_ident_char(char c) noexcept
        {
            return std::isalnum(static_cast<unsigned char>(c)) || c == '_'
                   || static_cast<unsigned char>(c) >= 0x80;
        }

        struct Ident
        {
            std::string name;
            ByteRange   range;
        };

        [[nodiscard]] inline std::optional<Ident> ident_at(
            std::string_view t,
            std::size_t      off
        )
        {
            if (off >= t.size() || !is_ident_char(t[off]))
            {
                if (off > 0 && off <= t.size() && is_ident_char(t[off - 1]))
                {
                    --off;
                }
                else
                {
                    return std::nullopt;
                }
            }
            std::size_t s = off, e = off;
            while (s > 0 && is_ident_char(t[s - 1]))
            {
                --s;
            }
            while (e < t.size() && is_ident_char(t[e]))
            {
                ++e;
            }
            if (s == e || std::isdigit(static_cast<unsigned char>(t[s])))
            {
                return std::nullopt;
            }
            return Ident{std::string(t.substr(s, e - s)), ByteRange{s, e}};
        }

        struct Qualified
        {
            std::string full, leaf;
            ByteRange   leaf_range;
        };

        [[nodiscard]] inline std::optional<Qualified> qualified_at(
            std::string_view t,
            std::size_t      off
        )
        {
            auto leaf = ident_at(t, off);
            if (!leaf)
            {
                return std::nullopt;
            }
            std::size_t s = leaf->range.start;
            while (s >= 2 && t[s - 1] == ':' && t[s - 2] == ':')
            {
                std::size_t pe = s - 2, ps = pe;
                while (ps > 0 && is_ident_char(t[ps - 1]))
                {
                    --ps;
                }
                if (ps == pe)
                {
                    break;
                }
                s = ps;
            }
            return Qualified{
                std::string(t.substr(s, leaf->range.end - s)),
                leaf->name,
                leaf->range
            };
        }

        [[nodiscard]] inline std::string trim_left(std::string_view s)
        {
            while (!s.empty() && (s.front() == ' ' || s.front() == '\t'))
            {
                s.remove_prefix(1);
            }
            return std::string(s);
        }

        // `import a.b;` / `module a;` name under the cursor.
        [[nodiscard]] inline std::optional<Ident> module_name_at(
            std::string_view t,
            std::size_t      off
        )
        {
            if (t.empty())
            {
                return std::nullopt;
            }
            if (off >= t.size())
            {
                off = t.size() - 1;
            }
            std::size_t ls = off;
            while (ls > 0 && t[ls - 1] != '\n')
            {
                --ls;
            }
            std::size_t le = off;
            while (le < t.size() && t[le] != '\n' && t[le] != '\r')
            {
                ++le;
            }
            auto trimmed = trim_left(t.substr(ls, le - ls));
            if (!(trimmed.starts_with("import ")
                  || trimmed.starts_with("export import ")
                  || trimmed.starts_with("module ")
                  || trimmed.starts_with("export module ")))
            {
                return std::nullopt;
            }
            auto mc = [](char c)
            {
                return is_ident_char(c) || c == '.' || c == ':';
            };
            if (!mc(t[off]))
            {
                if (off > ls && mc(t[off - 1]))
                {
                    --off;
                }
                else
                {
                    return std::nullopt;
                }
            }
            std::size_t s = off, e = off;
            while (s > ls && mc(t[s - 1]))
            {
                --s;
            }
            while (e < le && mc(t[e]))
            {
                ++e;
            }
            auto tok = std::string(t.substr(s, e - s));
            if (tok.empty() || tok == "import" || tok == "export"
                || tok == "module")
            {
                return std::nullopt;
            }
            return Ident{tok, ByteRange{s, e}};
        }

        // Expression to the left of a `.`/`->` that ends at `op_end`
        // (exclusive): `a.b(x)[i]`, `this`, `ns::f()`.
        [[nodiscard]] inline std::string chain_before(
            std::string_view t,
            std::size_t      op_end
        )
        {
            std::size_t cs    = op_end;
            int         paren = 0, brack = 0;
            while (cs > 0)
            {
                char ch = t[cs - 1];
                if (ch == ')')
                {
                    ++paren;
                    --cs;
                    continue;
                }
                if (ch == '(')
                {
                    if (paren > 0)
                    {
                        --paren;
                        --cs;
                        continue;
                    }
                    break;
                }
                if (ch == ']')
                {
                    ++brack;
                    --cs;
                    continue;
                }
                if (ch == '[')
                {
                    if (brack > 0)
                    {
                        --brack;
                        --cs;
                        continue;
                    }
                    break;
                }
                if (paren > 0 || brack > 0)
                {
                    --cs;
                    continue;
                }
                if (is_ident_char(ch) || ch == '.' || ch == ':')
                {
                    --cs;
                    continue;
                }
                if (ch == '>' && cs >= 2 && t[cs - 2] == '-')
                {
                    cs -= 2;
                    continue;
                }
                break;
            }
            return std::string(t.substr(cs, op_end - cs));
        }

        // Is there a member-access operator right before `ident_start`? Returns
        // the operator start, else npos.
        [[nodiscard]] inline std::size_t member_op_before(
            std::string_view t,
            std::size_t      ident_start
        )
        {
            std::size_t p = ident_start;
            while (p > 0 && (t[p - 1] == ' ' || t[p - 1] == '\t'))
            {
                --p;
            }
            if (p > 0 && t[p - 1] == '.')
            {
                return p - 1;
            }
            if (p >= 2 && t[p - 1] == '>' && t[p - 2] == '-')
            {
                return p - 2;
            }
            return std::string::npos;
        }

        // "const std::vector<int>&" -> "std::vector"
        [[nodiscard]] inline std::string base_type_name(std::string_view s)
        {
            std::string out;
            int         angle   = 0;
            std::size_t i       = 0;
            auto        skip_ws = [&]
            {
                while (i < s.size() && s[i] == ' ')
                {
                    ++i;
                }
            };
            while (i < s.size())
            {
                char c = s[i];
                if (c == '<')
                {
                    ++angle;
                    ++i;
                    continue;
                }
                if (c == '>')
                {
                    if (angle > 0)
                    {
                        --angle;
                    }
                    ++i;
                    continue;
                }
                if (angle > 0)
                {
                    ++i;
                    continue;
                }
                if (is_ident_char(c) || c == ':')
                {
                    std::size_t b = i;
                    while (i < s.size() && (is_ident_char(s[i]) || s[i] == ':'))
                    {
                        ++i;
                    }
                    auto w = s.substr(b, i - b);
                    if (w == "const" || w == "volatile" || w == "struct"
                        || w == "class" || w == "enum" || w == "union"
                        || w == "typename" || w == "static" || w == "constexpr"
                        || w == "inline" || w == "mutable" || w == "extern")
                    {
                        continue;
                    }
                    if (!out.empty() && out.back() != ':'
                        && !w.starts_with("::"))
                    {
                        break;  // second word: builtin multiword -> stop
                    }
                    out += w;
                    continue;
                }
                if (c == '*' || c == '&')
                {
                    ++i;
                    continue;
                }
                ++i;
                skip_ws();
            }
            return out;
        }

        struct Labels
        {
            bool ru;

            [[nodiscard]] std::string symbol() const
            {
                return ru ? "Символ" : "Symbol";
            }

            [[nodiscard]] std::string module() const
            {
                return ru ? "Модуль" : "Module";
            }

            [[nodiscard]] std::string local() const
            {
                return ru ? "Локальная переменная" : "Local variable";
            }

            [[nodiscard]] std::string param() const
            {
                return ru ? "Параметр" : "Parameter";
            }

            [[nodiscard]] std::string type() const
            {
                return ru ? "Тип" : "Type";
            }

            [[nodiscard]] std::string member_of() const
            {
                return ru ? "Член типа" : "Member of";
            }

            [[nodiscard]] std::string imports() const
            {
                return ru ? "Импортирует" : "Imports";
            }

            [[nodiscard]] std::string file() const
            {
                return ru ? "Файл" : "File";
            }

            [[nodiscard]] std::string auto_import() const
            {
                return ru ? "Добавит" : "Adds";
            }
        };

        [[nodiscard]] inline json::Value range_json(text::Range r)
        {
            auto pos = [](Position p)
            {
                json::Value o = json::Value::object();
                o.set("line", static_cast<std::int64_t>(p.line));
                o.set("character", static_cast<std::int64_t>(p.character));
                return o;
            };
            json::Value o = json::Value::object();
            o.set("start", pos(r.start));
            o.set("end", pos(r.end));
            return o;
        }

        [[nodiscard]] inline json::Value location(
            Doc const& d,
            ByteRange  r,
            Encoding   enc
        )
        {
            json::Value loc = json::Value::object();
            loc.set("uri", d.uri);
            loc.set("range", range_json(d.lines.to_range(d.text, r, enc)));
            return loc;
        }

        [[nodiscard]] inline json::Value markdown(std::string value)
        {
            json::Value c = json::Value::object();
            c.set("kind", "markdown");
            c.set("value", std::move(value));
            return c;
        }

    }  // namespace detail

    // ── Semantic helpers over the index ──────────────────────────────────────

    namespace detail
    {

        using Subst = std::vector<std::pair<std::string, std::string>>;

        // Replaces whole identifier tokens of `s` found in `m` (template
        // parameter -> argument); `::name` is never replaced.
        [[nodiscard]] inline std::string subst_text(
            std::string_view s,
            Subst const&     m
        )
        {
            if (m.empty())
            {
                return std::string(s);
            }
            std::string out;
            std::size_t i = 0;
            while (i < s.size())
            {
                if (is_ident_char(s[i]))
                {
                    std::size_t b = i;
                    while (i < s.size() && is_ident_char(s[i]))
                    {
                        ++i;
                    }
                    auto w = s.substr(b, i - b);
                    bool qualified =
                        b >= 2 && s[b - 1] == ':' && s[b - 2] == ':';
                    bool done = false;
                    if (!qualified
                        && !std::isdigit(static_cast<unsigned char>(w[0])))
                    {
                        for (auto const& [k, v] : m)
                        {
                            if (k == w)
                            {
                                out += v;
                                done = true;
                                break;
                            }
                        }
                    }
                    if (!done)
                    {
                        out += w;
                    }
                }
                else
                {
                    out += s[i++];
                }
            }
            return out;
        }

        // Top-level comma separated pieces of a parameter list, as trimmed
        // [begin,end) byte ranges.
        [[nodiscard]] inline std::vector<std::pair<std::size_t, std::size_t>>
        split_params(std::string_view p)
        {
            std::vector<std::pair<std::size_t, std::size_t>> out;
            int                                              depth = 0;
            std::size_t                                      b     = 0;
            auto flush = [&](std::size_t e)
            {
                std::size_t s = b;
                while (s < e && std::isspace(static_cast<unsigned char>(p[s])))
                {
                    ++s;
                }
                while (e > s
                       && std::isspace(static_cast<unsigned char>(p[e - 1])))
                {
                    --e;
                }
                if (e > s && p.substr(s, e - s) != "void")
                {
                    out.emplace_back(s, e);
                }
            };
            for (std::size_t i = 0; i < p.size(); ++i)
            {
                char c = p[i];
                if (c == '(' || c == '[' || c == '{' || c == '<')
                {
                    ++depth;
                }
                else if (
                    c == ')' || c == ']' || c == '}'
                    || (c == '>' && !(i > 0 && p[i - 1] == '-'))
                )
                {
                    if (depth > 0)
                    {
                        --depth;
                    }
                }
                else if (c == ',' && depth == 0)
                {
                    flush(i);
                    b = i + 1;
                }
            }
            flush(p.size());
            return out;
        }

        struct TypeHead
        {
            std::string              name;
            std::vector<std::string> args;
        };

        // "const std::map<K, V<int>> &" -> {"std::map", {"K", "V<int>"}}
        [[nodiscard]] inline TypeHead type_head(std::string_view s)
        {
            TypeHead    h;
            std::size_t i = 0;
            for (;;)
            {
                while (i < s.size() && !is_ident_char(s[i]) && s[i] != ':')
                {
                    ++i;
                }
                if (i >= s.size())
                {
                    return h;
                }
                std::size_t b = i;
                while (i < s.size() && (is_ident_char(s[i]) || s[i] == ':'))
                {
                    ++i;
                }
                auto w = s.substr(b, i - b);
                if (w == "const" || w == "volatile" || w == "struct"
                    || w == "class" || w == "enum" || w == "union"
                    || w == "typename" || w == "static" || w == "constexpr"
                    || w == "inline" || w == "mutable" || w == "extern")
                {
                    continue;
                }
                h.name = std::string(w);
                break;
            }
            while (i < s.size() && s[i] == ' ')
            {
                ++i;
            }
            if (i < s.size() && s[i] == '<')
            {
                int         depth = 0;
                std::size_t arg_b = i + 1;
                for (; i < s.size(); ++i)
                {
                    char c = s[i];
                    if (c == '<' || c == '(' || c == '[' || c == '{')
                    {
                        ++depth;
                    }
                    else if (c == '>' || c == ')' || c == ']' || c == '}')
                    {
                        if (--depth == 0)
                        {
                            h.args.push_back(
                                std::string(s.substr(arg_b, i - arg_b))
                            );
                            break;
                        }
                    }
                    else if (c == ',' && depth == 1)
                    {
                        h.args.push_back(
                            std::string(s.substr(arg_b, i - arg_b))
                        );
                        arg_b = i + 1;
                    }
                }
                for (auto& a : h.args)
                {
                    std::size_t x = 0, y = a.size();
                    while (x < y && a[x] == ' ')
                    {
                        ++x;
                    }
                    while (y > x && a[y - 1] == ' ')
                    {
                        --y;
                    }
                    a = a.substr(x, y - x);
                }
            }
            return h;
        }

        struct Bound
        {
            SymRef ref;
            Subst  subst;
        };

        class Resolver
        {
          public:

            Resolver(Index const& idx, Doc const& cur)
                : idx_(idx)
                , cur_(cur)
                , vis_(idx.visible_modules(cur))
            {}

            [[nodiscard]] int rank_of(Doc const& d) const
            {
                if (d.key == cur_.key)
                {
                    return 0;
                }
                if (!d.sk->module_name.empty()
                    && vis_.contains(d.sk->module_name))
                {
                    return 1;
                }
                return 2;
            }

            [[nodiscard]] bool visible(Doc const& d) const
            {
                return rank_of(d) < 2;
            }

            [[nodiscard]] std::vector<SymRef> ranked(
                std::vector<SymRef> v
            ) const
            {
                if (v.empty())
                {
                    return v;
                }
                for (auto& r : v)
                {
                    r.rank = rank_of(*r.doc);
                }
                int best = std::min_element(
                               v.begin(),
                               v.end(),
                               [](auto& a, auto& b)
                               {
                                   return a.rank < b.rank;
                               }
                )->rank;
                std::erase_if(
                    v,
                    [&](SymRef const& r)
                    {
                        return r.rank != best;
                    }
                );
                std::stable_sort(
                    v.begin(),
                    v.end(),
                    [](SymRef const& a, SymRef const& b)
                    {
                        if (a.doc->key != b.doc->key)
                        {
                            return a.doc->key < b.doc->key;
                        }
                        return a.sym->name_range.start
                               < b.sym->name_range.start;
                    }
                );
                return v;
            }

            // Symbols for a (possibly qualified) name: exact qualified match,
            // suffix match, then leaf match.
            [[nodiscard]] std::vector<SymRef> lookup(
                std::string const& full,
                std::string const& leaf
            ) const
            {
                std::vector<SymRef> out;
                if (auto it = idx_.by_qualified.find(full);
                    it != idx_.by_qualified.end())
                {
                    out = it->second;
                }
                if (out.empty())
                {
                    if (auto it = idx_.by_name.find(leaf);
                        it != idx_.by_name.end())
                    {
                        std::string suffix = "::" + full;
                        for (auto const& r : it->second)
                        {
                            if (full == leaf
                                || r.sym->qualified.ends_with(suffix))
                            {
                                out.push_back(r);
                            }
                        }
                        if (out.empty() && full != leaf)
                        {
                            // `Type::member` where Type is reachable through an
                            // alias or relative scope
                            return {};
                        }
                    }
                }
                if (out.empty())
                {
                    if (auto it = idx_.by_name.find(leaf);
                        it != idx_.by_name.end())
                    {
                        out = it->second;
                    }
                }
                return ranked(std::move(out));
            }

            // Type symbol for a type spelled in source (aliases followed,
            // cv/ref/ptr/template args stripped).
            [[nodiscard]] std::optional<SymRef> resolve_type(
                std::string const& spelled,
                int                hops = 0
            ) const
            {
                if (hops > 8)
                {
                    return std::nullopt;
                }
                auto name = base_type_name(spelled);
                if (name.empty())
                {
                    return std::nullopt;
                }
                std::string leaf = name.substr(
                    name.rfind("::") == std::string::npos ? 0
                                                          : name.rfind("::") + 2
                );
                auto cands = lookup(name, leaf);
                std::erase_if(
                    cands,
                    [](SymRef const& r)
                    {
                        return !sk::is_type_kind(r.sym->kind);
                    }
                );
                if (cands.empty())
                {
                    return std::nullopt;
                }
                // A real definition wins (prefer one that has members);
                // otherwise follow the alias chain.
                std::optional<SymRef> real;
                for (auto const& c : cands)
                {
                    if (c.sym->kind == sk::Kind::Alias)
                    {
                        continue;
                    }
                    if (!real
                        || (members_of_direct(*real).empty()
                            && !members_of_direct(c).empty()))
                    {
                        real = c;
                    }
                }
                if (real)
                {
                    return real;
                }
                for (auto const& c : cands)
                {
                    if (auto next = resolve_type(c.sym->alias_of, hops + 1))
                    {
                        return next;
                    }
                }
                return std::nullopt;
            }

            [[nodiscard]] std::vector<SymRef> members_of_direct(
                SymRef const& t
            ) const
            {
                std::vector<SymRef> out;
                if (auto it = idx_.members.find(t.sym->qualified);
                    it != idx_.members.end())
                {
                    out = it->second;
                }
                return out;
            }

            // Members including those inherited from base classes.
            [[nodiscard]] std::vector<SymRef> members_of(
                SymRef const& t,
                int           depth = 0
            ) const
            {
                auto out = members_of_direct(t);
                if (depth > 6)
                {
                    return out;
                }
                for (auto const& b : t.sym->bases)
                {
                    if (auto bt = resolve_type(b))
                    {
                        auto inherited = members_of(*bt, depth + 1);
                        for (auto& m : inherited)
                        {
                            if (m.sym->name == bt->sym->name)
                            {
                                continue;  // constructors are not inherited
                            }
                            out.push_back(std::move(m));
                        }
                    }
                }
                return out;
            }

            // Type symbol plus the template-parameter -> argument bindings
            // spelled in `spelled` (`Box<int>` binds T=int).
            [[nodiscard]] std::optional<std::pair<SymRef, Subst>> resolve_bound(
                std::string const& spelled,
                int                hops = 0
            ) const
            {
                if (hops > 8)
                {
                    return std::nullopt;
                }
                auto head = type_head(spelled);
                if (head.name.empty())
                {
                    return std::nullopt;
                }
                std::string leaf = head.name.substr(
                    head.name.rfind("::") == std::string::npos
                        ? 0
                        : head.name.rfind("::") + 2
                );
                auto cands = lookup(head.name, leaf);
                std::erase_if(
                    cands,
                    [](SymRef const& r)
                    {
                        return !sk::is_type_kind(r.sym->kind);
                    }
                );
                std::optional<SymRef> real;
                for (auto const& c : cands)
                {
                    if (c.sym->kind == sk::Kind::Alias)
                    {
                        continue;
                    }
                    if (!real
                        || (members_of_direct(*real).empty()
                            && !members_of_direct(c).empty()))
                    {
                        real = c;
                    }
                }
                if (real)
                {
                    Subst m;
                    for (std::size_t i = 0;
                         i < real->sym->tparams.size() && i < head.args.size();
                         ++i)
                    {
                        m.emplace_back(real->sym->tparams[i], head.args[i]);
                    }
                    return std::make_pair(*real, std::move(m));
                }
                for (auto const& c : cands)
                {
                    if (auto next = resolve_bound(c.sym->alias_of, hops + 1))
                    {
                        return next;
                    }
                }
                return std::nullopt;
            }

            // Members of the type spelled `spelled`, inherited ones included,
            // each with the bindings that apply to it.
            [[nodiscard]] std::vector<Bound> members_bound(
                std::string const& spelled,
                int                depth = 0
            ) const
            {
                std::vector<Bound> out;
                auto               t = resolve_bound(spelled);
                if (!t)
                {
                    return out;
                }
                for (auto const& m : members_of_direct(t->first))
                {
                    out.push_back({m, t->second});
                }
                if (depth > 6)
                {
                    return out;
                }
                for (auto const& b : t->first.sym->bases)
                {
                    for (auto& inh :
                         members_bound(subst_text(b, t->second), depth + 1))
                    {
                        auto const& s = *inh.ref.sym;
                        if (s.kind == sk::Kind::Method && !s.parent.empty()
                            && s.name
                                   == s.parent.substr(
                                       s.parent.rfind("::") == std::string::npos
                                           ? 0
                                           : s.parent.rfind("::") + 2
                                   ))
                        {
                            continue;  // constructors are not inherited
                        }
                        out.push_back(std::move(inh));
                    }
                }
                return out;
            }

            [[nodiscard]] std::vector<SymRef> members_named(
                std::string const& type_spelled,
                std::string const& name
            ) const
            {
                std::vector<SymRef> out;
                for (auto const& m : members_bound(type_spelled))
                {
                    if (m.ref.sym->name == name)
                    {
                        out.push_back(m.ref);
                    }
                }
                return out;
            }

            // Type produced by `expr[i]` for an expression of type `type` (""
            // when unknown).
            [[nodiscard]] std::string element_type(
                std::string const& type
            ) const
            {
                auto t = type;
                while (!t.empty() && (t.back() == ' ' || t.back() == '&'))
                {
                    t.pop_back();
                }
                if (!t.empty() && t.back() == '*')
                {
                    t.pop_back();
                    while (!t.empty() && t.back() == ' ')
                    {
                        t.pop_back();
                    }
                    return t;
                }
                for (auto const& m : members_bound(type))
                {
                    if (m.ref.sym->kind == sk::Kind::Method
                        && m.ref.sym->name == "operator[]")
                    {
                        return subst_text(m.ref.sym->type, m.subst);
                    }
                }
                return {};
            }

            [[nodiscard]] sk::Local const* local_at(
                std::string const& name,
                std::size_t        off
            ) const
            {
                sk::Local const* best = nullptr;
                for (auto const& l : cur_.sk->locals)
                {
                    if (l.name != name)
                    {
                        continue;
                    }
                    bool in_scope =
                        (off >= l.name_range.start && off < l.scope_end)
                        && off >= l.name_range.start;
                    if (in_scope
                        && (!best
                            || l.name_range.start >= best->name_range.start))
                    {
                        best = &l;
                    }
                }
                return best;
            }

            // Innermost function/method whose definition contains `off`.
            [[nodiscard]] sk::Symbol const* enclosing_function(
                std::size_t off
            ) const
            {
                sk::Symbol const* best = nullptr;
                for (auto const& s : cur_.sk->symbols)
                {
                    if ((s.kind == sk::Kind::Method
                         || s.kind == sk::Kind::Function)
                        && s.full_range.contains(off))
                    {
                        if (!best
                            || s.full_range.start >= best->full_range.start)
                        {
                            best = &s;
                        }
                    }
                }
                return best;
            }

            // Type (record) the code at `off` is a member of, if any.
            [[nodiscard]] std::optional<SymRef> enclosing_record(
                std::size_t off
            ) const
            {
                auto* f = enclosing_function(off);
                if (!f || f->kind != sk::Kind::Method || f->parent.empty())
                {
                    return std::nullopt;
                }
                auto it = idx_.by_qualified.find(f->parent);
                if (it == idx_.by_qualified.end())
                {
                    return std::nullopt;
                }
                for (auto const& r : it->second)
                {
                    if (sk::is_record_kind(r.sym->kind))
                    {
                        return r;
                    }
                }
                return std::nullopt;
            }

            // Spelled type of a local, deducing `auto` from the initializer
            // chain when possible.
            [[nodiscard]] std::string local_type(
                sk::Local const& l,
                std::size_t      off,
                int              depth = 0
            ) const
            {
                if (l.type.find("auto") == std::string::npos || depth > 4)
                {
                    return l.type;
                }
                if (l.init_chain.empty())
                {
                    return l.type;
                }
                std::string chain = l.init_chain;
                if (chain.starts_with("new "))
                {
                    chain = chain.substr(4);
                }
                auto t = chain_type(chain, l.name_range.start, depth + 1, true);
                return t.empty() ? l.type : t;
            }

            // Type (spelled) of an expression chain such as `w.child().name`,
            // `ns::Widget`, `this`. `callee_form`: the chain is a callee
            // (`ns::f` / `Type`), so a function yields its return type.
            [[nodiscard]] std::string chain_type(
                std::string const& chain,
                std::size_t        off,
                int                depth       = 0,
                bool               callee_form = false
            ) const
            {
                if (depth > 6 || chain.empty())
                {
                    return {};
                }
                // split into segments on '.', '->'; keep '::' inside a segment
                std::vector<std::string> segs;
                std::string              cur;
                int                      paren = 0, brack = 0, angle = 0;
                for (std::size_t i = 0; i < chain.size(); ++i)
                {
                    char c = chain[i];
                    if (c == '(')
                    {
                        ++paren;
                    }
                    else if (c == ')')
                    {
                        --paren;
                    }
                    else if (c == '[')
                    {
                        ++brack;
                    }
                    else if (c == ']')
                    {
                        --brack;
                    }
                    else if (c == '<' && paren == 0 && brack == 0)
                    {
                        ++angle;
                    }
                    else if (c == '>' && angle > 0)
                    {
                        --angle;
                    }
                    if (paren == 0 && brack == 0 && angle == 0)
                    {
                        if (c == '.')
                        {
                            segs.push_back(cur);
                            cur.clear();
                            continue;
                        }
                        if (c == '-' && i + 1 < chain.size()
                            && chain[i + 1] == '>')
                        {
                            segs.push_back(cur);
                            cur.clear();
                            ++i;
                            continue;
                        }
                    }
                    cur += c;
                }
                segs.push_back(cur);
                auto seg_name = [](std::string const& s)
                {
                    std::size_t e = 0;
                    while (e < s.size() && (is_ident_char(s[e]) || s[e] == ':'))
                    {
                        ++e;
                    }
                    return s.substr(0, e);
                };
                // number of top-level `[...]` subscripts in a segment such as
                // `items[0][1]` or `get(a[1])[2]`
                auto indexed = [](std::string const& s)
                {
                    int n = 0, paren = 0;
                    for (std::size_t i = 0; i < s.size(); ++i)
                    {
                        if (s[i] == '(')
                        {
                            ++paren;
                        }
                        else if (s[i] == ')')
                        {
                            --paren;
                        }
                        else if (s[i] == '[' && paren == 0)
                        {
                            ++n;
                            int d = 0;
                            while (i < s.size())
                            {
                                if (s[i] == '[')
                                {
                                    ++d;
                                }
                                else if (s[i] == ']' && --d == 0)
                                {
                                    break;
                                }
                                ++i;
                            }
                        }
                    }
                    return n;
                };
                auto subscript = [&](std::string t, int n)
                {
                    for (int k = 0; k < n && !t.empty(); ++k)
                    {
                        t = element_type(t);
                    }
                    return t;
                };

                std::string type;
                std::string first = seg_name(segs[0]);
                if (first.empty())
                {
                    return {};
                }
                if (first == "this")
                {
                    if (auto rec = enclosing_record(off))
                    {
                        type = rec->sym->qualified;
                    }
                }
                else if (
                    auto const* l = local_at(first, off);
                    l && first.find(':') == std::string::npos
                )
                {
                    type =
                        subscript(local_type(*l, off, depth), indexed(segs[0]));
                }
                else
                {
                    std::string leaf = first.substr(
                        first.rfind("::") == std::string::npos
                            ? 0
                            : first.rfind("::") + 2
                    );
                    std::vector<SymRef> found;
                    if (auto rec = enclosing_record(off);
                        rec && first.find(':') == std::string::npos)
                    {
                        for (auto const& m : members_of(*rec))
                        {
                            if (m.sym->name == first)
                            {
                                found.push_back(m);
                            }
                        }
                    }
                    if (found.empty())
                    {
                        found = lookup(first, leaf);
                    }
                    for (auto const& f : found)
                    {
                        auto k = f.sym->kind;
                        if (k == sk::Kind::Variable || k == sk::Kind::Field)
                        {
                            type = subscript(f.sym->type, indexed(segs[0]));
                            break;
                        }
                        if (k == sk::Kind::Function || k == sk::Kind::Method)
                        {
                            type = subscript(f.sym->type, indexed(segs[0]));
                            break;
                        }
                        if (sk::is_type_kind(k)
                            && (callee_form || segs.size() == 1
                                || segs[0].find('(') == std::string::npos))
                        {
                            type = f.sym->qualified;
                            break;
                        }
                    }
                }
                for (std::size_t i = 1; i < segs.size() && !type.empty(); ++i)
                {
                    auto        name = seg_name(segs[i]);
                    std::string next;
                    for (auto const& m : members_bound(type))
                    {
                        if (m.ref.sym->name != name)
                        {
                            continue;
                        }
                        if (m.ref.sym->kind == sk::Kind::Field
                            || m.ref.sym->kind == sk::Kind::Variable)
                        {
                            next = subscript(
                                subst_text(m.ref.sym->type, m.subst),
                                indexed(segs[i])
                            );
                            break;
                        }
                        if (m.ref.sym->kind == sk::Kind::Method)
                        {
                            next = subscript(
                                subst_text(m.ref.sym->type, m.subst),
                                indexed(segs[i])
                            );
                            break;
                        }
                    }
                    type = std::move(next);
                }
                return type;
            }

          private:

            Index const&                    idx_;
            Doc const&                      cur_;
            std::unordered_set<std::string> vis_;
        };

    }  // namespace detail

    // ── Overload selection (a skeleton is not Sema: arity + argument-type
    // scoring, §11.4) ──

    namespace detail
    {

        // Argument texts of the call whose `(` is at `open`, up to the matching
        // `)` or `limit` (cursor), trimmed.
        [[nodiscard]] inline std::vector<std::string> call_args(
            std::string_view t,
            std::size_t      open,
            std::size_t      limit = std::string_view::npos
        )
        {
            std::vector<std::string> out;
            int                      depth = 0;
            std::size_t              b = open + 1, i = open;
            auto                     push = [&](std::size_t e)
            {
                std::size_t s = b;
                while (s < e && std::isspace(static_cast<unsigned char>(t[s])))
                {
                    ++s;
                }
                while (e > s
                       && std::isspace(static_cast<unsigned char>(t[e - 1])))
                {
                    --e;
                }
                out.emplace_back(t.substr(s, e - s));
            };
            std::size_t stop = std::min(limit, t.size());
            for (; i < stop; ++i)
            {
                char c = t[i];
                if (c == '"' || c == '\'')
                {
                    char q = c;
                    for (++i; i < stop && t[i] != q; ++i)
                    {
                        if (t[i] == '\\')
                        {
                            ++i;
                        }
                    }
                    continue;
                }
                if (c == '(' || c == '[' || c == '{')
                {
                    ++depth;
                }
                else if (c == ')' || c == ']' || c == '}')
                {
                    if (--depth == 0 && c == ')')
                    {
                        push(i);
                        return out.size() == 1 && out[0].empty()
                                   ? std::vector<std::string>{}
                                   : out;
                    }
                }
                else if (c == ',' && depth == 1)
                {
                    push(i);
                    b = i + 1;
                }
                else if (c == ';')
                {
                    break;
                }
            }
            if (i >= stop)
            {
                push(stop);  // unfinished call (cursor inside): the last piece
                             // is the argument being typed
            }
            return out.size() == 1 && out[0].empty()
                       ? std::vector<std::string>{}
                       : out;
        }

        [[nodiscard]] inline bool is_integral_name(std::string_view b)
        {
            static constexpr std::array<std::string_view, 24> k = {
                "int",         "unsigned",  "signed",         "long",
                "short",       "char",      "bool",           "size_t",
                "std::size_t", "ptrdiff_t", "std::ptrdiff_t", "int8_t",
                "int16_t",     "int32_t",   "int64_t",        "uint8_t",
                "uint16_t",    "uint32_t",  "uint64_t",       "wchar_t",
                "char8_t",     "char16_t",  "char32_t",       "std::byte"
            };
            return std::find(k.begin(), k.end(), b) != k.end()
                   || b.starts_with("std::int") || b.starts_with("std::uint");
        }

        [[nodiscard]] inline bool is_floating_name(std::string_view b)
        {
            return b == "float" || b == "double";
        }

        // Spelled type of an argument expression ("" when it cannot be told).
        [[nodiscard]] inline std::string infer_arg_type(
            Resolver const& R,
            std::string     text,
            std::size_t     off,
            int             depth = 0
        )
        {
            while (!text.empty()
                   && std::isspace(static_cast<unsigned char>(text.front())))
            {
                text.erase(text.begin());
            }
            while (!text.empty()
                   && std::isspace(static_cast<unsigned char>(text.back())))
            {
                text.pop_back();
            }
            if (text.empty() || depth > 4)
            {
                return {};
            }
            char c = text[0];
            if (c == '"' || text.starts_with("R\"") || text.starts_with("u8\"")
                || text.starts_with("L\""))
            {
                return "const char *";
            }
            if (c == '\'')
            {
                return "char";
            }
            if (std::isdigit(static_cast<unsigned char>(c))
                || (c == '.' && text.size() > 1
                    && std::isdigit(static_cast<unsigned char>(text[1]))))
            {
                bool hex =
                    text.size() > 1 && (text[1] == 'x' || text[1] == 'X');
                bool fp =
                    !hex && text.find_first_of(".eE") != std::string::npos;
                char last = static_cast<char>(
                    std::tolower(static_cast<unsigned char>(text.back()))
                );
                if (fp)
                {
                    return last == 'f' ? "float" : "double";
                }
                bool u = false;
                int  l = 0;
                for (auto it = text.rbegin(); it != text.rend(); ++it)
                {
                    char x = static_cast<char>(
                        std::tolower(static_cast<unsigned char>(*it))
                    );
                    if (x == 'u')
                    {
                        u = true;
                    }
                    else if (x == 'l')
                    {
                        ++l;
                    }
                    else
                    {
                        break;
                    }
                }
                return l >= 2   ? (u ? "unsigned long long" : "long long")
                       : l == 1 ? (u ? "unsigned long" : "long")
                       : u      ? "unsigned"
                                : "int";
            }
            if (text == "true" || text == "false")
            {
                return "bool";
            }
            if (text == "nullptr")
            {
                return "std::nullptr_t";
            }
            if (c == '&')
            {
                auto t = infer_arg_type(R, text.substr(1), off, depth + 1);
                return t.empty() ? t : t + " *";
            }
            if (c == '*')
            {
                auto t = infer_arg_type(R, text.substr(1), off, depth + 1);
                return t.empty() ? t : R.element_type(t);
            }
            if (c == '!')
            {
                return "bool";
            }
            if (c == '-' || c == '+')
            {
                return infer_arg_type(R, text.substr(1), off, depth + 1);
            }
            if (text.starts_with("sizeof"))
            {
                return "unsigned long";
            }
            for (std::string_view cast :
                 {"static_cast<",
                  "reinterpret_cast<",
                  "const_cast<",
                  "dynamic_cast<"})
            {
                if (text.starts_with(cast))
                {
                    auto close = text.find('>');
                    if (close != std::string::npos)
                    {
                        return text.substr(cast.size(), close - cast.size());
                    }
                }
            }
            if (text.starts_with("std::move(") && text.back() == ')')
            {
                return infer_arg_type(
                    R,
                    text.substr(10, text.size() - 11),
                    off,
                    depth + 1
                );
            }
            // top-level operators make it an arithmetic/logical expression we
            // do not evaluate
            int d = 0;
            for (std::size_t i = 0; i < text.size(); ++i)
            {
                char x = text[i];
                if (x == '(' || x == '[' || x == '{')
                {
                    ++d;
                }
                else if (x == ')' || x == ']' || x == '}')
                {
                    --d;
                }
                else if (
                    d == 0
                    && std::string_view("+-*/%=!&|^?").find(x)
                           != std::string_view::npos
                    && !(x == '-' && i + 1 < text.size() && text[i + 1] == '>')
                )
                {
                    return {};
                }
                else if (
                    d == 0 && x == ':'
                    && !(i + 1 < text.size() && text[i + 1] == ':')
                    && !(i > 0 && text[i - 1] == ':')
                )
                {
                    return {};
                }
            }
            return R.chain_type(text, off, 0, true);
        }

        struct Shape
        {
            std::string base;
            int         ptr = 0;
        };

        [[nodiscard]] inline Shape shape_of(std::string const& spelled)
        {
            Shape s;
            s.base = base_type_name(spelled);
            for (char c : spelled)
            {
                if (c == '*' || c == '[')
                {
                    ++s.ptr;
                }
            }
            if (s.base.starts_with("::"))
            {
                s.base.erase(0, 2);
            }
            return s;
        }

        // Parameter type of one parameter piece: name and default argument
        // removed.
        [[nodiscard]] inline std::string param_type(std::string_view piece)
        {
            std::string p(piece);
            int         d = 0;
            for (std::size_t i = 0; i < p.size(); ++i)
            {
                char c = p[i];
                if (c == '(' || c == '[' || c == '{' || c == '<')
                {
                    ++d;
                }
                else if (c == ')' || c == ']' || c == '}' || c == '>')
                {
                    if (d > 0)
                    {
                        --d;
                    }
                }
                else if (c == '=' && d == 0)
                {
                    p.resize(i);
                    break;
                }
            }
            while (!p.empty()
                   && std::isspace(static_cast<unsigned char>(p.back())))
            {
                p.pop_back();
            }
            if (!p.empty() && p.back() == ']')
            {
                auto b = p.rfind('[');
                if (b != std::string::npos)
                {
                    p.resize(b);
                }
                while (!p.empty() && p.back() == ' ')
                {
                    p.pop_back();
                }
            }
            std::size_t e = p.size(), b = e;
            while (b > 0 && is_ident_char(p[b - 1]))
            {
                --b;
            }
            if (b < e && b > 0)
            {  // a name follows a type: drop it (`Foo f`, `int * p`), keep a
               // lone type (`int`, `unsigned long`)
                std::size_t q = b;
                while (q > 0 && p[q - 1] == ' ')
                {
                    --q;
                }
                if (q > 0
                    && (is_ident_char(p[q - 1]) || p[q - 1] == '&'
                        || p[q - 1] == '*' || p[q - 1] == '>'))
                {
                    auto w = p.substr(b, e - b);
                    bool builtin_second =
                        (w == "long" || w == "int" || w == "short"
                         || w == "char" || w == "double");
                    if (!builtin_second && w != "const" && w != "volatile")
                    {
                        p.resize(q);
                    }
                }
            }
            return p;
        }

        [[nodiscard]] inline std::string params_key(sk::Symbol const& s)
        {
            std::string key;
            for (auto [b, e] : split_params(s.params))
            {
                key += param_type(std::string_view(s.params).substr(b, e - b));
                key += ',';
            }
            key.erase(std::remove(key.begin(), key.end(), ' '), key.end());
            return key;
        }

        // How well does an argument of type `arg` fit a parameter of type
        // `param`? 0 = cannot, 3 = exact.
        [[nodiscard]] inline int arg_score(
            Resolver const&                 R,
            std::string const&              param,
            std::string const&              arg,
            std::vector<std::string> const& tparams
        )
        {
            if (arg.empty())
            {
                return 1;
            }
            auto P = shape_of(param), A = shape_of(arg);
            if (P.base.empty() || A.base.empty())
            {
                return 1;
            }
            bool wildcard = P.base == "auto"
                            || std::find(tparams.begin(), tparams.end(), P.base)
                                   != tparams.end();
            if (wildcard)
            {
                return (P.ptr > 0 && A.ptr == 0 && A.base != "std::nullptr_t")
                           ? 0
                           : 1;
            }
            if (A.base == "std::nullptr_t")
            {
                return P.ptr > 0 ? 2 : 0;
            }
            if (P.ptr != A.ptr)
            {
                bool stringish = P.base.ends_with("string")
                                 || P.base.ends_with("string_view");
                if (A.base == "char" && A.ptr == 1 && P.ptr == 0 && stringish)
                {
                    return 2;
                }
                if (P.base == "void" && P.ptr > 0 && A.ptr > 0)
                {
                    return 1;
                }
                return 0;
            }
            if (P.base == A.base)
            {
                return 3;
            }
            bool pi = is_integral_name(P.base), pf = is_floating_name(P.base),
                 ai = is_integral_name(A.base), af = is_floating_name(A.base);
            if ((pi || pf) && (ai || af))
            {
                return (pi == ai) ? 2 : 1;
            }
            if (P.ptr > 0)
            {  // pointers to different records: compatible only through
               // inheritance
                if (P.base == "void")
                {
                    return 1;
                }
            }
            auto pr = R.resolve_type(P.base);
            auto ar = R.resolve_type(A.base);
            if (pr && ar)
            {
                // derived -> base
                std::vector<std::string> work{ar->sym->qualified};
                for (int depth = 0; depth < 8 && !work.empty(); ++depth)
                {
                    std::vector<std::string> next;
                    for (auto const& w : work)
                    {
                        auto t = R.resolve_type(w);
                        if (!t)
                        {
                            continue;
                        }
                        if (t->sym->qualified == pr->sym->qualified)
                        {
                            return 2;
                        }
                        for (auto const& b : t->sym->bases)
                        {
                            next.push_back(b);
                        }
                    }
                    work = std::move(next);
                }
                return 0;
            }
            if (pr && (ai || af || (A.base == "char")))
            {  // converting constructor?
                for (auto const& m : R.members_of_direct(*pr))
                {
                    if (m.sym->kind == sk::Kind::Method
                        && m.sym->name == pr->sym->name
                        && split_params(m.sym->params).size() == 1)
                    {
                        return 1;
                    }
                }
                return 0;
            }
            if ((pi || pf) && ar)
            {
                return 0;
            }
            return 1;  // unknown on either side: stay neutral
        }

        // Overloads that can accept the call, best first. `partial`: the last
        // argument is still being typed.
        [[nodiscard]] inline std::vector<SymRef> pick_overloads(
            Resolver const&                 R,
            std::vector<SymRef> const&      cands,
            std::vector<std::string> const& arg_types,
            bool                            partial
        )
        {
            struct Scored
            {
                SymRef ref;
                int    score;
            };

            std::vector<Scored> viable, arity_only;
            std::size_t         known = partial && !arg_types.empty()
                                            ? arg_types.size() - 1
                                            : arg_types.size();
            for (auto const& c : cands)
            {
                auto const& s      = *c.sym;
                auto        pieces = split_params(s.params);
                bool variadic      = s.params.find("...") != std::string::npos;
                std::size_t n = pieces.size(), defaults = 0;
                for (auto [b, e] : pieces)
                {
                    auto piece = std::string_view(s.params).substr(b, e - b);
                    int  d     = 0;
                    bool has   = false;
                    for (char ch : piece)
                    {
                        if (ch == '(' || ch == '[' || ch == '{' || ch == '<')
                        {
                            ++d;
                        }
                        else if (
                            ch == ')' || ch == ']' || ch == '}' || ch == '>'
                        )
                        {
                            if (d)
                            {
                                --d;
                            }
                        }
                        else if (ch == '=' && d == 0)
                        {
                            has = true;
                        }
                    }
                    defaults += has ? 1 : 0;
                }
                std::size_t count = arg_types.size();
                bool        arity_ok =
                    variadic
                        ? count + 1 >= n
                        : (count <= n && (partial || count + defaults >= n));
                if (!arity_ok)
                {
                    continue;
                }
                int  total = 0;
                bool ok    = true;
                for (std::size_t i = 0; i < known && ok; ++i)
                {
                    if (i >= n)
                    {
                        break;  // variadic tail
                    }
                    auto ptype = param_type(
                        std::string_view(s.params).substr(
                            pieces[i].first,
                            pieces[i].second - pieces[i].first
                        )
                    );
                    int sc = arg_score(R, ptype, arg_types[i], s.tparams);
                    if (sc == 0)
                    {
                        ok = false;
                    }
                    else
                    {
                        total += sc;
                    }
                }
                arity_only.push_back({c, total});
                if (ok)
                {
                    viable.push_back({c, total});
                }
            }
            auto& use = !viable.empty() ? viable : arity_only;
            if (use.empty())
            {
                return cands;
            }
            int                 best = std::max_element(
                                           use.begin(),
                                           use.end(),
                                           [](auto& a, auto& b)
                                           {
                               return a.score < b.score;
                                           }
            )->score;
            std::vector<SymRef> out;
            for (auto& u : use)
            {
                if (u.score == best)
                {
                    out.push_back(u.ref);
                }
            }
            for (auto& u : use)
            {
                if (u.score != best)
                {
                    out.push_back(
                        u.ref
                    );  // keep the rest, ranked after the best
                }
            }
            return out;
        }

        // Number of leading entries of pick_overloads() that are tied for best.
        [[nodiscard]] inline std::size_t best_count(
            Resolver const&                 R,
            std::vector<SymRef> const&      picked,
            std::vector<std::string> const& arg_types,
            bool                            partial
        )
        {
            // recompute scores for ties (cheap): picked[0] defines the best
            std::size_t known = partial && !arg_types.empty()
                                    ? arg_types.size() - 1
                                    : arg_types.size();
            auto        score = [&](SymRef const& r)
            {
                auto pieces = split_params(r.sym->params);
                int  total  = 0;
                for (std::size_t i = 0; i < known && i < pieces.size(); ++i)
                {
                    total += arg_score(
                        R,
                        param_type(
                            std::string_view(r.sym->params)
                                .substr(
                                    pieces[i].first,
                                    pieces[i].second - pieces[i].first
                                )
                        ),
                        arg_types[i],
                        r.sym->tparams
                    );
                }
                return total;
            };
            if (picked.empty())
            {
                return 0;
            }
            int         best = score(picked[0]);
            std::size_t n    = 1;
            while (n < picked.size() && score(picked[n]) == best)
            {
                ++n;
            }
            return n;
        }

    }  // namespace detail

    // ── Navigator ────────────────────────────────────────────────────────────

    namespace detail
    {

        struct Site
        {
            Doc const* doc = nullptr;
            ByteRange  range;
            bool       decl    = false;
            bool       comment = false;
        };

        // Everything a symbol under the cursor stands for (references /
        // rename).
        struct RefSet
        {
            enum class Type
            {
                None,
                Module,
                Local,
                Symbols
            } type = Type::None;
            std::string         name;
            ByteRange           origin;
            sk::Local const*    local = nullptr;
            std::vector<SymRef> identity;
            std::vector<Site>   sites;
        };

    }  // namespace detail

    class Navigator
    {
      public:

        std::size_t prepare(Query const& q, bool force_scan = false)
        {
            ws_.refresh(q.roots, force_scan);
            if (!q.uri.empty())
            {
                ws_.set_overlay(q.uri, q.text, q.version, q.open_uris);
            }
            idx_ = ws_.snapshot();
            return ws_.file_count();
        }

        [[nodiscard]] std::string hover(Query const& q) const;
        [[nodiscard]] std::string definition(Query const& q) const;
        [[nodiscard]] std::string completion(Query const& q) const;
        [[nodiscard]] std::string signature_help(Query const& q) const;
        [[nodiscard]] std::string references(Query const& q) const;
        [[nodiscard]] NavResult   prepare_rename(Query const& q) const;
        [[nodiscard]] NavResult   rename(Query const& q) const;

      private:

        [[nodiscard]] Doc const* cur_doc(Query const& q) const
        {
            if (!idx_)
            {
                return nullptr;
            }
            auto it = idx_->docs.find(detail::key_of_uri(q.uri));
            return it == idx_->docs.end() ? nullptr : it->second.get();
        }

        // What the cursor is on, resolved. Shared by hover and definition.
        struct Target
        {
            enum class Type
            {
                None,
                Module,
                Local,
                Symbols
            } type = Type::None;
            ByteRange           range;  // range in the current document
            std::string         module_name;
            sk::Local const*    local = nullptr;
            std::string         local_type;
            std::vector<SymRef> symbols;
            std::string
                member_of;  // owning type when reached via member access
        };

        [[nodiscard]] Target resolve_target(
            Doc const&  cur,
            std::size_t off
        ) const
        {
            detail::Resolver R(*idx_, cur);
            return resolve_target(R, cur, off, false);
        }

        // `f(1, "x")`: keep only the overloads that can take these arguments.
        void narrow_overloads(
            detail::Resolver const& R,
            Doc const&              cur,
            Target&                 r
        ) const
        {
            std::vector<SymRef> funcs;
            for (auto const& s : r.symbols)
            {
                if (s.sym->kind == sk::Kind::Function
                    || s.sym->kind == sk::Kind::Method)
                {
                    funcs.push_back(s);
                }
            }
            if (funcs.size() < 2)
            {
                return;
            }
            std::string_view t = cur.text;
            std::size_t      p = r.range.end;
            while (p < t.size() && (t[p] == ' ' || t[p] == '	'))
            {
                ++p;
            }
            if (p < t.size() && t[p] == '<')
            {  // explicit template arguments
                int d = 0;
                for (; p < t.size() && p - r.range.end < 256; ++p)
                {
                    if (t[p] == '<')
                    {
                        ++d;
                    }
                    else if (t[p] == '>' && --d == 0)
                    {
                        ++p;
                        break;
                    }
                    else if (t[p] == ';')
                    {
                        return;
                    }
                }
                while (p < t.size() && (t[p] == ' ' || t[p] == '	'))
                {
                    ++p;
                }
            }
            if (p >= t.size() || t[p] != '(')
            {
                return;
            }
            auto                     args = detail::call_args(t, p);
            std::vector<std::string> types;
            for (auto const& a : args)
            {
                types.push_back(detail::infer_arg_type(R, a, r.range.start));
            }
            auto picked = detail::pick_overloads(R, funcs, types, false);
            picked.resize(detail::best_count(R, picked, types, false));
            std::vector<SymRef> out;
            for (auto const& s : r.symbols)
            {
                if (s.sym->kind != sk::Kind::Function
                    && s.sym->kind != sk::Kind::Method)
                {
                    out.push_back(s);
                }
            }
            for (auto const& f : picked)
            {
                out.push_back(f);
            }
            r.symbols = std::move(out);
        }

        // `strict`: only symbols the document can actually see (own module /
        // imports) count — used to decide whether an occurrence in another file
        // refers to the symbol (references, rename).
        [[nodiscard]] Target resolve_target(
            detail::Resolver const& R,
            Doc const&              cur,
            std::size_t             off,
            bool                    strict,
            bool                    narrow = true
        ) const
        {
            Target t;
            auto   finish = [&](Target r)
            {
                if (narrow && r.type == Target::Type::Symbols
                    && r.symbols.size() > 1)
                {
                    narrow_overloads(R, cur, r);
                }
                if (strict && r.type == Target::Type::Symbols)
                {
                    std::erase_if(
                        r.symbols,
                        [&](SymRef const& s)
                        {
                            return !R.visible(*s.doc);
                        }
                    );
                    if (r.symbols.empty())
                    {
                        r.type = Target::Type::None;
                    }
                }
                return r;
            };
            if (auto mod = detail::module_name_at(cur.text, off))
            {
                t.type        = Target::Type::Module;
                t.range       = mod->range;
                t.module_name = mod->name;
                return t;
            }
            auto id = detail::ident_at(cur.text, off);
            if (!id)
            {
                return t;
            }
            t.range = id->range;

            // This very token is the declared name of a symbol of this
            // document: it names exactly that symbol.
            for (auto const& s : cur.sk->symbols)
            {
                if (s.kind == sk::Kind::Module || s.kind == sk::Kind::Namespace)
                {
                    continue;
                }
                if (s.name_range.start <= id->range.start
                    && id->range.end <= s.name_range.end)
                {
                    t.type = Target::Type::Symbols;
                    t.symbols.push_back(SymRef{&cur, &s, 0});
                    if (!s.parent.empty())
                    {
                        t.member_of = s.parent;
                    }
                    return finish(std::move(t));
                }
            }

            std::size_t op =
                detail::member_op_before(cur.text, id->range.start);
            if (op != std::string::npos)
            {
                auto chain = detail::chain_before(cur.text, op);
                auto type  = R.chain_type(chain, id->range.start);
                auto ms    = R.members_named(type, id->name);
                if (!ms.empty())
                {
                    t.type      = Target::Type::Symbols;
                    t.symbols   = std::move(ms);
                    t.member_of = type;
                }
                return finish(std::move(t));
            }
            auto q = detail::qualified_at(cur.text, off);
            if (q && q->full != q->leaf)
            {  // `A::b`
                auto syms = R.lookup(q->full, q->leaf);
                if (syms.empty())
                {
                    auto qual = q->full.substr(0, q->full.rfind("::"));
                    auto ms   = R.members_named(qual, q->leaf);
                    syms      = std::move(ms);
                }
                if (!syms.empty())
                {
                    t.type    = Target::Type::Symbols;
                    t.symbols = std::move(syms);
                    t.range   = q->leaf_range;
                }
                return finish(std::move(t));
            }
            if (auto const* l = R.local_at(id->name, off))
            {
                t.type       = Target::Type::Local;
                t.local      = l;
                t.local_type = R.local_type(*l, off);
                return t;
            }
            if (auto rec = R.enclosing_record(off))
            {
                std::vector<SymRef> ms;
                for (auto const& m : R.members_of(*rec))
                {
                    if (m.sym->name == id->name)
                    {
                        ms.push_back(m);
                    }
                }
                if (!ms.empty())
                {
                    t.type      = Target::Type::Symbols;
                    t.symbols   = std::move(ms);
                    t.member_of = rec->sym->qualified;
                    return finish(std::move(t));
                }
            }
            auto syms = R.lookup(id->name, id->name);
            // A bare name outside any class cannot denote a member: prefer
            // namespace-level symbols when there are any.
            if (std::any_of(
                    syms.begin(),
                    syms.end(),
                    [](SymRef const& r)
                    {
                        return r.sym->kind != sk::Kind::Field
                               && r.sym->kind != sk::Kind::Method;
                    }
                ))
            {
                std::erase_if(
                    syms,
                    [](SymRef const& r)
                    {
                        return r.sym->kind == sk::Kind::Field
                               || r.sym->kind == sk::Kind::Method;
                    }
                );
            }
            if (!syms.empty())
            {
                t.type    = Target::Type::Symbols;
                t.symbols = std::move(syms);
            }
            return finish(std::move(t));
        }

        // `narrow`: for overloaded functions follow only the overload(s) under
        // the cursor (references); rename takes them all.
        [[nodiscard]] detail::RefSet collect(
            Doc const&  cur,
            std::size_t off,
            bool        narrow = false
        ) const;

        Workspace                    ws_;
        std::shared_ptr<Index const> idx_;
    };

    inline std::string Navigator::hover(Query const& q) const
    {
        auto null = []
        {
            return json::encode(json::Value(nullptr));
        };
        auto const* cur = cur_doc(q);
        if (!cur)
        {
            return null();
        }
        auto off = cur->lines.to_offset(
            cur->text,
            Position{q.line, q.character},
            q.enc
        );
        if (!off)
        {
            return null();
        }
        auto           t = resolve_target(*cur, *off);
        detail::Labels L{q.russian};

        auto reply = [&](std::string md)
        {
            json::Value res = json::Value::object();
            res.set("contents", detail::markdown(std::move(md)));
            res.set(
                "range",
                detail::range_json(
                    cur->lines.to_range(cur->text, t.range, q.enc)
                )
            );
            return json::encode(res);
        };

        switch (t.type)
        {
            case Target::Type::None:
                return null();
            case Target::Type::Module:
            {
                auto const* d = idx_->doc_for_module(t.module_name);
                if (!d)
                {
                    return null();
                }
                std::string s = std::format(
                    "```cpp\nexport module {};\n```",
                    t.module_name
                );
                if (!d->sk->imports.empty())
                {
                    s += "\n\n" + L.imports() + ": ";
                    std::size_t n = 0;
                    for (auto const& i : d->sk->imports)
                    {
                        if (n++)
                        {
                            s += ", ";
                        }
                        s += std::format("`{}`", i.name);
                        if (n >= 8)
                        {
                            s += "…";
                            break;
                        }
                    }
                }
                s += std::format("\n\n{}: `{}`", L.file(), d->uri);
                for (auto const& sym : d->sk->symbols)
                {
                    if (sym.kind == sk::Kind::Module && !sym.doc.empty())
                    {
                        s += "\n\n" + sym.doc;
                        break;
                    }
                }
                return reply(std::move(s));
            }
            case Target::Type::Local:
            {
                auto const& l = *t.local;
                std::string s = std::format(
                    "```cpp\n{} {}\n```\n{}",
                    t.local_type,
                    l.name,
                    l.is_param ? L.param() : L.local()
                );
                if (t.local_type != l.type)
                {
                    s += std::format(" · {}: `{}`", L.type(), t.local_type);
                }
                return reply(std::move(s));
            }
            case Target::Type::Symbols:
            {
                auto const& first = t.symbols.front();
                auto const& s     = *first.sym;
                std::string md    = std::format(
                    "```cpp\n{}\n```",
                    s.signature.empty() ? s.name : s.signature
                );
                if (!t.member_of.empty() || !s.parent.empty())
                {
                    md += std::format(
                        "\n\n{} `{}`",
                        L.member_of(),
                        s.parent.empty() ? t.member_of : s.parent
                    );
                }
                else
                {
                    md += std::format("\n\n{}: `{}`", L.symbol(), s.qualified);
                }
                auto const& mod = first.doc->sk->module_name;
                if (!mod.empty())
                {
                    md += std::format(" · {}: `{}`", L.module(), mod);
                }
                if (t.symbols.size() > 1)
                {
                    md += std::format("\n\n(+{})", t.symbols.size() - 1);
                }
                std::string doc = s.doc;
                for (auto const& other : t.symbols)
                {
                    if (doc.empty())
                    {
                        doc = other.sym->doc;
                    }
                }
                if (!doc.empty())
                {
                    md += "\n\n" + doc;
                }
                return reply(std::move(md));
            }
        }
        return null();
    }

    inline std::string Navigator::definition(Query const& q) const
    {
        json::Value locs = json::Value::array();
        auto const* cur  = cur_doc(q);
        if (!cur)
        {
            return json::encode(locs);
        }
        auto off = cur->lines.to_offset(
            cur->text,
            Position{q.line, q.character},
            q.enc
        );
        if (!off)
        {
            return json::encode(locs);
        }
        auto t = resolve_target(*cur, *off);
        switch (t.type)
        {
            case Target::Type::None:
                break;
            case Target::Type::Module:
                if (auto const* d = idx_->doc_for_module(t.module_name))
                {
                    ByteRange r{0, 0};
                    for (auto const& s : d->sk->symbols)
                    {
                        if (s.kind == sk::Kind::Module)
                        {
                            r = s.name_range;
                            break;
                        }
                    }
                    locs.push_back(detail::location(*d, r, q.enc));
                }
                break;
            case Target::Type::Local:
                locs.push_back(
                    detail::location(*cur, t.local->name_range, q.enc)
                );
                break;
            case Target::Type::Symbols:
                for (auto const& r : t.symbols)
                {
                    locs.push_back(
                        detail::location(*r.doc, r.sym->name_range, q.enc)
                    );
                }
                break;
        }
        return json::encode(locs);
    }

    // ── Completion ───────────────────────────────────────────────────────────

    namespace detail
    {

        struct Item
        {
            std::string label, detail, doc_md, insert, filter;
            int         kind = 6;
            int group = 3;  // 0 local, 1 same file / member, 2 visible, 3 needs
                            // import, 4 keyword
            std::string import_module;
        };

        [[nodiscard]] inline int completion_kind(sk::Kind k)
        {
            switch (k)
            {
                case sk::Kind::Module:
                case sk::Kind::Namespace:
                    return 9;
                case sk::Kind::Class:
                    return 7;
                case sk::Kind::Struct:
                case sk::Kind::Union:
                    return 22;
                case sk::Kind::Enum:
                    return 13;
                case sk::Kind::EnumValue:
                    return 20;
                case sk::Kind::Concept:
                    return 7;
                case sk::Kind::Function:
                    return 3;
                case sk::Kind::Method:
                    return 2;
                case sk::Kind::Field:
                    return 5;
                case sk::Kind::Alias:
                    return 25;
                default:
                    return 6;
            }
        }

        [[nodiscard]] inline bool ci_starts_with(
            std::string_view s,
            std::string_view p
        )
        {
            if (p.size() > s.size())
            {
                return false;
            }
            for (std::size_t i = 0; i < p.size(); ++i)
            {
                if (std::tolower(static_cast<unsigned char>(s[i]))
                    != std::tolower(static_cast<unsigned char>(p[i])))
                {
                    return false;
                }
            }
            return true;
        }

    }  // namespace detail

    inline std::string Navigator::completion(Query const& q) const
    {
        using detail::Item;
        auto empty = []
        {
            json::Value l = json::Value::object();
            l.set("isIncomplete", false);
            l.set("items", json::Value::array());
            return json::encode(l);
        };
        auto const* cur = cur_doc(q);
        if (!cur)
        {
            return empty();
        }
        auto off = cur->lines.to_offset(
            cur->text,
            Position{q.line, q.character},
            q.enc
        );
        if (!off)
        {
            return empty();
        }
        detail::Labels   L{q.russian};
        detail::Resolver R(*idx_, *cur);

        std::size_t ls = *off;
        while (ls > 0 && cur->text[ls - 1] != '\n')
        {
            --ls;
        }
        std::string_view prefix_line(cur->text.data() + ls, *off - ls);

        std::vector<Item>               items;
        std::unordered_set<std::string> direct_imports;
        for (auto const& i : cur->sk->imports)
        {
            direct_imports.insert(i.name);
        }

        auto symbol_doc = [&](SymRef const& r)
        {
            auto const& s  = *r.sym;
            std::string md = std::format(
                "```cpp\n{}\n```",
                s.signature.empty() ? s.name : s.signature
            );
            if (!s.parent.empty())
            {
                md += std::format("\n{} `{}`", L.member_of(), s.parent);
            }
            auto const& mod = r.doc->sk->module_name;
            if (!mod.empty())
            {
                md += std::format("\n{}: `{}`", L.module(), mod);
            }
            if (!s.doc.empty())
            {
                md += "\n\n" + s.doc;
            }
            return md;
        };
        auto symbol_item = [&](SymRef const& r, int group_override = -1)
        {
            Item        i;
            auto const& s = *r.sym;
            i.label       = s.name;
            i.kind        = detail::completion_kind(s.kind);
            i.detail =
                s.kind == sk::Kind::Method || s.kind == sk::Kind::Function
                    ? std::format(
                          "({}) -> {}",
                          s.params,
                          s.type.empty() ? "void" : s.type
                      )
                    : (s.type.empty() ? s.signature : s.type);
            i.doc_md        = symbol_doc(r);
            int rk          = R.rank_of(*r.doc);
            i.group         = group_override >= 0 ? group_override
                                                  : (rk == 0   ? 1
                                                     : rk == 1 ? 2
                                                               : 3);
            auto const& mod = r.doc->sk->module_name;
            if (rk == 2 && s.exported && !mod.empty()
                && mod != cur->sk->module_name)
            {
                i.import_module = mod;
            }
            return i;
        };

        auto finish = [&](std::string_view ident_prefix, bool allow_import)
        {
            std::unordered_set<std::string> seen;
            std::vector<Item>               out;
            for (auto& it : items)
            {
                if (!ident_prefix.empty()
                    && !detail::ci_starts_with(it.label, ident_prefix))
                {
                    continue;
                }
                if (!seen.insert(
                             std::format(
                                 "{}/{}/{}",
                                 it.kind,
                                 it.label,
                                 it.detail
                             )
                    )
                         .second)
                {
                    continue;
                }
                out.push_back(std::move(it));
            }
            auto match = [&](Item const& i)
            {
                return !ident_prefix.empty()
                               && i.label.starts_with(ident_prefix)
                           ? 0
                           : 1;
            };
            std::stable_sort(
                out.begin(),
                out.end(),
                [&](Item const& a, Item const& b)
                {
                    if (a.group != b.group)
                    {
                        return a.group < b.group;
                    }
                    if (match(a) != match(b))
                    {
                        return match(a) < match(b);
                    }
                    return a.label < b.label;
                }
            );
            constexpr std::size_t kMax      = 200;
            bool                  truncated = out.size() > kMax;
            if (truncated)
            {
                out.resize(kMax);
            }

            // import insertion point: after the last import, else after the
            // module declaration
            std::size_t      ins_off = 0, p = 0;
            std::string_view t            = cur->text;
            std::size_t      after_import = 0, after_module = 0;
            while (p < t.size())
            {
                std::size_t nl = t.find('\n', p);
                std::size_t next =
                    nl == std::string_view::npos ? t.size() : nl + 1;
                auto line = detail::trim_left(t.substr(p, next - p));
                if (line.starts_with("import ")
                    || line.starts_with("export import "))
                {
                    after_import = next;
                }
                else if (
                    (line.starts_with("module ")
                     && !line.starts_with("module :"))
                    || line.starts_with("export module ")
                )
                {
                    after_module = next;
                }
                p = next;
            }
            ins_off      = after_import ? after_import : after_module;
            auto ins_pos = cur->lines.to_position(cur->text, ins_off, q.enc);

            json::Value arr = json::Value::array();
            for (std::size_t n = 0; n < out.size(); ++n)
            {
                auto&       i = out[n];
                json::Value o = json::Value::object();
                o.set("label", i.label);
                o.set("kind", i.kind);
                o.set("detail", i.detail);
                o.set("insertText", i.insert.empty() ? i.label : i.insert);
                if (!i.filter.empty())
                {
                    o.set("filterText", i.filter);
                }
                o.set(
                    "sortText",
                    std::format("{}{}{:04}", i.group, match(i), n)
                );
                std::string md = i.doc_md;
                if (allow_import && q.auto_import && !i.import_module.empty())
                {
                    md += std::format(
                        "\n\n_{} `import {};`_",
                        L.auto_import(),
                        i.import_module
                    );
                    json::Value edit = json::Value::object();
                    text::Range r{ins_pos, ins_pos};
                    edit.set("range", detail::range_json(r));
                    edit.set(
                        "newText",
                        std::format("import {};\n", i.import_module)
                    );
                    json::Value edits = json::Value::array();
                    edits.push_back(std::move(edit));
                    o.set("additionalTextEdits", std::move(edits));
                }
                if (!md.empty())
                {
                    o.set("documentation", detail::markdown(std::move(md)));
                }
                arr.push_back(std::move(o));
            }
            json::Value list = json::Value::object();
            list.set("isIncomplete", truncated);
            list.set("items", std::move(arr));
            return json::encode(list);
        };

        // Context 1: `import <prefix>`
        auto trimmed = detail::trim_left(prefix_line);
        if (trimmed.starts_with("import ")
            || trimmed.starts_with("export import "))
        {
            std::size_t sp = trimmed.rfind(' ');
            std::string mod_prefix =
                sp == std::string::npos ? "" : trimmed.substr(sp + 1);
            std::size_t dot   = mod_prefix.rfind('.');
            std::size_t strip = dot == std::string::npos ? 0 : dot + 1;
            for (auto const& [name, key] : idx_->module_to_doc)
            {
                if (!name.starts_with(mod_prefix)
                    || name == cur->sk->module_name)
                {
                    continue;
                }
                Item i;
                i.label  = name;
                i.kind   = 9;
                i.detail = "module";
                i.insert = i.filter = name.substr(strip);
                i.doc_md            = std::format("`export module {};`", name);
                i.group             = direct_imports.contains(name) ? 2 : 1;
                items.push_back(std::move(i));
            }
            return finish("", false);
        }

        std::size_t leaf_start = prefix_line.size();
        while (leaf_start > 0
               && detail::is_ident_char(prefix_line[leaf_start - 1]))
        {
            --leaf_start;
        }
        std::string_view ident_prefix = prefix_line.substr(leaf_start);

        // Context 2: member access — never falls through to globals.
        if (auto op = detail::member_op_before(prefix_line, leaf_start);
            op != std::string::npos)
        {
            auto chain = detail::chain_before(prefix_line, op);
            auto type  = R.chain_type(chain, *off);
            if (auto t = R.resolve_type(type))
            {
                for (auto const& m : R.members_of(*t))
                {
                    auto const& s = *m.sym;
                    if (!s.is_public && !R.enclosing_record(*off))
                    {
                        continue;
                    }
                    if (s.kind == sk::Kind::EnumValue || s.name == t->sym->name
                        || s.name.starts_with("~"))
                    {
                        continue;
                    }
                    if (s.kind != sk::Kind::Method && s.kind != sk::Kind::Field
                        && s.kind != sk::Kind::Variable)
                    {
                        continue;
                    }
                    items.push_back(symbol_item(m, 1));
                }
            }
            return finish(ident_prefix, false);
        }

        // Context 3: `scope::` — enum values, static members, namespace
        // children.
        if (leaf_start >= 2 && prefix_line[leaf_start - 1] == ':'
            && prefix_line[leaf_start - 2] == ':')
        {
            std::size_t ne = leaf_start - 2, ns = ne;
            while (ns > 0
                   && (detail::is_ident_char(prefix_line[ns - 1])
                       || prefix_line[ns - 1] == ':'))
            {
                --ns;
            }
            std::string scope(prefix_line.substr(ns, ne - ns));
            std::string scope_prefix = scope + "::";
            // type scope
            std::string leaf = scope.substr(
                scope.rfind("::") == std::string::npos ? 0
                                                       : scope.rfind("::") + 2
            );
            if (auto t = R.resolve_type(scope))
            {
                for (auto const& m : R.members_of(*t))
                {
                    if (m.sym->is_static || m.sym->kind == sk::Kind::EnumValue
                        || m.sym->kind == sk::Kind::Alias
                        || sk::is_type_kind(m.sym->kind))
                    {
                        items.push_back(symbol_item(m, 1));
                    }
                }
            }
            // namespace scope: direct children + child namespaces
            std::unordered_set<std::string> child_ns;
            for (auto const& [name, refs] : idx_->by_name)
            {
                for (auto const& r : refs)
                {
                    auto const& s = *r.sym;
                    if (s.kind == sk::Kind::Module)
                    {
                        continue;
                    }
                    if (s.parent == scope && s.kind != sk::Kind::Method
                        && s.kind != sk::Kind::Field)
                    {
                        if (s.kind == sk::Kind::Namespace)
                        {
                            child_ns.insert(s.name);
                            continue;
                        }
                        items.push_back(symbol_item(r));
                    }
                }
            }
            for (auto const& n : child_ns)
            {
                Item i;
                i.label  = n;
                i.kind   = 9;
                i.detail = "namespace " + scope_prefix + n;
                i.group  = 2;
                items.push_back(std::move(i));
            }
            return finish(ident_prefix, true);
        }

        // Context 4: locals, members of the enclosing class, symbols, root
        // namespaces, keywords.
        for (auto const& l : cur->sk->locals)
        {
            if (*off < l.scope_begin || *off >= l.scope_end)
            {
                continue;
            }
            Item i;
            i.label  = l.name;
            i.kind   = 6;
            i.detail = R.local_type(l, *off);
            i.group  = 0;
            i.doc_md = std::format(
                "```cpp\n{} {}\n```\n{}",
                i.detail,
                l.name,
                l.is_param ? L.param() : L.local()
            );
            items.push_back(std::move(i));
        }
        if (auto rec = R.enclosing_record(*off))
        {
            for (auto const& m : R.members_of(*rec))
            {
                if (m.sym->kind == sk::Kind::Method
                    || m.sym->kind == sk::Kind::Field
                    || m.sym->kind == sk::Kind::EnumValue)
                {
                    items.push_back(symbol_item(m, 0));
                }
            }
        }
        std::unordered_set<std::string> root_ns_seen;
        for (auto const& [name, refs] : idx_->by_name)
        {
            for (auto const& r : refs)
            {
                auto const& s = *r.sym;
                if (s.kind == sk::Kind::Module)
                {
                    continue;
                }
                bool top = s.parent.empty();
                bool enum_unscoped =
                    s.kind == sk::Kind::EnumValue
                    && s.parent.find("::") == std::string::npos;
                if (!top && !enum_unscoped)
                {
                    // namespace members are reachable only through their root
                    // namespace (offered below)
                    auto root = s.qualified.substr(0, s.qualified.find("::"));
                    if (idx_->by_qualified.contains(root)
                        && root_ns_seen.insert(root).second)
                    {
                        auto ns_ref = idx_->by_qualified.at(root).front();
                        if (ns_ref.sym->kind == sk::Kind::Namespace)
                        {
                            Item i;
                            i.label  = root;
                            i.kind   = 9;
                            i.detail = "namespace " + root;
                            i.group  = R.visible(*ns_ref.doc) ? 2 : 3;
                            items.push_back(std::move(i));
                        }
                    }
                    continue;
                }
                if (s.kind == sk::Kind::Namespace)
                {
                    if (root_ns_seen.insert(s.name).second)
                    {
                        Item i   = symbol_item(r);
                        i.detail = "namespace " + s.name;
                        items.push_back(std::move(i));
                    }
                    continue;
                }
                items.push_back(symbol_item(r));
            }
        }
        for (std::string_view kw :
             {"import",
              "export",
              "module",
              "namespace",
              "constexpr",
              "consteval",
              "concept",
              "requires",
              "struct",
              "class",
              "enum",
              "auto",
              "return",
              "co_await",
              "co_return",
              "co_yield",
              "contract_assert",
              "pre",
              "post"})
        {
            Item i;
            i.label  = std::string(kw);
            i.kind   = 14;
            i.detail = "keyword";
            i.group  = 4;
            items.push_back(std::move(i));
        }
        return finish(ident_prefix, true);
    }

    // ── signatureHelp, references, rename (§11.4) ────────────────────────────

    namespace detail
    {

        [[nodiscard]] inline std::size_t utf16_units(std::string_view s)
        {
            std::size_t n = 0;
            for (unsigned char c : s)
            {
                if ((c & 0xC0) == 0x80)
                {
                    continue;  // continuation byte
                }
                n += c >= 0xF0 ? 2 : 1;
            }
            return n;
        }

        struct Call
        {
            std::size_t   open   = 0;
            std::uint32_t active = 0;
        };

        [[nodiscard]] inline bool is_space(char c) noexcept
        {
            return c == ' ' || c == '\t' || c == '\n' || c == '\r';
        }

        // Identifier that ends right before `p` (skipping blanks): its
        // [begin,end).
        [[nodiscard]] inline std::optional<ByteRange> ident_before(
            std::string_view t,
            std::size_t      p
        )
        {
            while (p > 0 && is_space(t[p - 1]))
            {
                --p;
            }
            std::size_t e = p, s = p;
            while (s > 0 && is_ident_char(t[s - 1]))
            {
                --s;
            }
            if (s == e || std::isdigit(static_cast<unsigned char>(t[s])))
            {
                return std::nullopt;
            }
            return ByteRange{s, e};
        }

        // Innermost call whose argument list contains `off`. Scans forward from
        // `from` (start of the enclosing function) tracking brackets, so
        // strings/comments/nested calls are handled; none when `off` is inside
        // a literal.
        [[nodiscard]] inline std::optional<Call> call_at(
            std::string_view t,
            std::size_t      from,
            std::size_t      off
        )
        {
            struct Frame
            {
                char          open;
                std::size_t   pos;
                std::uint32_t commas;
                bool          for_header;
            };

            std::vector<Frame> st;
            off           = std::min(off, t.size());
            std::size_t i = from;
            while (i < off)
            {
                char c = t[i];
                if (c == '/' && i + 1 < t.size() && t[i + 1] == '/')
                {
                    auto e = t.find('\n', i);
                    if (e == std::string_view::npos || e >= off)
                    {
                        return std::nullopt;
                    }
                    i = e + 1;
                    continue;
                }
                if (c == '/' && i + 1 < t.size() && t[i + 1] == '*')
                {
                    auto e = t.find("*/", i + 2);
                    if (e == std::string_view::npos || e + 2 > off)
                    {
                        return std::nullopt;
                    }
                    i = e + 2;
                    continue;
                }
                if (c == '"' && i > 0 && t[i - 1] == 'R')
                {  // raw string literal R"delim( ... )delim"
                    std::size_t d = i + 1;
                    while (d < t.size() && t[d] != '(' && d - i <= 17)
                    {
                        ++d;
                    }
                    if (d < t.size() && t[d] == '(')
                    {
                        std::string close =
                            ")" + std::string(t.substr(i + 1, d - i - 1))
                            + "\"";
                        auto e = t.find(close, d + 1);
                        if (e == std::string_view::npos
                            || e + close.size() > off)
                        {
                            return std::nullopt;
                        }
                        i = e + close.size();
                        continue;
                    }
                }
                if (c == '"'
                    || (c == '\'' && !(i > 0 && is_ident_char(t[i - 1]))))
                {
                    char q = c;
                    ++i;
                    while (i < off && t[i] != q)
                    {
                        if (t[i] == '\\')
                        {
                            ++i;
                        }
                        else if (t[i] == '\n' && q == '"')
                        {
                            break;
                        }
                        ++i;
                    }
                    if (i >= off)
                    {
                        return std::nullopt;  // cursor inside the literal
                    }
                    if (t[i] == q)
                    {
                        ++i;
                    }
                    continue;
                }
                if (c == '(' || c == '[' || c == '{')
                {
                    bool fh = false;
                    if (c == '(')
                    {
                        auto id = ident_before(t, i);
                        fh      = id
                                  && t.substr(id->start, id->end - id->start)
                                         == "for";
                    }
                    st.push_back({c, i, 0, fh});
                }
                else if (c == ')' || c == ']' || c == '}')
                {
                    if (!st.empty())
                    {
                        st.pop_back();
                    }
                }
                else if (c == ',')
                {
                    if (!st.empty() && st.back().open == '(')
                    {
                        ++st.back().commas;
                    }
                }
                else if (c == ';')
                {
                    while (!st.empty() && st.back().open != '{'
                           && !st.back().for_header)
                    {
                        st.pop_back();
                    }
                }
                ++i;
            }
            static constexpr std::array<std::string_view, 13> kNotCalls = {
                "if",
                "for",
                "while",
                "switch",
                "catch",
                "sizeof",
                "alignof",
                "alignas",
                "decltype",
                "noexcept",
                "typeid",
                "static_assert",
                "return"
            };
            static constexpr std::array<std::string_view, 8> kBlockPrev = {
                "else",
                "do",
                "try",
                "mutable",
                "noexcept",
                "const",
                "override",
                "final"
            };
            for (std::size_t k = st.size(); k-- > 0;)
            {
                auto const& f = st[k];
                if (f.open == '[')
                {
                    continue;
                }
                if (f.open == '{')
                {  // a statement/lambda body ends the search; a braced
                   // initializer lets it continue
                    std::size_t p = f.pos;
                    while (p > 0 && is_space(t[p - 1]))
                    {
                        --p;
                    }
                    if (p == 0)
                    {
                        return std::nullopt;
                    }
                    char pc = t[p - 1];
                    if (pc == ')' || pc == ']' || pc == ';' || pc == '{'
                        || pc == '}')
                    {
                        return std::nullopt;
                    }
                    if (auto id = ident_before(t, f.pos))
                    {
                        auto w = t.substr(id->start, id->end - id->start);
                        if (std::find(kBlockPrev.begin(), kBlockPrev.end(), w)
                            != kBlockPrev.end())
                        {
                            return std::nullopt;
                        }
                    }
                    continue;
                }
                auto id = ident_before(t, f.pos);
                if (!id)
                {
                    continue;  // grouping parenthesis
                }
                auto w = t.substr(id->start, id->end - id->start);
                if (std::find(kNotCalls.begin(), kNotCalls.end(), w)
                    != kNotCalls.end())
                {
                    continue;
                }
                return Call{f.pos, f.commas};
            }
            return std::nullopt;
        }

        // Start of the callee name in front of the `(` at `open` (skips
        // template arguments: `f<int>(`).
        [[nodiscard]] inline std::optional<std::size_t> callee_before(
            std::string_view t,
            std::size_t      open
        )
        {
            std::size_t p = open;
            while (p > 0 && is_space(t[p - 1]))
            {
                --p;
            }
            if (p > 0 && t[p - 1] == '>')
            {
                if (p >= 2 && t[p - 2] == '-')
                {
                    return std::nullopt;
                }
                int         d      = 0;
                std::size_t q      = p;
                bool        closed = false;
                while (q > 0 && p - q < 256)
                {
                    char ch = t[q - 1];
                    if (ch == '>')
                    {
                        ++d;
                    }
                    else if (ch == '<')
                    {
                        if (--d == 0)
                        {
                            --q;
                            closed = true;
                            break;
                        }
                    }
                    else if (ch == ';' || ch == '{' || ch == '}')
                    {
                        return std::nullopt;
                    }
                    --q;
                }
                if (!closed)
                {
                    return std::nullopt;
                }
                p = q;
            }
            auto id = ident_before(t, p);
            if (!id)
            {
                return std::nullopt;
            }
            return id->start;
        }

        [[nodiscard]] inline bool plain_use(
            std::string_view t,
            std::size_t      start
        )
        {
            if (member_op_before(t, start) != std::string::npos)
            {
                return false;
            }
            std::size_t p = start;
            while (p > 0 && (t[p - 1] == ' ' || t[p - 1] == '\t'))
            {
                --p;
            }
            return !(p >= 2 && t[p - 1] == ':' && t[p - 2] == ':');
        }

        [[nodiscard]] inline bool under_root(
            std::string const& key,
            std::string const& root_key
        )
        {
            if (root_key.empty() || !key.starts_with(root_key))
            {
                return false;
            }
            if (key.size() == root_key.size())
            {
                return true;
            }
            char last = root_key.back(), next = key[root_key.size()];
            return last == '/' || last == '\\' || next == '/' || next == '\\';
        }

        // A document may be edited when it is open, or under a project root and
        // not under a read-only one.
        [[nodiscard]] inline bool editable(Doc const& d, Query const& q)
        {
            for (auto const& r : q.readonly_roots)
            {
                if (under_root(d.key, pal::path_key(r)))
                {
                    return false;
                }
            }
            if (d.overlay)
            {
                return true;
            }
            for (auto const& r : q.roots)
            {
                if (under_root(d.key, pal::path_key(r)))
                {
                    return true;
                }
            }
            return false;
        }

        [[nodiscard]] inline std::string leaf_of(std::string const& qualified)
        {
            auto p = qualified.rfind("::");
            return p == std::string::npos ? qualified : qualified.substr(p + 2);
        }

        [[nodiscard]] inline std::string display_path(Doc const& d)
        {
            if (auto p = pal::uri_to_path(d.uri))
            {
                return *p;
            }
            return d.uri;
        }

        // Is `o` the name of a parameter in a function declaration's parameter
        // list (`int x` in `void f(int x);`)? Such a token is not a use of any
        // namespace/class member that happens to be called `x`.
        [[nodiscard]] inline bool is_param_name_token(Doc const& d, ByteRange o)
        {
            std::string_view t = d.text;
            for (auto const& s : d.sk->symbols)
            {
                if (s.kind != sk::Kind::Function && s.kind != sk::Kind::Method)
                {
                    continue;
                }
                if (!(s.name_range.end <= o.start && o.end <= s.full_range.end))
                {
                    continue;
                }
                auto open = t.find('(', s.name_range.end);
                if (open == std::string_view::npos || open >= o.start)
                {
                    continue;
                }
                int         depth   = 0;
                std::size_t close   = std::string_view::npos;
                std::size_t piece_b = open + 1,
                            piece_e = std::string_view::npos;
                for (std::size_t i = open; i < t.size(); ++i)
                {
                    char c = t[i];
                    if (c == '(' || c == '[' || c == '{' || c == '<')
                    {
                        ++depth;
                    }
                    else if (
                        c == ')' || c == ']' || c == '}'
                        || (c == '>' && !(i > 0 && t[i - 1] == '-'))
                    )
                    {
                        if (--depth == 0 && c == ')')
                        {
                            close = i;
                            if (piece_e == std::string_view::npos)
                            {
                                piece_e = i;
                            }
                            break;
                        }
                    }
                    else if (c == ',' && depth == 1)
                    {
                        if (o.start > i)
                        {
                            piece_b = i + 1;
                        }
                        else if (piece_e == std::string_view::npos)
                        {
                            piece_e = i;
                        }
                    }
                    else if (c == ';')
                    {
                        break;
                    }
                }
                if (close == std::string_view::npos || o.start > close
                    || piece_e == std::string_view::npos)
                {
                    continue;
                }
                // cut at a default argument
                std::size_t ce = piece_e;
                int         d2 = 0;
                for (std::size_t i = piece_b; i < piece_e; ++i)
                {
                    char c = t[i];
                    if (c == '(' || c == '[' || c == '{' || c == '<')
                    {
                        ++d2;
                    }
                    else if (c == ')' || c == ']' || c == '}' || c == '>')
                    {
                        if (d2 > 0)
                        {
                            --d2;
                        }
                    }
                    else if (c == '=' && d2 == 0)
                    {
                        ce = i;
                        break;
                    }
                }
                while (ce > piece_b && is_space(t[ce - 1]))
                {
                    --ce;
                }
                if (ce > piece_b && t[ce - 1] == ']')
                {  // array declarator `x[3]`
                    while (ce > piece_b && t[ce - 1] != '[')
                    {
                        --ce;
                    }
                    if (ce > piece_b)
                    {
                        --ce;
                    }
                    while (ce > piece_b && is_space(t[ce - 1]))
                    {
                        --ce;
                    }
                }
                std::size_t be = ce, bs = ce;
                while (bs > piece_b && is_ident_char(t[bs - 1]))
                {
                    --bs;
                }
                if (bs == be || bs != o.start || be != o.end)
                {
                    continue;
                }
                // a type must precede the name (`Point` alone in `f(Point)` is
                // a type, not a name)
                std::size_t q = bs;
                while (q > piece_b && is_space(t[q - 1]))
                {
                    --q;
                }
                if (q > piece_b)
                {
                    return true;
                }
            }
            return false;
        }

        // Whole-word occurrences of `name` inside the comment block that
        // directly precedes a declaration.
        inline void doc_comment_sites(
            Doc const&         d,
            std::size_t        decl_start,
            std::string const& name,
            std::vector<Site>& out
        )
        {
            std::string_view t   = d.text;
            std::size_t      end = decl_start, begin = decl_start;
            // walk up over `//` lines and one `/* */` block that touch the
            // declaration
            for (;;)
            {
                std::size_t p        = begin;
                int         newlines = 0;
                while (p > 0
                       && (t[p - 1] == ' ' || t[p - 1] == '\t'
                           || t[p - 1] == '\r' || t[p - 1] == '\n'))
                {
                    if (t[p - 1] == '\n')
                    {
                        ++newlines;
                    }
                    --p;
                }
                if (newlines > 1 || p == 0)
                {
                    break;
                }
                if (p >= 2 && t[p - 1] == '/' && t[p - 2] == '*')
                {
                    auto o = t.rfind("/*", p - 2);
                    if (o == std::string_view::npos)
                    {
                        break;
                    }
                    begin = o;
                    continue;
                }
                std::size_t ls = t.rfind('\n', p - 1);
                ls             = ls == std::string_view::npos ? 0 : ls + 1;
                std::size_t k  = ls;
                while (k < p && (t[k] == ' ' || t[k] == '\t'))
                {
                    ++k;
                }
                if (k + 1 < p + 0 && t[k] == '/' && t[k + 1] == '/')
                {
                    begin = ls;
                    continue;
                }
                break;
            }
            if (begin == end)
            {
                return;
            }
            for (std::size_t i = begin; i + name.size() <= end;)
            {
                auto f = t.find(name, i);
                if (f == std::string_view::npos || f + name.size() > end)
                {
                    break;
                }
                bool left  = f == 0 || !is_ident_char(t[f - 1]);
                bool right = f + name.size() >= t.size()
                             || !is_ident_char(t[f + name.size()]);
                if (left && right)
                {
                    out.push_back(
                        {&d, ByteRange{f, f + name.size()}, false, true}
                    );
                }
                i = f + name.size();
            }
        }

        [[nodiscard]] inline std::string workspace_edit(
            std::vector<Site> const& sites,
            std::string const&       new_text,
            Query const&             q,
            bool                     ru
        )
        {
            constexpr char          kUnopened[] = "cppls.unopened",
                                    kComments[] = "cppls.comments";
            std::vector<Doc const*> order;
            std::unordered_map<Doc const*, std::vector<Site const*>> by_doc;
            for (auto const& s : sites)
            {
                auto& v = by_doc[s.doc];
                if (v.empty())
                {
                    order.push_back(s.doc);
                }
                v.push_back(&s);
            }
            bool used_unopened = false, used_comments = false;
            auto edits_for = [&](Doc const& d)
            {
                json::Value arr = json::Value::array();
                for (auto const* s : by_doc[&d])
                {
                    json::Value e = json::Value::object();
                    e.set(
                        "range",
                        range_json(d.lines.to_range(d.text, s->range, q.enc))
                    );
                    e.set("newText", new_text);
                    if (q.edit_document_changes && q.edit_annotations)
                    {
                        if (s->comment)
                        {
                            e.set("annotationId", kComments);
                            used_comments = true;
                        }
                        else if (!d.overlay)
                        {
                            e.set("annotationId", kUnopened);
                            used_unopened = true;
                        }
                    }
                    arr.push_back(std::move(e));
                }
                return arr;
            };
            json::Value edit = json::Value::object();
            if (q.edit_document_changes)
            {
                json::Value changes = json::Value::array();
                for (auto const* d : order)
                {
                    json::Value tdoc = json::Value::object();
                    tdoc.set("uri", d->uri);
                    tdoc.set(
                        "version",
                        d->overlay ? json::Value(d->version)
                                   : json::Value(nullptr)
                    );
                    json::Value dc = json::Value::object();
                    dc.set("textDocument", std::move(tdoc));
                    dc.set("edits", edits_for(*d));
                    changes.push_back(std::move(dc));
                }
                edit.set("documentChanges", std::move(changes));
                if (used_unopened || used_comments)
                {
                    json::Value all = json::Value::object();
                    auto ann = [&](char const* label_ru, char const* label_en)
                    {
                        json::Value a = json::Value::object();
                        a.set("label", ru ? label_ru : label_en);
                        a.set("needsConfirmation", true);
                        return a;
                    };
                    if (used_unopened)
                    {
                        all.set(
                            kUnopened,
                            ann("Файлы, не открытые в редакторе",
                                "Files not open in the editor")
                        );
                    }
                    if (used_comments)
                    {
                        all.set(
                            kComments,
                            ann("Упоминания в комментариях документации",
                                "Mentions in documentation comments")
                        );
                    }
                    edit.set("changeAnnotations", std::move(all));
                }
            }
            else
            {
                json::Value changes = json::Value::object();
                for (auto const* d : order)
                {
                    changes.set(d->uri, edits_for(*d));
                }
                edit.set("changes", std::move(changes));
            }
            return json::encode(edit);
        }

        // `a.b.c` — every segment a plain identifier.
        [[nodiscard]] inline bool is_module_name(std::string const& n)
        {
            if (n.empty())
            {
                return false;
            }
            std::size_t b = 0;
            for (;;)
            {
                auto e = n.find('.', b);
                if (!sk::is_identifier(
                        std::string_view(n).substr(
                            b,
                            e == std::string::npos ? std::string::npos : e - b
                        )
                    ))
                {
                    return false;
                }
                if (e == std::string::npos)
                {
                    return true;
                }
                b = e + 1;
            }
        }

    }  // namespace detail

    inline std::string Navigator::signature_help(Query const& q) const
    {
        auto null = []
        {
            return json::encode(json::Value(nullptr));
        };
        auto const* cur = cur_doc(q);
        if (!cur)
        {
            return null();
        }
        auto off = cur->lines.to_offset(
            cur->text,
            Position{q.line, q.character},
            q.enc
        );
        if (!off)
        {
            return null();
        }
        detail::Resolver R(*idx_, *cur);

        std::size_t from = 0;
        if (auto const* f = R.enclosing_function(*off))
        {
            from = f->full_range.start;
        }
        auto call = detail::call_at(cur->text, from, *off);
        if (!call)
        {
            return null();
        }
        auto callee = detail::callee_before(cur->text, call->open);
        if (!callee)
        {
            return null();
        }
        auto t = resolve_target(
            R,
            *cur,
            *callee,
            false,
            /*narrow=*/false
        );  // every overload is listed; the scorer picks the active one

        std::vector<SymRef> cands;
        auto                add = [&](SymRef const& r)
        {
            if (std::none_of(
                    cands.begin(),
                    cands.end(),
                    [&](SymRef const& c)
                    {
                        return c.sym == r.sym;
                    }
                ))
            {
                cands.push_back(r);
            }
        };
        auto add_ctors = [&](std::string const& type)
        {
            if (auto rec = R.resolve_type(type))
            {
                for (auto const& m : R.members_of_direct(*rec))
                {
                    if (m.sym->kind == sk::Kind::Method
                        && m.sym->name == rec->sym->name)
                    {
                        add(m);
                    }
                }
            }
        };
        if (t.type == Target::Type::Symbols)
        {
            if (t.symbols.size() == 1 && t.symbols[0].doc == cur
                && t.symbols[0].sym->name_range.start <= *callee
                && *callee < t.symbols[0].sym->name_range.end)
            {
                return null();  // the parameter list of a declaration, not a
                                // call
            }
            for (auto const& r : t.symbols)
            {
                auto k = r.sym->kind;
                if (k == sk::Kind::Function || k == sk::Kind::Method)
                {
                    add(r);
                }
                else if (sk::is_type_kind(k))
                {
                    add_ctors(r.sym->qualified);
                }
            }
        }
        else if (t.type == Target::Type::Local)
        {
            add_ctors(t.local_type);  // `Widget w(1, |`
        }
        if (cands.empty())
        {
            return null();
        }

        json::Value                     sigs = json::Value::array();
        std::vector<std::size_t>        counts;
        std::vector<bool>               variadic;
        std::vector<SymRef>             kept;
        std::unordered_set<std::string> seen;
        for (auto const& r : cands)
        {
            auto const& s      = *r.sym;
            std::string label  = s.signature.empty()
                                     ? s.name + "(" + s.params + ")"
                                     : s.signature;
            auto        pieces = detail::split_params(s.params);
            std::size_t base   = std::string::npos;
            if (!pieces.empty())
            {
                if (auto np = label.find(s.name); np != std::string::npos)
                {
                    base = label.find(s.params, np);
                }
                if (base == std::string::npos)
                {
                    label = (s.type.empty() ? std::string{} : s.type + " ")
                            + s.name + "(" + s.params + ")";
                    base  = label.find('(') + 1;
                }
            }
            if (!seen.insert(label).second)
            {
                continue;
            }
            json::Value params = json::Value::array();
            for (auto [pb, pe] : pieces)
            {
                json::Value p    = json::Value::object();
                json::Value span = json::Value::array();
                span.push_back(
                    static_cast<std::int64_t>(detail::utf16_units(
                        std::string_view(label).substr(0, base + pb)
                    ))
                );
                span.push_back(
                    static_cast<std::int64_t>(detail::utf16_units(
                        std::string_view(label).substr(0, base + pe)
                    ))
                );
                p.set("label", std::move(span));
                params.push_back(std::move(p));
            }
            json::Value sig = json::Value::object();
            sig.set("label", label);
            if (!s.doc.empty())
            {
                sig.set("documentation", detail::markdown(s.doc));
            }
            sig.set("parameters", std::move(params));
            sigs.push_back(std::move(sig));
            counts.push_back(pieces.size());
            kept.push_back(r);
            variadic.push_back(s.params.find("...") != std::string::npos);
        }
        // Best signature for the arguments typed so far: arity first, then how
        // well the argument types fit.
        std::size_t best = 0;
        {
            auto args = detail::call_args(cur->text, call->open, *off);
            std::vector<std::string> types;
            for (auto const& a : args)
            {
                types.push_back(detail::infer_arg_type(R, a, *callee));
            }
            auto picked = detail::pick_overloads(R, kept, types, true);
            if (!picked.empty())
            {
                for (std::size_t i = 0; i < kept.size(); ++i)
                {
                    if (kept[i].sym == picked[0].sym)
                    {
                        best = i;
                        break;
                    }
                }
            }
        }
        auto active_for = [&](std::size_t i)
        {
            std::uint32_t a = call->active;
            if (variadic[i] && counts[i] > 0 && a >= counts[i])
            {
                a = static_cast<std::uint32_t>(counts[i] - 1);
            }
            return a;
        };
        // `signatures` is a JSON array we built above; add the per-signature
        // active parameter.
        json::Value out_sigs = json::Value::array();
        for (std::size_t i = 0; i < counts.size(); ++i)
        {
            auto const& sg   = (*sigs.as_array())[i];
            json::Value copy = sg;
            copy.set(
                "activeParameter",
                static_cast<std::int64_t>(active_for(i))
            );
            out_sigs.push_back(std::move(copy));
        }
        json::Value res = json::Value::object();
        res.set("signatures", std::move(out_sigs));
        res.set("activeSignature", static_cast<std::int64_t>(best));
        res.set("activeParameter", static_cast<std::int64_t>(active_for(best)));
        return json::encode(res);
    }

    inline detail::RefSet Navigator::collect(
        Doc const&  cur,
        std::size_t off,
        bool        narrow
    ) const
    {
        detail::RefSet   out;
        detail::Resolver R(*idx_, cur);
        auto             t = resolve_target(R, cur, off, false);
        out.origin         = t.range;
        switch (t.type)
        {
            case Target::Type::None:
                return out;
            case Target::Type::Module:
                out.type = detail::RefSet::Type::Module;
                out.name = t.module_name;
                return out;
            case Target::Type::Local:
            {
                auto const& l = *t.local;
                out.type      = detail::RefSet::Type::Local;
                out.name      = l.name;
                out.local     = &l;
                for (auto const& o :
                     sk::identifier_occurrences(cur.text, l.name))
                {
                    if (o.start < l.name_range.start || o.start >= l.scope_end)
                    {
                        continue;
                    }
                    bool decl = o.start == l.name_range.start;
                    if (!decl
                        && (!detail::plain_use(cur.text, o.start)
                            || R.local_at(l.name, o.start) != &l))
                    {
                        continue;
                    }
                    out.sites.push_back({&cur, o, decl});
                }
                return out;
            }
            case Target::Type::Symbols:
                break;
        }

        // Constructors and destructors stand for their class.
        std::vector<SymRef> prim;
        auto                push_unique = [&](SymRef const& r)
        {
            if (std::none_of(
                    prim.begin(),
                    prim.end(),
                    [&](SymRef const& p)
                    {
                        return p.sym == r.sym;
                    }
                ))
            {
                prim.push_back(r);
            }
        };
        for (auto const& r : t.symbols)
        {
            auto const& s    = *r.sym;
            auto        leaf = detail::leaf_of(s.parent);
            bool special     = s.kind == sk::Kind::Method && !s.parent.empty()
                               && (s.name == leaf || s.name == "~" + leaf);
            bool replaced    = false;
            if (special)
            {
                if (auto it = idx_->by_qualified.find(s.parent);
                    it != idx_->by_qualified.end())
                {
                    for (auto const& c : it->second)
                    {
                        if (sk::is_record_kind(c.sym->kind))
                        {
                            push_unique(c);
                            replaced = true;
                            break;
                        }
                    }
                }
            }
            if (!replaced)
            {
                push_unique(r);
            }
        }
        if (prim.empty())
        {
            return out;
        }
        out.type = detail::RefSet::Type::Symbols;
        out.name = prim.front().sym->name;

        // Identity = same qualified name inside the same module (or file when
        // there is no module) + ctors/dtors.
        std::unordered_set<sk::Symbol const*> ident;
        auto same_scope = [](Doc const& a, Doc const& b)
        {
            return a.sk->module_name.empty()
                       ? a.key == b.key
                       : a.sk->module_name == b.sk->module_name;
        };
        auto add_ident = [&](SymRef const& r)
        {
            if (ident.insert(r.sym).second)
            {
                out.identity.push_back(r);
            }
        };
        for (auto const& p : prim)
        {
            if (auto it = idx_->by_qualified.find(p.sym->qualified);
                it != idx_->by_qualified.end())
            {
                for (auto const& r : it->second)
                {
                    if (same_scope(*r.doc, *p.doc))
                    {
                        add_ident(r);
                    }
                }
            }
            add_ident(p);
            if (sk::is_record_kind(p.sym->kind))
            {
                for (auto const& m : R.members_of_direct(p))
                {
                    if (m.sym->kind == sk::Kind::Method
                        && (m.sym->name == p.sym->name
                            || m.sym->name == "~" + p.sym->name)
                        && same_scope(*m.doc, *p.doc))
                    {
                        add_ident(m);
                    }
                }
            }
        }

        if (narrow)
        {
            std::unordered_set<std::string> keys;
            for (auto const& p : prim)
            {
                if (p.sym->kind == sk::Kind::Function
                    || p.sym->kind == sk::Kind::Method)
                {
                    keys.insert(detail::params_key(*p.sym));
                }
            }
            if (!keys.empty())
            {
                std::erase_if(
                    out.identity,
                    [&](SymRef const& r)
                    {
                        return (r.sym->kind == sk::Kind::Function
                                || r.sym->kind == sk::Kind::Method)
                               && !keys.contains(detail::params_key(*r.sym));
                    }
                );
                ident.clear();
                for (auto const& r : out.identity)
                {
                    ident.insert(r.sym);
                }
            }
        }

        std::vector<Doc const*> docs;
        docs.reserve(idx_->docs.size());
        for (auto const& [k, d] : idx_->docs)
        {
            docs.push_back(d.get());
        }
        std::sort(
            docs.begin(),
            docs.end(),
            [](Doc const* a, Doc const* b)
            {
                return a->key < b->key;
            }
        );
        for (auto const* d : docs)
        {
            if (d->text.find(out.name) == std::string::npos)
            {
                continue;
            }
            auto occ = sk::identifier_occurrences(d->text, out.name);
            std::optional<detail::Resolver> Rd;
            for (auto const& o : occ)
            {
                bool decl = false;
                for (auto const& r : out.identity)
                {
                    if (r.doc == d && r.sym->name_range.start <= o.start
                        && o.end <= r.sym->name_range.end)
                    {
                        decl = true;
                        break;
                    }
                }
                if (!decl)
                {
                    if (detail::is_param_name_token(*d, o))
                    {
                        continue;
                    }
                    if (!Rd)
                    {
                        Rd.emplace(*idx_, *d);
                    }
                    auto tt = resolve_target(*Rd, *d, o.start, true);
                    if (tt.type != Target::Type::Symbols)
                    {
                        continue;
                    }
                    if (std::none_of(
                            tt.symbols.begin(),
                            tt.symbols.end(),
                            [&](SymRef const& s)
                            {
                                return ident.contains(s.sym);
                            }
                        ))
                    {
                        continue;
                    }
                }
                out.sites.push_back({d, o, decl});
            }
        }
        return out;
    }

    inline std::string Navigator::references(Query const& q) const
    {
        json::Value locs = json::Value::array();
        auto const* cur  = cur_doc(q);
        if (!cur)
        {
            return json::encode(locs);
        }
        auto off = cur->lines.to_offset(
            cur->text,
            Position{q.line, q.character},
            q.enc
        );
        if (!off)
        {
            return json::encode(locs);
        }
        auto rs = collect(*cur, *off, true);
        if (rs.type == detail::RefSet::Type::None
            || rs.type == detail::RefSet::Type::Module)
        {
            return json::encode(locs);
        }
        for (auto const& s : rs.sites)
        {
            if (s.decl && !q.include_declaration)
            {
                continue;
            }
            locs.push_back(detail::location(*s.doc, s.range, q.enc));
        }
        return json::encode(locs);
    }

    inline NavResult Navigator::prepare_rename(Query const& q) const
    {
        auto tr = [&](char const* ru, char const* en)
        {
            return std::string(q.russian ? ru : en);
        };
        auto const* cur = cur_doc(q);
        if (!cur)
        {
            return NavResult::failure(
                tr("Документ не найден", "Document not found")
            );
        }
        auto off = cur->lines.to_offset(
            cur->text,
            Position{q.line, q.character},
            q.enc
        );
        if (!off)
        {
            return NavResult::failure(
                tr("Неверная позиция", "Invalid position")
            );
        }
        detail::Resolver R(*idx_, *cur);
        auto             t = resolve_target(R, *cur, *off, false);
        switch (t.type)
        {
            case Target::Type::None:
                return NavResult::failure(
                    tr("Здесь нечего переименовывать",
                       "Nothing to rename at this position")
                );
            case Target::Type::Module:
            {
                auto const* md = idx_->doc_for_module(t.module_name);
                if (!md || t.module_name.find(':') != std::string::npos)
                {
                    return NavResult::failure(
                        tr("Модуль не найден в рабочей области (разделы "
                           "модулей переименовываются вместе с модулем)",
                           "Module not found in the workspace (partitions are "
                           "renamed together with their module)")
                    );
                }
                if (!detail::editable(*md, q))
                {
                    return NavResult::failure(tr(
                        "Модуль объявлен вне проекта и не может быть изменён",
                        "The module is declared outside the project and cannot "
                        "be edited"
                    ));
                }
                break;
            }
            case Target::Type::Local:
                break;
            case Target::Type::Symbols:
                for (auto const& r : t.symbols)
                {
                    if (!detail::editable(*r.doc, q))
                    {
                        return NavResult::failure(
                            std::format(
                                "{} ({})",
                                tr("Символ объявлен вне проекта и не может "
                                   "быть изменён",
                                   "The symbol is declared outside the project "
                                   "and cannot be edited"),
                                detail::display_path(*r.doc)
                            )
                        );
                    }
                }
                break;
        }
        json::Value res = json::Value::object();
        res.set(
            "range",
            detail::range_json(cur->lines.to_range(cur->text, t.range, q.enc))
        );
        res.set(
            "placeholder",
            cur->text.substr(t.range.start, t.range.end - t.range.start)
        );
        return NavResult::success(json::encode(res));
    }

    inline NavResult Navigator::rename(Query const& q) const
    {
        auto tr = [&](char const* ru, char const* en)
        {
            return std::string(q.russian ? ru : en);
        };
        auto const* cur = cur_doc(q);
        if (!cur)
        {
            return NavResult::failure(
                tr("Документ не найден", "Document not found")
            );
        }
        auto off = cur->lines.to_offset(
            cur->text,
            Position{q.line, q.character},
            q.enc
        );
        if (!off)
        {
            return NavResult::failure(
                tr("Неверная позиция", "Invalid position")
            );
        }
        auto rs = collect(*cur, *off);
        if (rs.type == detail::RefSet::Type::None)
        {
            return NavResult::failure(
                tr("Здесь нечего переименовывать",
                   "Nothing to rename at this position")
            );
        }
        if (rs.type == detail::RefSet::Type::Module)
        {
            if (!detail::is_module_name(q.new_name))
            {
                return NavResult::failure(
                    std::format(
                        "`{}` {}",
                        q.new_name,
                        tr("не является допустимым именем модуля (a.b.c)",
                           "is not a valid module name (a.b.c)")
                    )
                );
            }
            if (rs.name == q.new_name)
            {
                return NavResult::success("null");
            }
            if (rs.name.find(':') != std::string::npos
                || !idx_->doc_for_module(rs.name))
            {
                return NavResult::failure(
                    tr("Модуль не найден в рабочей области",
                       "Module not found in the workspace")
                );
            }
            if (idx_->doc_for_module(q.new_name))
            {
                return NavResult::failure(
                    std::format(
                        "`{}` {}",
                        q.new_name,
                        tr("— модуль с таким именем уже существует",
                           "— a module with this name already exists")
                    )
                );
            }
            // `module X;`, `module X:part;` and `import X;` / `import X:part;`
            // everywhere in the index
            std::vector<detail::Site> sites;
            std::vector<Doc const*>   docs;
            for (auto const& [k, d] : idx_->docs)
            {
                docs.push_back(d.get());
            }
            std::sort(
                docs.begin(),
                docs.end(),
                [](Doc const* a, Doc const* b)
                {
                    return a->key < b->key;
                }
            );
            auto matches = [&](std::string const& n)
            {
                return n == rs.name || n.starts_with(rs.name + ":");
            };
            auto push = [&](Doc const* d, ByteRange r)
            {
                if (r.start + rs.name.size() <= d->text.size()
                    && d->text.compare(r.start, rs.name.size(), rs.name) == 0)
                {
                    sites.push_back(
                        {d,
                         ByteRange{r.start, r.start + rs.name.size()},
                         false,
                         false}
                    );
                }
            };
            for (auto const* d : docs)
            {
                if (matches(d->sk->module_name))
                {
                    push(d, d->sk->module_range);
                }
                for (auto const& im : d->sk->imports)
                {
                    if (matches(im.name))
                    {
                        push(d, im.range);
                    }
                }
            }
            for (auto const& st : sites)
            {
                if (!detail::editable(*st.doc, q))
                {
                    return NavResult::failure(
                        std::format(
                            "{} ({})",
                            tr("Модуль используется в файле вне проекта, "
                               "который нельзя изменить",
                               "The module is used in a file outside the "
                               "project that cannot be edited"),
                            detail::display_path(*st.doc)
                        )
                    );
                }
            }
            return NavResult::success(
                detail::workspace_edit(sites, q.new_name, q, q.russian)
            );
        }
        if (!sk::is_identifier(q.new_name))
        {
            return NavResult::failure(
                std::format(
                    "`{}` {}",
                    q.new_name,
                    tr("не является допустимым идентификатором C++",
                       "is not a valid C++ identifier")
                )
            );
        }
        if (rs.name == q.new_name)
        {
            return NavResult::success("null");
        }

        auto where = [&](Doc const& d, std::size_t o)
        {
            auto p = d.lines.to_position(d.text, o, Encoding::Utf8);
            return std::format("{}:{}", detail::display_path(d), p.line + 1);
        };
        for (auto const& s : rs.sites)
        {
            if (!detail::editable(*s.doc, q))
            {
                return NavResult::failure(
                    std::format(
                        "{} ({})",
                        tr("Символ используется в файле вне проекта, который "
                           "нельзя изменить",
                           "The symbol occurs in a file outside the project "
                           "that cannot be edited"),
                        detail::display_path(*s.doc)
                    )
                );
            }
        }

        // ── conflicts: refuse instead of silently changing the program's
        // meaning ──
        if (rs.type == detail::RefSet::Type::Local)
        {
            auto const& l = *rs.local;
            for (auto const& o :
                 sk::identifier_occurrences(cur->text, q.new_name))
            {
                if (o.start >= l.name_range.start && o.start < l.scope_end
                    && detail::plain_use(cur->text, o.start))
                {
                    return NavResult::failure(
                        std::format(
                            "`{}` {} ({})",
                            q.new_name,
                            tr("уже используется в области видимости этой "
                               "переменной",
                               "is already used in the scope of this variable"),
                            where(*cur, o.start)
                        )
                    );
                }
            }
        }
        else
        {
            std::unordered_set<sk::Symbol const*> ident;
            for (auto const& r : rs.identity)
            {
                ident.insert(r.sym);
            }
            for (auto const& p : rs.identity)
            {
                auto leaf = detail::leaf_of(p.sym->parent);
                if (p.sym->kind == sk::Kind::Method
                    && (p.sym->name == leaf || p.sym->name == "~" + leaf))
                {
                    continue;  // ctor/dtor follow the class
                }
                std::string qn = p.sym->parent.empty()
                                     ? q.new_name
                                     : p.sym->parent + "::" + q.new_name;
                if (auto it = idx_->by_qualified.find(qn);
                    it != idx_->by_qualified.end())
                {
                    for (auto const& r : it->second)
                    {
                        bool same_scope = p.doc->sk->module_name.empty()
                                              ? p.doc->key == r.doc->key
                                              : p.doc->sk->module_name
                                                    == r.doc->sk->module_name;
                        if (same_scope && !ident.contains(r.sym))
                        {
                            return NavResult::failure(
                                std::format(
                                    "`{}` {} {} ({})",
                                    q.new_name,
                                    tr("уже объявлен в",
                                       "is already declared in"),
                                    p.sym->parent.empty()
                                        ? tr("глобальной области",
                                             "the global scope")
                                        : "`" + p.sym->parent + "`",
                                    where(*r.doc, r.sym->name_range.start)
                                )
                            );
                        }
                    }
                }
            }
            std::unordered_map<std::string, std::unique_ptr<detail::Resolver>>
                resolvers;
            for (auto const& s : rs.sites)
            {
                if (s.decl || !detail::plain_use(s.doc->text, s.range.start))
                {
                    continue;
                }
                auto& rp = resolvers[s.doc->key];
                if (!rp)
                {
                    rp = std::make_unique<detail::Resolver>(*idx_, *s.doc);
                }
                if (rp->local_at(q.new_name, s.range.start))
                {
                    return NavResult::failure(
                        std::format(
                            "`{}` {} ({})",
                            q.new_name,
                            tr("будет перекрыто локальной переменной с тем же "
                               "именем",
                               "would be shadowed by a local variable of the "
                               "same name"),
                            where(*s.doc, s.range.start)
                        )
                    );
                }
                for (auto const& r : rp->lookup(q.new_name, q.new_name))
                {
                    auto k = r.sym->kind;
                    if (k == sk::Kind::Field || k == sk::Kind::Method
                        || k == sk::Kind::EnumValue || k == sk::Kind::Module)
                    {
                        continue;
                    }
                    if (!rp->visible(*r.doc) || ident.contains(r.sym))
                    {
                        continue;
                    }
                    return NavResult::failure(
                        std::format(
                            "`{}` {} `{}` ({})",
                            q.new_name,
                            tr("уже обозначает другой символ",
                               "already names another symbol"),
                            r.sym->qualified,
                            where(*s.doc, s.range.start)
                        )
                    );
                }
            }
        }

        // ── WorkspaceEdit: code sites, plus mentions in the documentation
        // comments of the renamed declarations ──
        std::vector<detail::Site> sites = rs.sites;
        if (rs.type == detail::RefSet::Type::Symbols)
        {
            for (auto const& r : rs.identity)
            {
                auto leaf = detail::leaf_of(r.sym->parent);
                if (r.sym->kind == sk::Kind::Method
                    && (r.sym->name == leaf || r.sym->name == "~" + leaf))
                {
                    continue;
                }
                std::vector<detail::Site> found;
                detail::doc_comment_sites(
                    *r.doc,
                    r.sym->full_range.start,
                    rs.name,
                    found
                );
                for (auto& f : found)
                {
                    if (std::none_of(
                            sites.begin(),
                            sites.end(),
                            [&](detail::Site const& x)
                            {
                                return x.doc == f.doc
                                       && x.range.start == f.range.start;
                            }
                        ))
                    {
                        sites.push_back(f);
                    }
                }
            }
        }
        return NavResult::success(
            detail::workspace_edit(sites, q.new_name, q, q.russian)
        );
    }

}  // namespace cppls::nav
