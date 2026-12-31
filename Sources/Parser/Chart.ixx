/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Parser.Forest;
import Lexer.Lookup;

export namespace luna::parse
{
    class Chart
    {
        Storage data_;
        lex::Options profile_;
        Symbol start_ = none;
        Site site_;
        Index heads_[2048];
        Index waits_[8192];
        Symbol queue_[tables::nonterminals];
        Index empty_[tables::nonterminals];
        Index column_ = 0;
        std::uint64_t budget_ = 0;

        auto Exhaust(Resource what) noexcept -> bool
        {
            status = Status::Limit;
            resource = what;
            return false;
        }

        auto Step() noexcept -> bool
        {
            if (stats.steps >= budget_) return Exhaust(Resource::Steps);
            ++stats.steps;
            return true;
        }

        auto ValidToken(lex::Kind kind, Text raw) const noexcept -> bool
        {
            if (lex::TokenName(kind).empty()) return false;
            if (kind == lex::Kind::IntegerLiteralOctalExplicit) return profile_.cpp29;
            if (kind == lex::Kind::ExperimentalUnicodeOperator) return profile_.unicode_operators;
            if (kind == lex::Kind::ExperimentalTemplateStringBegin) return profile_.template_strings;
            bool id = kind == lex::Kind::Identifier;
            if (!id && lex::Spelling(kind).empty()) return true;
            auto options = profile_;
            options.contextual_keywords = !id;
            auto actual = lex::Lookup(raw, options);
            if (id) return actual == lex::Kind::Invalid || actual == kind;
            if (actual == kind) return true;
            // Compare the logical spelling of line-spliced keywords.
            char compact[32];
            Index n = 0;
            for (std::size_t i = 0; i < raw.size(); ++i)
            {
                if (raw[i] == '\\' && lex::Newline(lex::At(raw, i + 1)))
                {
                    ++i;
                    if (raw[i] == '\r' && lex::At(raw, i + 1) == '\n') ++i;
                }
                else
                {
                    if (n == sizeof(compact)) return false;
                    compact[n++] = raw[i];
                }
            }
            return lex::Lookup(written(buffer(compact), n), options) == kind;
        }

        auto GetColumn(std::size_t end, lex::Kind token) noexcept -> bool
        {
            if (stats.columns >= data_.columns.size()) return Exhaust(Resource::Columns);
            column_ = stats.columns++;
            auto& c = data_.columns[column_];
            c.first = stats.states;
            c.limit = stats.states;
            c.previous_end = end;
            c.next_begin = end;
            c.token = token;
            for (Index i = 0; i < (tables::nonterminals + 63) / 64; ++i) c.predicted[i] = 0;
            root = none;
            return true;
        }

        auto Add(Index rule, Index dot, Index origin, Index left, Index right) noexcept -> bool
        {
            if (!Step()) return false;
            bool done = tables::offset[rule] + dot == tables::offset[rule + 1];
            Symbol lhs = tables::lhs[rule];
            Index key = done ? tables::rules * 32 + lhs : rule * 32 + dot;
            Index bucket = (key * 2654435761u + origin * 40503u) & 2047u;
            auto& c = data_.columns[column_];
            Index node = heads_[bucket];
            while (node != none && node >= c.first)
            {
                const auto& item = data_.states[node];
                if (item.origin == origin && (done
                    ? tables::lhs[item.rule] == lhs && item.Next() == none
                    : item.rule == rule && item.dot == dot)) break;
                if (!Step()) return false;
                node = item.link;
            }
            if (node == none || node < c.first)
            {
                if (stats.states >= data_.states.size()) return Exhaust(Resource::States);
                node = stats.states++;
                auto& item = data_.states[node];
                item.rule = rule;
                item.dot = dot;
                item.origin = origin;
                item.end = column_;
                item.first = none;
                item.link = heads_[bucket];
                item.waiting = none;
                heads_[bucket] = node;
                c.limit = stats.states;
                if (done && origin == column_) empty_[lhs] = node;
                if (done && origin == 0 && lhs == start_) root = node;
            }
            auto& state = data_.states[node];
            for (Index i = state.first; i != none; i = data_.alternatives[i].next)
            {
                if (!Step()) return false;
                const auto& edge = data_.alternatives[i];
                if (edge.rule == rule && edge.left == left && edge.right == right) return true;
            }
            if (stats.alternatives >= data_.alternatives.size()) return Exhaust(Resource::Alternatives);
            Index id = stats.alternatives++;
            auto& edge = data_.alternatives[id];
            edge.rule = rule;
            edge.left = left;
            edge.right = right;
            edge.next = state.first;
            state.first = id;
            return true;
        }

