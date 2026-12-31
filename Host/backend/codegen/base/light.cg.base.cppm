export module light.cg.base;

import std;
export import light.diagnostics.broker;

export namespace light::codegen
{
    inline constexpr std::uint32_t invalid_id =
        std::numeric_limits<std::uint32_t>::max();

    using ValueId  = std::uint32_t;
    using BlockId  = std::uint32_t;
    using InstId   = std::uint32_t;
    using SymbolId = std::uint32_t;

    [[nodiscard]] constexpr std::uint32_t align_up_u32(
        std::uint32_t value,
        std::uint32_t alignment
    ) noexcept
    {
        return (value + alignment - 1u) & ~(alignment - 1u);
    }

    [[nodiscard]] constexpr std::uint64_t align_up_u64(
        std::uint64_t value,
        std::uint64_t alignment
    ) noexcept
    {
        return (value + alignment - 1u) & ~(alignment - 1u);
    }

    [[nodiscard]] constexpr std::int64_t align_up_i64(
        std::int64_t value,
        std::int64_t alignment
    ) noexcept
    {
        return (value + alignment - 1) & ~(alignment - 1);
    }

    // Append-only little-endian byte buffer.
    class ByteBuffer
    {
      public:

        ByteBuffer() = default;

        void reserve(std::size_t cap)
        {
            bytes_.reserve(cap);
        }

        void clear() noexcept
        {
            bytes_.clear();
        }

        [[nodiscard]] std::size_t size() const noexcept
        {
            return bytes_.size();
        }

        [[nodiscard]] bool empty() const noexcept
        {
            return bytes_.empty();
        }

        [[nodiscard]] std::uint8_t* data() noexcept
        {
            return bytes_.data();
        }

        [[nodiscard]] std::uint8_t const* data() const noexcept
        {
            return bytes_.data();
        }

        [[nodiscard]] std::span<std::uint8_t const> view() const noexcept
        {
            return bytes_;
        }

        [[nodiscard]] std::vector<std::uint8_t>& raw() noexcept
        {
            return bytes_;
        }

        [[nodiscard]] std::vector<std::uint8_t> const& raw() const noexcept
        {
            return bytes_;
        }

        [[nodiscard]] std::string_view as_string_view() const noexcept
        {
            return {
                reinterpret_cast<char const*>(bytes_.data()),
                bytes_.size()
            };
        }

        void push_u8(std::uint8_t value)
        {
            bytes_.push_back(value);
        }

        void push_u16(std::uint16_t value)
        {
            std::uint8_t tmp[2]{
                static_cast<std::uint8_t>(value),
                static_cast<std::uint8_t>(value >> 8)
            };
            bytes_.insert(bytes_.end(), tmp, tmp + 2);
        }

        void push_u32(std::uint32_t value)
        {
            std::uint8_t tmp[4]{
                static_cast<std::uint8_t>(value),
                static_cast<std::uint8_t>(value >> 8),
                static_cast<std::uint8_t>(value >> 16),
                static_cast<std::uint8_t>(value >> 24)
            };
            bytes_.insert(bytes_.end(), tmp, tmp + 4);
        }

        void push_u64(std::uint64_t value)
        {
            std::uint8_t tmp[8]{
                static_cast<std::uint8_t>(value),
                static_cast<std::uint8_t>(value >> 8),
                static_cast<std::uint8_t>(value >> 16),
                static_cast<std::uint8_t>(value >> 24),
                static_cast<std::uint8_t>(value >> 32),
                static_cast<std::uint8_t>(value >> 40),
                static_cast<std::uint8_t>(value >> 48),
                static_cast<std::uint8_t>(value >> 56)
            };
            bytes_.insert(bytes_.end(), tmp, tmp + 8);
        }

        void push_bytes(void const* src, std::size_t count)
        {
            if (count == 0)
            {
                return;
            }
            auto const* ptr = static_cast<std::uint8_t const*>(src);
            bytes_.insert(bytes_.end(), ptr, ptr + count);
        }

        void push_bytes(std::span<std::uint8_t const> src)
        {
            if (!src.empty())
            {
                bytes_.insert(bytes_.end(), src.begin(), src.end());
            }
        }

        void push_text(std::string_view text)
        {
            push_bytes(text.data(), text.size());
        }

        void push_char(char ch)
        {
            bytes_.push_back(static_cast<std::uint8_t>(ch));
        }

        void push_zeros(std::size_t count)
        {
            if (count != 0)
            {
                bytes_.resize(bytes_.size() + count, 0);
            }
        }

