// Bounded binary envelopes for deferred workers. Integers are little-endian.
// A trusted transport must bind the session/lease to the intended connection.
export module light.ast.streaming.packet;
import std;
export import light.ast.streaming;

export namespace light::ast::stream
{
    struct PacketLimits
    {
        std::size_t max_bytes = 32u << 20, max_values = 8192,
                    max_text = 16u << 20;
    };

    struct ResultEnvelope
    {
        Lease              lease;
        std::vector<Value> values;
    };

    namespace stream_wire
    {
        static_assert(
            sizeof(double) == 8 && std::numeric_limits<double>::is_iec559
        );
        enum class Type : std::uint8_t
        {
            Absent,
            Boolean,
            Unsigned,
            Signed,
            Real,
            Node,
            Source,
            Token,
            Text
        };

        struct Writer
        {
            PacketLimits           limits;
            std::vector<std::byte> bytes;

            void room(std::size_t n)
            {
                if (n > limits.max_bytes - bytes.size())
                {
                    throw std::length_error("Light AST wire: byte budget");
                }
            }

            void number(std::uint64_t n, unsigned count)
            {
                room(count);
                for (unsigned i = 0; i < count; ++i)
                {
                    bytes.push_back(
                        static_cast<std::byte>((n >> (8 * i)) & 0xff)
                    );
                }
            }

            void u8(std::uint8_t n)
            {
                number(n, 1);
            }

            void u16(std::uint16_t n)
            {
                number(n, 2);
            }

            void u32(std::uint32_t n)
            {
                number(n, 4);
            }

            void u64(std::uint64_t n)
            {
                number(n, 8);
            }

            void text(std::string_view s)
            {
                if (s.size() > limits.max_text)
                {
                    throw std::length_error("Light AST wire: text budget");
                }
                u64(s.size());
                room(s.size());
                for (unsigned char c : s)
                {
                    bytes.push_back(static_cast<std::byte>(c));
                }
            }

            void count(std::size_t n)
            {
                if (n > limits.max_values
                    || n > std::numeric_limits<std::uint32_t>::max())
                {
                    throw std::length_error("Light AST wire: value budget");
                }
                u32(static_cast<std::uint32_t>(n));
            }
        };

        struct Reader
        {
            PacketLimits               limits;
            std::span<std::byte const> bytes;
            std::size_t                pos = 0;

            Reader(PacketLimits l, std::span<std::byte const> b)
                : limits(l)
                , bytes(b)
            {
                if (b.size() > l.max_bytes)
                {
                    throw std::length_error("Light AST wire: byte budget");
                }
            }

            std::size_t remaining() const noexcept
            {
                return bytes.size() - pos;
            }

            std::uint64_t number(unsigned count)
            {
                if (count > remaining())
                {
                    throw std::invalid_argument(
                        "Light AST wire: truncated integer"
                    );
                }
                std::uint64_t v = 0;
                for (unsigned i = 0; i < count; ++i)
                {
                    v |= std::uint64_t(
                             std::to_integer<unsigned char>(bytes[pos++])
                         )
                         << (8 * i);
                }
                return v;
            }

            std::uint8_t u8()
            {
                return static_cast<std::uint8_t>(number(1));
            }

            std::uint16_t u16()
            {
                return static_cast<std::uint16_t>(number(2));
            }

            std::uint32_t u32()
            {
                return static_cast<std::uint32_t>(number(4));
            }

            std::uint64_t u64()
            {
                return number(8);
            }

            std::string text()
            {
                auto n = u64();
                if (n > limits.max_text || n > remaining())
                {
                    throw std::length_error(
                        "Light AST wire: invalid text length"
                    );
                }
                std::string s;
                s.resize(static_cast<std::size_t>(n));
                if (n)
                {
                    std::memcpy(
                        s.data(),
                        bytes.data() + pos,
                        static_cast<std::size_t>(n)
                    );
                }
                pos += static_cast<std::size_t>(n);
                return s;
            }

            std::size_t count(std::size_t min_size)
            {
                auto n = u32();
                if (n > limits.max_values || n > remaining() / min_size)
                {
                    throw std::length_error("Light AST wire: invalid count");
                }
                return n;
            }

            bool boolean()
            {
                auto b = u8();
                if (b > 1)
                {
                    throw std::invalid_argument(
                        "Light AST wire: invalid boolean"
                    );
                }
                return b != 0;
            }

            void end() const
            {
                if (remaining())
                {
                    throw std::invalid_argument(
                        "Light AST wire: trailing bytes"
                    );
                }
            }
        };