        // A set of predicted symbols replaces hundreds of zero-dot
        // states per position. Only materialize a prefix once it matches.
        auto Predict(Symbol symbol) noexcept -> bool
        {
            auto& c = data_.columns[column_];
            if (c.Contains(symbol)) return true;
            Index count = 1;
            queue_[0] = symbol;
            c.predicted[symbol / 64] |= 1ull << (symbol % 64);
            for (Index i = 0; i < count; ++i)
            {
                Symbol s = queue_[i];
                for (Index p = tables::index[s]; p < tables::index[s + 1]; ++p)
                {
                    if (!Step()) return false;
                    Index rule = tables::productions[p];
                    if (!Enabled(rule, profile_)) continue;
                    Index begin = tables::offset[rule];
                    if (begin == tables::offset[rule + 1])
                    {
                        if (!Add(rule, 0, column_, none, none)) return false;
                        continue;
                    }
                    Symbol first = tables::rhs[begin];
                    if (first >= tables::nonterminals) continue;
                    if (!c.Contains(first))
                    {
                        c.predicted[first / 64] |= 1ull << (first % 64);
                        queue_[count++] = first;
                    }
                    Index e = empty_[first];
                    if (e != none && e >= c.first && !Add(rule, 1, column_, none, e)) return false;
                }
            }
            return true;
        }

        auto Initial(Index origin, Symbol symbol, Index child) noexcept -> bool
        {
            const auto& c = data_.columns[origin];
            for (Index p = tables::initial_index[symbol]; p < tables::initial_index[symbol + 1]; ++p)
            {
                if (!Step()) return false;
                Index rule = tables::initial[p];
                if (c.Contains(tables::lhs[rule]) && Enabled(rule, profile_)
                    && !Add(rule, 1, origin, none, child)) return false;
            }
            return true;
        }

        auto Advance(Index parent, Index child) noexcept -> bool
        {
            const auto& item = data_.states[parent];
            return Add(item.rule, item.dot + 1, item.origin, parent, child);
        }

        auto WaitBucket(Index pos, Symbol symbol) const noexcept -> Index
        {
            return (pos * 40503u + symbol) & 8191u;
        }

        auto Close() noexcept -> bool
        {
            const auto& c = data_.columns[column_];
            // New items append to this same column until the agenda is empty.
            for (Index i = c.first; i < stats.states; ++i)
            {
                if (!Step()) return false;
                auto& item = data_.states[i];
                Symbol next = item.Next();
                if (next == none)
                {
                    Symbol lhs = tables::lhs[item.rule];
                    if (!Initial(item.origin, lhs, i)) return false;
                    Index j = waits_[WaitBucket(item.origin, lhs)];
                    while (j != none)
                    {
                        if (!Step()) return false;
                        const auto& parent = data_.states[j];
                        if (parent.end == item.origin && parent.Next() == lhs && !Advance(j, i)) return false;
                        j = parent.waiting;
                    }
                }
                else if (next < tables::nonterminals)
                {
                    Index bucket = WaitBucket(column_, next);
                    item.waiting = waits_[bucket];
                    waits_[bucket] = i;
                    if (!Predict(next)) return false;
                    // A zero-width completion may predate this waiter.
                    Index e = empty_[next];
                    if (e != none && e >= c.first && !Advance(i, e)) return false;
                }
            }
            if (stats.states - c.first > stats.peak_column) stats.peak_column = stats.states - c.first;
            return true;
        }

        auto Scan(Index from, lex::Kind kind, Text raw, bool split, bool directive) noexcept -> bool
        {
            const auto& c = data_.columns[from];
            for (Symbol s = tables::nonterminals; s < tables::symbols; ++s)
            {
                if (Matches(s, kind, raw, split, directive) && !Initial(from, s, none)) return false;
            }
            for (Index i = c.first; i < c.limit; ++i)
            {
                if (!Step()) return false;
                Symbol next = data_.states[i].Next();
                if (next != none && next >= tables::nonterminals
                    && Matches(next, kind, raw, split, directive) && !Advance(i, none)) return false;
            }
            return true;
        }

