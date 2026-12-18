// inspect: print the patch a Style + idea number rolls to (no locks). Build:
//   python -m ziglang c++ -std=c++17 -O1 -I<sdk>/framework -I../src inspect.cpp -o inspect.exe
#include "randomizer_random.h"
#include <cstdio>
#include <cstdlib>
using namespace dz;
int main(int argc, char** argv)
{
    initTables();
    const int style = argc > 1 ? std::atoi(argv[1]) : 0;
    const uint32_t seed = argc > 2 ? (uint32_t)std::atoi(argv[2]) : 1;
    static float v[kNumParams] = {};
    Roller(seed, style).roll(v, 0, seed);
    std::printf("%s #%u type=%s scale=%s bpm=%.0f dlyMix=%.0f revMix=%.0f\n", kStyleNames[style], seed, kTypeNames[(int)v[kType]],
                kScales[(int)v[kScale]].name, v[kBpm], v[kDlyMix], v[kRevMix]);
    for (int m = 0; m < 4; ++m) if (v[kMod1Src + 3 * m] > 0)
        std::printf("  mod %s -> %s %+.0f\n", kModSrcNames[(int)v[kMod1Src + 3 * m]], kModDstNames[(int)v[kMod1Dst + 3 * m]], v[kMod1Amt + 3 * m]);
    for (int t = 0; t < kTracks; ++t)
    {
        auto P = [&](int p) { return v[tp(t, p)]; };
        std::printf("  %c %s %-8s oct%+d lvl%3.0f T%3.0f C%3.0f %s cut%5.0f res%2.0f A%6.1f D%5.0f S%3.0f R%5.0f  %s %2.0f/%2.0f %s %s gate%3.0f hold%2.0f lfo:%s %.0f\n",
            'A' + t, P(tOn) > 0.5f ? "ON " : "off", kEngineNames[(int)P(tEngine)], (int)P(tOctave), P(tLevel), P(tTimbre), P(tColor),
            kVoicesNames[(int)P(tVoices)], P(tCutoff), P(tReso), P(tAttack), P(tDecay), P(tSustain), P(tRelease),
            kRateNames[(int)P(tRate)], P(tHits), P(tSteps), kMotionNames[(int)P(tMotion)], kChordNames[(int)P(tChord)], P(tGate), P(tHold),
            kLfoDestNames[(int)P(tLfoDest)], P(tLfoDepth));
    }
}
