// Immutable byte-addressed piece table. No preprocessing, no implicit
// flattening.
export module light.ast.source;
import std;

export namespace light::ast
{
    using ByteOffset = std::uint64_t;

    struct ByteRange
    {
        ByteOffset begin = 0, length = 0;

        constexpr bool fits(ByteOffset size) const noexcept
        {
            return begin <= size && length <= size - begin;
        }

        constexpr ByteOffset end() const
        {
            if (!fits(std::numeric_limits<ByteOffset>::max()))
            {
                throw std::overflow_error("Light AST: range overflow");
            }
            return begin + length;
        }

        friend constexpr bool operator==(ByteRange, ByteRange) = default;
    };

    struct SourceLimits
    {
        ByteOffset  max_bytes              = 1ull << 32;
        std::size_t max_pieces             = 1u << 20;
        std::size_t max_line_index_entries = 2u << 20;
    };

    struct SourceFingerprint
    {
        ByteOffset            length;
        std::uint64_t         lane0, lane1;
        friend constexpr bool operator==(SourceFingerprint, SourceFingerprint) =
            default;
    };

    struct SourcePosition
    {
        ByteOffset row = 1, column = 1;
    };

    class SourceText final
    {
        struct Piece
        {
            std::shared_ptr<std::string const> storage;
            ByteOffset                         offset, length, end;
        };

        struct Data
        {
            std::vector<Piece> pieces;
            ByteOffset         size = 0;
            SourceLimits       limits;

            struct LineBreak
            {
                ByteOffset after_first, after_full;
            };

            mutable std::once_flag         line_once;
            mutable std::vector<LineBreak> line_index;
            mutable bool                   line_index_complete = false;
        };

        std::shared_ptr<Data const> data_;

        explicit SourceText(std::shared_ptr<Data const> d)
            : data_(std::move(d))
        {}

        static void append(
            Data&                              d,
            std::shared_ptr<std::string const> s,
            ByteOffset                         off,
            ByteOffset                         n
        )
        {
            if (!n)
            {
                return;
            }
            if (!s || !ByteRange{off, n}.fits(s->size())
                || n > d.limits.max_bytes - d.size)
            {
                throw std::length_error("Light AST: source budget/range");
            }
            if (!d.pieces.empty())
            {
                auto& p = d.pieces.back();
                if (p.storage == s && p.offset + p.length == off)
                {
                    p.length += n;
                    p.end += n;
                    d.size += n;
                    return;
                }
            }
            if (d.pieces.size() >= d.limits.max_pieces)
            {
                throw std::length_error("Light AST: piece budget");
            }
            d.pieces.push_back({std::move(s), off, n, d.size + n});
            d.size += n;
        }

        auto first(ByteOffset off) const
        {
            return std::upper_bound(
                data_->pieces.begin(),
                data_->pieces.end(),
                off,
                [](ByteOffset n, Piece const& p)
                {
                    return n < p.end;
                }
            );
        }

        template <class F>
        void pieces(ByteRange r, F&& f) const
        {
            if (!r.fits(size()))
            {
                throw std::out_of_range("Light AST: source slice");
            }
            if (!r.length)
            {
                return;
            }
            auto it   = first(r.begin);
            auto at   = r.begin;
            auto left = r.length;
            while (left)
            {
                auto const local = at - (it->end - it->length);
                auto const n     = std::min(left, it->length - local);
                f(*it, it->offset + local, n);
                at += n;
                left -= n;
                ++it;
            }
        }

      public:

        // Owns backing bytes; a view may only be retained while this Slice
        // lives.
        class Slice final
        {
            friend class SourceText;
            std::shared_ptr<std::string const> storage_;
            ByteOffset                         offset_ = 0, length_ = 0;

            Slice(
                std::shared_ptr<std::string const> p,
                ByteOffset                         o,
                ByteOffset                         n
            )
                : storage_(std::move(p))
                , offset_(o)
                , length_(n)
            {}

          public:

