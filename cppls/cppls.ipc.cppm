// RFC-0001 §5.1: binary front <-> analysis-worker protocol over the PAL pipes.
// Frame: u32 length (LE) | u8 type | payload.  Payload fields are LE u32/u64
// and length-prefixed strings. Bounds-checked: a corrupt peer cannot crash the
// reader.
export module cppls.ipc;

import std;

export namespace cppls::ipc
{

    enum class Type : std::uint8_t
    {
        Analyze     = 1,  // front -> worker
        Diagnostics = 2,  // worker -> front
        Ping        = 3,
        Pong        = 4,
        Quit        = 5,
        Error       = 6,  // worker -> front: request failed but worker survived
        Navigate =
            7,  // front -> worker: hover / definition / completion / warm-up
        NavResult = 8,  // worker -> front: ready-to-send LSP `result` JSON
    };

    inline constexpr std::uint32_t kMaxFrame = 64u * 1024u * 1024u;

    class Writer
    {
      public:

        void u8(std::uint8_t v)
        {
            buf_.push_back(static_cast<std::byte>(v));
        }

        void u32(std::uint32_t v)
        {
            for (int i = 0; i < 4; ++i)
            {
                u8(static_cast<std::uint8_t>(v >> (8 * i)));
            }
        }

        void u64(std::uint64_t v)
        {
            for (int i = 0; i < 8; ++i)
            {
                u8(static_cast<std::uint8_t>(v >> (8 * i)));
            }
        }

        void str(std::string_view s)
        {
            u32(static_cast<std::uint32_t>(s.size()));
            auto p = reinterpret_cast<std::byte const*>(s.data());
            buf_.insert(buf_.end(), p, p + s.size());
        }

        [[nodiscard]] std::vector<std::byte> frame(Type t) const
        {
            std::vector<std::byte> out;
            std::uint32_t len = static_cast<std::uint32_t>(buf_.size() + 1);
            for (int i = 0; i < 4; ++i)
            {
                out.push_back(static_cast<std::byte>(len >> (8 * i)));
            }
            out.push_back(static_cast<std::byte>(t));
            out.insert(out.end(), buf_.begin(), buf_.end());
            return out;
        }

      private:

        std::vector<std::byte> buf_;
    };

    class Reader
    {
      public:

        explicit Reader(std::span<std::byte const> b)
            : b_(b)
        {}

        [[nodiscard]] bool ok() const noexcept
        {
            return ok_;
        }

        [[nodiscard]] bool done() const noexcept
        {
            return pos_ == b_.size();
        }

        std::uint8_t u8()
        {
            if (pos_ + 1 > b_.size())
            {
                ok_ = false;
                return 0;
            }
            return static_cast<std::uint8_t>(b_[pos_++]);
        }

        std::uint32_t u32()
        {
            if (pos_ + 4 > b_.size())
            {
                ok_  = false;
                pos_ = b_.size();
                return 0;
            }
            std::uint32_t v = 0;
            for (int i = 0; i < 4; ++i)
            {
                v |= static_cast<std::uint32_t>(
                         static_cast<std::uint8_t>(b_[pos_++])
                     )
                     << (8 * i);
            }
            return v;
        }

        std::uint64_t u64()
        {
            if (pos_ + 8 > b_.size())
            {
                ok_  = false;
                pos_ = b_.size();
                return 0;
            }
            std::uint64_t v = 0;
            for (int i = 0; i < 8; ++i)
            {
                v |= static_cast<std::uint64_t>(
                         static_cast<std::uint8_t>(b_[pos_++])
                     )
                     << (8 * i);
            }
            return v;
        }

        std::string str()
        {
            std::uint32_t n = u32();
            if (!ok_ || pos_ + n > b_.size())
            {
                ok_ = false;
                return {};
            }
            std::string s(reinterpret_cast<char const*>(b_.data() + pos_), n);
            pos_ += n;
            return s;
        }

      private:

        std::span<std::byte const> b_;
        std::size_t                pos_ = 0;
        bool                       ok_  = true;
    };

    // ── Messages ─────────────────────────────────────────────────────────────

