/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

import pal;
import std.types;
import std.traits;
import std.utility;
import std.limits;
import std.exception;

namespace luna::chrono_detail
{
    [[nodiscard]] constexpr auto abs_i64(long long v) noexcept -> long long
    {
        return v < 0 ? -v : v;
    }

    [[nodiscard]] constexpr auto gcd_i64(long long a, long long b) noexcept -> long long
    {
        a = abs_i64(a);
        b = abs_i64(b);
        while (b != 0)
        {
            long long t = b;
            b = a % b;
            a = t;
        }
        return a == 0 ? 1 : a;
    }

    [[nodiscard]] constexpr auto lcm_i64(long long a, long long b) noexcept -> long long
    {
        if (a == 0 || b == 0)
        {
            return 0;
        }
        return (abs_i64(a) / gcd_i64(a, b)) * abs_i64(b);
    }

    [[nodiscard]] constexpr auto is_leap_year(int y) noexcept -> bool
    {
        return (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
    }

    [[nodiscard]] constexpr auto last_day_of_month_common(unsigned m) noexcept -> unsigned
    {
        constexpr unsigned table[12] =
        {
            31u, 28u, 31u, 30u, 31u, 30u, 31u, 31u, 30u, 31u, 30u, 31u
        };
        if (m < 1u || m > 12u)
        {
            return 0u;
        }
        return table[m - 1u];
    }

    [[nodiscard]] constexpr auto last_day_of_month(int y, unsigned m) noexcept -> unsigned
    {
        if (m == 2u && is_leap_year(y))
        {
            return 29u;
        }
        return last_day_of_month_common(m);
    }

    // Howard Hinnant's civil-to-days algorithm (days since 1970-01-01).
    [[nodiscard]] constexpr auto days_from_civil(long long y, unsigned m, unsigned d) noexcept -> long long
    {
        y -= (m <= 2u) ? 1 : 0;
        long long const era = (y >= 0 ? y : y - 399) / 400;
        unsigned const yoe = static_cast<unsigned>(y - era * 400);
        unsigned const doy = (153u * (m + (m > 2u ? static_cast<unsigned>(-3) : 9u)) + 2u) / 5u + d - 1u;
        unsigned const doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
        return era * 146097 + static_cast<long long>(doe) - 719468;
    }

    struct civil_ymd
    {
        int year = 0;
        unsigned month = 0u;
        unsigned day = 0u;
    };

    // Howard Hinnant's days-to-civil algorithm (days since 1970-01-01).
    [[nodiscard]] constexpr auto civil_from_days(long long z) noexcept -> civil_ymd
    {
        z += 719468;
        long long const era = (z >= 0 ? z : z - 146096) / 146097;
        unsigned const doe = static_cast<unsigned>(z - era * 146097);
        unsigned const yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
        long long const y = static_cast<long long>(yoe) + era * 400;
        unsigned const doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
        unsigned const mp = (5u * doy + 2u) / 153u;
        unsigned const d = doy - (153u * mp + 2u) / 5u + 1u;
        unsigned const m = mp + (mp < 10u ? 3u : static_cast<unsigned>(-9));
        civil_ymd res;
        res.year = static_cast<int>(y + (m <= 2u ? 1 : 0));
        res.month = m;
        res.day = d;
        return res;
    }

    [[nodiscard]] constexpr auto weekday_from_days(long long z) noexcept -> unsigned
    {
        return static_cast<unsigned>(z >= -4 ? (z + 4) % 7 : (z + 5) % 7 + 6);
    }

    [[nodiscard]] constexpr auto str_eq(char const* a, char const* b) noexcept -> bool
    {
        if (!a || !b)
        {
            return a == b;
        }
        std::size_t i = 0;
        while (a[i] != '\0' && b[i] != '\0')
        {
            if (a[i] != b[i])
            {
                return false;
            }
            ++i;
        }
        return a[i] == b[i];
    }

    [[nodiscard]] constexpr auto str_n_eq(
        char const* a,
        std::size_t len,
        char const* b
    ) noexcept -> bool
    {
        if (!a || !b)
        {
            return false;
        }
        std::size_t i = 0;
        for (; i < len; ++i)
        {
            if (b[i] == '\0' || a[i] != b[i])
            {
                return false;
            }
        }
        return b[i] == '\0';
    }
}

export namespace std
{
    using time_t = long long;
    using clock_t = long long;

    struct timespec
    {
        time_t tv_sec = 0;
        long tv_nsec = 0;
    };

    struct tm
    {
        int tm_sec = 0;
        int tm_min = 0;
        int tm_hour = 0;
        int tm_mday = 0;
        int tm_mon = 0;
        int tm_year = 0;
        int tm_wday = 0;
        int tm_yday = 0;
        int tm_isdst = 0;
    };

    // lint:ignore-next-line style.uppercase-id reason="ISO C standard macro/constant"
    inline constexpr clock_t CLOCKS_PER_SEC = 1000LL;
    // lint:ignore-next-line style.uppercase-id reason="ISO C standard macro/constant"
    inline constexpr int TIME_UTC = 1;
}

export namespace std::chrono
{
    template <typename rep_t>
    struct treat_as_floating_point : is_floating_point<rep_t>
    {
    };

    template <typename rep_t>
    inline constexpr bool treat_as_floating_point_v = treat_as_floating_point<rep_t>::value;

    template <typename rep_t>
    struct duration_values
    {
        [[nodiscard]] static constexpr auto zero() noexcept -> rep_t
        {
            return rep_t(0);
        }

        [[nodiscard]] static constexpr auto min() noexcept -> rep_t
        {
            return numeric_limits<rep_t>::lowest();
        }

        [[nodiscard]] static constexpr auto max() noexcept -> rep_t
        {
            return numeric_limits<rep_t>::max();
        }
    };

    template <typename rep_t, typename period_t = ratio<1>>
    class duration;

    namespace detail
    {
        template <typename rep1_t, typename p1_t, typename rep2_t, typename p2_t, typename = void>
        struct common_duration_impl
        {
        };

        template <typename rep1_t, typename p1_t, typename rep2_t, typename p2_t>
        struct common_duration_impl<
            rep1_t,
            p1_t,
            rep2_t,
            p2_t,
            void_t<typename common_type<rep1_t, rep2_t>::type>
        >
        {
            using rep_t = common_type_t<rep1_t, rep2_t>;
            static constexpr long long num_v = luna::chrono_detail::gcd_i64(p1_t::num, p2_t::num);
            static constexpr long long den_v = luna::chrono_detail::lcm_i64(p1_t::den, p2_t::den);
            using type = duration<rep_t, ratio<num_v, den_v>>;
        };

        template <typename d1_t, typename d2_t>
        struct common_duration;

        template <typename rep1_t, typename p1_t, typename rep2_t, typename p2_t>
        struct common_duration<duration<rep1_t, p1_t>, duration<rep2_t, p2_t>>
            : common_duration_impl<rep1_t, p1_t, rep2_t, p2_t>
        {
        };

        template <typename d1_t, typename d2_t>
        using common_duration_t = typename common_duration<d1_t, d2_t>::type;

        template <typename t>
        struct is_duration : false_type
        {
        };

        template <typename r_t, typename p_t>
        struct is_duration<duration<r_t, p_t>> : true_type
        {
        };
    }

    template <typename to_dur_t, typename rep_t, typename period_t>
    [[nodiscard]] constexpr auto duration_cast(duration<rep_t, period_t> const& d) noexcept -> to_dur_t
    {
        using to_period_t = typename to_dur_t::period;
        using to_rep_t = typename to_dur_t::rep;
        constexpr long long raw_num = period_t::num * to_period_t::den;
        constexpr long long raw_den = period_t::den * to_period_t::num;
        constexpr long long g = luna::chrono_detail::gcd_i64(raw_num, raw_den);
        constexpr long long num = raw_num / g;
        constexpr long long den = raw_den / g;

        if constexpr (treat_as_floating_point_v<to_rep_t> || treat_as_floating_point_v<rep_t>)
        {
            using calc_t = common_type_t<to_rep_t, rep_t, double>;
            calc_t val = (static_cast<calc_t>(d.count()) * static_cast<calc_t>(num)) / static_cast<calc_t>(den);
            return to_dur_t(static_cast<to_rep_t>(val));
        }
        else
        {
            if constexpr (num == 1 && den == 1)
            {
                return to_dur_t(static_cast<to_rep_t>(d.count()));
            }
            else if constexpr (num == 1)
            {
                return to_dur_t(static_cast<to_rep_t>(d.count() / den));
            }
            else if constexpr (den == 1)
            {
                return to_dur_t(static_cast<to_rep_t>(d.count() * num));
            }
            else
            {
                using calc_t = common_type_t<to_rep_t, rep_t, long long>;
                calc_t val = (static_cast<calc_t>(d.count()) * static_cast<calc_t>(num)) / static_cast<calc_t>(den);
                return to_dur_t(static_cast<to_rep_t>(val));
            }
        }
    }

    template <typename rep_t, typename period_t>
    class duration
    {
      public:

        using rep = rep_t;
        using period = typename period_t::type;

        constexpr duration() noexcept = default;
        constexpr duration(duration const&) noexcept = default;
        constexpr auto operator=(duration const&) noexcept -> duration& = default;

        template <typename rep2_t>
            requires is_convertible_v<rep2_t const&, rep>
                     && (treat_as_floating_point_v<rep> || !treat_as_floating_point_v<rep2_t>)
        constexpr explicit duration(rep2_t const& r) noexcept
            : rep_(static_cast<rep>(r))
        {
        }

        template <typename rep2_t, typename period2_t>
            requires (treat_as_floating_point_v<rep>
                      || (ratio_divide<period2_t, period>::den == 1 && !treat_as_floating_point_v<rep2_t>))
        constexpr duration(duration<rep2_t, period2_t> const& d) noexcept
            : rep_(duration_cast<duration>(d).count())
        {
        }

        [[nodiscard]] constexpr auto count() const noexcept -> rep
        {
            return rep_;
        }

        [[nodiscard]] static constexpr auto zero() noexcept -> duration
        {
            return duration(duration_values<rep>::zero());
        }

        [[nodiscard]] static constexpr auto min() noexcept -> duration
        {
            return duration(duration_values<rep>::min());
        }

        [[nodiscard]] static constexpr auto max() noexcept -> duration
        {
            return duration(duration_values<rep>::max());
        }

        [[nodiscard]] constexpr auto operator+() const noexcept -> common_type_t<duration>
        {
            return common_type_t<duration>(*this);
        }

        [[nodiscard]] constexpr auto operator-() const noexcept -> common_type_t<duration>
        {
            return common_type_t<duration>(-rep_);
        }

        constexpr auto operator++() noexcept -> duration&
        {
            ++rep_;
            return *this;
        }

        constexpr auto operator++(int) noexcept -> duration
        {
            duration tmp = *this;
            ++rep_;
            return tmp;
        }

        constexpr auto operator--() noexcept -> duration&
        {
            --rep_;
            return *this;
        }

        constexpr auto operator--(int) noexcept -> duration
        {
            duration tmp = *this;
            --rep_;
            return tmp;
        }

        constexpr auto operator+=(duration const& d) noexcept -> duration&
        {
            rep_ += d.count();
            return *this;
        }

        constexpr auto operator-=(duration const& d) noexcept -> duration&
        {
            rep_ -= d.count();
            return *this;
        }

        constexpr auto operator*=(rep const& rhs) noexcept -> duration&
        {
            rep_ *= rhs;
            return *this;
        }

        constexpr auto operator/=(rep const& rhs) noexcept -> duration&
        {
            rep_ /= rhs;
            return *this;
        }

        constexpr auto operator%=(rep const& rhs) noexcept -> duration&
            requires (!treat_as_floating_point_v<rep>)
        {
            rep_ %= rhs;
            return *this;
        }

        constexpr auto operator%=(duration const& rhs) noexcept -> duration&
            requires (!treat_as_floating_point_v<rep>)
        {
            rep_ %= rhs.count();
            return *this;
        }

      private:

        rep rep_ = duration_values<rep>::zero();
    };

    template <typename rep1_t, typename p1_t, typename rep2_t, typename p2_t>
    [[nodiscard]] constexpr auto operator+(
        duration<rep1_t, p1_t> const& lhs,
        duration<rep2_t, p2_t> const& rhs
    ) noexcept -> detail::common_duration_t<duration<rep1_t, p1_t>, duration<rep2_t, p2_t>>
    {
        using cd_t = detail::common_duration_t<duration<rep1_t, p1_t>, duration<rep2_t, p2_t>>;
        return cd_t(cd_t(lhs).count() + cd_t(rhs).count());
    }

    template <typename rep1_t, typename p1_t, typename rep2_t, typename p2_t>
    [[nodiscard]] constexpr auto operator-(
        duration<rep1_t, p1_t> const& lhs,
        duration<rep2_t, p2_t> const& rhs
    ) noexcept -> detail::common_duration_t<duration<rep1_t, p1_t>, duration<rep2_t, p2_t>>
    {
        using cd_t = detail::common_duration_t<duration<rep1_t, p1_t>, duration<rep2_t, p2_t>>;
        return cd_t(cd_t(lhs).count() - cd_t(rhs).count());
    }

