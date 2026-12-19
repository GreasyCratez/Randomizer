// stats: roll many ideas per Style and count what comes out (engines, roles' voicing, chords, track counts).
// Used to check the Roller's weights do what the README says. Build:
//   python -m ziglang c++ -std=c++17 -O1 -I<sdk>/framework -I../src stats.cpp -o stats.exe
// Run: stats.exe [ideas per style, default 5000]
#include "randomizer_random.h"
#include <cstdio>
#include <cstdlib>
using namespace dz;
int main(int argc, char** argv)
{
    initTables();
    const int n = argc > 1 ? std::atoi(argv[1]) : 5000;
    static float v[kNumParams] = {};
    std::printf("%-8s %6s %8s %8s %8s %8s %8s  engines of switched-on tracks (%%)\n", "Style", "tracks", "anyPoly", "anyChord", "fastChd", "chordTrk", "granular");
    std::printf("%-8s %6s %8s %8s %8s %8s %8s  ", "", "", "", "", "", "", "");
    for (int e = 0; e < kNumEngines; ++e) std::printf("%5.5s", kEngineNames[e]);
    std::printf("\n");
    for (int style = 0; style < kNumStyles; ++style)
    {
        long tracks = 0, anyPoly = 0, anyChord = 0, anyFast = 0, chordTracks = 0, gran = 0;
        long eng[kNumEngines] = {};
        for (int i = 0; i < n; ++i)
        {
            const uint32_t seed = (uint32_t)(i * 7919 + 13);
            Roller(seed, style).roll(v, 0, seed);
            bool p = false, c = false, g = false, fc = false;
            for (int t = 0; t < kTracks; ++t)
            {
                if (v[tp(t, tOn)] < 0.5f) continue;
                ++tracks;
                ++eng[(int)v[tp(t, tEngine)]];
                if (v[tp(t, tVoices)] > 0.5f) p = true;
                if (v[tp(t, tVoices)] > 0.5f && v[tp(t, tChord)] > 0.5f) { c = true; ++chordTracks; if (v[tp(t, tAttack)] < 100.0f) fc = true; }
                if ((int)v[tp(t, tEngine)] == kNumEngines - 1) g = true;
            }
            anyPoly += p; anyChord += c; anyFast += fc; gran += g;
        }
        std::printf("%-8s %6.2f %7.1f%% %7.1f%% %7.1f%% %7.1f%% %7.1f%%  ", kStyleNames[style], (double)tracks / n, 100.0 * anyPoly / n,
                    100.0 * anyChord / n, 100.0 * anyFast / n, 100.0 * chordTracks / tracks, 100.0 * gran / n);
        for (int e = 0; e < kNumEngines; ++e) std::printf("%5.1f", 100.0 * eng[e] / tracks);
        std::printf("\n");
    }
}
