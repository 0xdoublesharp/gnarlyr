#include "device/ape_accel.h"

#include <string.h>

#include "hifi_accel_regs.h"

#define ACCEL_APE_CFG (FLAC_ACCEL_BASE + 0x20u)
#define APE_NEW_ADAPTATION (1u << 31)
#define APE_CLEAR_STATE (1u << 21)

enum {
    JOB_CHANNEL_SHIFT = 29,
    CLEAR_SAMPLES = 4096,
    LOWEST_LEVEL = 2000,
    HIGHEST_LEVEL = 5000,
    HIGHEST_SOFTWARE_LEVEL = 3000,
    LEVEL_STEP = 1000,
    LEVEL_COUNT = 4,
    TEST_STEPS = 8,
    TEST_TAIL = 17
};

/* The digests stand for what the software filter makes of the test input: before version 3980,
   and from it on. */
typedef struct ApePreset {
    uint32_t config;
    uint32_t digests[2];
} ApePreset;

static const ApePreset PRESETS[LEVEL_COUNT] = {
    {0x040B0000u, {0x83C65EFEu, 0x6EF37319u}},
    {0x100B0000u, {0xF431C31Fu, 0x9176FECCu}},
    {0x280AD000u, {0x1DA604B2u, 0x9BB79097u}},
    {0x440BDF00u, {0xC20AD32Du, 0xB69F3025u}},
};

typedef struct ApeDmaJob {
    const int32_t *input;
    int32_t *output;
    uint32_t count;
    uint32_t channel;
    uint32_t config;
} ApeDmaJob;

static bool is_new_version(DemacFilterJob job)
{
    return job.version >= 3980;
}

static const ApePreset *preset_of(DemacFilterJob job)
{
    return &PRESETS[(job.level - LOWEST_LEVEL) / LEVEL_STEP];
}

static uint32_t preset_mask(DemacFilterJob job)
{
    uint32_t level = (uint32_t)(job.level - LOWEST_LEVEL) / LEVEL_STEP;
    return 1u << (level + (is_new_version(job) ? (uint32_t)LEVEL_COUNT : 0u));
}

static uint32_t preset_config(DemacFilterJob job)
{
    return preset_of(job)->config | (is_new_version(job) ? APE_NEW_ADAPTATION : 0u);
}

static void program_dma(const AccelBus *bus, uint32_t channel, ApeDmaJob job)
{
    uint32_t base = FLAC_ACCEL_DMAC + channel * HIFI_DMAC_CHANNEL_STRIDE;
    bool input = channel == HIFI_DMAC_INPUT_CHANNEL;
    bus->write(bus->context, base + HIFI_DMAC_SAR,
               input ? (uint32_t)(uintptr_t)job.input : HIFI_ACCEL_OUTPUT);
    bus->write(bus->context, base + HIFI_DMAC_DAR,
               input ? HIFI_ACCEL_INPUT : (uint32_t)(uintptr_t)job.output);
    bus->write(bus->context, base + HIFI_DMAC_LLP, 0);
    bus->write(bus->context, base + HIFI_DMAC_CTL_LOW,
               input ? HIFI_DMAC_INPUT_CTL_LOW : HIFI_DMAC_OUTPUT_CTL_LOW);
    bus->write(bus->context, base + HIFI_DMAC_CTL_HIGH, job.count);
    bus->write(bus->context, base + HIFI_DMAC_CFG_LOW,
               input ? HIFI_DMAC_INPUT_CFG_LOW : HIFI_DMAC_OUTPUT_CFG_LOW);
    bus->write(bus->context, base + HIFI_DMAC_CFG_HIGH,
               input ? HIFI_DMAC_INPUT_CFG_HIGH : HIFI_DMAC_OUTPUT_CFG_HIGH);
}

static bool wait_for_dma(const AccelBus *bus)
{
    for (uint32_t poll = 0; poll < HIFI_POLL_LIMIT; poll++) {
        if ((bus->read(bus->context, HIFI_DMAC_RAW_ERROR) & HIFI_DMAC_BOTH_CHANNELS) != 0) {
            return false;
        }
        if ((bus->read(bus->context, HIFI_DMAC_RAW_TFR) & HIFI_DMAC_BOTH_CHANNELS) ==
            HIFI_DMAC_BOTH_CHANNELS) {
            return true;
        }
    }
    return false;
}

/* Clearing alone is not enough after a block shorter than the filters of Extra High and Insane. */
static void start_frame(const AccelBus *bus, uint32_t config)
{
    uint32_t command = (uint32_t)CLEAR_SAMPLES << HIFI_JOB_LENGTH_SHIFT;
    flac_accel_start(bus);
    bus->write(bus->context, HIFI_ACCEL_JOB, command);
    bus->write(bus->context, ACCEL_APE_CFG, config);
    bus->write(bus->context, ACCEL_APE_CFG, config | APE_CLEAR_STATE);
    hifi_accel_set_up(bus);
    bus->write(bus->context, HIFI_ACCEL_JOB, command | HIFI_JOB_START);
    hifi_accel_settle(bus);
}

static void prepare_job(const AccelBus *bus, ApeDmaJob job, uint32_t command)
{
    for (uint32_t reg = HIFI_DMAC_CLEAR_TFR; reg <= HIFI_DMAC_CLEAR_ERROR; reg += 8) {
        bus->write(bus->context, reg, HIFI_DMAC_BOTH_CHANNELS);
    }
    bus->write(bus->context, HIFI_ACCEL_JOB, command);
    bus->write(bus->context, ACCEL_APE_CFG, job.config);
    program_dma(bus, HIFI_DMAC_INPUT_CHANNEL, job);
    program_dma(bus, HIFI_DMAC_OUTPUT_CHANNEL, job);
    bus->write(bus->context, HIFI_DMAC_CONFIG, 1);
    __atomic_thread_fence(__ATOMIC_RELEASE);
}