        inline void header(Writer& w, std::uint8_t kind)
        {
            w.u32(0x4154534c);
            w.u16(1);
            w.u8(kind);
            w.u8(0);
        }

        inline void header(Reader& r, std::uint8_t kind)
        {
            if (r.u32() != 0x4154534c || r.u16() != 1 || r.u8() != kind
                || r.u8() != 0)
            {
                throw std::invalid_argument("Light AST wire: invalid header");
            }
        }

        inline void put(Writer& w, Lease l)
        {
            if (!l.task.session || !l.task.slot || !l.attempt)
            {
                throw std::invalid_argument("Light AST wire: invalid lease");
            }
            w.u64(l.task.session);
            w.u64(l.task.slot);
            w.u64(l.attempt);
        }

        inline Lease get_lease(Reader& r)
        {
            Lease l{{r.u64(), r.u64()}, r.u64()};
            if (!l.task.session || !l.task.slot || !l.attempt)
            {
                throw std::invalid_argument("Light AST wire: invalid lease");
            }
            return l;
        }

        inline void put(Writer& w, Address a)
        {
            w.u64(a.node.store);
            w.u64(a.node.slot);
            w.u8(static_cast<std::uint8_t>(a.field.facet));
            w.u16(static_cast<std::uint16_t>(a.field.role));
            w.u32(a.field.ordinal);
        }

        inline Address get_address(Reader& r, std::uint64_t session)
        {
            Address a{
                {r.u64(), r.u64()},
                {static_cast<Facet>(r.u8()),
                 static_cast<Role>(r.u16()),
                 r.u32()}
            };
            if (a.node.store != session || !a.node.slot
                || !streaming_detail::valid(a.field))
            {
                throw std::invalid_argument("Light AST wire: invalid address");
            }
            return a;
        }

        inline void put(Writer& w, Value const& v)
        {
            if (v.absent())
            {
                w.u8(static_cast<std::uint8_t>(Type::Absent));
            }
            else if (auto p = v.get<bool>())
            {
                w.u8(static_cast<std::uint8_t>(Type::Boolean));
                w.u8(*p);
            }
            else if (auto p = v.get<std::uint64_t>())
            {
                w.u8(static_cast<std::uint8_t>(Type::Unsigned));
                w.u64(*p);
            }
            else if (auto p = v.get<std::int64_t>())
            {
                w.u8(static_cast<std::uint8_t>(Type::Signed));
                w.u64(std::bit_cast<std::uint64_t>(*p));
            }
            else if (auto p = v.get<double>())
            {
                w.u8(static_cast<std::uint8_t>(Type::Real));
                w.u64(std::bit_cast<std::uint64_t>(*p));
            }
            else if (auto p = v.get<NodeId>())
            {
                w.u8(static_cast<std::uint8_t>(Type::Node));
                w.u64(p->store);
                w.u64(p->slot);
            }
            else if (auto p = v.get<SourceSpan>())
            {
                w.u8(static_cast<std::uint8_t>(Type::Source));
                w.u64(p->file.session);
                w.u64(p->file.slot);
                w.u64(p->range.begin);
                w.u64(p->range.length);
            }
            else if (auto p = v.get<TokenKind>())
            {
                w.u8(static_cast<std::uint8_t>(Type::Token));
                w.u16(static_cast<std::uint16_t>(*p));
            }
            else if (auto p = v.get<Value::Text>(); p && *p)
            {
                w.u8(static_cast<std::uint8_t>(Type::Text));
                w.text(**p);
            }
            else
            {
                throw std::invalid_argument("Light AST wire: invalid value");
            }
        }

        inline Value get_value(Reader& r)
        {
            switch (static_cast<Type>(r.u8()))
            {
                case Type::Absent:
                    return {};
                case Type::Boolean:
                    return Value::boolean(r.boolean());
                case Type::Unsigned:
                    return Value::u64(r.u64());
                case Type::Signed:
                    return Value::i64(std::bit_cast<std::int64_t>(r.u64()));
                case Type::Real:
                    return Value::real(std::bit_cast<double>(r.u64()));
                case Type::Node:
                    return Value::node({r.u64(), r.u64()});
                case Type::Source:
                    return Value::source(
                        {{r.u64(), r.u64()}, {r.u64(), r.u64()}}
                    );
                case Type::Token:
                    return Value::token(static_cast<TokenKind>(r.u16()));
                case Type::Text:
                    return Value::text(r.text());
                default:
                    throw std::invalid_argument(
                        "Light AST wire: unknown value tag"
                    );
            }
        }