    template <typename rep1_t, typename p_t, typename rep2_t>
        requires is_convertible_v<rep2_t const&, common_type_t<rep1_t, rep2_t>>
    [[nodiscard]] constexpr auto operator*(
        duration<rep1_t, p_t> const& d,
        rep2_t const& s
    ) noexcept -> duration<common_type_t<rep1_t, rep2_t>, p_t>
    {
        using cr_t = common_type_t<rep1_t, rep2_t>;
        return duration<cr_t, p_t>(static_cast<cr_t>(d.count()) * static_cast<cr_t>(s));
    }

    template <typename rep1_t, typename rep2_t, typename p_t>
        requires is_convertible_v<rep1_t const&, common_type_t<rep1_t, rep2_t>>
    [[nodiscard]] constexpr auto operator*(
        rep1_t const& s,
        duration<rep2_t, p_t> const& d
    ) noexcept -> duration<common_type_t<rep1_t, rep2_t>, p_t>
    {
        return d * s;
    }

    template <typename rep1_t, typename p_t, typename rep2_t>
        requires (!detail::is_duration<rep2_t>::value)
                 && is_convertible_v<rep2_t const&, common_type_t<rep1_t, rep2_t>>
    [[nodiscard]] constexpr auto operator/(
        duration<rep1_t, p_t> const& d,
        rep2_t const& s
    ) noexcept -> duration<common_type_t<rep1_t, rep2_t>, p_t>
    {
        using cr_t = common_type_t<rep1_t, rep2_t>;
        return duration<cr_t, p_t>(static_cast<cr_t>(d.count()) / static_cast<cr_t>(s));
    }

    template <typename rep1_t, typename p1_t, typename rep2_t, typename p2_t>
    [[nodiscard]] constexpr auto operator/(
        duration<rep1_t, p1_t> const& lhs,
        duration<rep2_t, p2_t> const& rhs
    ) noexcept -> common_type_t<rep1_t, rep2_t>
    {
        using cd_t = detail::common_duration_t<duration<rep1_t, p1_t>, duration<rep2_t, p2_t>>;
        return cd_t(lhs).count() / cd_t(rhs).count();
    }

    template <typename rep1_t, typename p_t, typename rep2_t>
        requires (!detail::is_duration<rep2_t>::value)
                 && is_convertible_v<rep2_t const&, common_type_t<rep1_t, rep2_t>>
    [[nodiscard]] constexpr auto operator%(
        duration<rep1_t, p_t> const& d,
        rep2_t const& s
    ) noexcept -> duration<common_type_t<rep1_t, rep2_t>, p_t>
    {
        using cr_t = common_type_t<rep1_t, rep2_t>;
        return duration<cr_t, p_t>(static_cast<cr_t>(d.count()) % static_cast<cr_t>(s));
    }

    template <typename rep1_t, typename p1_t, typename rep2_t, typename p2_t>
    [[nodiscard]] constexpr auto operator%(
        duration<rep1_t, p1_t> const& lhs,
        duration<rep2_t, p2_t> const& rhs
    ) noexcept -> detail::common_duration_t<duration<rep1_t, p1_t>, duration<rep2_t, p2_t>>
    {
        using cd_t = detail::common_duration_t<duration<rep1_t, p1_t>, duration<rep2_t, p2_t>>;
        return cd_t(cd_t(lhs).count() % cd_t(rhs).count());
    }

    template <typename rep1_t, typename p1_t, typename rep2_t, typename p2_t>
    [[nodiscard]] constexpr auto operator==(
        duration<rep1_t, p1_t> const& lhs,
        duration<rep2_t, p2_t> const& rhs
    ) noexcept -> bool
    {
        using cd_t = detail::common_duration_t<duration<rep1_t, p1_t>, duration<rep2_t, p2_t>>;
        return cd_t(lhs).count() == cd_t(rhs).count();
    }

    template <typename rep1_t, typename p1_t, typename rep2_t, typename p2_t>
    [[nodiscard]] constexpr auto operator!=(
        duration<rep1_t, p1_t> const& lhs,
        duration<rep2_t, p2_t> const& rhs
    ) noexcept -> bool
    {
        return !(lhs == rhs);
    }

    template <typename rep1_t, typename p1_t, typename rep2_t, typename p2_t>
    [[nodiscard]] constexpr auto operator<(
        duration<rep1_t, p1_t> const& lhs,
        duration<rep2_t, p2_t> const& rhs
    ) noexcept -> bool
    {
        using cd_t = detail::common_duration_t<duration<rep1_t, p1_t>, duration<rep2_t, p2_t>>;
        return cd_t(lhs).count() < cd_t(rhs).count();
    }

    template <typename rep1_t, typename p1_t, typename rep2_t, typename p2_t>
    [[nodiscard]] constexpr auto operator<=(
        duration<rep1_t, p1_t> const& lhs,
        duration<rep2_t, p2_t> const& rhs
    ) noexcept -> bool
    {
        return !(rhs < lhs);
    }

    template <typename rep1_t, typename p1_t, typename rep2_t, typename p2_t>
    [[nodiscard]] constexpr auto operator>(
        duration<rep1_t, p1_t> const& lhs,
        duration<rep2_t, p2_t> const& rhs
    ) noexcept -> bool
    {
        return rhs < lhs;
    }

    template <typename rep1_t, typename p1_t, typename rep2_t, typename p2_t>
    [[nodiscard]] constexpr auto operator>=(
        duration<rep1_t, p1_t> const& lhs,
        duration<rep2_t, p2_t> const& rhs
    ) noexcept -> bool
    {
        return !(lhs < rhs);
    }

    template <typename rep1_t, typename p1_t, typename rep2_t, typename p2_t>
    [[nodiscard]] constexpr auto operator<=>(
        duration<rep1_t, p1_t> const& lhs,
        duration<rep2_t, p2_t> const& rhs
    ) noexcept
    {
        using cd_t = detail::common_duration_t<duration<rep1_t, p1_t>, duration<rep2_t, p2_t>>;
        return cd_t(lhs).count() <=> cd_t(rhs).count();
    }

    template <typename to_dur_t, typename rep_t, typename period_t>
    [[nodiscard]] constexpr auto floor(duration<rep_t, period_t> const& d) noexcept -> to_dur_t
    {
        to_dur_t t = duration_cast<to_dur_t>(d);
        if (t > d)
        {
            return t - to_dur_t(1);
        }
        return t;
    }

    template <typename to_dur_t, typename rep_t, typename period_t>
    [[nodiscard]] constexpr auto ceil(duration<rep_t, period_t> const& d) noexcept -> to_dur_t
    {
        to_dur_t t = duration_cast<to_dur_t>(d);
        if (t < d)
        {
            return t + to_dur_t(1);
        }
        return t;
    }

    template <typename to_dur_t, typename rep_t, typename period_t>
        requires (!treat_as_floating_point_v<typename to_dur_t::rep>)
    [[nodiscard]] constexpr auto round(duration<rep_t, period_t> const& d) noexcept -> to_dur_t
    {
        to_dur_t t0 = floor<to_dur_t>(d);
        to_dur_t t1 = t0 + to_dur_t(1);
        auto diff0 = d - t0;
        auto diff1 = t1 - d;
        if (diff0 == diff1)
        {
            if ((t0.count() & 1) != 0)
            {
                return t1;
            }
            return t0;
        }
        if (diff0 < diff1)
        {
            return t0;
        }
        return t1;
    }

    template <typename rep_t, typename period_t>
        requires (numeric_limits<rep_t>::is_signed)
    [[nodiscard]] constexpr auto abs(duration<rep_t, period_t> d) noexcept -> duration<rep_t, period_t>
    {
        return d >= duration<rep_t, period_t>::zero() ? d : -d;
    }

    using nanoseconds = duration<long long, nano>;
    using microseconds = duration<long long, micro>;
    using milliseconds = duration<long long, milli>;
    using seconds = duration<long long>;
    using minutes = duration<long long, ratio<60>>;
    using hours = duration<long long, ratio<3600>>;
    using days = duration<int, ratio<86400>>;
    using weeks = duration<int, ratio<604800>>;
    using months = duration<int, ratio<2629746>>;
    using years = duration<int, ratio<31556952>>;

    template <typename clock_t, typename dur_t = typename clock_t::duration>
    class time_point
    {
      public:

        using clock = clock_t;
        using duration = dur_t;
        using rep = typename dur_t::rep;
        using period = typename dur_t::period;

        constexpr time_point() noexcept = default;

        constexpr explicit time_point(dur_t const& d) noexcept
            : d_(d)
        {
        }

        template <typename dur2_t>
            requires is_convertible_v<dur2_t, dur_t>
        constexpr time_point(time_point<clock_t, dur2_t> const& t) noexcept
            : d_(t.time_since_epoch())
        {
        }

        [[nodiscard]] constexpr auto time_since_epoch() const noexcept -> dur_t
        {
            return d_;
        }

        constexpr auto operator++() noexcept -> time_point&
        {
            ++d_;
            return *this;
        }

        constexpr auto operator++(int) noexcept -> time_point
        {
            time_point tmp = *this;
            ++d_;
            return tmp;
        }

        constexpr auto operator--() noexcept -> time_point&
        {
            --d_;
            return *this;
        }

        constexpr auto operator--(int) noexcept -> time_point
        {
            time_point tmp = *this;
            --d_;
            return tmp;
        }

        constexpr auto operator+=(dur_t const& d) noexcept -> time_point&
        {
            d_ += d;
            return *this;
        }

        constexpr auto operator-=(dur_t const& d) noexcept -> time_point&
        {
            d_ -= d;
            return *this;
        }

        [[nodiscard]] static constexpr auto min() noexcept -> time_point
        {
            return time_point(dur_t::min());
        }

        [[nodiscard]] static constexpr auto max() noexcept -> time_point
        {
            return time_point(dur_t::max());
        }

      private:

        dur_t d_ = dur_t::zero();
    };

    template <typename to_dur_t, typename clock_t, typename dur_t>
    [[nodiscard]] constexpr auto time_point_cast(
        time_point<clock_t, dur_t> const& t
    ) noexcept -> time_point<clock_t, to_dur_t>
    {
        return time_point<clock_t, to_dur_t>(duration_cast<to_dur_t>(t.time_since_epoch()));
    }

    template <typename to_dur_t, typename clock_t, typename dur_t>
    [[nodiscard]] constexpr auto floor(
        time_point<clock_t, dur_t> const& t
    ) noexcept -> time_point<clock_t, to_dur_t>
    {
        return time_point<clock_t, to_dur_t>(floor<to_dur_t>(t.time_since_epoch()));
    }

    template <typename to_dur_t, typename clock_t, typename dur_t>
    [[nodiscard]] constexpr auto ceil(
        time_point<clock_t, dur_t> const& t
    ) noexcept -> time_point<clock_t, to_dur_t>
    {
        return time_point<clock_t, to_dur_t>(ceil<to_dur_t>(t.time_since_epoch()));
    }

    template <typename to_dur_t, typename clock_t, typename dur_t>
    [[nodiscard]] constexpr auto round(
        time_point<clock_t, dur_t> const& t
    ) noexcept -> time_point<clock_t, to_dur_t>
    {
        return time_point<clock_t, to_dur_t>(round<to_dur_t>(t.time_since_epoch()));
    }

    template <typename clock_t, typename d1_t, typename rep2_t, typename p2_t>
    [[nodiscard]] constexpr auto operator+(
        time_point<clock_t, d1_t> const& pt,
        duration<rep2_t, p2_t> const& d
    ) noexcept -> time_point<clock_t, detail::common_duration_t<d1_t, duration<rep2_t, p2_t>>>
    {
        using cd_t = detail::common_duration_t<d1_t, duration<rep2_t, p2_t>>;
        return time_point<clock_t, cd_t>(pt.time_since_epoch() + d);
    }

    template <typename rep1_t, typename p1_t, typename clock_t, typename d2_t>
    [[nodiscard]] constexpr auto operator+(
        duration<rep1_t, p1_t> const& d,
        time_point<clock_t, d2_t> const& pt
    ) noexcept -> time_point<clock_t, detail::common_duration_t<duration<rep1_t, p1_t>, d2_t>>
    {
        return pt + d;
    }

    template <typename clock_t, typename d1_t, typename rep2_t, typename p2_t>
    [[nodiscard]] constexpr auto operator-(
        time_point<clock_t, d1_t> const& pt,
        duration<rep2_t, p2_t> const& d
    ) noexcept -> time_point<clock_t, detail::common_duration_t<d1_t, duration<rep2_t, p2_t>>>
    {
        using cd_t = detail::common_duration_t<d1_t, duration<rep2_t, p2_t>>;
        return time_point<clock_t, cd_t>(pt.time_since_epoch() - d);
    }

    template <typename clock_t, typename d1_t, typename d2_t>
    [[nodiscard]] constexpr auto operator-(
        time_point<clock_t, d1_t> const& lhs,
        time_point<clock_t, d2_t> const& rhs
    ) noexcept -> detail::common_duration_t<d1_t, d2_t>
    {
        return lhs.time_since_epoch() - rhs.time_since_epoch();
    }

    template <typename clock_t, typename d1_t, typename d2_t>
    [[nodiscard]] constexpr auto operator==(
        time_point<clock_t, d1_t> const& lhs,
        time_point<clock_t, d2_t> const& rhs
    ) noexcept -> bool
    {
        return lhs.time_since_epoch() == rhs.time_since_epoch();
    }

