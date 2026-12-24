#include "core/audio_visual.h"
#include "core/seam.h"

enum {
    AUDIO_VISUAL_OFFSETS_PER_SERVICE = 8,
    AUDIO_VISUAL_FRAMES_PER_SERVICE = 64,
    NEEDLE_SHIFT = 20,
    // 576 and 39360 millionths per millisecond step, as fractions of 1 << NEEDLE_SHIFT.
    NEEDLE_PULL = 604,
    NEEDLE_DRAG = 41272
};

static int32_t absolute(int32_t value)
{
    return value < 0 ? -value : value;
}

static unsigned reverse_bin(unsigned index)
{
    _Static_assert(AUDIO_VISUAL_FFT == 256, "eight-bit FFT indices");
#if defined(__ARM_ARCH_7M__) && defined(__GNUC__) && __GNUC__ >= 15
    return __builtin_arm_rbit(index) >> 24;
#else
    index = ((index & 0x55u) << 1) | ((index & 0xaau) >> 1);
    index = ((index & 0x33u) << 2) | ((index & 0xccu) >> 2);
    return ((index & 0x0fu) << 4) | (index >> 4);
#endif
}

static void swap(int32_t *first, int32_t *second)
{
    int32_t value = *first;
    *first = *second;
    *second = value;
}

static void reverse(AudioVisualWork *work)
{
    for (unsigned index = 1; index < AUDIO_VISUAL_FFT; index++) {
        unsigned reversed = reverse_bin(index);
        if (index < reversed) {
            swap(&work->real[index], &work->real[reversed]);
            swap(&work->imag[index], &work->imag[reversed]);
        }
    }
}

void audio_visual_fft(AudioVisualWork *work)
{
    static const int32_t COSINE[] = {-32768, 0, 23170, 30274, 32138, 32610, 32729, 32758};
    static const int32_t SINE[] = {0, -32768, -23170, -12540, -6393, -3212, -1608, -804};
    reverse(work);
    for (int stage = 0, span = 2; span <= AUDIO_VISUAL_FFT; stage++, span *= 2) {
        int32_t real = 32768;
        int32_t imag = 0;
        for (int offset = 0; offset < span / 2; offset++) {
            if (offset % AUDIO_VISUAL_OFFSETS_PER_SERVICE == 0) {
                audio_visual_service();
            }
            for (int first = offset; first < AUDIO_VISUAL_FFT; first += span) {
                int second = first + span / 2;
                int32_t re = (real * work->real[second] - imag * work->imag[second]) / 32768;
                int32_t im = (real * work->imag[second] + imag * work->real[second]) / 32768;
                work->real[second] = (work->real[first] - re) / 2;
                work->imag[second] = (work->imag[first] - im) / 2;
                work->real[first] = (work->real[first] + re) / 2;
                work->imag[first] = (work->imag[first] + im) / 2;
            }
            int32_t next = (real * COSINE[stage] - imag * SINE[stage]) / 32768;
            imag = (real * SINE[stage] + imag * COSINE[stage]) / 32768;
            real = next;
        }
    }
}

static int32_t scaled(int64_t value)
{
    int32_t size = (int32_t)((uint64_t)(value < 0 ? -value : value) >> NEEDLE_SHIFT);
    return value < 0 ? -size : size;
}

void audio_visual_needle(AudioVisualNeedle *needle, uint16_t target, uint32_t elapsed_ms)
{
    uint32_t remaining = elapsed_ms > 1000 ? 1000 : elapsed_ms;
    while (remaining > 0) {
        int32_t step = remaining > 2 ? 2 : (int32_t)remaining;
        int32_t error = (int32_t)target * 256 - needle->position;
        needle->velocity +=
            scaled(((int64_t)error * NEEDLE_PULL - (int64_t)needle->velocity * NEEDLE_DRAG) * step);
        needle->position += needle->velocity * step;
        if (needle->position < 0) {
            needle->position = 0;
            needle->velocity = 0;
        }
        remaining -= (uint32_t)step;
        if ((remaining & AUDIO_VISUAL_NEEDLE_REST) == 0) {
            audio_visual_service();
        }
    }
}

int audio_visual_band_edge(int band)
{
    static const uint8_t EDGES[AUDIO_VISUAL_BANDS + 1] = {1,  2,  3,  4,  5,  7,   10,  14, 19,
                                                          26, 36, 49, 66, 88, 108, 120, 129};
    return EDGES[band < 0 ? 0 : band > AUDIO_VISUAL_BANDS ? AUDIO_VISUAL_BANDS : band];
}

