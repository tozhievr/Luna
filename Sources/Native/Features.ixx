/*
    Luna - C++ Compiler
    MIT Licensed Component
*/

export namespace luna::native
{
    // Keep the bit numbers shared with pal.config stable for existing modules.
    constexpr unsigned CpuSse2 = 1u << 0;
    constexpr unsigned CpuSse3 = 1u << 9;
    constexpr unsigned CpuSsse3 = 1u << 10;
    constexpr unsigned CpuSse41 = 1u << 11;
    constexpr unsigned CpuSse42 = 1u << 12;
    constexpr unsigned CpuPopcnt = 1u << 8;
    constexpr unsigned CpuAvx = 1u << 13;
    constexpr unsigned CpuFma = 1u << 2;
    constexpr unsigned CpuAvx2 = 1u << 1;
    constexpr unsigned CpuBmi = 1u << 6;
    constexpr unsigned CpuBmi2 = 1u << 7;
    constexpr unsigned CpuAvx512F = 1u << 3;
    constexpr unsigned CpuAvx512Dq = 1u << 14;
    constexpr unsigned CpuAvx512Cd = 1u << 15;
    constexpr unsigned CpuAvx512Bw = 1u << 4;
    constexpr unsigned CpuAvx512Vl = 1u << 16;
    constexpr unsigned CpuAvx512Vnni = 1u << 5;

    constexpr unsigned CpuV2 = CpuSse2 | CpuSse3 | CpuSsse3 | CpuSse41 | CpuSse42 | CpuPopcnt;
    constexpr unsigned CpuV3 = CpuV2 | CpuAvx | CpuAvx2 | CpuFma | CpuBmi | CpuBmi2;
    constexpr unsigned CpuV4 = CpuV3 | CpuAvx512F | CpuAvx512Dq | CpuAvx512Cd | CpuAvx512Bw | CpuAvx512Vl;
}