    template <typename clock_t, typename d1_t, typename d2_t>
    [[nodiscard]] constexpr auto operator!=(
        time_point<clock_t, d1_t> const& lhs,
        time_point<clock_t, d2_t> const& rhs
    ) noexcept -> bool
    {
        return !(lhs == rhs);
    }

    template <typename clock_t, typename d1_t, typename d2_t>
    [[nodiscard]] constexpr auto operator<(
        time_point<clock_t, d1_t> const& lhs,
        time_point<clock_t, d2_t> const& rhs
    ) noexcept -> bool
    {
        return lhs.time_since_epoch() < rhs.time_since_epoch();
    }

    template <typename clock_t, typename d1_t, typename d2_t>
    [[nodiscard]] constexpr auto operator<=(
        time_point<clock_t, d1_t> const& lhs,
        time_point<clock_t, d2_t> const& rhs
    ) noexcept -> bool
    {
        return !(rhs < lhs);
    }

    template <typename clock_t, typename d1_t, typename d2_t>
    [[nodiscard]] constexpr auto operator>(
        time_point<clock_t, d1_t> const& lhs,
        time_point<clock_t, d2_t> const& rhs
    ) noexcept -> bool
    {
        return rhs < lhs;
    }

    template <typename clock_t, typename d1_t, typename d2_t>
    [[nodiscard]] constexpr auto operator>=(
        time_point<clock_t, d1_t> const& lhs,
        time_point<clock_t, d2_t> const& rhs
    ) noexcept -> bool
    {
        return !(lhs < rhs);
    }

    template <typename clock_t, typename d1_t, typename d2_t>
    [[nodiscard]] constexpr auto operator<=>(
        time_point<clock_t, d1_t> const& lhs,
        time_point<clock_t, d2_t> const& rhs
    ) noexcept
    {
        return lhs.time_since_epoch() <=> rhs.time_since_epoch();
    }

    namespace detail
    {
        template <typename clock_t, typename d1_t, typename d2_t, typename = void>
        struct common_time_point_impl
        {
        };

        template <typename clock_t, typename d1_t, typename d2_t>
        struct common_time_point_impl<
            clock_t,
            d1_t,
            d2_t,
            void_t<typename common_type<d1_t, d2_t>::type>
        >
        {
            using type = time_point<clock_t, common_type_t<d1_t, d2_t>>;
        };
    }
}

export namespace std
{
    template <typename rep1_t, typename p1_t, typename rep2_t, typename p2_t>
    struct common_type<chrono::duration<rep1_t, p1_t>, chrono::duration<rep2_t, p2_t>>
        : chrono::detail::common_duration<chrono::duration<rep1_t, p1_t>, chrono::duration<rep2_t, p2_t>>
    {
    };

    template <typename clock_t, typename d1_t, typename d2_t>
    struct common_type<chrono::time_point<clock_t, d1_t>, chrono::time_point<clock_t, d2_t>>
        : chrono::detail::common_time_point_impl<clock_t, d1_t, d2_t>
    {
    };
}

export namespace std::chrono
{

    struct system_clock
    {
        using duration = nanoseconds;
        using rep = typename duration::rep;
        using period = typename duration::period;
        using time_point = chrono::time_point<system_clock, duration>;
        static constexpr bool is_steady = false;

        [[nodiscard]] static auto now() noexcept -> time_point
        {
            return time_point(nanoseconds(luna::pal::system_now_ns()));
        }

        [[nodiscard]] static constexpr auto to_time_t(time_point const& t) noexcept -> time_t
        {
            return duration_cast<seconds>(t.time_since_epoch()).count();
        }

        [[nodiscard]] static constexpr auto from_time_t(time_t t) noexcept -> time_point
        {
            return time_point_cast<duration>(chrono::time_point<system_clock, seconds>(seconds(t)));
        }
    };

    template <typename dur_t>
    using sys_time = time_point<system_clock, dur_t>;
    using sys_seconds = sys_time<seconds>;
    using sys_days = sys_time<days>;

    struct local_t
    {
    };

    template <typename dur_t>
    using local_time = time_point<local_t, dur_t>;
    using local_seconds = local_time<seconds>;
    using local_days = local_time<days>;

    struct steady_clock
    {
        using duration = nanoseconds;
        using rep = typename duration::rep;
        using period = typename duration::period;
        using time_point = chrono::time_point<steady_clock, duration>;
        static constexpr bool is_steady = true;

        [[nodiscard]] static auto now() noexcept -> time_point
        {
            return time_point(nanoseconds(luna::pal::steady_now_ns()));
        }
    };

    using high_resolution_clock = steady_clock;

    struct file_clock
    {
        using duration = nanoseconds;
        using rep = typename duration::rep;
        using period = typename duration::period;
        using time_point = chrono::time_point<file_clock, duration>;
        static constexpr bool is_steady = false;

        [[nodiscard]] static auto now() noexcept -> time_point
        {
            return time_point(nanoseconds(luna::pal::system_now_ns()));
        }

        template <typename dur_t>
        [[nodiscard]] static constexpr auto to_sys(
            chrono::time_point<file_clock, dur_t> const& t
        ) noexcept -> sys_time<dur_t>
        {
            return sys_time<dur_t>(t.time_since_epoch());
        }

        template <typename dur_t>
        [[nodiscard]] static constexpr auto from_sys(
            sys_time<dur_t> const& t
        ) noexcept -> chrono::time_point<file_clock, dur_t>
        {
            return chrono::time_point<file_clock, dur_t>(t.time_since_epoch());
        }
    };

    template <typename dur_t>
    using file_time = time_point<file_clock, dur_t>;

    struct utc_clock
    {
        using duration = nanoseconds;
        using rep = typename duration::rep;
        using period = typename duration::period;
        using time_point = chrono::time_point<utc_clock, duration>;
        static constexpr bool is_steady = false;

        [[nodiscard]] static auto now() noexcept -> time_point
        {
            return time_point(nanoseconds(luna::pal::system_now_ns()));
        }

        template <typename dur_t>
        [[nodiscard]] static constexpr auto to_sys(
            chrono::time_point<utc_clock, dur_t> const& t
        ) noexcept -> sys_time<dur_t>
        {
            return sys_time<dur_t>(t.time_since_epoch());
        }

        template <typename dur_t>
        [[nodiscard]] static constexpr auto from_sys(
            sys_time<dur_t> const& t
        ) noexcept -> chrono::time_point<utc_clock, dur_t>
        {
            return chrono::time_point<utc_clock, dur_t>(t.time_since_epoch());
        }
    };

    template <typename dur_t>
    using utc_time = time_point<utc_clock, dur_t>;
    using utc_seconds = utc_time<seconds>;

    // TAI offset ahead of Unix/UTC epoch since 1972: 10s + leap seconds; simplified 37s offset.
    struct tai_clock
    {
        using duration = nanoseconds;
        using rep = typename duration::rep;
        using period = typename duration::period;
        using time_point = chrono::time_point<tai_clock, duration>;
        static constexpr bool is_steady = false;

        // 1958-01-01 to 1970-01-01 is 4383 days = 378691200 seconds; + 10s initial offset.
        static constexpr long long tai_epoch_diff_s = 378691200LL + 10LL;

        [[nodiscard]] static auto now() noexcept -> time_point
        {
            return from_utc(utc_clock::now());
        }

        template <typename dur_t>
        [[nodiscard]] static constexpr auto to_utc(
            chrono::time_point<tai_clock, dur_t> const& t
        ) noexcept -> utc_time<common_type_t<dur_t, seconds>>
        {
            using res_dur_t = common_type_t<dur_t, seconds>;
            return utc_time<res_dur_t>(t.time_since_epoch() - seconds(tai_epoch_diff_s));
        }

        template <typename dur_t>
        [[nodiscard]] static constexpr auto from_utc(
            utc_time<dur_t> const& t
        ) noexcept -> chrono::time_point<tai_clock, common_type_t<dur_t, seconds>>
        {
            using res_dur_t = common_type_t<dur_t, seconds>;
            return chrono::time_point<tai_clock, res_dur_t>(t.time_since_epoch() + seconds(tai_epoch_diff_s));
        }
    };

    template <typename dur_t>
    using tai_time = time_point<tai_clock, dur_t>;
    using tai_seconds = tai_time<seconds>;

    struct gps_clock
    {
        using duration = nanoseconds;
        using rep = typename duration::rep;
        using period = typename duration::period;
        using time_point = chrono::time_point<gps_clock, duration>;
        static constexpr bool is_steady = false;

        // 1970-01-01 to 1980-01-06 is 3657 days = 315964800 seconds.
        static constexpr long long gps_epoch_diff_s = 315964800LL;

        [[nodiscard]] static auto now() noexcept -> time_point
        {
            return from_utc(utc_clock::now());
        }

        template <typename dur_t>
        [[nodiscard]] static constexpr auto to_utc(
            chrono::time_point<gps_clock, dur_t> const& t
        ) noexcept -> utc_time<common_type_t<dur_t, seconds>>
        {
            using res_dur_t = common_type_t<dur_t, seconds>;
            return utc_time<res_dur_t>(t.time_since_epoch() + seconds(gps_epoch_diff_s));
        }

        template <typename dur_t>
        [[nodiscard]] static constexpr auto from_utc(
            utc_time<dur_t> const& t
        ) noexcept -> chrono::time_point<gps_clock, common_type_t<dur_t, seconds>>
        {
            using res_dur_t = common_type_t<dur_t, seconds>;
            return chrono::time_point<gps_clock, res_dur_t>(t.time_since_epoch() - seconds(gps_epoch_diff_s));
        }
    };

    template <typename dur_t>
    using gps_time = time_point<gps_clock, dur_t>;
    using gps_seconds = gps_time<seconds>;

    template <typename dest_clock_t, typename src_clock_t, typename dur_t>
    [[nodiscard]] constexpr auto clock_cast(time_point<src_clock_t, dur_t> const& t) noexcept
    {
        if constexpr (is_same_v<dest_clock_t, src_clock_t>)
        {
            return t;
        }
        else if constexpr (is_same_v<src_clock_t, system_clock> && is_same_v<dest_clock_t, utc_clock>)
        {
            return utc_clock::from_sys(t);
        }
        else if constexpr (is_same_v<src_clock_t, utc_clock> && is_same_v<dest_clock_t, system_clock>)
        {
            return utc_clock::to_sys(t);
        }
        else if constexpr (is_same_v<src_clock_t, system_clock> && is_same_v<dest_clock_t, file_clock>)
        {
            return file_clock::from_sys(t);
        }
        else if constexpr (is_same_v<src_clock_t, file_clock> && is_same_v<dest_clock_t, system_clock>)
        {
            return file_clock::to_sys(t);
        }
        else if constexpr (is_same_v<src_clock_t, utc_clock> && is_same_v<dest_clock_t, tai_clock>)
        {
            return tai_clock::from_utc(t);
        }
        else if constexpr (is_same_v<src_clock_t, tai_clock> && is_same_v<dest_clock_t, utc_clock>)
        {
            return tai_clock::to_utc(t);
        }
        else if constexpr (is_same_v<src_clock_t, utc_clock> && is_same_v<dest_clock_t, gps_clock>)
        {
            return gps_clock::from_utc(t);
        }
        else if constexpr (is_same_v<src_clock_t, gps_clock> && is_same_v<dest_clock_t, utc_clock>)
        {
            return gps_clock::to_utc(t);
        }
        else if constexpr (is_same_v<src_clock_t, system_clock>)
        {
            return clock_cast<dest_clock_t>(utc_clock::from_sys(t));
        }
        else if constexpr (is_same_v<dest_clock_t, system_clock>)
        {
            return utc_clock::to_sys(clock_cast<utc_clock>(t));
        }
        else
        {
            return clock_cast<dest_clock_t>(clock_cast<utc_clock>(t));
        }
    }

    // === Civil / Gregorian Calendar ===

    struct last_spec
    {
        explicit last_spec() = default;
    };

    inline constexpr last_spec last = last_spec();

    class day
    {
      public:

        day() = default;

        constexpr explicit day(unsigned d) noexcept
            : d_(static_cast<unsigned char>(d))
        {
        }

        constexpr auto operator++() noexcept -> day&
        {
            ++d_;
            return *this;
        }

        constexpr auto operator++(int) noexcept -> day
        {
            day tmp = *this;
            ++d_;
            return tmp;
        }

        constexpr auto operator--() noexcept -> day&
        {
            --d_;
            return *this;
        }

        constexpr auto operator--(int) noexcept -> day
        {
            day tmp = *this;
            --d_;
            return tmp;
        }

        constexpr auto operator+=(days const& d) noexcept -> day&
        {
            d_ = static_cast<unsigned char>(static_cast<int>(d_) + d.count());
            return *this;
        }

        constexpr auto operator-=(days const& d) noexcept -> day&
        {
            d_ = static_cast<unsigned char>(static_cast<int>(d_) - d.count());
            return *this;
        }

        [[nodiscard]] constexpr explicit operator unsigned() const noexcept
        {
            return static_cast<unsigned>(d_);
        }

        [[nodiscard]] constexpr auto ok() const noexcept -> bool
        {
            return d_ >= 1u && d_ <= 31u;
        }