        void align(std::uint32_t alignment)
        {
            if (alignment <= 1)
            {
                return;
            }
            auto const cur     = static_cast<std::uint32_t>(bytes_.size());
            auto const aligned = align_up_u32(cur, alignment);
            push_zeros(aligned - cur);
        }

        void patch_u32(std::size_t offset, std::uint32_t value) noexcept
        {
            std::memcpy(bytes_.data() + offset, &value, 4);
        }

        void patch_u64(std::size_t offset, std::uint64_t value) noexcept
        {
            std::memcpy(bytes_.data() + offset, &value, 8);
        }

      private:

        std::vector<std::uint8_t> bytes_;
    };

    // Dense bit set backed by 64-bit words.
    class BitSet
    {
      public:

        BitSet() = default;

        explicit BitSet(std::uint32_t bit_count)
        {
            reset_size(bit_count);
        }

        void reset_size(std::uint32_t bit_count)
        {
            bit_count_     = bit_count;
            std::size_t nw = (static_cast<std::size_t>(bit_count) + 63u) / 64u;
            words_.assign(nw == 0 ? 1u : nw, 0ull);
        }

        void clear() noexcept
        {
            std::fill(words_.begin(), words_.end(), 0ull);
        }

        [[nodiscard]] std::uint32_t bit_count() const noexcept
        {
            return bit_count_;
        }

        [[nodiscard]] std::span<std::uint64_t const> words() const noexcept
        {
            return words_;
        }

        [[nodiscard]] bool test(std::uint32_t bit) const noexcept
        {
            return ((words_[bit >> 6] >> (bit & 63u)) & 1ull) != 0ull;
        }

        void set(std::uint32_t bit) noexcept
        {
            words_[bit >> 6] |= 1ull << (bit & 63u);
        }

        void reset(std::uint32_t bit) noexcept
        {
            words_[bit >> 6] &= ~(1ull << (bit & 63u));
        }

        // *this |= src; returns true if changed.
        bool union_with(BitSet const& src) noexcept
        {
            std::size_t const nw =
                (static_cast<std::size_t>(bit_count_) + 63u) / 64u;
            bool changed = false;
            for (std::size_t i = 0; i < nw; ++i)
            {
                std::uint64_t const merged = words_[i] | src.words_[i];
                changed |= (merged != words_[i]);
                words_[i] = merged;
            }
            return changed;
        }

        // *this |= (src & ~mask); returns true if changed.
        bool union_minus(BitSet const& src, BitSet const& mask) noexcept
        {
            std::size_t const nw =
                (static_cast<std::size_t>(bit_count_) + 63u) / 64u;
            bool changed = false;
            for (std::size_t i = 0; i < nw; ++i)
            {
                std::uint64_t const merged =
                    words_[i] | (src.words_[i] & ~mask.words_[i]);
                changed |= (merged != words_[i]);
                words_[i] = merged;
            }
            return changed;
        }

      private:

        std::vector<std::uint64_t> words_;
        std::uint32_t              bit_count_ = 0;
    };

    // Contiguous-pool string interner with stable insertion-ordered IDs.
    class StringInterner
    {
      public:

        struct Entry
        {
            std::uint32_t offset = 0;
            std::uint32_t length = 0;
        };

        StringInterner() = default;

        [[nodiscard]] std::uint32_t count() const noexcept
        {
            return static_cast<std::uint32_t>(entries_.size());
        }

        [[nodiscard]] std::uint32_t intern(std::string_view text)
        {
            if (table_.empty() || entries_.size() * 2 >= table_.size())
            {
                rehash(
                    table_.empty()
                        ? 64u
                        : static_cast<std::uint32_t>(table_.size() * 2)
                );
            }
            std::uint32_t const mask =
                static_cast<std::uint32_t>(table_.size() - 1);
            std::uint32_t slot = hash_fnv1a(text) & mask;
            while (table_[slot] != invalid_id)
            {
                std::uint32_t const id = table_[slot];
                if (get(id) == text)
                {
                    return id;
                }
                slot = (slot + 1u) & mask;
            }
            auto const offset = static_cast<std::uint32_t>(pool_.size());
            auto const length = static_cast<std::uint32_t>(text.size());
            pool_.append(text);
            pool_.push_back('\0');
            auto const id = static_cast<std::uint32_t>(entries_.size());
            entries_.push_back(Entry{offset, length});
            table_[slot] = id;
            return id;
        }

