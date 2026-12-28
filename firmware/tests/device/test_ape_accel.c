#include <string.h>

#include "check.h"
#include "device/ape_accel.h"

enum {
    HIFIACC = 0x01060000,
    DMAC = 0x01070000,
    CRU_GATE = 0x4018008C,
    CRU_ACCEL_RESET = 0x401800C8,
    CRU_DMA_RESET = 0x401800CC,
    CHANNEL_STRIDE = 0x58,
    LEVEL_COUNT = 4,
    PRESET_COUNT = 2 * LEVEL_COUNT,
    JOBS_PER_PRESET = 8,
    TEST_JOBS = PRESET_COUNT * JOBS_PER_PRESET,
    ALL_PRESETS = (1u << PRESET_COUNT) - 1,
    MODERN_NORMAL = LEVEL_COUNT,
    MODERN_EXTRA = MODERN_NORMAL + 2,
    MODERN_INSANE = MODERN_NORMAL + 3,
    CLEAR_COMMAND = 4096 << 15,
    CLEAR_BIT = 1 << 21
};

typedef struct ExpectedJob {
    uint32_t count;
    uint32_t channel;
    int32_t input[APE_CHUNK_SAMPLES];
    int32_t output[APE_CHUNK_SAMPLES];
} ExpectedJob;

/* What the chip needs before a block comes out right, as seen on a DAP Neo: the setup registers
   written while the job register selects an APE channel, and for a new frame a reset and then a
   start without data that has the clear bit set. */
typedef struct Fake {
    uint32_t dma[2][CHANNEL_STRIDE / 4];
    uint32_t gate;
    uint32_t command;
    uint32_t config;
    uint32_t done;
    unsigned next[PRESET_COUNT];
    unsigned polls;
    unsigned stops;
    unsigned resets;
    unsigned jobs;
    int mismatch_preset;
    int timeout_preset;
    unsigned timeout_after;
    uint32_t timeout_channel;
    uint8_t set_up;
    bool fresh;
    bool cleared;
    bool unmodeled_gate;
    bool dma_enabled;
    bool input_enabled;
} Fake;

static ApeAccel accel;
static Fake fake;
static ExpectedJob oracle[PRESET_COUNT][JOBS_PER_PRESET];
static filter_int stage1[(64 * 3 + FILTER_HISTORY_SIZE) * 2];
static filter_int stage2[(256 * 3 + FILTER_HISTORY_SIZE) * 2];
static filter_int stage3[(1280 * 3 + FILTER_HISTORY_SIZE) * 2];
static int32_t samples[2][APE_CHUNK_SAMPLES];

static int level_of(int preset)
{
    return (preset % LEVEL_COUNT + 2) * 1000;
}

static int version_of(int preset)
{
    return preset >= MODERN_NORMAL ? 3980 : 3970;
}

static void oracle_init(int preset)
{
    switch (level_of(preset)) {
    case 2000:
        init_filter_16_11(stage1);
        break;
    case 3000:
        init_filter_64_11(stage1);
        break;
    case 4000:
        init_filter_32_10(stage1);
        init_filter_256_13(stage2);
        break;
    default:
        init_filter_16_11(stage1);
        init_filter_256_13(stage2);
        init_filter_1280_15(stage3);
        break;
    }
}

static void oracle_apply(int preset, ExpectedJob *job)
{
    int version = version_of(preset);
    int channel = (int)job->channel;
    int count = (int)job->count;
    switch (level_of(preset)) {
    case 2000:
        apply_filter_16_11(version, channel, job->output, count);
        break;
    case 3000:
        apply_filter_64_11(version, channel, job->output, count);
        break;
    case 4000:
        apply_filter_32_10(version, channel, job->output, count);
        apply_filter_256_13(version, channel, job->output, count);
        break;
    default:
        apply_filter_16_11(version, channel, job->output, count);
        apply_filter_256_13(version, channel, job->output, count);
        apply_filter_1280_15(version, channel, job->output, count);
        break;
    }
}

static bool starts_a_frame(unsigned index)
{
    return index == 0 || index == 6;
}

static void oracle_job(int preset, unsigned index)
{
    ExpectedJob *job = &oracle[preset][index];
    unsigned chunk = index / 2;
    if (starts_a_frame(index)) {
        oracle_init(preset);
    }
    job->count = chunk < 2 ? APE_CHUNK_SAMPLES : 17;
    job->channel = index % 2;
    uint32_t offset = chunk < 3 ? chunk * APE_CHUNK_SAMPLES : 0;
    ape_accel_test_input(job->input, job->count, offset, job->channel);
    memcpy(job->output, job->input, job->count * sizeof(*job->input));
    oracle_apply(preset, job);
}

