/*
    NextOS - identity value for capability bindings
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import NextOS.ABI.Types;

export namespace next::abi
{
struct Id128 {
    u8 b[16]{};

    [[nodiscard]] constexpr auto is_zero() const noexcept -> bool {
        for (u32 i = 0u; i < 16u; ++i) {
            if (b[i] != 0u) return false;
        }
        return true;
    }

    [[nodiscard]] constexpr auto operator==(Id128 const& o) const noexcept -> bool {
        for (u32 i = 0u; i < 16u; ++i) {
            if (b[i] != o.b[i]) return false;
        }
        return true;
    }

    [[nodiscard]] constexpr auto operator!=(Id128 const& o) const noexcept -> bool {
        return !(*this == o);
    }
};

}
