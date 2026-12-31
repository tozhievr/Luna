/*
    Luna - C++ Compiler
    MIT Licensed Component
    Author Email : tozhievr@gmail.com
*/

export import Skarn.Fabric;
export import Skarn.Uops;

export namespace luna::skarn
{
    using Form = uops::Form;

    struct Timing
    {
        unsigned latency = 0;
        unsigned throughput = 0;
        unsigned micro_ops = 0;
        unsigned mask = 0;

        auto Score() const noexcept -> unsigned
        {
            return 100 * latency + throughput + 25 * micro_ops;
        }
    };

    struct Tuning
    {
        unsigned cpu = 0;
        unsigned isa = 2;

        auto Configure(Text name, unsigned level) noexcept -> bool
        {
            if (level < 2 || level > 4) return false;
            for (unsigned i = 0; i <= uops::cpus; ++i)
            {
                if (!Equal(name, uops::Name(i))) continue;
                cpu = i;
                isa = level;
                return true;
            }
            return false;
        }

        auto Get(Form form) const noexcept -> Timing
        {
            Timing t{};
            if (!cpu || cpu > uops::cpus || form >= Form::Count) return t;
            auto slot = (cpu - 1) * static_cast<unsigned>(Form::Count) + static_cast<unsigned>(form);
            unsigned m = uops::GetField(slot * 12, 8);
            t.latency = (m >> 16) & 255u;
            t.throughput = m & 65535u;
            t.micro_ops = m >> 24;
            t.mask = uops::GetField(slot * 12 + 8, 4);
            return t;
        }

        auto Prefer(Form candidate, Form baseline, bool fallback) const noexcept -> bool
        {
            auto a = Get(candidate);
            auto b = Get(baseline);
            if (!a.Score() || !b.Score()) return fallback;
            return a.Score() <= b.Score();
        }

        auto Bmi(Code code) const noexcept -> bool
        {
            if (isa < 3) return false;
            if (code == Code::Shl) return Prefer(Form::Shlx, Form::Shl, true);
            if (code == Code::Shr) return Prefer(Form::Shrx, Form::Shr, true);
            if (code == Code::Sar) return Prefer(Form::Sarx, Form::Sar, true);
            return false;
        }

        auto GetForm(Code code) const noexcept -> Form
        {
            switch (code)
            {
                case Code::Mov: return Form::Mov;
                case Code::Add: return Form::Add;
                case Code::Sub: return Form::Sub;
                case Code::IMul: return Form::IMul;
                case Code::And: return Form::And;
                case Code::Or: return Form::Or;
                case Code::Xor: return Form::Xor;
                case Code::Shl: return Bmi(code) ? Form::Shlx : Form::Shl;
                case Code::Shr: return Bmi(code) ? Form::Shrx : Form::Shr;
                case Code::Sar: return Bmi(code) ? Form::Sarx : Form::Sar;
                case Code::Div: return Form::Div;
                case Code::Frame: case Code::Element:
                case Code::Address: return Form::Address;
                case Code::Read: return Form::Read;
                case Code::Write: return Form::Write;
                case Code::UAddSat: case Code::USubSat: case Code::SAddSat: case Code::SSubSat:
                case Code::Skip: return Form::Count;
                default: return Form::Compare;
            }
        }

        auto Latency(Code code) const noexcept -> unsigned
        {
            if (code == Code::Skip) return 0;
            if (code == Code::UAddSat) return 3;
            if (code == Code::USubSat || code == Code::SAddSat || code == Code::SSubSat) return 4;
            if (cpu)
            {
                unsigned cycles = Get(GetForm(code)).latency;
                if (cycles) return cycles;
            }
            if (code == Code::Div) return 24;
            if (code == Code::Read) return 4;
            if (code == Code::IMul) return 3;
            return 1;
        }
    };

    struct Pressure
    {
        unsigned busy[16]{};
        unsigned work = 0;
        unsigned peak = 0;

        auto Add(Timing t) noexcept -> void
        {
            work += t.micro_ops;
            if (!t.mask) return;
            unsigned best = 16;
            for (unsigned i = 0; i < 16; ++i)
                if ((t.mask & (1u << i)) && (best == 16 || busy[i] < busy[best])) best = i;
            if (best < 16)
            {
                ++busy[best];
                if (busy[best] > peak) peak = busy[best];
            }
        }
    };
}