static uint32_t dma_address(const void *pointer)
{
    return (uint32_t)(uintptr_t)pointer;
}

static void verify_dma(const Fake *state, const ExpectedJob *job, const int32_t *input,
                       int32_t *output)
{
    const uint32_t *in = state->dma[1];
    const uint32_t *out = state->dma[0];
    CHECK_EQUAL(dma_address(input), in[0x00 / 4]);
    CHECK_EQUAL(HIFIACC + 0x40u, in[0x08 / 4]);
    CHECK_EQUAL(0x02109125u, in[0x18 / 4]);
    CHECK_EQUAL(0x800u, in[0x40 / 4]);
    CHECK_EQUAL(0x807u, in[0x44 / 4]);
    CHECK_EQUAL(HIFIACC + 0xA0u, out[0x00 / 4]);
    CHECK_EQUAL(dma_address(output), out[0x08 / 4]);
    CHECK_EQUAL(0x00A09425u, out[0x18 / 4]);
    CHECK_EQUAL(0x400u, out[0x40 / 4]);
    CHECK_EQUAL(7u, out[0x44 / 4]);
    for (unsigned channel = 0; channel < 2; channel++) {
        CHECK_EQUAL(0, state->dma[channel][0x10 / 4]);
        CHECK_EQUAL(job->count, state->dma[channel][0x1C / 4]);
    }
}

static int selected_preset(uint32_t config)
{
    static const uint32_t LEVELS[LEVEL_COUNT] = {0x040B0000u, 0x100B0000u, 0x280AD000u,
                                                 0x440BDF00u};
    for (int level = 0; level < LEVEL_COUNT; level++) {
        if ((config & 0x7FFFFFFFu) == LEVELS[level]) {
            return level + ((config & 0x80000000u) != 0 ? MODERN_NORMAL : 0);
        }
    }
    return -1;
}

static bool chip_is_ready(Fake *state, unsigned index)
{
    bool ready = state->set_up == 7 && (!starts_a_frame(index) || state->cleared);
    state->cleared = false;
    state->fresh = false;
    return ready;
}

static void dma_transfer(Fake *state)
{
    int preset = selected_preset(state->config);
    CHECK(preset >= 0);
    if (preset < 0) {
        return;
    }
    unsigned index = state->next[preset]++ % JOBS_PER_PRESET;
    const ExpectedJob *job = &oracle[preset][index];
    bool self_test = state->dma[1][0] == dma_address(accel.output[1]);
    const int32_t *input = self_test ? accel.output[1] : samples[job->channel];
    int32_t *output = accel.output[self_test ? 0 : job->channel];
    CHECK(state->dma_enabled && state->input_enabled);
    CHECK_EQUAL((job->count << 15) | (job->channel << 29) | 3u, state->command);
    verify_dma(state, job, input, output);
    CHECK(memcmp(job->input, input, job->count * sizeof(*input)) == 0);
    state->jobs++;
    if (preset == state->timeout_preset && job->channel == state->timeout_channel &&
        state->next[preset] > state->timeout_after) {
        output[0] = 1234567;
        state->done = 2;
        return;
    }
    memcpy(output, job->output, job->count * sizeof(*output));
    if (!chip_is_ready(state, index) || (preset == state->mismatch_preset && index == 5)) {
        output[job->count - 1] ^= 1;
    }
    state->done = 3;
}

static uint32_t read_register(void *context, uint32_t address)
{
    Fake *state = context;
    if (address == CRU_GATE) {
        return state->gate;
    }
    if (address == DMAC + 0x2C0u) {
        state->polls++;
        return state->done;
    }
    return 0;
}

static void write_enable(Fake *state, uint32_t value)
{
    if (value == 0x202u) {
        state->input_enabled = true;
    } else if (value == 0x101u) {
        dma_transfer(state);
    } else {
        CHECK_EQUAL(0x300u, value);
        state->input_enabled = false;
        state->stops++;
    }
}

static bool selects_ape(const Fake *state)
{
    return state->command >> 30 == 0 && state->command != 0;
}

static void write_setup(Fake *state, uint8_t bit, bool right)
{
    if (selects_ape(state)) {
        state->set_up = (uint8_t)(right ? state->set_up | bit : state->set_up & ~bit);
    }
}

static void write_command(Fake *state, uint32_t value)
{
    if ((value & 3u) != 0) {
        CHECK_EQUAL(state->command | 3u, value);
    }
    state->command = value;
    if ((state->config & CLEAR_BIT) != 0 && value == (CLEAR_COMMAND | 3u)) {
        state->cleared = state->fresh && state->set_up == 7;
    }
}