        [[nodiscard]] friend constexpr auto operator==(day x, day y) noexcept -> bool
        {
            return x.d_ == y.d_;
        }

        [[nodiscard]] friend constexpr auto operator<=>(day x, day y) noexcept = default;

      private:

        unsigned char d_ = 0u;
    };

    [[nodiscard]] constexpr auto operator+(day const& x, days const& y) noexcept -> day
    {
        return day(static_cast<unsigned>(static_cast<int>(static_cast<unsigned>(x)) + y.count()));
    }

    [[nodiscard]] constexpr auto operator+(days const& x, day const& y) noexcept -> day
    {
        return y + x;
    }

    [[nodiscard]] constexpr auto operator-(day const& x, days const& y) noexcept -> day
    {
        return day(static_cast<unsigned>(static_cast<int>(static_cast<unsigned>(x)) - y.count()));
    }

    [[nodiscard]] constexpr auto operator-(day const& x, day const& y) noexcept -> days
    {
        return days(static_cast<int>(static_cast<unsigned>(x)) - static_cast<int>(static_cast<unsigned>(y)));
    }

    class month
    {
      public:

        month() = default;

        constexpr explicit month(unsigned m) noexcept
            : m_(static_cast<unsigned char>(m))
        {
        }

        constexpr auto operator++() noexcept -> month&
        {
            *this += months(1);
            return *this;
        }

        constexpr auto operator++(int) noexcept -> month
        {
            month tmp = *this;
            ++(*this);
            return tmp;
        }

        constexpr auto operator--() noexcept -> month&
        {
            *this -= months(1);
            return *this;
        }

        constexpr auto operator--(int) noexcept -> month
        {
            month tmp = *this;
            --(*this);
            return tmp;
        }

        constexpr auto operator+=(months const& m) noexcept -> month&
        {
            int v = (static_cast<int>(m_) - 1 + m.count()) % 12;
            if (v < 0)
            {
                v += 12;
            }
            m_ = static_cast<unsigned char>(v + 1);
            return *this;
        }

        constexpr auto operator-=(months const& m) noexcept -> month&
        {
            return *this += months(-m.count());
        }

        [[nodiscard]] constexpr explicit operator unsigned() const noexcept
        {
            return static_cast<unsigned>(m_);
        }

        [[nodiscard]] constexpr auto ok() const noexcept -> bool
        {
            return m_ >= 1u && m_ <= 12u;
        }

        [[nodiscard]] friend constexpr auto operator==(month x, month y) noexcept -> bool
        {
            return x.m_ == y.m_;
        }

        [[nodiscard]] friend constexpr auto operator<=>(month x, month y) noexcept = default;

      private:

        unsigned char m_ = 0u;
    };

    [[nodiscard]] constexpr auto operator+(month const& x, months const& y) noexcept -> month
    {
        month r = x;
        r += y;
        return r;
    }

    [[nodiscard]] constexpr auto operator+(months const& x, month const& y) noexcept -> month
    {
        return y + x;
    }

    [[nodiscard]] constexpr auto operator-(month const& x, months const& y) noexcept -> month
    {
        return x + months(-y.count());
    }

    [[nodiscard]] constexpr auto operator-(month const& x, month const& y) noexcept -> months
    {
        int d = static_cast<int>(static_cast<unsigned>(x)) - static_cast<int>(static_cast<unsigned>(y));
        if (d < 0)
        {
            d += 12;
        }
        return months(d);
    }

    // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
    inline constexpr month January = month(1u);
    // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
    inline constexpr month February = month(2u);
    // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
    inline constexpr month March = month(3u);
    // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
    inline constexpr month April = month(4u);
    // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
    inline constexpr month May = month(5u);
    // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
    inline constexpr month June = month(6u);
    // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
    inline constexpr month July = month(7u);
    // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
    inline constexpr month August = month(8u);
    // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
    inline constexpr month September = month(9u);
    // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
    inline constexpr month October = month(10u);
    // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
    inline constexpr month November = month(11u);
    // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
    inline constexpr month December = month(12u);

    class year
    {
      public:

        year() = default;

        constexpr explicit year(int y) noexcept
            : y_(static_cast<short>(y))
        {
        }

        constexpr auto operator++() noexcept -> year&
        {
            ++y_;
            return *this;
        }

        constexpr auto operator++(int) noexcept -> year
        {
            year tmp = *this;
            ++y_;
            return tmp;
        }

        constexpr auto operator--() noexcept -> year&
        {
            --y_;
            return *this;
        }

        constexpr auto operator--(int) noexcept -> year
        {
            year tmp = *this;
            --y_;
            return tmp;
        }

        constexpr auto operator+=(years const& y) noexcept -> year&
        {
            y_ = static_cast<short>(static_cast<int>(y_) + y.count());
            return *this;
        }

        constexpr auto operator-=(years const& y) noexcept -> year&
        {
            y_ = static_cast<short>(static_cast<int>(y_) - y.count());
            return *this;
        }

        [[nodiscard]] constexpr auto operator+() const noexcept -> year
        {
            return *this;
        }

        [[nodiscard]] constexpr auto operator-() const noexcept -> year
        {
            return year(-static_cast<int>(y_));
        }

        [[nodiscard]] constexpr auto is_leap() const noexcept -> bool
        {
            return luna::chrono_detail::is_leap_year(static_cast<int>(y_));
        }

        [[nodiscard]] constexpr explicit operator int() const noexcept
        {
            return static_cast<int>(y_);
        }

        [[nodiscard]] constexpr auto ok() const noexcept -> bool
        {
            return y_ != numeric_limits<short>::min();
        }

        [[nodiscard]] static constexpr auto min() noexcept -> year
        {
            return year(-32767);
        }

        [[nodiscard]] static constexpr auto max() noexcept -> year
        {
            return year(32767);
        }

        [[nodiscard]] friend constexpr auto operator==(year x, year y) noexcept -> bool
        {
            return x.y_ == y.y_;
        }

        [[nodiscard]] friend constexpr auto operator<=>(year x, year y) noexcept = default;

      private:

        short y_ = 0;
    };

    [[nodiscard]] constexpr auto operator+(year const& x, years const& y) noexcept -> year
    {
        return year(static_cast<int>(x) + y.count());
    }

    [[nodiscard]] constexpr auto operator+(years const& x, year const& y) noexcept -> year
    {
        return y + x;
    }

    [[nodiscard]] constexpr auto operator-(year const& x, years const& y) noexcept -> year
    {
        return year(static_cast<int>(x) - y.count());
    }

    [[nodiscard]] constexpr auto operator-(year const& x, year const& y) noexcept -> years
    {
        return years(static_cast<int>(x) - static_cast<int>(y));
    }

    class weekday_indexed;
    class weekday_last;

    class weekday
    {
      public:

        weekday() = default;

        constexpr explicit weekday(unsigned wd) noexcept
            : wd_(static_cast<unsigned char>(wd == 7u ? 0u : wd))
        {
        }

        constexpr weekday(sys_days const& dp) noexcept
            : wd_(static_cast<unsigned char>(luna::chrono_detail::weekday_from_days(dp.time_since_epoch().count())))
        {
        }

        constexpr explicit weekday(local_days const& dp) noexcept
            : wd_(static_cast<unsigned char>(luna::chrono_detail::weekday_from_days(dp.time_since_epoch().count())))
        {
        }

        constexpr auto operator++() noexcept -> weekday&
        {
            *this += days(1);
            return *this;
        }

        constexpr auto operator++(int) noexcept -> weekday
        {
            weekday tmp = *this;
            ++(*this);
            return tmp;
        }

        constexpr auto operator--() noexcept -> weekday&
        {
            *this -= days(1);
            return *this;
        }

        constexpr auto operator--(int) noexcept -> weekday
        {
            weekday tmp = *this;
            --(*this);
            return tmp;
        }

        constexpr auto operator+=(days const& d) noexcept -> weekday&
        {
            int v = (static_cast<int>(wd_) + d.count()) % 7;
            if (v < 0)
            {
                v += 7;
            }
            wd_ = static_cast<unsigned char>(v);
            return *this;
        }

        constexpr auto operator-=(days const& d) noexcept -> weekday&
        {
            return *this += days(-d.count());
        }

        [[nodiscard]] constexpr auto ok() const noexcept -> bool
        {
            return wd_ <= 6u;
        }

        [[nodiscard]] constexpr auto c_encoding() const noexcept -> unsigned
        {
            return static_cast<unsigned>(wd_);
        }

        [[nodiscard]] constexpr auto iso_encoding() const noexcept -> unsigned
        {
            return wd_ == 0u ? 7u : static_cast<unsigned>(wd_);
        }

        [[nodiscard]] constexpr auto operator[](unsigned index) const noexcept -> weekday_indexed;
        [[nodiscard]] constexpr auto operator[](last_spec) const noexcept -> weekday_last;

        [[nodiscard]] friend constexpr auto operator==(weekday x, weekday y) noexcept -> bool
        {
            return x.wd_ == y.wd_;
        }

      private:

        unsigned char wd_ = 0u;
    };

    [[nodiscard]] constexpr auto operator+(weekday const& x, days const& y) noexcept -> weekday
    {
        weekday r = x;
        r += y;
        return r;
    }

    [[nodiscard]] constexpr auto operator+(days const& x, weekday const& y) noexcept -> weekday
    {
        return y + x;
    }

    [[nodiscard]] constexpr auto operator-(weekday const& x, days const& y) noexcept -> weekday
    {
        return x + days(-y.count());
    }

    [[nodiscard]] constexpr auto operator-(weekday const& x, weekday const& y) noexcept -> days
    {
        int d = static_cast<int>(x.c_encoding()) - static_cast<int>(y.c_encoding());
        if (d < 0)
        {
            d += 7;
        }
        return days(d);
    }

    // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
    inline constexpr weekday Sunday = weekday(0u);
    // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
    inline constexpr weekday Monday = weekday(1u);
    // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
    inline constexpr weekday Tuesday = weekday(2u);
    // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
    inline constexpr weekday Wednesday = weekday(3u);
    // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
    inline constexpr weekday Thursday = weekday(4u);
    // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
    inline constexpr weekday Friday = weekday(5u);
    // lint:ignore-next-line style.uppercase-id reason="ISO C++ standard identifier"
    inline constexpr weekday Saturday = weekday(6u);

    class weekday_indexed
    {
      public:

        weekday_indexed() = default;

        constexpr weekday_indexed(chrono::weekday const& wd, unsigned index) noexcept
            : wd_(wd)
            , idx_(static_cast<unsigned char>(index))
        {
        }

        [[nodiscard]] constexpr auto weekday() const noexcept -> chrono::weekday
        {
            return wd_;
        }

        [[nodiscard]] constexpr auto index() const noexcept -> unsigned
        {
            return static_cast<unsigned>(idx_);
        }

        [[nodiscard]] constexpr auto ok() const noexcept -> bool
        {
            return wd_.ok() && idx_ >= 1u && idx_ <= 5u;
        }

        [[nodiscard]] friend constexpr auto operator==(
            weekday_indexed const& x,
            weekday_indexed const& y
        ) noexcept -> bool
        {
            return x.wd_ == y.wd_ && x.idx_ == y.idx_;
        }

      private:

        chrono::weekday wd_ = chrono::weekday();
        unsigned char idx_ = 0u;
    };

    class weekday_last
    {
      public:

        constexpr explicit weekday_last(chrono::weekday const& wd) noexcept
            : wd_(wd)
        {
        }

        [[nodiscard]] constexpr auto weekday() const noexcept -> chrono::weekday
        {
            return wd_;
        }

        [[nodiscard]] constexpr auto ok() const noexcept -> bool
        {
            return wd_.ok();
        }

        [[nodiscard]] friend constexpr auto operator==(
            weekday_last const& x,
            weekday_last const& y
        ) noexcept -> bool
        {
            return x.wd_ == y.wd_;
        }

      private:

        chrono::weekday wd_ = chrono::weekday();
    };

    constexpr auto weekday::operator[](unsigned index) const noexcept -> weekday_indexed
    {
        return weekday_indexed(*this, index);
    }

    constexpr auto weekday::operator[](last_spec) const noexcept -> weekday_last
    {
        return weekday_last(*this);
    }

    class month_day
    {
      public:

        month_day() = default;

        constexpr month_day(chrono::month const& m, chrono::day const& d) noexcept
            : m_(m)
            , d_(d)
        {
        }

        [[nodiscard]] constexpr auto month() const noexcept -> chrono::month
        {
            return m_;
        }

        [[nodiscard]] constexpr auto day() const noexcept -> chrono::day
        {
            return d_;
        }

        [[nodiscard]] constexpr auto ok() const noexcept -> bool
        {
            if (!m_.ok())
            {
                return false;
            }
            unsigned const max_d = m_ == February
                ? 29u
                : luna::chrono_detail::last_day_of_month_common(static_cast<unsigned>(m_));
            unsigned const dv = static_cast<unsigned>(d_);
            return dv >= 1u && dv <= max_d;
        }

        [[nodiscard]] friend constexpr auto operator==(
            month_day const& x,
            month_day const& y
        ) noexcept -> bool
        {
            return x.m_ == y.m_ && x.d_ == y.d_;
        }

        [[nodiscard]] friend constexpr auto operator<=>(
            month_day const& x,
            month_day const& y
        ) noexcept = default;

      private:

