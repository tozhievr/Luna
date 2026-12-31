// LunaLint edit planning primitives (RFC-0001 §16): applying edits, conflict
// detection, lexical-equivalence checks, unified diff and guarded writes.
// Rules only *propose*; nothing here is reachable from a plain `check`.
export module lunalint.edits;

import std;
import lunalint.core;
import lunalint.text;

export namespace lunalint::edits
{
    enum class Outcome : std::uint8_t
    {
        Verified,
        Stale,
        Conflict,
        Rejected
    };

    [[nodiscard]] constexpr std::string_view to_string(Outcome o) noexcept
    {
        switch (o)
        {
            case Outcome::Verified:
                return "verified";
            case Outcome::Stale:
                return "stale";
            case Outcome::Conflict:
                return "conflict";
            case Outcome::Rejected:
                return "rejected";
        }
        return "rejected";
    }

    struct GroupCheck
    {
        std::string              group_id;
        std::string              rule;
        Outcome                  outcome = Outcome::Rejected;
        std::string              reason;
        std::vector<std::string> invariants;  // verified invariants
    };

    // Step 1 (§16.2): revision and per-range hash must still match.
    [[nodiscard]] inline std::optional<std::string> check_fresh(
        std::string_view         current,
        std::vector<Edit> const& edits
    )
    {
        for (auto const& e : edits)
        {
            if (e.begin > e.end || e.end > current.size())
            {
                return "edit range lies outside the file";
            }
            auto cut = current.substr(
                static_cast<std::size_t>(e.begin),
                static_cast<std::size_t>(e.end - e.begin)
            );
            if (text::sha256_hex(cut) != e.expected_sha256)
            {
                return "bytes under the edit range changed";
            }
            // UTF-8 boundaries: the range must not split a scalar value.
            auto cont = [&](std::size_t i)
            {
                return i < current.size()
                       && (static_cast<unsigned char>(current[i]) & 0xC0)
                              == 0x80;
            };
            if (cont(static_cast<std::size_t>(e.begin))
                || cont(static_cast<std::size_t>(e.end)))
            {
                return "edit range splits a UTF-8 scalar";
            }
        }
        return std::nullopt;
    }

    // Applies edits right to left. Caller guarantees they do not overlap.
    [[nodiscard]] inline std::string apply(
        std::string_view  base,
        std::vector<Edit> edits
    )
    {
        std::ranges::sort(
            edits,
            [](Edit const& a, Edit const& b)
            {
                return std::tie(a.begin, a.end) > std::tie(b.begin, b.end);
            }
        );
        std::string out(base);
        for (auto const& e : edits)
        {
            out.replace(
                static_cast<std::size_t>(e.begin),
                static_cast<std::size_t>(e.end - e.begin),
                e.replacement
            );
        }
        return out;
    }

    // Step 2: identical replacements merge; overlap or ambiguous insertions are
    // conflicts. Returns the ids of groups that cannot be applied together.
    [[nodiscard]] inline std::set<std::string> find_conflicts(
        std::vector<FixPlan> const& plans
    )
    {
        struct Item
        {
            Edit        e;
            std::string group;
        };

        std::vector<Item> items;
        for (auto const& p : plans)
        {
            for (auto const& e : p.edits)
            {
                items.push_back({e, p.group_id});
            }
        }
        std::ranges::sort(
            items,
            [](Item const& a, Item const& b)
            {
                return std::tie(a.e.file, a.e.begin, a.e.end)
                       < std::tie(b.e.file, b.e.begin, b.e.end);
            }
        );
        std::set<std::string> bad;
        for (std::size_t i = 0; i < items.size(); ++i)
        {
            for (std::size_t j = i + 1;
                 j < items.size() && items[j].e.file == items[i].e.file;
                 ++j)
            {
                auto const& a = items[i].e;
                auto const& b = items[j].e;
                if (b.begin > a.end)
                {
                    break;
                }
                bool identical = a.begin == b.begin && a.end == b.end
                                 && a.replacement == b.replacement;
                if (identical)
                {
                    continue;
                }
                bool a_insert = a.begin == a.end, b_insert = b.begin == b.end;
                bool touching =
                    b.begin == a.end && !a_insert
                    && !b_insert;  // adjacent replacements are independent
                if (touching)
                {
                    continue;
                }
                if (items[i].group != items[j].group)
                {
                    bad.insert(items[i].group);
                    bad.insert(items[j].group);
                }
            }
        }
        return bad;
    }