static void write_register(void *context, uint32_t address, uint32_t value)
{
    Fake *state = context;
    if (address >= DMAC && address < DMAC + 2 * CHANNEL_STRIDE) {
        uint32_t offset = address - DMAC;
        state->dma[offset / CHANNEL_STRIDE][offset % CHANNEL_STRIDE / 4] = value;
        return;
    }
    switch (address) {
    case CRU_GATE:
        state->gate = state->unmodeled_gate ? value : 0;
        break;
    case CRU_ACCEL_RESET:
        if (value == 0x00080008u) {
            state->resets++;
            state->set_up = 0;
            state->fresh = true;
        }
        break;
    case HIFIACC:
        write_setup(state, 1, value == 0x01080108u);
        break;
    case HIFIACC + 4:
        write_setup(state, 2, value == 0x00830083u);
        break;
    case HIFIACC + 0x0C:
        write_command(state, value);
        break;
    case HIFIACC + 0x10:
        write_setup(state, 4, value == 3);
        break;
    case HIFIACC + 0x20:
        state->config = value;
        break;
    case DMAC + 0x338:
        CHECK_EQUAL(3u, value);
        state->done = 0;
        break;
    case DMAC + 0x398:
        state->dma_enabled = value == 1;
        break;
    case DMAC + 0x3A0:
        write_enable(state, value);
        break;
    }
}

static const AccelBus BUS = {read_register, write_register, &fake};

static void prepare(void)
{
    fake = (Fake){.mismatch_preset = -1, .timeout_preset = -1};
    demac_filter_set_hook(NULL, NULL);
    for (int preset = 0; preset < PRESET_COUNT; preset++) {
        for (unsigned index = 0; index < JOBS_PER_PRESET; index++) {
            oracle_job(preset, index);
        }
    }
    CHECK(ape_accel_start(&accel, &BUS));
}

static void start_runtime(int preset)
{
    demac_filter_init(level_of(preset));
    demac_filter_set_hook(ape_accel_filter, &accel);
}

static bool decode_stereo_chunk(int preset, unsigned chunk)
{
    const ExpectedJob *left = &oracle[preset][2 * chunk];
    const ExpectedJob *right = left + 1;
    memcpy(samples[0], left->input, left->count * sizeof(*left->input));
    memcpy(samples[1], right->input, right->count * sizeof(*right->input));
    return demac_filter_decode((DemacFilterJob){.level = level_of(preset),
                                                .version = version_of(preset),
                                                .count = (int)left->count,
                                                .frame_start = chunk == 0 || chunk == 3,
                                                .samples = {samples[0], samples[1]}});
}

static void check_stereo_chunk(int preset, unsigned chunk)
{
    const ExpectedJob *left = &oracle[preset][2 * chunk];
    const ExpectedJob *right = left + 1;
    CHECK(decode_stereo_chunk(preset, chunk));
    CHECK(memcmp(samples[0], left->output, left->count * sizeof(*left->output)) == 0);
    CHECK(memcmp(samples[1], right->output, right->count * sizeof(*right->output)) == 0);
}

static bool needs_the_chip(int preset)
{
    return level_of(preset) > 3000;
}

static void every_level_matches_the_software_filter(void)
{
    prepare();
    const ExpectedJob *edge = &oracle[MODERN_NORMAL][0];
    static const int32_t RESIDUALS[] = {257, -32, 0, 32767, 32768, -32768, -32769};
    CHECK(memcmp(edge->input, RESIDUALS, sizeof RESIDUALS) == 0);
    CHECK_EQUAL(257, edge->output[0]);
    CHECK_EQUAL(-32, edge->output[1]);
    CHECK_EQUAL(1, edge->output[2]);
    for (int preset = 0; preset < PRESET_COUNT; preset++) {
        start_runtime(preset);
        for (unsigned chunk = 0; chunk < JOBS_PER_PRESET / 2; chunk++) {
            check_stereo_chunk(preset, chunk);
        }
        CHECK_EQUAL((2u << (unsigned)preset) - 1u, accel.verified);
    }
    CHECK_EQUAL(ALL_PRESETS, accel.verified);
    CHECK_EQUAL(2 * TEST_JOBS, fake.jobs);
    CHECK_EQUAL(fake.jobs, fake.polls);
    CHECK_EQUAL(0, fake.stops);
}

static void a_level_is_tested_once_when_a_song_first_needs_it(void)
{
    prepare();
    CHECK_EQUAL(0, fake.jobs);
    start_runtime(MODERN_INSANE);
    check_stereo_chunk(MODERN_INSANE, 0);
    CHECK_EQUAL(JOBS_PER_PRESET + 2, fake.jobs);
    CHECK_EQUAL(1u << MODERN_INSANE, accel.verified);
    for (unsigned chunk = 1; chunk < JOBS_PER_PRESET / 2; chunk++) {
        check_stereo_chunk(MODERN_INSANE, chunk);
    }
    CHECK_EQUAL(2 * JOBS_PER_PRESET, fake.jobs);
}