        chrono::month m_ = chrono::month();
        chrono::day d_ = chrono::day();
    };

    class month_day_last
    {
      public:

        constexpr explicit month_day_last(chrono::month const& m) noexcept
            : m_(m)
        {
        }

        [[nodiscard]] constexpr auto month() const noexcept -> chrono::month
        {
            return m_;
        }

        [[nodiscard]] constexpr auto ok() const noexcept -> bool
        {
            return m_.ok();
        }

        [[nodiscard]] friend constexpr auto operator==(
            month_day_last const& x,
            month_day_last const& y
        ) noexcept -> bool
        {
            return x.m_ == y.m_;
        }

        [[nodiscard]] friend constexpr auto operator<=>(
            month_day_last const& x,
            month_day_last const& y
        ) noexcept = default;

      private:

        chrono::month m_ = chrono::month();
    };

    class month_weekday
    {
      public:

        constexpr month_weekday(chrono::month const& m, chrono::weekday_indexed const& wdi) noexcept
            : m_(m)
            , wdi_(wdi)
        {
        }

        [[nodiscard]] constexpr auto month() const noexcept -> chrono::month
        {
            return m_;
        }

        [[nodiscard]] constexpr auto weekday_indexed() const noexcept -> chrono::weekday_indexed
        {
            return wdi_;
        }

        [[nodiscard]] constexpr auto ok() const noexcept -> bool
        {
            return m_.ok() && wdi_.ok();
        }

        [[nodiscard]] friend constexpr auto operator==(
            month_weekday const& x,
            month_weekday const& y
        ) noexcept -> bool
        {
            return x.m_ == y.m_ && x.wdi_ == y.wdi_;
        }

      private:

        chrono::month m_ = chrono::month();
        chrono::weekday_indexed wdi_ = chrono::weekday_indexed();
    };

    class month_weekday_last
    {
      public:

        constexpr month_weekday_last(chrono::month const& m, chrono::weekday_last const& wdl) noexcept
            : m_(m)
            , wdl_(wdl)
        {
        }

        [[nodiscard]] constexpr auto month() const noexcept -> chrono::month
        {
            return m_;
        }

        [[nodiscard]] constexpr auto weekday_last() const noexcept -> chrono::weekday_last
        {
            return wdl_;
        }

        [[nodiscard]] constexpr auto ok() const noexcept -> bool
        {
            return m_.ok() && wdl_.ok();
        }

        [[nodiscard]] friend constexpr auto operator==(
            month_weekday_last const& x,
            month_weekday_last const& y
        ) noexcept -> bool
        {
            return x.m_ == y.m_ && x.wdl_ == y.wdl_;
        }

      private:

        chrono::month m_ = chrono::month();
        chrono::weekday_last wdl_;
    };

    class year_month
    {
      public:

        year_month() = default;

        constexpr year_month(chrono::year const& y, chrono::month const& m) noexcept
            : y_(y)
            , m_(m)
        {
        }

        [[nodiscard]] constexpr auto year() const noexcept -> chrono::year
        {
            return y_;
        }

        [[nodiscard]] constexpr auto month() const noexcept -> chrono::month
        {
            return m_;
        }

        constexpr auto operator+=(months const& dm) noexcept -> year_month&
        {
            long long const total = static_cast<long long>(static_cast<int>(y_)) * 12
                + (static_cast<long long>(static_cast<unsigned>(m_)) - 1) + dm.count();
            long long ny = total >= 0 ? total / 12 : (total - 11) / 12;
            long long nm = total - ny * 12;
            y_ = chrono::year(static_cast<int>(ny));
            m_ = chrono::month(static_cast<unsigned>(nm + 1));
            return *this;
        }

        constexpr auto operator-=(months const& dm) noexcept -> year_month&
        {
            return *this += months(-dm.count());
        }

        constexpr auto operator+=(years const& dy) noexcept -> year_month&
        {
            y_ += dy;
            return *this;
        }

        constexpr auto operator-=(years const& dy) noexcept -> year_month&
        {
            y_ -= dy;
            return *this;
        }

        [[nodiscard]] constexpr auto ok() const noexcept -> bool
        {
            return y_.ok() && m_.ok();
        }

        [[nodiscard]] friend constexpr auto operator==(
            year_month const& x,
            year_month const& y
        ) noexcept -> bool
        {
            return x.y_ == y.y_ && x.m_ == y.m_;
        }

        [[nodiscard]] friend constexpr auto operator<=>(
            year_month const& x,
            year_month const& y
        ) noexcept = default;

      private:

        chrono::year y_ = chrono::year();
        chrono::month m_ = chrono::month();
    };

    [[nodiscard]] constexpr auto operator+(year_month const& ym, months const& dm) noexcept -> year_month
    {
        year_month r = ym;
        r += dm;
        return r;
    }

    [[nodiscard]] constexpr auto operator+(months const& dm, year_month const& ym) noexcept -> year_month
    {
        return ym + dm;
    }

    [[nodiscard]] constexpr auto operator-(year_month const& ym, months const& dm) noexcept -> year_month
    {
        year_month r = ym;
        r -= dm;
        return r;
    }

    [[nodiscard]] constexpr auto operator-(year_month const& x, year_month const& y) noexcept -> months
    {
        int const dy = static_cast<int>(x.year()) - static_cast<int>(y.year());
        int const dm = static_cast<int>(static_cast<unsigned>(x.month()))
            - static_cast<int>(static_cast<unsigned>(y.month()));
        return months(dy * 12 + dm);
    }

    [[nodiscard]] constexpr auto operator+(year_month const& ym, years const& dy) noexcept -> year_month
    {
        return year_month(ym.year() + dy, ym.month());
    }

    [[nodiscard]] constexpr auto operator+(years const& dy, year_month const& ym) noexcept -> year_month
    {
        return ym + dy;
    }

    [[nodiscard]] constexpr auto operator-(year_month const& ym, years const& dy) noexcept -> year_month
    {
        return year_month(ym.year() - dy, ym.month());
    }

    class year_month_day_last;
    class year_month_weekday;
    class year_month_weekday_last;

    class year_month_day
    {
      public:

        year_month_day() = default;

        constexpr year_month_day(
            chrono::year const& y,
            chrono::month const& m,
            chrono::day const& d
        ) noexcept
            : y_(y)
            , m_(m)
            , d_(d)
        {
        }

        constexpr year_month_day(year_month_day_last const& ymdl) noexcept;

        constexpr year_month_day(sys_days const& dp) noexcept
        {
            luna::chrono_detail::civil_ymd c = luna::chrono_detail::civil_from_days(dp.time_since_epoch().count());
            y_ = chrono::year(c.year);
            m_ = chrono::month(c.month);
            d_ = chrono::day(c.day);
        }

        constexpr explicit year_month_day(local_days const& dp) noexcept
            : year_month_day(sys_days(dp.time_since_epoch()))
        {
        }

        constexpr auto operator+=(months const& dm) noexcept -> year_month_day&
        {
            year_month ym(y_, m_);
            ym += dm;
            y_ = ym.year();
            m_ = ym.month();
            return *this;
        }

        constexpr auto operator-=(months const& dm) noexcept -> year_month_day&
        {
            return *this += months(-dm.count());
        }

        constexpr auto operator+=(years const& dy) noexcept -> year_month_day&
        {
            y_ += dy;
            return *this;
        }

        constexpr auto operator-=(years const& dy) noexcept -> year_month_day&
        {
            y_ -= dy;
            return *this;
        }

        [[nodiscard]] constexpr auto year() const noexcept -> chrono::year
        {
            return y_;
        }

        [[nodiscard]] constexpr auto month() const noexcept -> chrono::month
        {
            return m_;
        }

        [[nodiscard]] constexpr auto day() const noexcept -> chrono::day
        {
            return d_;
        }

        [[nodiscard]] constexpr operator sys_days() const noexcept
        {
            long long const z = luna::chrono_detail::days_from_civil(
                static_cast<long long>(static_cast<int>(y_)),
                static_cast<unsigned>(m_),
                static_cast<unsigned>(d_)
            );
            return sys_days(days(static_cast<int>(z)));
        }

        [[nodiscard]] constexpr explicit operator local_days() const noexcept
        {
            return local_days(sys_days(*this).time_since_epoch());
        }

        [[nodiscard]] constexpr auto ok() const noexcept -> bool
        {
            if (!y_.ok() || !m_.ok())
            {
                return false;
            }
            unsigned const max_d = luna::chrono_detail::last_day_of_month(
                static_cast<int>(y_),
                static_cast<unsigned>(m_)
            );
            unsigned const dv = static_cast<unsigned>(d_);
            return dv >= 1u && dv <= max_d;
        }

        [[nodiscard]] friend constexpr auto operator==(
            year_month_day const& x,
            year_month_day const& y
        ) noexcept -> bool
        {
            return x.y_ == y.y_ && x.m_ == y.m_ && x.d_ == y.d_;
        }

        [[nodiscard]] friend constexpr auto operator<=>(
            year_month_day const& x,
            year_month_day const& y
        ) noexcept = default;

      private:

        chrono::year y_ = chrono::year();
        chrono::month m_ = chrono::month();
        chrono::day d_ = chrono::day();
    };

    [[nodiscard]] constexpr auto operator+(year_month_day const& ymd, months const& dm) noexcept -> year_month_day
    {
        year_month_day r = ymd;
        r += dm;
        return r;
    }

    [[nodiscard]] constexpr auto operator+(months const& dm, year_month_day const& ymd) noexcept -> year_month_day
    {
        return ymd + dm;
    }

    [[nodiscard]] constexpr auto operator-(year_month_day const& ymd, months const& dm) noexcept -> year_month_day
    {
        year_month_day r = ymd;
        r -= dm;
        return r;
    }

    [[nodiscard]] constexpr auto operator+(year_month_day const& ymd, years const& dy) noexcept -> year_month_day
    {
        return year_month_day(ymd.year() + dy, ymd.month(), ymd.day());
    }

    [[nodiscard]] constexpr auto operator+(years const& dy, year_month_day const& ymd) noexcept -> year_month_day
    {
        return ymd + dy;
    }

    [[nodiscard]] constexpr auto operator-(year_month_day const& ymd, years const& dy) noexcept -> year_month_day
    {
        return year_month_day(ymd.year() - dy, ymd.month(), ymd.day());
    }

    class year_month_day_last
    {
      public:

        constexpr year_month_day_last(
            chrono::year const& y,
            chrono::month_day_last const& mdl
        ) noexcept
            : y_(y)
            , mdl_(mdl)
        {
        }

        constexpr auto operator+=(months const& dm) noexcept -> year_month_day_last&
        {
            year_month ym(y_, mdl_.month());
            ym += dm;
            y_ = ym.year();
            mdl_ = chrono::month_day_last(ym.month());
            return *this;
        }

        constexpr auto operator-=(months const& dm) noexcept -> year_month_day_last&
        {
            return *this += months(-dm.count());
        }

        constexpr auto operator+=(years const& dy) noexcept -> year_month_day_last&
        {
            y_ += dy;
            return *this;
        }

        constexpr auto operator-=(years const& dy) noexcept -> year_month_day_last&
        {
            y_ -= dy;
            return *this;
        }

        [[nodiscard]] constexpr auto year() const noexcept -> chrono::year
        {
            return y_;
        }

        [[nodiscard]] constexpr auto month() const noexcept -> chrono::month
        {
            return mdl_.month();
        }

        [[nodiscard]] constexpr auto month_day_last() const noexcept -> chrono::month_day_last
        {
            return mdl_;
        }

        [[nodiscard]] constexpr auto day() const noexcept -> chrono::day
        {
            return chrono::day(
                luna::chrono_detail::last_day_of_month(static_cast<int>(y_), static_cast<unsigned>(mdl_.month()))
            );
        }

        [[nodiscard]] constexpr operator sys_days() const noexcept
        {
            return sys_days(year_month_day(y_, mdl_.month(), day()));
        }

        [[nodiscard]] constexpr explicit operator local_days() const noexcept
        {
            return local_days(sys_days(*this).time_since_epoch());
        }

        [[nodiscard]] constexpr auto ok() const noexcept -> bool
        {
            return y_.ok() && mdl_.ok();
        }

        [[nodiscard]] friend constexpr auto operator==(
            year_month_day_last const& x,
            year_month_day_last const& y
        ) noexcept -> bool
        {
            return x.y_ == y.y_ && x.mdl_ == y.mdl_;
        }

        [[nodiscard]] friend constexpr auto operator<=>(
            year_month_day_last const& x,
            year_month_day_last const& y
        ) noexcept = default;

      private:

        chrono::year y_ = chrono::year();
        chrono::month_day_last mdl_;
    };

    constexpr year_month_day::year_month_day(year_month_day_last const& ymdl) noexcept
        : y_(ymdl.year())
        , m_(ymdl.month())
        , d_(ymdl.day())
    {
    }

    [[nodiscard]] constexpr auto operator+(
        year_month_day_last const& ymdl,
        months const& dm
    ) noexcept -> year_month_day_last
    {
        year_month_day_last r = ymdl;
        r += dm;
        return r;
    }

    [[nodiscard]] constexpr auto operator+(
        months const& dm,
        year_month_day_last const& ymdl
    ) noexcept -> year_month_day_last
    {
        return ymdl + dm;
    }