            [[nodiscard]] std::string_view view() const& noexcept
            {
                if (!storage_)
                {
                    return {};
                }
                return std::string_view(*storage_).substr(
                    static_cast<std::size_t>(offset_),
                    static_cast<std::size_t>(length_)
                );
            }

            std::string_view view() const&& = delete;

            [[nodiscard]] auto owner() const noexcept
            {
                return storage_;
            }

            [[nodiscard]] ByteOffset offset() const noexcept
            {
                return offset_;
            }

            [[nodiscard]] ByteOffset size() const noexcept
            {
                return length_;
            }
        };

        explicit SourceText(std::string text = {}, SourceLimits limits = {})
        {
            if (!limits.max_pieces || text.size() > limits.max_bytes)
            {
                throw std::length_error("Light AST: source limits");
            }
            auto d    = std::make_shared<Data>();
            d->limits = limits;
            auto n    = text.size();
            if (n)
            {
                append(
                    *d,
                    std::make_shared<std::string const>(std::move(text)),
                    0,
                    n
                );
            }
            data_ = std::move(d);
        }

        SourceText(SourceText const&) noexcept            = default;
        SourceText& operator=(SourceText const&) noexcept = default;

        // Copy the small handle on move too: moved-from source remains usable.
        SourceText(SourceText&& other) noexcept
            : data_(other.data_)
        {}

        SourceText& operator=(SourceText&& other) noexcept
        {
            data_ = other.data_;
            return *this;
        }

        [[nodiscard]] ByteOffset size() const noexcept
        {
            return data_->size;
        }

        [[nodiscard]] bool same_storage(SourceText const& other) const noexcept
        {
            return data_ == other.data_;
        }

        [[nodiscard]] std::size_t piece_count() const noexcept
        {
            return data_->pieces.size();
        }

        [[nodiscard]] SourceLimits limits() const noexcept
        {
            return data_->limits;
        }

        template <class F>
        void visit(ByteRange r, F&& f) const
        {
            pieces(
                r,
                [&](Piece const& p, ByteOffset o, ByteOffset n)
                {
                    f(std::string_view(*p.storage)
                          .substr(
                              static_cast<std::size_t>(o),
                              static_cast<std::size_t>(n)
                          ));
                }
            );
        }

        [[nodiscard]] std::string copy(ByteRange r) const
        {
            if (!r.fits(size()) || r.length > std::string{}.max_size())
            {
                throw std::out_of_range("Light AST: source copy");
            }
            std::string out;
            out.reserve(static_cast<std::size_t>(r.length));
            visit(
                r,
                [&](std::string_view v)
                {
                    out.append(v);
                }
            );
            return out;
        }

        // Non-cryptographic identity check for accidental stale/wrong-source
        // packets. Never use as an authentication or adversarial integrity
        // primitive.
        [[nodiscard]] SourceFingerprint fingerprint(ByteRange r) const
        {
            SourceFingerprint h{
                r.length,
                14'695'981'039'346'656'037ull,
                0x243f'6a88'85a3'08d3ull
            };
            visit(
                r,
                [&](std::string_view bytes)
                {
                    for (unsigned char c : bytes)
                    {
                        h.lane0 = (h.lane0 ^ c) * 1'099'511'628'211ull;
                        h.lane1 = std::rotl(
                                      h.lane1 ^ static_cast<std::uint64_t>(c),
                                      13
                                  )
                                  * 0x9e37'79b1'85eb'ca87ull;
                    }
                }
            );
            return h;
        }

        [[nodiscard]] std::string flatten() const
        {
            return copy({0, size()});
        }

        [[nodiscard]] bool equals(ByteRange r, std::string_view text) const
        {
            if (!r.fits(size()) || r.length != text.size())
            {
                return false;
            }
            bool        equal  = true;
            std::size_t offset = 0;
            visit(
                r,
                [&](std::string_view v)
                {
                    if (v != text.substr(offset, v.size()))
                    {
                        equal = false;
                    }
                    offset += v.size();
                }
            );
            return equal;
        }