static void missing_hardware_leaves_every_level_in_software(void)
{
    prepare();
    fake.unmodeled_gate = true;
    CHECK(!ape_accel_start(&accel, &BUS));
    CHECK_EQUAL(0, fake.resets);
    CHECK_EQUAL(0, fake.jobs);
}

static void one_wrong_bit_disables_only_that_level_and_version(void)
{
    prepare();
    fake.mismatch_preset = MODERN_NORMAL;
    start_runtime(MODERN_NORMAL);
    for (unsigned chunk = 0; chunk < 3; chunk++) {
        check_stereo_chunk(MODERN_NORMAL, chunk);
    }
    CHECK_EQUAL(JOBS_PER_PRESET, fake.jobs);
    CHECK_EQUAL(0, accel.verified);
    start_runtime(0);
    check_stereo_chunk(0, 0);
    CHECK_EQUAL(1, accel.verified);
}

static void a_level_too_slow_for_software_fails_when_the_chip_does_not_match(void)
{
    for (int preset = MODERN_EXTRA; preset <= MODERN_INSANE; preset++) {
        prepare();
        fake.mismatch_preset = preset;
        start_runtime(preset);
        CHECK(!decode_stereo_chunk(preset, 0));
        CHECK_EQUAL(0, accel.verified);
        CHECK_EQUAL(JOBS_PER_PRESET, fake.jobs);
    }
}

static void a_timeout_in_the_test_leaves_the_other_levels_usable(void)
{
    prepare();
    fake.timeout_preset = MODERN_NORMAL;
    fake.timeout_channel = 1;
    start_runtime(MODERN_NORMAL);
    check_stereo_chunk(MODERN_NORMAL, 0);
    CHECK_EQUAL(0, accel.verified);
    CHECK_EQUAL(1, fake.stops);
    CHECK_EQUAL(400000u + fake.jobs - 1u, fake.polls);
    start_runtime(MODERN_EXTRA);
    check_stereo_chunk(MODERN_EXTRA, 0);
    CHECK_EQUAL(1u << MODERN_EXTRA, accel.verified);
}

static void a_timeout_after_the_frame_start_fails_the_frame(void)
{
    for (int preset = 0; preset < PRESET_COUNT; preset++) {
        prepare();
        start_runtime(preset);
        check_stereo_chunk(preset, 0);
        check_stereo_chunk(preset, 1);
        fake.timeout_preset = preset;
        fake.timeout_channel = 1;
        CHECK(!decode_stereo_chunk(preset, 2));
        CHECK_EQUAL(0, accel.verified);
        unsigned jobs = fake.jobs;
        CHECK(!decode_stereo_chunk(preset, 2));
        demac_filter_init(level_of(preset));
        if (needs_the_chip(preset)) {
            CHECK(!decode_stereo_chunk(preset, 3));
        } else {
            check_stereo_chunk(preset, 3);
        }
        CHECK_EQUAL(jobs, fake.jobs);
        CHECK_EQUAL(1, fake.stops);
    }
}

static void a_timeout_at_the_frame_start_decodes_the_whole_frame_in_software(void)
{
    for (int preset = 0; preset < PRESET_COUNT; preset++) {
        prepare();
        start_runtime(preset);
        fake.timeout_preset = preset;
        fake.timeout_after = JOBS_PER_PRESET;
        fake.timeout_channel = 1;
        for (unsigned chunk = 0; chunk < 3; chunk++) {
            if (needs_the_chip(preset)) {
                CHECK(!decode_stereo_chunk(preset, chunk));
            } else {
                check_stereo_chunk(preset, chunk);
            }
        }
        CHECK_EQUAL(JOBS_PER_PRESET + 2, fake.jobs);
        CHECK_EQUAL(0, accel.verified);
        CHECK_EQUAL(1, fake.stops);
    }
}

int main(void)
{
    static const TestCase cases[] = {
        TEST_CASE(every_level_matches_the_software_filter),
        TEST_CASE(a_level_is_tested_once_when_a_song_first_needs_it),
        TEST_CASE(missing_hardware_leaves_every_level_in_software),
        TEST_CASE(one_wrong_bit_disables_only_that_level_and_version),
        TEST_CASE(a_level_too_slow_for_software_fails_when_the_chip_does_not_match),
        TEST_CASE(a_timeout_in_the_test_leaves_the_other_levels_usable),
        TEST_CASE(a_timeout_after_the_frame_start_fails_the_frame),
        TEST_CASE(a_timeout_at_the_frame_start_decodes_the_whole_frame_in_software),
    };
    return test_run_all(cases, TEST_CASE_COUNT(cases));
}