uint8_t audio_visual_db(uint32_t magnitude)
{
    if (magnitude < 16) {
        return 0;
    }
    int bit = 0;
    uint32_t reduced = magnitude;
    while (reduced > 1) {
        reduced >>= 1;
        bit++;
    }
    unsigned level = (unsigned)(bit - 4) * 23 + ((magnitude >> (bit - 4)) & 15) * 23 / 16;
    return (uint8_t)(level > 255 ? 255 : level);
}

static uint32_t magnitude_of(int32_t real, int32_t imag)
{
    uint32_t re = (uint32_t)absolute(real);
    uint32_t im = (uint32_t)absolute(imag);
    return re > im ? re + im / 2 : im + re / 2;
}

static uint32_t stereo_magnitude(const AudioVisualWork *work, int bin)
{
    int mirror = AUDIO_VISUAL_FFT - bin;
    int32_t left_real = work->real[bin] + work->real[mirror];
    int32_t left_imag = work->imag[bin] - work->imag[mirror];
    int32_t right_real = work->imag[bin] + work->imag[mirror];
    int32_t right_imag = work->real[mirror] - work->real[bin];
    uint32_t together = magnitude_of(left_real + right_real, left_imag + right_imag);
    uint32_t opposite = magnitude_of(left_real - right_real, left_imag - right_imag);
    return together > opposite ? together : opposite;
}

static void bands(AudioVisualWork *work, AudioVisualLevels *levels)
{
    audio_visual_fft(work);
    for (int band = 0; band < AUDIO_VISUAL_BANDS; band++) {
        uint32_t peak = 0;
        for (int bin = audio_visual_band_edge(band); bin < audio_visual_band_edge(band + 1);
             bin++) {
            uint32_t magnitude = stereo_magnitude(work, bin);
            peak = magnitude > peak ? magnitude : peak;
        }
        levels->band[band] = audio_visual_db(peak);
        audio_visual_service();
    }
}

static void window_group(AudioVisualWork *work, int bin, const int32_t *group, int32_t stride)
{
    int32_t window = AUDIO_VISUAL_FFT / 2 - absolute(bin - AUDIO_VISUAL_FFT / 2);
    work->real[bin] = group[0] / stride * window / (AUDIO_VISUAL_FFT / 2);
    work->imag[bin] = group[1] / stride * window / (AUDIO_VISUAL_FFT / 2);
}

CORE_SEAM AudioVisualLevels audio_visual_measure(AudioVisualWork *work, AudioVisualBuffer buffer,
                                                 bool spectrum)
{
    AudioVisualLevels levels = {0};
    if (buffer.words == 0 || buffer.frames == 0 || buffer.count == 0) {
        return levels;
    }
    uint32_t stride = (buffer.rate + 22049) / 22050;
    stride = stride == 0 ? 1 : stride > 9 ? 9 : stride;
    uint32_t count = AUDIO_VISUAL_FFT * stride;
    count = count < buffer.count ? count : buffer.count;
    count = count < buffer.frames ? count : buffer.frames;
    uint32_t cursor = buffer.first % buffer.frames;
    uint32_t sum[2] = {0};
    int32_t group[2] = {0};
    int32_t low = 0;
    uint32_t bass = 0;
    uint32_t grouped = 0;
    for (int bin = 0; bin < AUDIO_VISUAL_FFT; bin++) {
        work->real[bin] = 0;
        work->imag[bin] = 0;
    }
    for (uint32_t frame = 0; frame < count; frame++) {
        if (frame % AUDIO_VISUAL_FRAMES_PER_SERVICE == 0) {
            audio_visual_service();
        }
        for (int channel = 0; channel < 2; channel++) {
            int32_t sample = (int32_t)buffer.words[cursor * 2 + (unsigned)channel] >> 16;
            uint16_t magnitude = (uint16_t)absolute(sample);
            sum[channel] += magnitude;
            if (magnitude > levels.peak[channel]) {
                levels.peak[channel] = magnitude;
            }
            group[channel] += sample;
        }
        if (++grouped == stride) {
            if (spectrum) {
                window_group(work, (int)(frame / stride), group, (int32_t)stride);
            } else {
                int32_t mono = (group[0] + group[1]) / (int32_t)(stride * 2);
                low += (mono - low) / AUDIO_VISUAL_BASS_SMOOTHING;
                bass += (uint32_t)absolute(low);
            }
            grouped = 0;
            group[0] = 0;
            group[1] = 0;
        }
        if (++cursor == buffer.frames) {
            cursor = 0;
        }
    }
    for (int channel = 0; channel < 2; channel++) {
        levels.mean[channel] = (uint16_t)(sum[channel] / count);
    }
    levels.bass = (uint16_t)(bass / (count / stride > 0 ? count / stride : 1));
    if (spectrum) {
        bands(work, &levels);
    }
    return levels;
}
