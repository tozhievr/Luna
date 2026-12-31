/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import std.slice;
export import Core.WorkspaceBudget;

export namespace luna
{
    struct ModuleSet
    {
        static constexpr unsigned limit = WorkspaceBudget::modules;
        unsigned long long bits[limit / 64]{};
        bool utility = false;

        auto Include(unsigned id) noexcept -> void
        {
            bits[id / 64] |= 1ull << (id % 64);
        }

        auto Merge(const ModuleSet& other) noexcept -> void
        {
            for (unsigned i = 0; i < limit / 64; ++i) bits[i] |= other.bits[i];
            utility = utility || other.utility;
        }

        auto Intersects(const ModuleSet& other) const noexcept -> bool
        {
            for (unsigned i = 0; i < limit / 64; ++i)
                if (bits[i] & other.bits[i]) return true;
            return false;
        }

        auto Contains(unsigned id) const noexcept -> bool
        {
            return (bits[id / 64] & (1ull << (id % 64))) != 0;
        }
    };

    struct ModuleScope
    {
        unsigned begin;
        ModuleSet visible;
    };

    // Source ranges follow the dependency postorder. Both semantic lookup
    // and lowering consult the same view, including for deferred bodies.
    struct Visibility
    {
        slice<const ModuleScope> scopes;
        slice<const unsigned long long> exports;
        slice<const unsigned> definitions;

        // An imported prototype may already have a body in the image.
        // Use the declaration offset so overloads keep distinct identities.
        auto Defined(unsigned point) const noexcept -> bool
        {
            unsigned first = 0;
            unsigned end = definitions.size();
            while (first < end)
            {
                unsigned mid = first + (end - first) / 2;
                if (definitions[mid] < point) first = mid + 1;
                else end = mid;
            }
            return first < definitions.size() && definitions[first] == point;
        }

        auto Owner(unsigned point) const noexcept -> unsigned
        {
            unsigned low = 0;
            unsigned high = scopes.size();
            while (low + 1 < high)
            {
                unsigned mid = low + (high - low) / 2;
                if (scopes[mid].begin <= point) low = mid;
                else high = mid;
            }
            return low;
        }

        auto Allows(unsigned use, unsigned declaration) const noexcept -> bool
        {
            if (scopes.empty()) return true;
            auto caller = Owner(use);
            auto owner = Owner(declaration);
            if (caller == owner) return true;
            return scopes[caller].visible.Contains(owner) && declaration / 64 < exports.size()
                && (exports[declaration / 64] & (1ull << (declaration % 64))) != 0;
        }

        auto Utility(unsigned point) const noexcept -> bool
        {
            return !scopes.empty() && scopes[Owner(point)].visible.utility;
        }
    };
}