        [[nodiscard]] Slice slice(ByteRange r) const
        {
            if (!r.fits(size()))
            {
                throw std::out_of_range("Light AST: source slice");
            }
            if (!r.length)
            {
                return Slice({}, 0, 0);
            }
            auto it    = first(r.begin);
            auto local = r.begin - (it->end - it->length);
            if (r.length <= it->length - local)
            {
                return Slice(it->storage, it->offset + local, r.length);
            }
            // Exactly one copy only when a spelling crosses backing-buffer
            // boundaries.
            return Slice(
                std::make_shared<std::string const>(copy(r)),
                0,
                r.length
            );
        }

        [[nodiscard]] SourceText edit(
            ByteRange   erased,
            std::string inserted
        ) const
        {
            if (!erased.fits(size()))
            {
                throw std::out_of_range("Light AST: edit range");
            }
            if (inserted.size()
                > data_->limits.max_bytes - (size() - erased.length))
            {
                throw std::length_error("Light AST: edit byte budget");
            }
            if (!erased.length && inserted.empty())
            {
                return *this;
            }
            auto d    = std::make_shared<Data>();
            d->limits = data_->limits;
            auto add  = [&](Piece const& p, ByteOffset off, ByteOffset n)
            {
                append(*d, p.storage, off, n);
            };
            pieces({0, erased.begin}, add);
            auto n = inserted.size();
            if (n)
            {
                append(
                    *d,
                    std::make_shared<std::string const>(std::move(inserted)),
                    0,
                    n
                );
            }
            pieces({erased.end(), size() - erased.end()}, add);
            return SourceText(std::move(d));
        }

        // Coordinates match Light lexer: 1-based row/column, UTF-8 bytes, CRLF
        // one newline. A bounded lazy line index is shared by all readers of
        // the same snapshot.
        [[nodiscard]] SourcePosition position(ByteOffset offset) const
        {
            if (offset > size())
            {
                throw std::out_of_range("Light AST: position outside source");
            }
            std::call_once(
                data_->line_once,
                [this]
                {
                    if (!data_->limits.max_line_index_entries)
                    {
                        return;
                    }
                    std::vector<Data::LineBreak> index;
                    ByteOffset                   at = 0;
                    bool                         cr = false, overflow = false;
                    visit(
                        {0, size()},
                        [&](std::string_view v)
                        {
                            if (overflow)
                            {
                                return;
                            }
                            for (char c : v)
                            {
                                ++at;
                                if (c == '\n' && cr)
                                {
                                    index.back().after_full = at;
                                    cr                      = false;
                                    continue;
                                }
                                if (c == '\r' || c == '\n')
                                {
                                    if (index.size()
                                        >= data_->limits.max_line_index_entries)
                                    {
                                        overflow = true;
                                        break;
                                    }
                                    index.push_back({at, at});
                                }
                                cr = c == '\r';
                            }
                        }
                    );
                    if (!overflow)
                    {
                        data_->line_index          = std::move(index);
                        data_->line_index_complete = true;
                    }
                }
            );
            if (data_->line_index_complete)
            {
                auto& index = data_->line_index;
                auto  it    = std::upper_bound(
                    index.begin(),
                    index.end(),
                    offset,
                    [](ByteOffset n, Data::LineBreak const& b)
                    {
                        return n < b.after_first;
                    }
                );
                if (it == index.begin())
                {
                    return {1, offset + 1};
                }
                return {
                    static_cast<ByteOffset>(it - index.begin()) + 1,
                    offset - std::min(offset, (it - 1)->after_full) + 1
                };
            }
            // Fallback when the line-index budget is exceeded; no unbounded
            // metadata allocation.
            SourcePosition p;
            bool           cr = false;
            visit(
                {0, offset},
                [&](std::string_view v)
                {
                    for (char c : v)
                    {
                        if (c == '\r')
                        {
                            ++p.row;
                            p.column = 1;
                            cr       = true;
                        }
                        else if (c == '\n')
                        {
                            if (!cr)
                            {
                                ++p.row;
                            }
                            p.column = 1;
                            cr       = false;
                        }
                        else
                        {
                            ++p.column;
                            cr = false;
                        }
                    }
                }
            );
            return p;
        }
    };
}  // namespace light::ast
