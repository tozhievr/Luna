/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export import Native.Diagnostics;

export namespace luna::native
{
    extern "C" unsigned __luna_cpuid_eax(unsigned);
    extern "C" unsigned __luna_cpuid_ebx(unsigned);
    extern "C" unsigned __luna_cpuid_ecx(unsigned);
    extern "C" unsigned long long __luna_xgetbv(unsigned);

    struct CpuOptions
    {
        const char* Architecture;
        Id Enable;
        Id Disable;
        Id Width;
        bool Print;
    };

    auto EqualOption(const char* value, const char* key) noexcept -> bool
    {
        Id n = Length(value);
        return Length(key) == n && Same(value, key, n);
    }

    auto HostFeatures() noexcept -> Id
    {
        Id features = CpuSse2;
        Id maximum = __luna_cpuid_eax(0);
        if (!maximum) return features;
        Id basic = __luna_cpuid_ecx(1);
        if (basic & 1) features |= CpuSse3;
        if (basic & (1u << 9)) features |= CpuSsse3;
        if (basic & (1u << 19)) features |= CpuSse41;
        if (basic & (1u << 20)) features |= CpuSse42;
        if (basic & (1u << 23)) features |= CpuPopcnt;
        Id extra = maximum >= 7 ? __luna_cpuid_ebx(7) : 0;
        if (extra & (1u << 3)) features |= CpuBmi;
        if (extra & (1u << 8)) features |= CpuBmi2;

        // XGETBV itself requires OSXSAVE. YMM and ZMM registers have
        // separate XCR0 requirements even on a CPU supporting both.
        Id avx = (1u << 27) | (1u << 28);
        if ((basic & avx) != avx) return features;
        Word state = __luna_xgetbv(0);
        if ((state & 6) != 6) return features;
        features |= CpuAvx;
        if (basic & (1u << 12)) features |= CpuFma;
        if (extra & (1u << 5)) features |= CpuAvx2;
        if ((state & 0xe0) != 0xe0 || !(extra & (1u << 16))) return features;
        features |= CpuAvx512F;
        if (extra & (1u << 17)) features |= CpuAvx512Dq;
        if (extra & (1u << 28)) features |= CpuAvx512Cd;
        if (extra & (1u << 30)) features |= CpuAvx512Bw;
        if (extra & (1u << 31)) features |= CpuAvx512Vl;
        if (__luna_cpuid_ecx(7) & (1u << 11)) features |= CpuAvx512Vnni;
        return features;
    }

    auto CpuName(Id feature) noexcept -> const char*
    {
        if (feature == CpuSse2) return "sse2";
        if (feature == CpuSse3) return "sse3";
        if (feature == CpuSsse3) return "ssse3";
        if (feature == CpuSse41) return "sse4.1";
        if (feature == CpuSse42) return "sse4.2";
        if (feature == CpuPopcnt) return "popcnt";
        if (feature == CpuAvx) return "avx";
        if (feature == CpuFma) return "fma";
        if (feature == CpuAvx2) return "avx2";
        if (feature == CpuBmi) return "bmi";
        if (feature == CpuBmi2) return "bmi2";
        if (feature == CpuAvx512F) return "avx512f";
        if (feature == CpuAvx512Dq) return "avx512dq";
        if (feature == CpuAvx512Cd) return "avx512cd";
        if (feature == CpuAvx512Bw) return "avx512bw";
        if (feature == CpuAvx512Vl) return "avx512vl";
        if (feature == CpuAvx512Vnni) return "avx512vnni";
        return "";
    }

    // The integer vector kernels use narrower instructions for the final
    // reduction. FMA needs AVX state but does not require AVX2.
    auto Prerequisites(Id feature) noexcept -> Id
    {
        if (feature & (CpuAvx512Dq | CpuAvx512Cd | CpuAvx512Bw | CpuAvx512Vl | CpuAvx512Vnni))
            feature |= CpuAvx512F;
        if (feature & CpuAvx512F) feature |= CpuAvx2;
        if (feature & (CpuAvx2 | CpuFma)) feature |= CpuAvx;
        if (feature & CpuAvx) feature |= CpuSse42;
        if (feature & CpuSse42) feature |= CpuSse41;
        if (feature & CpuSse41) feature |= CpuSsse3;
        if (feature & CpuSsse3) feature |= CpuSse3;
        if (feature & CpuSse3) feature |= CpuSse2;
        return feature;
    }