    struct AnalyzeRequest
    {
        std::uint64_t            id = 0;
        std::string              uri;
        std::int64_t             version = 0;
        std::string              text;
        bool                     russian = false;
        std::vector<std::string> module_paths;
        std::uint32_t            mode =
            2;  // 0 skeleton, 1 light, 2 full, 3 parity (RFC 6.3)
        std::string stdlib_dir;
        std::uint32_t memory_mb = 1536;
        bool cpp29 = false;
        bool quick_fixes = false;
        std::uint32_t first = 0, last = 0;

        [[nodiscard]] std::vector<std::byte> encode() const
        {
            Writer w;
            w.u64(id);
            w.str(uri);
            w.u64(static_cast<std::uint64_t>(version));
            w.str(text);
            w.u8(russian ? 1 : 0);
            bool extended = cpp29 || memory_mb != 1536;
            w.u32(mode | (extended ? 0x80000000u : 0u));
            w.u32(static_cast<std::uint32_t>(module_paths.size()));
            for (auto const& p : module_paths)
            {
                w.str(p);
            }
            if (extended)
            {
                w.u32(memory_mb);
                w.u8(cpp29);
            }
            if (!stdlib_dir.empty() || quick_fixes) w.str(stdlib_dir);
            if (quick_fixes)
            {
                w.u32(first);
                w.u32(last);
            }
            return w.frame(Type::Analyze);
        }

        [[nodiscard]] static std::optional<AnalyzeRequest> decode(
            std::span<std::byte const> payload
        )
        {
            Reader         r(payload);
            AnalyzeRequest q;
            q.id      = r.u64();
            q.uri     = r.str();
            q.version = static_cast<std::int64_t>(r.u64());
            q.text    = r.str();
            q.russian = r.u8() != 0;
            q.mode    = r.u32();
            auto n    = r.u32();
            if (!r.ok() || n > 4096)
            {
                return std::nullopt;
            }
            for (std::uint32_t i = 0; i < n; ++i)
            {
                q.module_paths.push_back(r.str());
            }
            if (q.mode & 0x80000000u)
            {
                q.mode &= 0x7fffffffu;
                q.memory_mb = r.u32();
                q.cpp29 = r.u8() != 0;
            }
            if (!r.done()) q.stdlib_dir = r.str();
            if (!r.done())
            {
                q.quick_fixes = true;
                q.first = r.u32();
                q.last = r.u32();
                if (q.first > q.last || q.last > q.text.size()) return std::nullopt;
            }
            if (!r.ok() || !r.done())
            {
                return std::nullopt;
            }
            return q;
        }
    };

    struct Diag
    {
        std::uint32_t begin    = 0,
                      end      = 0;  // byte offsets into the analysed text
        std::uint8_t  severity = 1;  // LSP: 1 error, 2 warning, 3 info, 4 hint
        std::string   code;
        std::string   message;
        bool          lint = false;

        [[nodiscard]] std::uint64_t content_hash() const noexcept
        {
            std::uint64_t h   = 0xcbf2'9ce4'8422'2325ull;
            auto          mix = [&](std::string_view s)
            {
                for (unsigned char c : s)
                {
                    h ^= c;
                    h *= 0x100'0000'01b3ull;
                }
                h ^= 0xff;
                h *= 0x100'0000'01b3ull;
            };
            mix(code);
            mix(message);
            mix(lint ? "lint" : "compiler");
            h ^= begin;
            h *= 0x100'0000'01b3ull;
            h ^= end;
            h *= 0x100'0000'01b3ull;
            h ^= severity;
            return h;
        }
    };

    struct Fix
    {
        std::uint32_t diagnostic, begin, end;
        std::string replacement;
    };

    struct DiagnosticsResponse
    {
        std::uint64_t     id          = 0;
        std::int64_t      version     = 0;
        bool              cache_hit   = false;
        std::uint32_t     analysis_us = 0;
        std::vector<Diag> diags;
        std::vector<Fix> fixes;