static bool run_job(const AccelBus *bus, ApeDmaJob job)
{
    uint32_t command = (job.count << HIFI_JOB_LENGTH_SHIFT) | (job.channel << JOB_CHANNEL_SHIFT);
    prepare_job(bus, job, command);
    bus->write(bus->context, HIFI_ACCEL_JOB, command | HIFI_JOB_START);
    bus->write(bus->context, HIFI_DMAC_ENABLE, HIFI_DMAC_INPUT_ON);
    bus->write(bus->context, HIFI_DMAC_ENABLE, HIFI_DMAC_OUTPUT_ON);
    bool done = wait_for_dma(bus);
    if (!done) {
        bus->write(bus->context, HIFI_DMAC_ENABLE, HIFI_DMAC_BOTH_OFF);
        flac_accel_start(bus);
    }
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    return done;
}

void ape_accel_test_input(int32_t *samples, uint32_t count, uint32_t offset, uint32_t channel)
{
    static const int32_t EDGES[] = {257,     -32,      0,        32767,   32768, -32768, -32769, 0,
                                    8388607, -8388608, 16777219, -500007, 0,     127,    -159,   1};
    for (uint32_t i = 0; i < count; i++) {
        uint32_t index = offset + i + channel * 37u;
        uint32_t position = index & 127u;
        uint32_t mixed = (index + 1u) * 0x9E3779B9u;
        samples[i] = position < sizeof EDGES / sizeof EDGES[0]
                         ? EDGES[position]
                         : (int32_t)((mixed ^ (mixed >> 16)) & 2047u) - 1024;
    }
}

static uint32_t add_to_digest(uint32_t digest, const int32_t *samples, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++) {
        digest = (digest ^ (uint32_t)samples[i]) * 0x01000193u;
    }
    return digest;
}

/* Two frames on both channels: two whole blocks and a short one, then a short one. */
static bool matches_software(ApeAccel *accel, uint32_t config, uint32_t expected)
{
    static const uint16_t OFFSETS[] = {0, APE_CHUNK_SAMPLES, 2 * APE_CHUNK_SAMPLES, 0};
    uint32_t digest = 0x811C9DC5u;
    for (uint32_t step = 0; step < TEST_STEPS; step++) {
        uint32_t channel = step % 2;
        uint32_t offset = OFFSETS[step / 2];
        uint32_t count = step < 4 ? APE_CHUNK_SAMPLES : TEST_TAIL;
        if (channel == 0 && offset == 0) {
            start_frame(accel->bus, config);
        }
        ape_accel_test_input(accel->output[1], count, offset, channel);
        ApeDmaJob job = {accel->output[1], accel->output[0], count, channel, config};
        if (!run_job(accel->bus, job)) {
            return false;
        }
        digest = add_to_digest(digest, accel->output[0], count);
    }
    return digest == expected;
}

static bool is_verified(ApeAccel *accel, DemacFilterJob filter)
{
    uint32_t mask = preset_mask(filter);
    if ((accel->tested & mask) == 0) {
        uint32_t expected = preset_of(filter)->digests[is_new_version(filter)];
        accel->tested |= mask;
        accel->verified |= matches_software(accel, preset_config(filter), expected) ? mask : 0u;
    }
    return (accel->verified & mask) != 0;
}

bool ape_accel_start(ApeAccel *accel, const AccelBus *bus)
{
    accel->bus = bus;
    accel->tested = 0;
    accel->verified = 0;
    accel->owns_frame = false;
    return hifi_accel_clock_available(bus);
}

static bool filter_channels(ApeAccel *accel, DemacFilterJob filter)
{
    uint32_t config = preset_config(filter);
    if (filter.frame_start) {
        start_frame(accel->bus, config);
    }
    for (uint32_t channel = 0; channel < 2; channel++) {
        ApeDmaJob job = {filter.samples[channel], accel->output[channel], (uint32_t)filter.count,
                         channel, config};
        if (job.input != NULL && !run_job(accel->bus, job)) {
            return false;
        }
    }
    return true;
}

static bool has_filter(DemacFilterJob filter)
{
    return filter.level >= LOWEST_LEVEL && filter.level <= HIGHEST_LEVEL &&
           filter.level % LEVEL_STEP == 0 && filter.count > 0 && filter.count <= APE_CHUNK_SAMPLES;
}

/* At a frame start the software filter is freshly reset and the input is untouched. */
static DemacFilterResult without_hardware(DemacFilterJob filter)
{
    return filter.level > HIGHEST_SOFTWARE_LEVEL ? DEMAC_FILTER_LOST : DEMAC_FILTER_SOFTWARE;
}

DemacFilterResult ape_accel_filter(void *context, DemacFilterJob filter)
{
    ApeAccel *accel = context;
    if (filter.frame_start) {
        accel->owns_frame = has_filter(filter) && is_verified(accel, filter);
    }
    if (!accel->owns_frame) {
        return without_hardware(filter);
    }
    if ((accel->verified & preset_mask(filter)) == 0) {
        return DEMAC_FILTER_LOST;
    }
    if (!filter_channels(accel, filter)) {
        accel->verified &= ~preset_mask(filter);
        accel->owns_frame = !filter.frame_start;
        return filter.frame_start ? without_hardware(filter) : DEMAC_FILTER_LOST;
    }
    for (uint32_t channel = 0; channel < 2; channel++) {
        if (filter.samples[channel] != NULL) {
            memcpy(filter.samples[channel], accel->output[channel],
                   (size_t)filter.count * sizeof(int32_t));
        }
    }
    return DEMAC_FILTER_DONE;
}
