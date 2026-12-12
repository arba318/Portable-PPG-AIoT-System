#include "ppg_replay.h"

ppg_sample_t ppg_replay_sample(size_t index)
{
    // One 80-sample cycle with a steep upstroke and a smaller return wave.
    const unsigned int phase = (unsigned int)(index % 80);
    const float rising = (float)phase / 15;
    const float falling = (float)(80 - phase) / 65;
    const float pulse = phase < 15 ? rising * rising
                                   : falling * falling * falling;
    const unsigned int notch = phase > 34 && phase < 49
                                   ? 28 - (unsigned int)(phase > 41 ? phase - 41 : 41 - phase) * 4
                                   : 0;
    return (ppg_sample_t){
        .red = 18000 + (uint32_t)(750 * pulse) + notch,
        .ir = 25000 + (uint32_t)(1200 * pulse) + 2 * notch,
    };
}