        [[nodiscard]] std::vector<std::byte> encode() const
        {
            Writer w;
            w.u64(id);
            w.u64(static_cast<std::uint64_t>(version));
            w.u8(cache_hit ? 1 : 0);
            w.u32(analysis_us);
            w.u32(static_cast<std::uint32_t>(diags.size()));
            for (auto const& d : diags)
            {
                w.u32(d.begin);
                w.u32(d.end);
                w.u8(d.severity);
                w.str(d.code);
                w.str(d.message);
                w.u8(d.lint);
            }
            for (auto const& f : fixes)
            {
                w.u32(f.diagnostic);
                w.u32(f.begin);
                w.u32(f.end);
                w.str(f.replacement);
            }
            return w.frame(Type::Diagnostics);
        }

        [[nodiscard]] static std::optional<DiagnosticsResponse> decode(
            std::span<std::byte const> payload
        )
        {
            Reader              r(payload);
            DiagnosticsResponse q;
            q.id          = r.u64();
            q.version     = static_cast<std::int64_t>(r.u64());
            q.cache_hit   = r.u8() != 0;
            q.analysis_us = r.u32();
            auto n        = r.u32();
            if (!r.ok() || n > 1'000'000)
            {
                return std::nullopt;
            }
            for (std::uint32_t i = 0; i < n; ++i)
            {
                Diag d;
                d.begin    = r.u32();
                d.end      = r.u32();
                d.severity = r.u8();
                d.code     = r.str();
                d.message  = r.str();
                d.lint     = r.u8() != 0;
                if (!r.ok())
                {
                    return std::nullopt;
                }
                q.diags.push_back(std::move(d));
            }
            while (r.ok() && !r.done())
            {
                Fix f{r.u32(), r.u32(), r.u32(), r.str()};
                if (f.diagnostic >= n || f.begin > f.end || q.fixes.size() >= 8)
                    return std::nullopt;
                q.fixes.push_back(std::move(f));
            }
            if (!r.ok() || !r.done())
            {
                return std::nullopt;
            }
            return q;
        }
    };

    // ── Navigation (hover / definition / completion) ─────────────────────────

    enum class NavKind : std::uint8_t
    {
        Warm          = 0,
        Hover         = 1,
        Definition    = 2,
        Completion    = 3,
        SignatureHelp = 4,
        References    = 5,
        PrepareRename = 6,
        Rename        = 7,
    };

    struct NavRequest
    {
        std::uint64_t id   = 0;
        NavKind       kind = NavKind::Hover;
        std::string   uri;
        std::int64_t  version = 0;
        std::string   text;  // current text of `uri` (empty for Warm)
        std::uint32_t line = 0, character = 0;  // in the negotiated encoding
        bool          utf8        = false;
        bool          russian     = false;
        bool          auto_import = true;
        std::vector<std::string>
            roots;  // directories indexed for cross-file facts
        std::vector<std::string>
            open_uris;  // overlays of documents not listed here are dropped
        std::string new_name;                    // Rename
        bool        include_declaration = true;  // References
        bool        edit_document_changes =
            false;  // client supports WorkspaceEdit.documentChanges
        bool edit_annotations = false;  // client supports changeAnnotations
        std::vector<std::string>
            readonly_roots;  // indexed but never edited (standard library)

        [[nodiscard]] std::vector<std::byte> encode() const
        {
            Writer w;
            w.u64(id);
            w.u8(static_cast<std::uint8_t>(kind));
            w.str(uri);
            w.u64(static_cast<std::uint64_t>(version));
            w.str(text);
            w.u32(line);
            w.u32(character);
            w.u8(utf8 ? 1 : 0);
            w.u8(russian ? 1 : 0);
            w.u8(auto_import ? 1 : 0);
            w.u32(static_cast<std::uint32_t>(roots.size()));
            for (auto const& r : roots)
            {
                w.str(r);
            }
            w.u32(static_cast<std::uint32_t>(open_uris.size()));
            for (auto const& r : open_uris)
            {
                w.str(r);
            }
            w.str(new_name);
            w.u8(include_declaration ? 1 : 0);
            w.u8(edit_document_changes ? 1 : 0);
            w.u8(edit_annotations ? 1 : 0);
            w.u32(static_cast<std::uint32_t>(readonly_roots.size()));
            for (auto const& r : readonly_roots)
            {
                w.str(r);
            }
            return w.frame(Type::Navigate);
        }