    auto CpuFlag(CpuOptions& cpu, const char* option, Id n) noexcept -> bool
    {
        if (n > 7 && Same(option, "-march=", 7))
        {
            cpu.Architecture = option + 7;
            return true;
        }
        if (n > 22 && Same(option, "-mprefer-vector-width=", 22))
        {
            const char* width = option + 22;
            if (EqualOption(width, "128")) cpu.Width = 128;
            else if (EqualOption(width, "256")) cpu.Width = 256;
            else if (EqualOption(width, "512")) cpu.Width = 512;
            else if (EqualOption(width, "none")) cpu.Width = 0;
            else return false;
            return true;
        }
        bool disable = n > 5 && Same(option, "-mno-", 5);
        const char* name = option + (disable ? 5 : 2);
        if (EqualOption(name, "sse41")) name = "sse4.1";
        if (EqualOption(name, "sse42")) name = "sse4.2";
        if (EqualOption(name, "avx512")) name = "avx512f";
        Id feature = 1;
        while (feature <= CpuAvx512Vl && !EqualOption(name, CpuName(feature))) feature <<= 1;
        if (feature > CpuAvx512Vl) return false;
        if (disable)
        {
            for (Id mask = 1; mask <= CpuAvx512Vl; mask <<= 1)
                if (Prerequisites(mask) & feature) cpu.Disable |= mask;
            cpu.Enable &= ~cpu.Disable;
        }
        else
        {
            cpu.Enable |= Prerequisites(feature);
            cpu.Disable &= ~cpu.Enable;
        }
        return true;
    }

    auto SelectCpu(Workspace& w, const CpuOptions& cpu, bool local) noexcept -> bool
    {
        const char* name = cpu.Architecture;
        if (!name || EqualOption(name, "auto")) w.Features = local ? HostFeatures() : CpuSse2;
        else if (EqualOption(name, "native") && local) w.Features = HostFeatures();
        else if (EqualOption(name, "x86-64")) w.Features = CpuSse2;
        else if (EqualOption(name, "x86-64-v2")) w.Features = CpuV2;
        else if (EqualOption(name, "x86-64-v3")) w.Features = CpuV3;
        else if (EqualOption(name, "x86-64-v4")) w.Features = CpuV4;
        else return false;
        w.Features = (w.Features | cpu.Enable) & ~cpu.Disable;
        if (!(w.Features & CpuSse2)) w.NoVectorize = true;
        if ((w.Features & CpuAvx2) && cpu.Width != 128)
            w.VectorBits = (w.Features & CpuAvx512F) && cpu.Width != 256 ? 512 : 256;
        w.RealBits = (w.Features & CpuAvx) && cpu.Width != 128 ? 256 : 128;
        if ((w.Features & CpuAvx512F) && (!cpu.Width || cpu.Width == 512)) w.RealBits = 512;
        return true;
    }

    auto PrintCpu(Workspace& w, const CpuOptions& cpu, Id target) noexcept -> int
    {
        Say(w, "target=");
        Say(w, target == 0 ? "linux" : target == 1 ? "windows" : target == 2 ? "macos" : "nextos");
        Say(w, " arch=");
        Say(w, cpu.Architecture ? cpu.Architecture : "auto");
        Say(w, " -O");
        Decimal(w, w.Optimization);
        Say(w, " vector=");
        Decimal(w, VectorWidth(w, false));
        Say(w, " fp-vector=");
        Decimal(w, VectorWidth(w, true));
        Say(w, " contract=");
        bool fuse = (w.Features & CpuFma) && w.Optimization >= 2 && w.Contract;
        Say(w, !fuse ? "off" : w.FastContract ? "fast" : "on");
        Say(w, w.Reassociate && !w.NoVectorize && w.Optimization >= 2 ? " reassociate=on" : " reassociate=off");
        Say(w, " features=");
        bool first = true;
        for (Id mask = 1; mask <= CpuAvx512Vl; mask <<= 1)
        {
            if (!(w.Features & mask)) continue;
            if (!first) Say(w, ",");
            Say(w, CpuName(mask));
            first = false;
        }
        Say(w, "\n");
        return 0;
    }
}