        [[nodiscard]] std::uint32_t find(std::string_view text) const noexcept
        {
            if (table_.empty())
            {
                return invalid_id;
            }
            std::uint32_t const mask =
                static_cast<std::uint32_t>(table_.size() - 1);
            std::uint32_t slot = hash_fnv1a(text) & mask;
            while (table_[slot] != invalid_id)
            {
                std::uint32_t const id = table_[slot];
                if (get(id) == text)
                {
                    return id;
                }
                slot = (slot + 1u) & mask;
            }
            return invalid_id;
        }

        [[nodiscard]] std::string_view get(std::uint32_t id) const noexcept
        {
            auto const e = entries_[id];
            return {pool_.data() + e.offset, e.length};
        }

        [[nodiscard]] char const* c_str(std::uint32_t id) const noexcept
        {
            return pool_.data() + entries_[id].offset;
        }

      private:

        static constexpr std::uint32_t hash_fnv1a(
            std::string_view text
        ) noexcept
        {
            std::uint32_t h = 2'166'136'261u;
            for (char ch : text)
            {
                h = (h ^ static_cast<std::uint8_t>(ch)) * 16'777'619u;
            }
            return h;
        }

        void rehash(std::uint32_t new_size)
        {
            std::vector<std::uint32_t> next(new_size, invalid_id);
            std::uint32_t const        mask = new_size - 1u;
            for (std::uint32_t id = 0; id < entries_.size(); ++id)
            {
                std::uint32_t slot = hash_fnv1a(get(id)) & mask;
                while (next[slot] != invalid_id)
                {
                    slot = (slot + 1u) & mask;
                }
                next[slot] = id;
            }
            table_ = std::move(next);
        }

        std::string                pool_;
        std::vector<Entry>         entries_;
        std::vector<std::uint32_t> table_;
    };

    using DiagCode     = light::diagnostics::DiagnosticEngineErrorCode;
    using DiagLanguage = light::diagnostics::DiagnosticEngineNaturalLanguageId;
    using DiagBroker   = light::diagnostics::DiagnosticMessageBroker;

    struct DiagContext
    {
        DiagBroker const* broker   = nullptr;
        DiagLanguage      language = DiagLanguage::English;
        std::string       filename;
        std::uint64_t     compilation_id      = 0;
        std::uint64_t     translation_unit_id = 0;
        std::uint64_t     producer_id         = 0;
        std::uint64_t     correlation_id      = 0;
    };

    // Diagnostic sink bridged to light::diagnostics::DiagnosticMessageBroker.
    // Always tracks error_count and a bounded text log locally; when a broker
    // is attached (explicitly or via Diag::global()), every emitted diagnostic
    // is delivered asynchronously to the broker with its typed ErrorCode.
    struct Diag
    {
        static constexpr std::size_t capacity = 1024;

        DiagContext   context{};
        char          text[capacity]{};
        std::uint32_t length      = 0;
        std::uint32_t error_count = 0;

        [[nodiscard]] static Diag with_broker(
            DiagBroker const& broker,
            DiagLanguage      language = DiagLanguage::English,
            std::string_view  filename = {}
        )
        {
            Diag d{};
            d.context.broker   = &broker;
            d.context.language = language;
            d.context.filename = std::string(filename);
            return d;
        }

        [[nodiscard]] static Diag global(
            DiagLanguage     language = DiagLanguage::English,
            std::string_view filename = {}
        )
        {
            return with_broker(DiagBroker::Instance(), language, filename);
        }

        void attach_broker(
            DiagBroker const& broker,
            DiagLanguage      language = DiagLanguage::English,
            std::string_view  filename = {}
        )
        {
            context.broker   = &broker;
            context.language = language;
            if (!filename.empty())
            {
                context.filename = std::string(filename);
            }
        }

        [[nodiscard]] bool ok() const noexcept
        {
            return error_count == 0;
        }

        [[nodiscard]] std::string_view view() const noexcept
        {
            return {text, length};
        }

        void clear() noexcept
        {
            length      = 0;
            error_count = 0;
            text[0]     = '\0';
        }

