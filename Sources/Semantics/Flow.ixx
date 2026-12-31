/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Semantics.Store;

export namespace luna::sema
{
    // Even keys describe the pointee, odd keys the end of object lifetime.
    auto FlowValue(const Store& s, Id key) noexcept -> Id
    {
        const auto& item = s.symbols[key / 2];
        return key % 2 ? item.ended_at : item.pointee_origin;
    }

    auto SetFlowValue(Store& s, Id key, Id value) noexcept -> void
    {
        auto& item = s.symbols[key / 2];
        if (key % 2) item.ended_at = value;
        else item.pointee_origin = value;
    }

    auto WriteFlow(Store& s, Id key, Id value) noexcept -> void
    {
        if (s.probing || FlowValue(s, key) == value) return;
        if (s.flow_start != none)
        {
            Id i = s.flow_start;
            while (i < s.flow_size && s.flow_keys[i] != key && s.Step()) ++i;
            if (i == s.flow_size)
            {
                if (i == 256)
                {
                    s.status = Status::Limit;
                    return;
                }
                s.flow_keys[i] = key;
                s.flow_before[i] = FlowValue(s, key);
                s.flow_first[i] = s.flow_before[i];
                ++s.flow_size;
            }
        }
        SetFlowValue(s, key, value);
    }

    struct BranchFlow
    {
        Id parent;
        Id symbols;

        auto Begin(Store& s) noexcept -> void
        {
            parent = s.flow_start;
            symbols = s.symbol_count;
            s.flow_start = s.flow_size;
        }

        auto Alternate(Store& s) const noexcept -> void
        {
            for (Id i = s.flow_start; i < s.flow_size; ++i)
            {
                Id key = s.flow_keys[i];
                s.flow_first[i] = FlowValue(s, key);
                SetFlowValue(s, key, s.flow_before[i]);
            }
        }

        auto Join(Store& s, bool first_returns, bool second_returns) const noexcept -> void
        {
            Id start = s.flow_start;
            Id end = s.flow_size;
            s.flow_start = parent;
            s.flow_size = start;
            // Replay into the parent from left to right. Each entry can add at
            // most one outer entry, so unread records cannot be overwritten.
            for (Id i = start; i < end; ++i)
            {
                Id key = s.flow_keys[i];
                if (key / 2 >= symbols) continue;
                Id a = s.flow_first[i];
                Id b = FlowValue(s, key);
                SetFlowValue(s, key, s.flow_before[i]);
                if (first_returns && second_returns) continue;
                Id result = first_returns ? b : second_returns ? a : a == b ? a : none;
                if (key % 2 && !first_returns && !second_returns && a != none && b != none) result = a;
                WriteFlow(s, key, result);
            }
        }
    };
}