    [[nodiscard]] constexpr auto operator-(
        year_month_day_last const& ymdl,
        months const& dm
    ) noexcept -> year_month_day_last
    {
        year_month_day_last r = ymdl;
        r -= dm;
        return r;
    }

    [[nodiscard]] constexpr auto operator+(
        year_month_day_last const& ymdl,
        years const& dy
    ) noexcept -> year_month_day_last
    {
        return year_month_day_last(ymdl.year() + dy, ymdl.month_day_last());
    }

    [[nodiscard]] constexpr auto operator+(
        years const& dy,
        year_month_day_last const& ymdl
    ) noexcept -> year_month_day_last
    {
        return ymdl + dy;
    }

    [[nodiscard]] constexpr auto operator-(
        year_month_day_last const& ymdl,
        years const& dy
    ) noexcept -> year_month_day_last
    {
        return year_month_day_last(ymdl.year() - dy, ymdl.month_day_last());
    }

    class year_month_weekday
    {
      public:

        year_month_weekday() = default;

        constexpr year_month_weekday(
            chrono::year const& y,
            chrono::month const& m,
            chrono::weekday_indexed const& wdi
        ) noexcept
            : y_(y)
            , m_(m)
            , wdi_(wdi)
        {
        }

        constexpr year_month_weekday(sys_days const& dp) noexcept
        {
            year_month_day ymd(dp);
            y_ = ymd.year();
            m_ = ymd.month();
            unsigned const d = static_cast<unsigned>(ymd.day());
            wdi_ = chrono::weekday_indexed(chrono::weekday(dp), (d - 1u) / 7u + 1u);
        }

        constexpr explicit year_month_weekday(local_days const& dp) noexcept
            : year_month_weekday(sys_days(dp.time_since_epoch()))
        {
        }

        constexpr auto operator+=(months const& dm) noexcept -> year_month_weekday&
        {
            year_month ym(y_, m_);
            ym += dm;
            y_ = ym.year();
            m_ = ym.month();
            return *this;
        }

        constexpr auto operator-=(months const& dm) noexcept -> year_month_weekday&
        {
            return *this += months(-dm.count());
        }

        constexpr auto operator+=(years const& dy) noexcept -> year_month_weekday&
        {
            y_ += dy;
            return *this;
        }

        constexpr auto operator-=(years const& dy) noexcept -> year_month_weekday&
        {
            y_ -= dy;
            return *this;
        }

        [[nodiscard]] constexpr auto year() const noexcept -> chrono::year
        {
            return y_;
        }

        [[nodiscard]] constexpr auto month() const noexcept -> chrono::month
        {
            return m_;
        }

        [[nodiscard]] constexpr auto weekday() const noexcept -> chrono::weekday
        {
            return wdi_.weekday();
        }

        [[nodiscard]] constexpr auto index() const noexcept -> unsigned
        {
            return wdi_.index();
        }

        [[nodiscard]] constexpr auto weekday_indexed() const noexcept -> chrono::weekday_indexed
        {
            return wdi_;
        }

        [[nodiscard]] constexpr operator sys_days() const noexcept
        {
            sys_days first(year_month_day(y_, m_, day(1u)));
            chrono::weekday first_wd(first);
            int offset = (wdi_.weekday() - first_wd).count();
            int total_days = offset + (static_cast<int>(wdi_.index()) - 1) * 7;
            return first + days(total_days);
        }

        [[nodiscard]] constexpr explicit operator local_days() const noexcept
        {
            return local_days(sys_days(*this).time_since_epoch());
        }

        [[nodiscard]] constexpr auto ok() const noexcept -> bool
        {
            if (!y_.ok() || !m_.ok() || !wdi_.ok())
            {
                return false;
            }
            sys_days const dp(*this);
            return year_month_day(dp).month() == m_;
        }

        [[nodiscard]] friend constexpr auto operator==(
            year_month_weekday const& x,
            year_month_weekday const& y
        ) noexcept -> bool
        {
            return x.y_ == y.y_ && x.m_ == y.m_ && x.wdi_ == y.wdi_;
        }

      private:

        chrono::year y_ = chrono::year();
        chrono::month m_ = chrono::month();
        chrono::weekday_indexed wdi_ = chrono::weekday_indexed();
    };

    class year_month_weekday_last
    {
      public:

        constexpr year_month_weekday_last(
            chrono::year const& y,
            chrono::month const& m,
            chrono::weekday_last const& wdl
        ) noexcept
            : y_(y)
            , m_(m)
            , wdl_(wdl)
        {
        }

        constexpr auto operator+=(months const& dm) noexcept -> year_month_weekday_last&
        {
            year_month ym(y_, m_);
            ym += dm;
            y_ = ym.year();
            m_ = ym.month();
            return *this;
        }

        constexpr auto operator-=(months const& dm) noexcept -> year_month_weekday_last&
        {
            return *this += months(-dm.count());
        }

        constexpr auto operator+=(years const& dy) noexcept -> year_month_weekday_last&
        {
            y_ += dy;
            return *this;
        }

        constexpr auto operator-=(years const& dy) noexcept -> year_month_weekday_last&
        {
            y_ -= dy;
            return *this;
        }

        [[nodiscard]] constexpr auto year() const noexcept -> chrono::year
        {
            return y_;
        }

        [[nodiscard]] constexpr auto month() const noexcept -> chrono::month
        {
            return m_;
        }

        [[nodiscard]] constexpr auto weekday() const noexcept -> chrono::weekday
        {
            return wdl_.weekday();
        }

        [[nodiscard]] constexpr auto weekday_last() const noexcept -> chrono::weekday_last
        {
            return wdl_;
        }

        [[nodiscard]] constexpr operator sys_days() const noexcept
        {
            sys_days const last_dp(year_month_day_last(y_, month_day_last(m_)));
            chrono::weekday const last_wd(last_dp);
            int const diff = (last_wd - wdl_.weekday()).count();
            return last_dp - days(diff);
        }

        [[nodiscard]] constexpr explicit operator local_days() const noexcept
        {
            return local_days(sys_days(*this).time_since_epoch());
        }

        [[nodiscard]] constexpr auto ok() const noexcept -> bool
        {
            return y_.ok() && m_.ok() && wdl_.ok();
        }

        [[nodiscard]] friend constexpr auto operator==(
            year_month_weekday_last const& x,
            year_month_weekday_last const& y
        ) noexcept -> bool
        {
            return x.y_ == y.y_ && x.m_ == y.m_ && x.wdl_ == y.wdl_;
        }

      private:

        chrono::year y_ = chrono::year();
        chrono::month m_ = chrono::month();
        chrono::weekday_last wdl_;
    };

    // Calendar operator/ overloads
    [[nodiscard]] constexpr auto operator/(year const& y, month const& m) noexcept -> year_month
    {
        return year_month(y, m);
    }

    [[nodiscard]] constexpr auto operator/(year const& y, int m) noexcept -> year_month
    {
        return y / month(static_cast<unsigned>(m));
    }

    [[nodiscard]] constexpr auto operator/(month const& m, day const& d) noexcept -> month_day
    {
        return month_day(m, d);
    }

    [[nodiscard]] constexpr auto operator/(month const& m, int d) noexcept -> month_day
    {
        return m / day(static_cast<unsigned>(d));
    }

    [[nodiscard]] constexpr auto operator/(int m, day const& d) noexcept -> month_day
    {
        return month(static_cast<unsigned>(m)) / d;
    }

    [[nodiscard]] constexpr auto operator/(day const& d, month const& m) noexcept -> month_day
    {
        return m / d;
    }

    [[nodiscard]] constexpr auto operator/(day const& d, int m) noexcept -> month_day
    {
        return month(static_cast<unsigned>(m)) / d;
    }

    [[nodiscard]] constexpr auto operator/(month const& m, last_spec) noexcept -> month_day_last
    {
        return month_day_last(m);
    }

    [[nodiscard]] constexpr auto operator/(int m, last_spec) noexcept -> month_day_last
    {
        return month(static_cast<unsigned>(m)) / last;
    }

    [[nodiscard]] constexpr auto operator/(last_spec, month const& m) noexcept -> month_day_last
    {
        return m / last;
    }

    [[nodiscard]] constexpr auto operator/(last_spec, int m) noexcept -> month_day_last
    {
        return month(static_cast<unsigned>(m)) / last;
    }

    [[nodiscard]] constexpr auto operator/(month const& m, weekday_indexed const& wdi) noexcept -> month_weekday
    {
        return month_weekday(m, wdi);
    }

    [[nodiscard]] constexpr auto operator/(int m, weekday_indexed const& wdi) noexcept -> month_weekday
    {
        return month(static_cast<unsigned>(m)) / wdi;
    }

    [[nodiscard]] constexpr auto operator/(weekday_indexed const& wdi, month const& m) noexcept -> month_weekday
    {
        return m / wdi;
    }

    [[nodiscard]] constexpr auto operator/(weekday_indexed const& wdi, int m) noexcept -> month_weekday
    {
        return month(static_cast<unsigned>(m)) / wdi;
    }

    [[nodiscard]] constexpr auto operator/(month const& m, weekday_last const& wdl) noexcept -> month_weekday_last
    {
        return month_weekday_last(m, wdl);
    }

    [[nodiscard]] constexpr auto operator/(int m, weekday_last const& wdl) noexcept -> month_weekday_last
    {
        return month(static_cast<unsigned>(m)) / wdl;
    }

    [[nodiscard]] constexpr auto operator/(weekday_last const& wdl, month const& m) noexcept -> month_weekday_last
    {
        return m / wdl;
    }

    [[nodiscard]] constexpr auto operator/(weekday_last const& wdl, int m) noexcept -> month_weekday_last
    {
        return month(static_cast<unsigned>(m)) / wdl;
    }

    [[nodiscard]] constexpr auto operator/(year_month const& ym, day const& d) noexcept -> year_month_day
    {
        return year_month_day(ym.year(), ym.month(), d);
    }

    [[nodiscard]] constexpr auto operator/(year_month const& ym, int d) noexcept -> year_month_day
    {
        return ym / day(static_cast<unsigned>(d));
    }

    [[nodiscard]] constexpr auto operator/(year const& y, month_day const& md) noexcept -> year_month_day
    {
        return y / md.month() / md.day();
    }

    [[nodiscard]] constexpr auto operator/(int y, month_day const& md) noexcept -> year_month_day
    {
        return year(y) / md;
    }

    [[nodiscard]] constexpr auto operator/(month_day const& md, year const& y) noexcept -> year_month_day
    {
        return y / md;
    }

    [[nodiscard]] constexpr auto operator/(month_day const& md, int y) noexcept -> year_month_day
    {
        return year(y) / md;
    }

    [[nodiscard]] constexpr auto operator/(year_month const& ym, last_spec) noexcept -> year_month_day_last
    {
        return year_month_day_last(ym.year(), month_day_last(ym.month()));
    }

    [[nodiscard]] constexpr auto operator/(year const& y, month_day_last const& mdl) noexcept -> year_month_day_last
    {
        return year_month_day_last(y, mdl);
    }

    [[nodiscard]] constexpr auto operator/(int y, month_day_last const& mdl) noexcept -> year_month_day_last
    {
        return year(y) / mdl;
    }

    [[nodiscard]] constexpr auto operator/(month_day_last const& mdl, year const& y) noexcept -> year_month_day_last
    {
        return y / mdl;
    }

    [[nodiscard]] constexpr auto operator/(month_day_last const& mdl, int y) noexcept -> year_month_day_last
    {
        return year(y) / mdl;
    }

    [[nodiscard]] constexpr auto operator/(
        year_month const& ym,
        weekday_indexed const& wdi
    ) noexcept -> year_month_weekday
    {
        return year_month_weekday(ym.year(), ym.month(), wdi);
    }

    [[nodiscard]] constexpr auto operator/(year const& y, month_weekday const& mwd) noexcept -> year_month_weekday
    {
        return year_month_weekday(y, mwd.month(), mwd.weekday_indexed());
    }

    [[nodiscard]] constexpr auto operator/(int y, month_weekday const& mwd) noexcept -> year_month_weekday
    {
        return year(y) / mwd;
    }

    [[nodiscard]] constexpr auto operator/(month_weekday const& mwd, year const& y) noexcept -> year_month_weekday
    {
        return y / mwd;
    }

    [[nodiscard]] constexpr auto operator/(month_weekday const& mwd, int y) noexcept -> year_month_weekday
    {
        return year(y) / mwd;
    }

    [[nodiscard]] constexpr auto operator/(
        year_month const& ym,
        weekday_last const& wdl
    ) noexcept -> year_month_weekday_last
    {
        return year_month_weekday_last(ym.year(), ym.month(), wdl);
    }

    [[nodiscard]] constexpr auto operator/(
        year const& y,
        month_weekday_last const& mwdl
    ) noexcept -> year_month_weekday_last
    {
        return year_month_weekday_last(y, mwdl.month(), mwdl.weekday_last());
    }

    [[nodiscard]] constexpr auto operator/(int y, month_weekday_last const& mwdl) noexcept -> year_month_weekday_last
    {
        return year(y) / mwdl;
    }

    [[nodiscard]] constexpr auto operator/(
        month_weekday_last const& mwdl,
        year const& y
    ) noexcept -> year_month_weekday_last
    {
        return y / mwdl;
    }