        void emit(
            DiagCode         code,
            std::string_view detail,
            std::string_view arg0 = {}
        )
        {
            ++error_count;
            append_local(detail);
            if (context.broker == nullptr)
            {
                return;
            }
            light::diagnostics::DiagnosticsEngineRequest req{};
            req.msg = light::diagnostics::DiagnosticEngineMessageProps::Make(
                code,
                context.language
            );
            req.filename               = context.filename;
            req.primary_range.filename = context.filename;
            req.compilation_id         = context.compilation_id;
            req.translation_unit_id    = context.translation_unit_id;
            req.producer_id            = context.producer_id;
            req.correlation_id         = context.correlation_id;
            auto const* desc = light::diagnostics::FindDescriptor(code);
            if (desc == nullptr)
            {
                code = DiagCode::BackendEmissionFailed;
                req.msg =
                    light::diagnostics::DiagnosticEngineMessageProps::Make(
                        code,
                        context.language
                    );
                desc = light::diagnostics::FindDescriptor(code);
            }
            if (desc != nullptr)
            {
                if (desc->argument_count == 0u)
                {
                    if (!detail.empty())
                    {
                        req.note = std::string(detail);
                    }
                }
                else if (desc->argument_count == 1u)
                {
                    std::string_view const primary =
                        arg0.empty() ? detail : arg0;
                    req.arguments.emplace_back(
                        primary.empty() ? "unknown error" : primary
                    );
                    if (!arg0.empty() && !detail.empty() && detail != arg0)
                    {
                        req.note = std::string(detail);
                    }
                }
                else if (desc->argument_count == 2u)
                {
                    if (!arg0.empty())
                    {
                        req.arguments.emplace_back(arg0);
                        req.arguments.emplace_back(
                            detail.empty() ? arg0 : detail
                        );
                    }
                    else
                    {
                        DiagCode const fb =
                            (code == DiagCode::BackendInvalidIr
                             || code == DiagCode::BackendInvalidInstruction)
                                ? DiagCode::BackendInvalidIr
                                : DiagCode::BackendEmissionFailed;
                        req.msg =
                            light::diagnostics::DiagnosticEngineMessageProps::
                                Make(fb, context.language);
                        req.arguments.emplace_back(
                            detail.empty() ? "unknown error" : detail
                        );
                    }
                }
                else
                {
                    for (std::size_t i = 0; i < desc->argument_count; ++i)
                    {
                        req.arguments.emplace_back(
                            (i == 0 && !arg0.empty())
                                ? arg0
                                : (detail.empty() ? "unknown" : detail)
                        );
                    }
                }
            }
            (void)context.broker->Delivery(std::move(req));
        }

        void error_msg(
            std::string_view msg,
            DiagCode         code = DiagCode::BackendEmissionFailed
        )
        {
            emit(code, msg);
        }

        template <typename... Args>
        void error(std::format_string<Args...> fmt, Args&&... args)
        {
            emit(
                DiagCode::BackendEmissionFailed,
                std::format(fmt, std::forward<Args>(args)...)
            );
        }

        template <typename... Args>
        void error_code(
            DiagCode                    code,
            std::format_string<Args...> fmt,
            Args&&... args
        )
        {
            emit(code, std::format(fmt, std::forward<Args>(args)...));
        }

      private:

        void append_local(std::string_view msg) noexcept
        {
            if (length + 2 >= capacity)
            {
                return;
            }
            std::size_t const avail = capacity - length - 2;
            std::size_t const n     = std::min(msg.size(), avail);
            if (n > 0)
            {
                std::memcpy(text + length, msg.data(), n);
                length += static_cast<std::uint32_t>(n);
            }
            text[length++] = '\n';
            text[length]   = '\0';
        }
    };

    inline void diag_emit(
        Diag*            diag,
        DiagCode         code,
        std::string_view detail,
        std::string_view arg0 = {}
    )
    {
        if (diag != nullptr)
        {
            diag->emit(code, detail, arg0);
        }
    }

    inline void diag_error_msg(
        Diag*            diag,
        std::string_view msg,
        DiagCode         code = DiagCode::BackendEmissionFailed
    )
    {
        if (diag != nullptr)
        {
            diag->emit(code, msg);
        }
    }

    template <typename... Args>
    inline void diag_error(
        Diag*                       diag,
        std::format_string<Args...> fmt,
        Args&&... args
    )
    {
        if (diag != nullptr)
        {
            diag->emit(
                DiagCode::BackendEmissionFailed,
                std::format(fmt, std::forward<Args>(args)...)
            );
        }
    }

    template <typename... Args>
    inline void diag_error_code(
        Diag*                       diag,
        DiagCode                    code,
        std::format_string<Args...> fmt,
        Args&&... args
    )
    {
        if (diag != nullptr)
        {
            diag->emit(code, std::format(fmt, std::forward<Args>(args)...));
        }
    }

}  // namespace light::codegen