        inline void put(Writer& w, Read const& v)
        {
            put(w, v.address);
            w.u64(v.version);
            w.u8(static_cast<std::uint8_t>(v.state));
            put(w, v.value);
        }

        inline Read get_read(Reader& r, std::uint64_t session)
        {
            Read v;
            v.address = get_address(r, session);
            v.version = r.u64();
            v.state   = static_cast<Readiness>(r.u8());
            v.value   = get_value(r);
            if (v.state > Readiness::Final
                || (v.state == Readiness::Missing && !v.value.absent())
                || (v.state != Readiness::Missing && !v.version)
                || (v.state == Readiness::Available && v.value.absent()))
            {
                throw std::invalid_argument(
                    "Light AST wire: inconsistent field state"
                );
            }
            return v;
        }
    }  // namespace stream_wire

    [[nodiscard]] inline std::vector<std::byte> EncodeWork(
        Work const&  work,
        PacketLimits limits = {}
    )
    {
        stream_wire::Writer w{limits, {}};
        stream_wire::header(w, 1);
        stream_wire::put(w, work.lease);
        w.u64(work.operation);
        w.u8(work.final_inputs);
        if (work.inputs.size() > limits.max_values
            || work.outputs.size() > limits.max_values - work.inputs.size()
            || work.outputs.empty())
        {
            throw std::length_error("Light AST wire: work arity");
        }
        w.count(work.inputs.size());
        for (auto& x : work.inputs)
        {
            stream_wire::put(w, x);
        }
        w.count(work.outputs.size());
        for (auto& x : work.outputs)
        {
            stream_wire::put(w, x);
        }
        return std::move(w.bytes);
    }

    [[nodiscard]] inline Work DecodeWork(
        std::span<std::byte const> bytes,
        PacketLimits               limits = {}
    )
    {
        stream_wire::Reader r(limits, bytes);
        stream_wire::header(r, 1);
        Work w;
        w.lease        = stream_wire::get_lease(r);
        w.operation    = r.u64();
        w.final_inputs = r.boolean();
        auto n         = r.count(33);
        w.inputs.reserve(n);
        bool all_final = true;
        for (std::size_t i = 0; i < n; ++i)
        {
            auto v = stream_wire::get_read(r, w.lease.task.session);
            if (!v.ready())
            {
                throw std::invalid_argument(
                    "Light AST wire: unavailable input"
                );
            }
            all_final = all_final && v.final();
            w.inputs.push_back(std::move(v));
        }
        if (all_final != w.final_inputs)
        {
            throw std::invalid_argument("Light AST wire: readiness mismatch");
        }
        n = r.count(33);
        if (!n || n > limits.max_values - w.inputs.size())
        {
            throw std::length_error("Light AST wire: work arity");
        }
        w.outputs.reserve(n);
        for (std::size_t i = 0; i < n; ++i)
        {
            auto v = stream_wire::get_read(r, w.lease.task.session);
            if (v.final())
            {
                throw std::invalid_argument("Light AST wire: final output");
            }
            w.outputs.push_back(std::move(v));
        }
        r.end();
        return w;
    }

    [[nodiscard]] inline std::vector<std::byte> EncodeResult(
        Lease                  lease,
        std::span<Value const> values,
        PacketLimits           limits = {}
    )
    {
        stream_wire::Writer w{limits, {}};
        stream_wire::header(w, 2);
        stream_wire::put(w, lease);
        w.count(values.size());
        for (auto& v : values)
        {
            stream_wire::put(w, v);
        }
        return std::move(w.bytes);
    }

    [[nodiscard]] inline ResultEnvelope DecodeResult(
        std::span<std::byte const> bytes,
        PacketLimits               limits = {}
    )
    {
        stream_wire::Reader r(limits, bytes);
        stream_wire::header(r, 2);
        ResultEnvelope out;
        out.lease = stream_wire::get_lease(r);
        auto n    = r.count(1);
        out.values.reserve(n);
        for (std::size_t i = 0; i < n; ++i)
        {
            out.values.push_back(stream_wire::get_value(r));
        }
        r.end();
        return out;
    }

    // Host uses only lease + output order from the remote envelope. Field IDs,
    // readiness and version stamps remain authoritative in CompilationGraph.
    [[nodiscard]] inline Delivery Deliver(
        CompilationGraph&          graph,
        std::span<std::byte const> bytes,
        PacketLimits               limits = {}
    )
    {
        auto result = DecodeResult(bytes, limits);
        return graph.commit_values(result.lease, result.values);
    }
}  // namespace light::ast::stream