    // Lexical equivalence for a whitespace-only change (step 4). Significant
    // and comment tokens must have identical class, spelling, line and column;
    // newline tokens must keep their count. Only whitespace tokens may vanish.
    [[nodiscard]] inline std::optional<std::string> same_token_sequence(
        UnitView const& before,
        UnitView const& after
    )
    {
        if (!before.tokens_exact || !after.tokens_exact)
        {
            return "token stream is not exact";
        }
        auto keep = [](UnitView const& u)
        {
            std::vector<Tok> v;
            for (auto const& t : u.tokens)
            {
                if (t.cls != TokClass::Whitespace)
                {
                    v.push_back(t);
                }
            }
            return v;
        };
        auto a = keep(before), b = keep(after);
        if (a.size() != b.size())
        {
            return "token count changed";
        }
        for (std::size_t i = 0; i < a.size(); ++i)
        {
            if (a[i].cls != b[i].cls || a[i].kind != b[i].kind)
            {
                return "token kind changed at index " + std::to_string(i);
            }
            auto sa = std::string_view(before.bytes)
                          .substr(a[i].begin, a[i].end - a[i].begin);
            auto sb = std::string_view(after.bytes)
                          .substr(b[i].begin, b[i].end - b[i].begin);
            if (sa != sb)
            {
                return "token spelling changed at index " + std::to_string(i);
            }
            if (before.lines.line_of(a[i].begin)
                != after.lines.line_of(b[i].begin))
            {
                return "token line changed";
            }
            if (a[i].cls != TokClass::NewLine
                && text::scalar_column(before.bytes, before.lines, a[i].begin)
                       != text::scalar_column(
                           after.bytes,
                           after.lines,
                           b[i].begin
                       ))
            {
                return "token column changed";
            }
        }
        return std::nullopt;
    }

    // Unified diff for edits that keep the line structure (no inserted or
    // removed newlines), which is the only shape produced by automatic fixes.
    [[nodiscard]] inline std::string unified_diff(
        std::string const& path,
        std::string_view   before,
        std::string_view   after,
        std::size_t        context = 2
    )
    {
        auto split = [](std::string_view s)
        {
            std::vector<std::string_view> v;
            std::size_t                   b = 0;
            for (std::size_t i = 0; i < s.size(); ++i)
            {
                if (s[i] == '\n')
                {
                    v.push_back(s.substr(b, i - b));
                    b = i + 1;
                }
            }
            if (b < s.size())
            {
                v.push_back(s.substr(b));
            }
            return v;
        };
        auto a = split(before), b = split(after);
        if (a.size() != b.size())
        {
            return "# diff unavailable: the line structure changed\n";
        }
        std::vector<std::size_t> changed;
        for (std::size_t i = 0; i < a.size(); ++i)
        {
            if (a[i] != b[i])
            {
                changed.push_back(i);
            }
        }
        if (changed.empty())
        {
            return "";
        }
        std::string out = std::format("--- a/{}\n+++ b/{}\n", path, path);
        std::size_t i   = 0;
        while (i < changed.size())
        {
            std::size_t lo = changed[i] > context ? changed[i] - context : 0;
            std::size_t hi = changed[i];
            std::size_t j  = i;
            while (j + 1 < changed.size()
                   && changed[j + 1] <= hi + 2 * context + 1)
            {
                ++j;
                hi = changed[j];
            }
            hi = std::min(a.size() - 1, hi + context);
            out += std::format(
                "@@ -{},{} +{},{} @@\n",
                lo + 1,
                hi - lo + 1,
                lo + 1,
                hi - lo + 1
            );
            for (std::size_t k = lo; k <= hi; ++k)
            {
                bool c = std::ranges::binary_search(changed, k);
                if (c)
                {
                    out += "-" + std::string(a[k]) + "\n";
                    out += "+" + std::string(b[k]) + "\n";
                }
                else
                {
                    out += " " + std::string(a[k]) + "\n";
                }
            }
            i = j + 1;
        }
        return out;
    }

    // Step 7 / §16.3: write via a temporary file in the same directory after a
    // final revision check. Returns an error text, or nullopt on success.
    [[nodiscard]] inline std::optional<std::string> guarded_write(
        std::filesystem::path const& file,
        std::string_view             expected_old_sha256,
        std::string_view             new_bytes
    )
    {
        namespace fs = std::filesystem;
        {
            std::ifstream in(file, std::ios::binary);
            if (!in)
            {
                return "cannot reopen the file for the final revision check";
            }
            std::string cur(
                (std::istreambuf_iterator<char>(in)),
                std::istreambuf_iterator<char>()
            );
            if (text::sha256_hex(cur) != expected_old_sha256)
            {
                return "the file changed after validation (stale revision)";
            }
        }

        auto tmp = file;
        tmp += ".lunalint-tmp";
        {
            std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
            if (!out)
            {
                return "cannot create the temporary file next to the target";
            }
            out.write(
                new_bytes.data(),
                static_cast<std::streamsize>(new_bytes.size())
            );
            out.flush();
            if (!out)
            {
                std::error_code ec;
                fs::remove(tmp, ec);
                return "failed to write the temporary file";
            }
        }
        std::error_code ec;
        fs::permissions(tmp, fs::status(file, ec).permissions(), ec);
        fs::rename(tmp, file, ec);
        if (ec)
        {
            std::error_code ec2;
            fs::remove(tmp, ec2);
            return "atomic replace failed: " + ec.message();
        }
        return std::nullopt;
    }
}  // namespace lunalint::edits