    [[nodiscard]] constexpr auto operator/(
        month_weekday_last const& mwdl,
        int y
    ) noexcept -> year_month_weekday_last
    {
        return year(y) / mwdl;
    }

    // === hh_mm_ss & 12/24-hour helpers ===

    template <typename dur_t>
    class hh_mm_ss
    {
      public:

        static constexpr unsigned fractional_width = 9u;
        using precision = nanoseconds;

        constexpr hh_mm_ss() noexcept = default;

        constexpr explicit hh_mm_ss(dur_t d) noexcept
        {
            if (d < dur_t::zero())
            {
                neg_ = true;
                d = -d;
            }
            nanoseconds const ns = duration_cast<nanoseconds>(d);
            long long const total_s = ns.count() / 1000000000LL;
            long long const rem_ns = ns.count() % 1000000000LL;
            h_ = chrono::hours(total_s / 3600LL);
            m_ = chrono::minutes((total_s % 3600LL) / 60LL);
            s_ = chrono::seconds(total_s % 60LL);
            sub_ = duration_cast<precision>(nanoseconds(rem_ns));
        }

        [[nodiscard]] constexpr auto is_negative() const noexcept -> bool
        {
            return neg_;
        }

        [[nodiscard]] constexpr auto hours() const noexcept -> chrono::hours
        {
            return h_;
        }

        [[nodiscard]] constexpr auto minutes() const noexcept -> chrono::minutes
        {
            return m_;
        }

        [[nodiscard]] constexpr auto seconds() const noexcept -> chrono::seconds
        {
            return s_;
        }

        [[nodiscard]] constexpr auto subseconds() const noexcept -> precision
        {
            return sub_;
        }

        [[nodiscard]] constexpr auto to_duration() const noexcept -> precision
        {
            precision total = duration_cast<precision>(h_ + m_ + s_) + sub_;
            return neg_ ? -total : total;
        }

        [[nodiscard]] constexpr explicit operator precision() const noexcept
        {
            return to_duration();
        }

      private:

        bool neg_ = false;
        chrono::hours h_ = chrono::hours(0);
        chrono::minutes m_ = chrono::minutes(0);
        chrono::seconds s_ = chrono::seconds(0);
        precision sub_ = precision(0);
    };

    [[nodiscard]] constexpr auto is_am(hours const& h) noexcept -> bool
    {
        return h >= hours(0) && h <= hours(11);
    }

    [[nodiscard]] constexpr auto is_pm(hours const& h) noexcept -> bool
    {
        return h >= hours(12) && h <= hours(23);
    }

    [[nodiscard]] constexpr auto make12(hours const& h) noexcept -> hours
    {
        if (h == hours(0))
        {
            return hours(12);
        }
        if (h >= hours(13))
        {
            return h - hours(12);
        }
        return h;
    }

    [[nodiscard]] constexpr auto make24(hours const& h, bool pm) noexcept -> hours
    {
        if (!pm)
        {
            return h == hours(12) ? hours(0) : h;
        }
        return h == hours(12) ? hours(12) : (h + hours(12));
    }

    // === Time Zones (tzdb / time_zone / zoned_time) ===

    struct sys_info
    {
        sys_seconds begin = sys_seconds(seconds::min());
        sys_seconds end = sys_seconds(seconds::max());
        seconds offset = seconds(0);
        minutes save = minutes(0);
        char const* abbrev = "UTC";
    };

    struct local_info
    {
        static constexpr int unique = 0;
        static constexpr int nonexistent = 1;
        static constexpr int ambiguous = 2;

        int result = unique;
        sys_info first = sys_info();
        sys_info second = sys_info();
    };

    enum class choose
    {
        earliest = 0,
        latest = 1
    };

    class time_zone
    {
      public:

        constexpr time_zone(char const* zone_name, bool is_local_zone) noexcept
            : name_(zone_name)
            , is_local_(is_local_zone)
        {
        }

        [[nodiscard]] constexpr auto name() const noexcept -> char const*
        {
            return name_;
        }

        template <typename dur_t>
        [[nodiscard]] auto get_info(sys_time<dur_t> const&) const noexcept -> sys_info
        {
            sys_info info;
            if (is_local_)
            {
                info.offset = seconds(luna::pal::local_utc_offset_sec());
                info.abbrev = "LOCAL";
            }
            else
            {
                info.offset = seconds(0);
                info.abbrev = "UTC";
            }
            return info;
        }

        template <typename dur_t>
        [[nodiscard]] auto get_info(local_time<dur_t> const& tp) const noexcept -> local_info
        {
            local_info li;
            li.result = local_info::unique;
            li.first = get_info(sys_time<dur_t>(tp.time_since_epoch()));
            return li;
        }

        template <typename dur_t>
        [[nodiscard]] auto to_local(sys_time<dur_t> const& tp) const noexcept
            -> local_time<common_type_t<dur_t, seconds>>
        {
            using res_dur_t = common_type_t<dur_t, seconds>;
            sys_info const info = get_info(tp);
            return local_time<res_dur_t>(tp.time_since_epoch() + info.offset);
        }

        template <typename dur_t>
        [[nodiscard]] auto to_sys(local_time<dur_t> const& tp) const noexcept
            -> sys_time<common_type_t<dur_t, seconds>>
        {
            using res_dur_t = common_type_t<dur_t, seconds>;
            local_info const li = get_info(tp);
            return sys_time<res_dur_t>(tp.time_since_epoch() - li.first.offset);
        }

        template <typename dur_t>
        [[nodiscard]] auto to_sys(local_time<dur_t> const& tp, choose) const noexcept
            -> sys_time<common_type_t<dur_t, seconds>>
        {
            return to_sys(tp);
        }

        [[nodiscard]] friend constexpr auto operator==(
            time_zone const& a,
            time_zone const& b
        ) noexcept -> bool
        {
            return luna::chrono_detail::str_eq(a.name_, b.name_);
        }

      private:

        char const* name_ = "Etc/UTC";
        bool is_local_ = false;
    };

    template <typename str_t>
    concept tz_name_like = requires(str_t const& s)
    {
        s.data();
        s.size();
    };

    struct tzdb
    {
        char const* version = "2024a";

        [[nodiscard]] auto locate_zone(char const* tz_name) const -> time_zone const*
        {
            static time_zone const utc_zone("Etc/UTC", false);
            static time_zone const local_zone("Local", true);
            if (!tz_name)
            {
                throw runtime_error("tzdb::locate_zone: null zone name");
            }
            if (luna::chrono_detail::str_eq(tz_name, "Etc/UTC")
                || luna::chrono_detail::str_eq(tz_name, "UTC")
                || luna::chrono_detail::str_eq(tz_name, "GMT")
                || luna::chrono_detail::str_eq(tz_name, "Z"))
            {
                return &utc_zone;
            }
            if (luna::chrono_detail::str_eq(tz_name, "Local"))
            {
                return &local_zone;
            }
            throw runtime_error("tzdb::locate_zone: unknown time zone");
        }

        template <tz_name_like str_t>
        [[nodiscard]] auto locate_zone(str_t const& tz_name) const -> time_zone const*
        {
            static time_zone const utc_zone("Etc/UTC", false);
            static time_zone const local_zone("Local", true);
            char const* d = tz_name.data();
            std::size_t const n = static_cast<std::size_t>(tz_name.size());
            if (luna::chrono_detail::str_n_eq(d, n, "Etc/UTC")
                || luna::chrono_detail::str_n_eq(d, n, "UTC")
                || luna::chrono_detail::str_n_eq(d, n, "GMT")
                || luna::chrono_detail::str_n_eq(d, n, "Z"))
            {
                return &utc_zone;
            }
            if (luna::chrono_detail::str_n_eq(d, n, "Local"))
            {
                return &local_zone;
            }
            throw runtime_error("tzdb::locate_zone: unknown time zone");
        }

        [[nodiscard]] auto current_zone() const noexcept -> time_zone const*
        {
            static time_zone const local_zone("Local", true);
            return &local_zone;
        }
    };

    [[nodiscard]] inline auto get_tzdb() noexcept -> tzdb const&
    {
        static tzdb const db;
        return db;
    }

    [[nodiscard]] inline auto locate_zone(char const* tz_name) -> time_zone const*
    {
        return get_tzdb().locate_zone(tz_name);
    }

    template <tz_name_like str_t>
    [[nodiscard]] inline auto locate_zone(str_t const& tz_name) -> time_zone const*
    {
        return get_tzdb().locate_zone(tz_name);
    }

    [[nodiscard]] inline auto current_zone() noexcept -> time_zone const*
    {
        return get_tzdb().current_zone();
    }

    template <typename tz_ptr_t>
    struct zoned_traits
    {
        [[nodiscard]] static auto default_zone() noexcept -> tz_ptr_t
        {
            return locate_zone("Etc/UTC");
        }

        [[nodiscard]] static auto locate_zone(char const* name) -> tz_ptr_t
        {
            return chrono::locate_zone(name);
        }

        template <tz_name_like str_t>
        [[nodiscard]] static auto locate_zone(str_t const& name) -> tz_ptr_t
        {
            return chrono::locate_zone(name);
        }
    };

    template <typename dur_t, typename tz_ptr_t = time_zone const*>
    class zoned_time
    {
      public:

        using duration = common_type_t<dur_t, seconds>;

        zoned_time()
            : zone_(zoned_traits<tz_ptr_t>::default_zone())
            , tp_(sys_time<duration>(duration::zero()))
        {
        }

        zoned_time(sys_time<dur_t> const& st)
            : zone_(zoned_traits<tz_ptr_t>::default_zone())
            , tp_(st)
        {
        }

        explicit zoned_time(tz_ptr_t z)
            : zone_(z)
            , tp_(sys_time<duration>(duration::zero()))
        {
        }

        zoned_time(tz_ptr_t z, sys_time<dur_t> const& st)
            : zone_(z)
            , tp_(st)
        {
        }

        zoned_time(tz_ptr_t z, local_time<dur_t> const& lt)
            : zone_(z)
            , tp_(z->to_sys(lt))
        {
        }

        zoned_time(char const* name, sys_time<dur_t> const& st)
            : zone_(zoned_traits<tz_ptr_t>::locate_zone(name))
            , tp_(st)
        {
        }

        template <tz_name_like str_t>
        zoned_time(str_t const& name, sys_time<dur_t> const& st)
            : zone_(zoned_traits<tz_ptr_t>::locate_zone(name))
            , tp_(st)
        {
        }

        [[nodiscard]] auto get_time_zone() const noexcept -> tz_ptr_t
        {
            return zone_;
        }

        [[nodiscard]] auto get_sys_time() const noexcept -> sys_time<duration>
        {
            return tp_;
        }

        [[nodiscard]] auto get_local_time() const noexcept -> local_time<duration>
        {
            return zone_->to_local(tp_);
        }

        [[nodiscard]] auto get_info() const noexcept -> sys_info
        {
            return zone_->get_info(tp_);
        }

        [[nodiscard]] operator sys_time<duration>() const noexcept
        {
            return get_sys_time();
        }

        [[nodiscard]] explicit operator local_time<duration>() const noexcept
        {
            return get_local_time();
        }

      private:

        tz_ptr_t zone_ = nullptr;
        sys_time<duration> tp_ = sys_time<duration>(duration::zero());
    };

    // Parse manipulator tag used by std::chrono::parse in <chrono>/<sstream>.
    template <typename parsable_t>
    struct parse_manip
    {
        char const* fmt = nullptr;
        parsable_t& target;
    };

    template <typename parsable_t>
    [[nodiscard]] constexpr auto parse(char const* fmt, parsable_t& target) noexcept -> parse_manip<parsable_t>
    {
        return parse_manip<parsable_t>(fmt, target);
    }