        [[nodiscard]] static std::optional<NavRequest> decode(
            std::span<std::byte const> payload
        )
        {
            Reader     r(payload);
            NavRequest q;
            q.id          = r.u64();
            q.kind        = static_cast<NavKind>(r.u8());
            q.uri         = r.str();
            q.version     = static_cast<std::int64_t>(r.u64());
            q.text        = r.str();
            q.line        = r.u32();
            q.character   = r.u32();
            q.utf8        = r.u8() != 0;
            q.russian     = r.u8() != 0;
            q.auto_import = r.u8() != 0;
            auto n        = r.u32();
            if (!r.ok() || n > 4096)
            {
                return std::nullopt;
            }
            for (std::uint32_t i = 0; i < n; ++i)
            {
                q.roots.push_back(r.str());
            }
            auto m = r.u32();
            if (!r.ok() || m > 100'000)
            {
                return std::nullopt;
            }
            for (std::uint32_t i = 0; i < m; ++i)
            {
                q.open_uris.push_back(r.str());
            }
            q.new_name              = r.str();
            q.include_declaration   = r.u8() != 0;
            q.edit_document_changes = r.u8() != 0;
            q.edit_annotations      = r.u8() != 0;
            auto k                  = r.u32();
            if (!r.ok() || k > 4096)
            {
                return std::nullopt;
            }
            for (std::uint32_t i = 0; i < k; ++i)
            {
                q.readonly_roots.push_back(r.str());
            }
            if (!r.ok() || !r.done() || q.kind > NavKind::Rename)
            {
                return std::nullopt;
            }
            return q;
        }
    };

    struct NavResponse
    {
        std::uint64_t id            = 0;
        std::uint32_t analysis_us   = 0;
        std::uint32_t indexed_files = 0;
        std::string result_json;  // ready-to-send LSP `result` (the reason when
                                  // `refused`)
        bool        refused =
            false;  // rename/prepareRename declined with a user-facing message

        [[nodiscard]] std::vector<std::byte> encode() const
        {
            Writer w;
            w.u64(id);
            w.u32(analysis_us);
            w.u32(indexed_files);
            w.str(result_json);
            w.u8(refused ? 1 : 0);
            return w.frame(Type::NavResult);
        }

        [[nodiscard]] static std::optional<NavResponse> decode(
            std::span<std::byte const> payload
        )
        {
            Reader      r(payload);
            NavResponse q;
            q.id            = r.u64();
            q.analysis_us   = r.u32();
            q.indexed_files = r.u32();
            q.result_json   = r.str();
            q.refused       = r.u8() != 0;
            if (!r.ok() || !r.done())
            {
                return std::nullopt;
            }
            return q;
        }
    };

    [[nodiscard]] inline std::vector<std::byte> encode_error(
        std::uint64_t    id,
        std::string_view msg
    )
    {
        Writer w;
        w.u64(id);
        w.str(msg);
        return w.frame(Type::Error);
    }

    [[nodiscard]] inline std::vector<std::byte> encode_simple(Type t)
    {
        return Writer{}.frame(t);
    }

    // Frame transport over any blocking byte stream (PAL pipe or std::istream).
    template <class ReadExact>
    [[nodiscard]] std::optional<std::pair<Type, std::vector<std::byte>>>
    read_frame(ReadExact&& read_exact)
    {
        std::byte hdr[4];
        if (!read_exact(std::span<std::byte>(hdr)))
        {
            return std::nullopt;
        }
        std::uint32_t len = 0;
        for (int i = 0; i < 4; ++i)
        {
            len |= static_cast<std::uint32_t>(static_cast<std::uint8_t>(hdr[i]))
                   << (8 * i);
        }
        if (len < 1 || len > kMaxFrame)
        {
            return std::nullopt;
        }
        std::vector<std::byte> body(len);
        if (!read_exact(std::span<std::byte>(body)))
        {
            return std::nullopt;
        }
        Type t = static_cast<Type>(body[0]);
        body.erase(body.begin());
        return std::make_pair(t, std::move(body));
    }

}  // namespace cppls::ipc