    public:
        Status status = Status::InvalidInput;
        Resource resource = Resource::None;
        Stats stats;
        Index root = none;
        Index failed_at = 0;

        Chart(const Storage& storage, const lex::Options& profile) noexcept
            : data_(storage), profile_(profile) {}

        auto Reset(Symbol start, std::uint64_t steps = 10000000) noexcept -> bool
        {
            status = Status::InvalidInput;
            stats = Stats{};
            resource = Resource::None;
            root = none;
            failed_at = 0;
            if (start >= tables::nonterminals) return false;
            start_ = start;
            budget_ = steps;
            site_ = Site{};
            site_.unit = start == tables::translation_unit || start == tables::unit_item
                || start == tables::unit_sequence || start == tables::global_tail
                || start == tables::module_tail || start == tables::declaration_seq;
            for (Index i = 0; i < 2048; ++i) heads_[i] = none;
            for (Index i = 0; i < 8192; ++i) waits_[i] = none;
            for (Index i = 0; i < tables::nonterminals; ++i)
            {
                empty_[i] = none;
            }
            status = Status::Ready;
            return GetColumn(0, lex::Kind::Invalid) && Predict(start) && Close();
        }

        auto Accepts() const noexcept -> bool
        {
            return root != none && (status == Status::Ready || status == Status::Accepted);
        }

        auto Expects(Symbol symbol) const noexcept -> bool
        {
            if (!stats.columns || symbol >= tables::symbols) return false;
            Index pos = status == Status::Syntax ? failed_at : column_;
            const auto& c = data_.columns[pos];
            for (Index p = tables::initial_index[symbol]; p < tables::initial_index[symbol + 1]; ++p)
            {
                Index rule = tables::initial[p];
                if (c.Contains(tables::lhs[rule]) && Enabled(rule, profile_)) return true;
            }
            for (Index i = c.first; i < c.limit; ++i)
                if (data_.states[i].Next() == symbol) return true;
            return false;
        }

        auto Push(const lex::Token& t, Text source) noexcept -> bool
        {
            if (status != Status::Ready) return false;
            Index from = column_;
            auto& previous = data_.columns[from];
            if (t.begin < previous.previous_end || t.begin > t.end || t.end > source.size()
                || (t.begin == t.end && t.type != lex::Kind::EndOfFile))
            {
                status = Status::InvalidInput;
                return false;
            }
            if (t.type == lex::Kind::Invalid)
            {
                status = Status::Lexical;
                return false;
            }
            if (t.type == lex::Kind::EndOfFile)
            {
                if (t.begin != source.size())
                {
                    status = Status::InvalidInput;
                    return false;
                }
                failed_at = from;
                previous.next_begin = t.begin;
                status = Accepts() ? Status::Accepted : Status::Syntax;
                return status == Status::Accepted;
            }
            if (static_cast<unsigned>(t.type) <= 5) return true;
            previous.next_begin = t.begin;
            auto raw = t.Spelling(source);
            if (!ValidToken(t.type, raw))
            {
                status = Status::InvalidInput;
                return false;
            }
            bool split = t.type == lex::Kind::ShiftRight && raw.size() == 2 && lex::Starts(raw, 0, text(">>"));
            if (split)
            {
                if (!GetColumn(t.begin + 1, lex::Kind::Greater)
                    || !Scan(from, lex::Kind::Greater, text(">"), true, false) || !Close()) return false;
            }
            if (!GetColumn(t.end, t.type) || !Scan(from, t.type, raw, false, site_.Directive(t.type, raw))) return false;
            if (split && !Scan(from + 1, lex::Kind::Greater, text(">"), false, false)) return false;
            if (!Close()) return false;
            if (data_.columns[column_].first == stats.states)
            {
                failed_at = from;
                status = Status::Syntax;
                return false;
            }
            site_.Advance(t.type);
            return true;
        }

        auto GetForest() const noexcept -> Forest
        {
            Forest result{};
            if (Accepts()) result.root = root;
            result.states.prefix(data_.states, stats.states);
            result.columns.prefix(data_.columns, stats.columns);
            result.alternatives.prefix(data_.alternatives, stats.alternatives);
            return result;
        }
    };
}