    inline namespace literals
    {
        inline namespace chrono_literals
        {
            [[nodiscard]] constexpr auto operator""h(unsigned long long val) noexcept -> hours
            {
                return hours(static_cast<long long>(val));
            }

            [[nodiscard]] constexpr auto operator""h(long double val) noexcept -> duration<double, ratio<3600>>
            {
                return duration<double, ratio<3600>>(static_cast<double>(val));
            }

            [[nodiscard]] constexpr auto operator""min(unsigned long long val) noexcept -> minutes
            {
                return minutes(static_cast<long long>(val));
            }

            [[nodiscard]] constexpr auto operator""min(long double val) noexcept -> duration<double, ratio<60>>
            {
                return duration<double, ratio<60>>(static_cast<double>(val));
            }

            [[nodiscard]] constexpr auto operator""s(unsigned long long val) noexcept -> seconds
            {
                return seconds(static_cast<long long>(val));
            }

            [[nodiscard]] constexpr auto operator""s(long double val) noexcept -> duration<double>
            {
                return duration<double>(static_cast<double>(val));
            }

            [[nodiscard]] constexpr auto operator""ms(unsigned long long val) noexcept -> milliseconds
            {
                return milliseconds(static_cast<long long>(val));
            }

            [[nodiscard]] constexpr auto operator""ms(long double val) noexcept -> duration<double, milli>
            {
                return duration<double, milli>(static_cast<double>(val));
            }

            [[nodiscard]] constexpr auto operator""us(unsigned long long val) noexcept -> microseconds
            {
                return microseconds(static_cast<long long>(val));
            }

            [[nodiscard]] constexpr auto operator""us(long double val) noexcept -> duration<double, micro>
            {
                return duration<double, micro>(static_cast<double>(val));
            }

            [[nodiscard]] constexpr auto operator""ns(unsigned long long val) noexcept -> nanoseconds
            {
                return nanoseconds(static_cast<long long>(val));
            }

            [[nodiscard]] constexpr auto operator""ns(long double val) noexcept -> duration<double, nano>
            {
                return duration<double, nano>(static_cast<double>(val));
            }

            [[nodiscard]] constexpr auto operator""d(unsigned long long val) noexcept -> day
            {
                return day(static_cast<unsigned>(val));
            }

            [[nodiscard]] constexpr auto operator""y(unsigned long long val) noexcept -> year
            {
                return year(static_cast<int>(val));
            }
        }
    }
}

namespace luna::ctime_detail
{
    [[nodiscard]] constexpr auto unix_to_tm(std::time_t t, std::tm* out, int isdst = 0) noexcept -> int
    {
        if (!out)
        {
            return 22;
        }
        long long days = t / 86400LL;
        long long rem = t % 86400LL;
        if (rem < 0)
        {
            rem += 86400LL;
            --days;
        }
        out->tm_hour = static_cast<int>(rem / 3600LL);
        rem %= 3600LL;
        out->tm_min = static_cast<int>(rem / 60LL);
        out->tm_sec = static_cast<int>(rem % 60LL);
        out->tm_wday = static_cast<int>(luna::chrono_detail::weekday_from_days(days));

        luna::chrono_detail::civil_ymd const ymd = luna::chrono_detail::civil_from_days(days);
        out->tm_year = ymd.year - 1900;
        out->tm_mon = static_cast<int>(ymd.month) - 1;
        out->tm_mday = static_cast<int>(ymd.day);
        long long const jan1 = luna::chrono_detail::days_from_civil(ymd.year, 1u, 1u);
        out->tm_yday = static_cast<int>(days - jan1);
        out->tm_isdst = isdst;
        return 0;
    }

    [[nodiscard]] constexpr auto append_char(char* buf, std::size_t cap, std::size_t& pos, char c) noexcept -> bool
    {
        if (pos + 1 >= cap)
        {
            return false;
        }
        buf[pos++] = c;
        return true;
    }

    [[nodiscard]] constexpr auto append_cstr(
        char* buf,
        std::size_t cap,
        std::size_t& pos,
        char const* s
    ) noexcept -> bool
    {
        if (!s)
        {
            return true;
        }
        for (std::size_t i = 0; s[i] != '\0'; ++i)
        {
            if (!append_char(buf, cap, pos, s[i]))
            {
                return false;
            }
        }
        return true;
    }

    [[nodiscard]] constexpr auto append_digits(
        char* buf,
        std::size_t cap,
        std::size_t& pos,
        int val,
        int width,
        char pad = '0'
    ) noexcept -> bool
    {
        if (val < 0)
        {
            val = 0;
        }
        char tmp[16] =
        {
            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
        };
        int idx = 0;
        if (val == 0)
        {
            tmp[idx++] = '0';
        }
        else
        {
            while (val > 0 && idx < 16)
            {
                tmp[idx++] = static_cast<char>('0' + (val % 10));
                val /= 10;
            }
        }
        for (int p = idx; p < width; ++p)
        {
            if (!append_char(buf, cap, pos, pad))
            {
                return false;
            }
        }
        for (int k = idx - 1; k >= 0; --k)
        {
            if (!append_char(buf, cap, pos, tmp[k]))
            {
                return false;
            }
        }
        return true;
    }
}

export namespace std
{
    inline namespace literals
    {
        inline namespace chrono_literals
        {
            using namespace std::chrono::literals::chrono_literals;
        }
    }

    namespace chrono_literals = literals::chrono_literals;

    [[nodiscard]] inline auto time(time_t* arg) noexcept -> time_t
    {
        time_t const now = chrono::system_clock::to_time_t(chrono::system_clock::now());
        if (arg)
        {
            *arg = now;
        }
        return now;
    }

    [[nodiscard]] inline auto clock() noexcept -> clock_t
    {
        return chrono::duration_cast<chrono::milliseconds>(
            chrono::steady_clock::now().time_since_epoch()
        ).count();
    }

    [[nodiscard]] constexpr auto difftime(time_t time_end, time_t time_beg) noexcept -> double
    {
        return static_cast<double>(time_end - time_beg);
    }

    inline auto timespec_get(timespec* ts, int base) noexcept -> int
    {
        if (!ts || base != TIME_UTC)
        {
            return 0;
        }
        long long const ns = luna::pal::system_now_ns();
        ts->tv_sec = ns / 1000000000LL;
        long long rem = ns % 1000000000LL;
        if (rem < 0)
        {
            rem += 1000000000LL;
            --ts->tv_sec;
        }
        ts->tv_nsec = static_cast<long>(rem);
        return base;
    }

    inline auto gmtime_s(tm* result, time_t const* timer) noexcept -> int
    {
        if (!result || !timer)
        {
            return 22;
        }
        return luna::ctime_detail::unix_to_tm(*timer, result, 0);
    }

    inline auto localtime_s(tm* result, time_t const* timer) noexcept -> int
    {
        if (!result || !timer)
        {
            return 22;
        }
        long long const local_t = *timer + static_cast<long long>(luna::pal::local_utc_offset_sec());
        return luna::ctime_detail::unix_to_tm(local_t, result, 0);
    }

    [[nodiscard]] inline auto gmtime(time_t const* timer) noexcept -> tm*
    {
        static tm storage = tm();
        if (!timer)
        {
            return nullptr;
        }
        luna::ctime_detail::unix_to_tm(*timer, &storage, 0);
        return &storage;
    }

    [[nodiscard]] inline auto localtime(time_t const* timer) noexcept -> tm*
    {
        static tm storage = tm();
        if (!timer)
        {
            return nullptr;
        }
        long long const local_t = *timer + static_cast<long long>(luna::pal::local_utc_offset_sec());
        luna::ctime_detail::unix_to_tm(local_t, &storage, 0);
        return &storage;
    }

    inline auto mktime(tm* tp) noexcept -> time_t
    {
        if (!tp)
        {
            return static_cast<time_t>(-1);
        }
        long long total_m = static_cast<long long>(tp->tm_year) * 12LL + static_cast<long long>(tp->tm_mon);
        long long ny = total_m >= 0 ? total_m / 12LL : (total_m - 11LL) / 12LL;
        long long nm = total_m - ny * 12LL;
        long long const d = luna::chrono_detail::days_from_civil(
            ny + 1900LL,
            static_cast<unsigned>(nm + 1LL),
            1u
        ) + static_cast<long long>(tp->tm_mday) - 1LL;
        long long const local_sec = d * 86400LL
            + static_cast<long long>(tp->tm_hour) * 3600LL
            + static_cast<long long>(tp->tm_min) * 60LL
            + static_cast<long long>(tp->tm_sec);
        luna::ctime_detail::unix_to_tm(local_sec, tp, tp->tm_isdst);
        return local_sec - static_cast<long long>(luna::pal::local_utc_offset_sec());
    }

    inline auto strftime(
        char* str,
        size_t count,
        char const* format,
        tm const* tp
    ) noexcept -> size_t
    {
        if (!str || count == 0 || !format || !tp)
        {
            return 0;
        }
        static constexpr char const* wday_abbr[7] =
        {
            "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"
        };
        static constexpr char const* wday_full[7] =
        {
            "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"
        };
        static constexpr char const* mon_abbr[12] =
        {
            "Jan", "Feb", "Mar", "Apr", "May", "Jun",
            "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
        };
        static constexpr char const* mon_full[12] =
        {
            "January", "February", "March", "April", "May", "June",
            "July", "August", "September", "October", "November", "December"
        };

        size_t pos = 0;
        for (size_t i = 0; format[i] != '\0'; ++i)
        {
            if (format[i] != '%')
            {
                if (!luna::ctime_detail::append_char(str, count, pos, format[i]))
                {
                    return 0;
                }
                continue;
            }
            ++i;
            char const spec = format[i];
            if (spec == '\0')
            {
                break;
            }
            bool ok = true;
            switch (spec)
            {
                case '%':
                    ok = luna::ctime_detail::append_char(str, count, pos, '%');
                    break;
                case 'n':
                    ok = luna::ctime_detail::append_char(str, count, pos, '\n');
                    break;
                case 't':
                    ok = luna::ctime_detail::append_char(str, count, pos, '\t');
                    break;
                case 'Y':
                    ok = luna::ctime_detail::append_digits(str, count, pos, tp->tm_year + 1900, 4);
                    break;
                case 'y':
                    ok = luna::ctime_detail::append_digits(str, count, pos, (tp->tm_year + 1900) % 100, 2);
                    break;
                case 'm':
                    ok = luna::ctime_detail::append_digits(str, count, pos, tp->tm_mon + 1, 2);
                    break;
                case 'd':
                    ok = luna::ctime_detail::append_digits(str, count, pos, tp->tm_mday, 2);
                    break;
                case 'e':
                    ok = luna::ctime_detail::append_digits(str, count, pos, tp->tm_mday, 2, ' ');
                    break;
                case 'j':
                    ok = luna::ctime_detail::append_digits(str, count, pos, tp->tm_yday + 1, 3);
                    break;
                case 'H':
                    ok = luna::ctime_detail::append_digits(str, count, pos, tp->tm_hour, 2);
                    break;
                case 'I':
                {
                    int h12 = tp->tm_hour % 12;
                    if (h12 == 0)
                    {
                        h12 = 12;
                    }
                    ok = luna::ctime_detail::append_digits(str, count, pos, h12, 2);
                    break;
                }
                case 'M':
                    ok = luna::ctime_detail::append_digits(str, count, pos, tp->tm_min, 2);
                    break;
                case 'S':
                    ok = luna::ctime_detail::append_digits(str, count, pos, tp->tm_sec, 2);
                    break;
                case 'p':
                    ok = luna::ctime_detail::append_cstr(str, count, pos, tp->tm_hour < 12 ? "AM" : "PM");
                    break;
                case 'w':
                    ok = luna::ctime_detail::append_digits(str, count, pos, tp->tm_wday, 1);
                    break;
                case 'u':
                    ok = luna::ctime_detail::append_digits(str, count, pos, tp->tm_wday == 0 ? 7 : tp->tm_wday, 1);
                    break;
                case 'a':
                    ok = (tp->tm_wday >= 0 && tp->tm_wday < 7)
                        && luna::ctime_detail::append_cstr(str, count, pos, wday_abbr[tp->tm_wday]);
                    break;
                case 'A':
                    ok = (tp->tm_wday >= 0 && tp->tm_wday < 7)
                        && luna::ctime_detail::append_cstr(str, count, pos, wday_full[tp->tm_wday]);
                    break;
                case 'b':
                case 'h':
                    ok = (tp->tm_mon >= 0 && tp->tm_mon < 12)
                        && luna::ctime_detail::append_cstr(str, count, pos, mon_abbr[tp->tm_mon]);
                    break;
                case 'B':
                    ok = (tp->tm_mon >= 0 && tp->tm_mon < 12)
                        && luna::ctime_detail::append_cstr(str, count, pos, mon_full[tp->tm_mon]);
                    break;
                case 'T':
                    ok = luna::ctime_detail::append_digits(str, count, pos, tp->tm_hour, 2)
                        && luna::ctime_detail::append_char(str, count, pos, ':')
                        && luna::ctime_detail::append_digits(str, count, pos, tp->tm_min, 2)
                        && luna::ctime_detail::append_char(str, count, pos, ':')
                        && luna::ctime_detail::append_digits(str, count, pos, tp->tm_sec, 2);
                    break;
                case 'F':
                    ok = luna::ctime_detail::append_digits(str, count, pos, tp->tm_year + 1900, 4)
                        && luna::ctime_detail::append_char(str, count, pos, '-')
                        && luna::ctime_detail::append_digits(str, count, pos, tp->tm_mon + 1, 2)
                        && luna::ctime_detail::append_char(str, count, pos, '-')
                        && luna::ctime_detail::append_digits(str, count, pos, tp->tm_mday, 2);
                    break;
                case 'R':
                    ok = luna::ctime_detail::append_digits(str, count, pos, tp->tm_hour, 2)
                        && luna::ctime_detail::append_char(str, count, pos, ':')
                        && luna::ctime_detail::append_digits(str, count, pos, tp->tm_min, 2);
                    break;
                case 'Z':
                    ok = luna::ctime_detail::append_cstr(str, count, pos, "UTC");
                    break;
                case 'z':
                    ok = luna::ctime_detail::append_cstr(str, count, pos, "+0000");
                    break;
                default:
                    return 0;
            }
            if (!ok)
            {
                return 0;
            }
        }
        str[pos] = '\0';
        return pos;
    }

    [[nodiscard]] inline auto asctime(tm const* tp) noexcept -> char*
    {
        static char buf[32] =
        {
            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
        };
        if (!tp)
        {
            return nullptr;
        }
        if (strftime(buf, sizeof(buf), "%a %b %e %H:%M:%S %Y\n", tp) == 0)
        {
            return nullptr;
        }
        return buf;
    }

    [[nodiscard]] inline auto ctime(time_t const* timer) noexcept -> char*
    {
        return asctime(localtime(timer));
    }
}
