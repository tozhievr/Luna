// RFC-0001 §11.1: JSON-RPC 2.0 envelope + Content-Length framing for LSP.
export module cppls.lsp;

import std;
import cppls.json;
import cppls.text;

export namespace cppls::lsp
{

    enum class ErrorCode : std::int32_t
    {
        ParseError           = -32'700,
        InvalidRequest       = -32'600,
        MethodNotFound       = -32'601,
        InvalidParams        = -32'602,
        InternalError        = -32'603,
        ServerNotInitialized = -32'002,
        RequestCancelled     = -32'800,
        ContentModified      = -32'801,
        ServerCancelled      = -32'802,
        RequestFailed        = -32'803,
    };

    struct RequestId
    {
        bool        is_string = false;
        std::string key;  // exact numeric lexeme or string text

        [[nodiscard]] std::string map_key() const
        {
            return (is_string ? "s:" : "n:") + key;
        }

        [[nodiscard]] json::Value to_json() const
        {
            return is_string ? json::Value(key)
                             : json::Value(json::Number{key, false});
        }
    };

    enum class Kind : std::uint8_t
    {
        Request,
        Notification,
        Response,
        Invalid
    };

    struct Message
    {
        Kind                     kind = Kind::Invalid;
        std::optional<RequestId> id;
        std::string              method;
        json::Value              params;
        ErrorCode   error = ErrorCode::InvalidRequest;  // when kind == Invalid
        std::string detail;
    };

    [[nodiscard]] inline Message decode(std::string_view raw)
    {
        Message m;
        auto    bad = [&](ErrorCode c, std::string d)
        {
            m.kind   = Kind::Invalid;
            m.error  = c;
            m.detail = std::move(d);
            return m;
        };
        auto parsed = json::parse(raw);
        if (!parsed)
        {
            return bad(ErrorCode::ParseError, parsed.error.message);
        }
        auto const& root = *parsed.value;
        if (!root.is_object())
        {
            return bad(ErrorCode::InvalidRequest, "message must be an object");
        }
        auto const* ver = root.find("jsonrpc");
        if (!ver || !ver->as_string() || *ver->as_string() != "2.0")
        {
            return bad(ErrorCode::InvalidRequest, "jsonrpc must be \"2.0\"");
        }

        if (auto const* id = root.find("id"))
        {
            if (id->as_string())
            {
                m.id = RequestId{true, *id->as_string()};
            }
            else if (id->as_i64())
            {
                m.id = RequestId{false, id->as_number()->raw};
            }
            else
            {
                return bad(
                    ErrorCode::InvalidRequest,
                    "id must be a string or an integer"
                );
            }
        }
        auto const* meth = root.find("method");
        if (!meth)
        {
            if (m.id && (root.find("result") || root.find("error")))
            {
                m.kind = Kind::Response;
                return m;
            }
            return bad(ErrorCode::InvalidRequest, "missing method");
        }
        if (!meth->as_string() || meth->as_string()->empty())
        {
            return bad(
                ErrorCode::InvalidRequest,
                "method must be a non-empty string"
            );
        }
        m.method = *meth->as_string();
        if (auto const* p = root.find("params"))
        {
            m.params = *p;
        }
        m.kind = m.id ? Kind::Request : Kind::Notification;
        return m;
    }

    [[nodiscard]] inline std::string response(
        RequestId const& id,
        json::Value      result
    )
    {
        json::Value o = json::Value::object();
        o.set("jsonrpc", "2.0");
        o.set("id", id.to_json());
        o.set("result", std::move(result));
        return json::encode(o);
    }

    [[nodiscard]] inline std::string failure(
        std::optional<RequestId> const& id,
        ErrorCode                       code,
        std::string_view                message
    )
    {
        json::Value err = json::Value::object();
        err.set("code", static_cast<std::int64_t>(code));
        err.set("message", message);
        json::Value o = json::Value::object();
        o.set("jsonrpc", "2.0");
        o.set("id", id ? id->to_json() : json::Value(nullptr));
        o.set("error", std::move(err));
        return json::encode(o);
    }

    [[nodiscard]] inline std::string notification(
        std::string_view method,
        json::Value      params
    )
    {
        json::Value o = json::Value::object();
        o.set("jsonrpc", "2.0");
        o.set("method", method);
        o.set("params", std::move(params));
        return json::encode(o);
    }

    [[nodiscard]] inline json::Value range_to_json(text::Range r)
    {
        auto pos = [](text::Position p)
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

    // ── Framing ──────────────────────────────────────────────────────────────

    struct FrameLimits
    {
        std::size_t max_header_bytes  = 8 * 1024;
        std::size_t max_message_bytes = 64u * 1024 * 1024;
    };

    // Returns nullopt on EOF or a malformed/oversized frame (the stream cannot
    // be resynchronized).
    [[nodiscard]] inline std::optional<std::string> read_frame(
        std::istream& in,
        FrameLimits   lim = {}
    )
    {
        std::size_t header_bytes = 0, length = 0;
        bool        have_length = false;
        std::string line;
        while (std::getline(in, line))
        {
            header_bytes += line.size() + 1;
            if (header_bytes > lim.max_header_bytes)
            {
                return std::nullopt;
            }
            if (!line.empty() && line.back() == '\r')
            {
                line.pop_back();
            }
            if (line.empty())
            {
                break;
            }
            constexpr std::string_view key = "Content-Length:";
            if (line.size() >= key.size()
                && std::equal(
                    key.begin(),
                    key.end(),
                    line.begin(),
                    [](char a, char b)
                    {
                        return std::tolower(static_cast<unsigned char>(a))
                               == std::tolower(static_cast<unsigned char>(b));
                    }
                ))
            {
                std::string_view v = std::string_view(line).substr(key.size());
                while (!v.empty() && v.front() == ' ')
                {
                    v.remove_prefix(1);
                }
                auto r = std::from_chars(v.data(), v.data() + v.size(), length);
                if (r.ec != std::errc{} || r.ptr != v.data() + v.size()
                    || have_length)
                {
                    return std::nullopt;
                }
                have_length = true;
            }
        }
        if (!have_length || length == 0 || length > lim.max_message_bytes)
        {
            return std::nullopt;
        }
        std::string body(length, '\0');
        in.read(body.data(), static_cast<std::streamsize>(length));
        if (static_cast<std::size_t>(in.gcount()) != length)
        {
            return std::nullopt;
        }
        return body;
    }

    inline void write_frame(std::ostream& out, std::string_view body)
    {
        out << "Content-Length: " << body.size() << "\r\n\r\n"
            << body << std::flush;
    }

}  // namespace cppls::lsp
