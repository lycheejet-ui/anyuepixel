#include "pcm_resample.h"

#include <math.h>

#define RS_STEP (24000.0 / 16000.0)

void pcm_rs_init(pcm_rs_t *st)
{
    if (st == NULL) {
        return;
    }
    st->phase = 0.0;
    st->last = 0;
    st->primed = false;
}

size_t pcm_rs_24k_to_16k(pcm_rs_t *st, const int16_t *in, size_t in_count,
                         int16_t *out, size_t out_cap)
{
    if (st == NULL || in == NULL || out == NULL || out_cap == 0U || in_count == 0U) {
        return 0U;
    }

    /* 虚拟输入为 [last, in[0..n-1]]，位置 0 对应 last */
    size_t produced = 0U;
    while (st->phase < (double)in_count && produced < out_cap) {
        size_t i = (size_t)st->phase;
        double frac = st->phase - (double)i;

        int32_t s0 = (i == 0U) ? (st->primed ? st->last : in[0]) : in[i - 1U];
        int32_t s1 = in[i];

        double v = (double)s0 + ((double)s1 - (double)s0) * frac;
        if (v > 32767.0) {
            v = 32767.0;
        } else if (v < -32768.0) {
            v = -32768.0;
        }
        out[produced++] = (int16_t)lround(v);
        st->phase += RS_STEP;
    }

    st->phase -= (double)in_count;
    if (st->phase < 0.0) {
        st->phase = 0.0;
    }
    st->last = in[in_count - 1U];
    st->primed = true;
    return produced;
}
