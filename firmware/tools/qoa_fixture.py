import struct


FRAME_SAMPLES = 5120
SLICE_SAMPLES = 20
SEED_PERIOD = 64
RESIDUAL_CODES = (0, 2)
PCM_STEPS = (1, 3)


def frame_seed(frame, channel):
    frame %= SEED_PERIOD
    return -24000 + frame * 137 if channel else 1000 + frame * 187


def qoa_pcm_frame(sample, channels):
    frame, within_frame = divmod(sample, FRAME_SAMPLES)
    return tuple(frame_seed(frame, channel) + (within_frame + 1) * PCM_STEPS[channel]
                 for channel in range(channels))


def qoa_slices(channels, samples):
    return b"".join(
        struct.pack(">Q", sum(RESIDUAL_CODES[channel] << (57 - 3 * index)
                              for index in range(samples)))
        for channel in range(channels)
    )


def qoa_frame(frame, channels, sample_rate, samples):
    full, partial = divmod(samples, SLICE_SAMPLES)
    predictors = b"".join(
        struct.pack(">8h", *([frame_seed(frame, channel)] * 4), 0, 0, 0, 8192)
        for channel in range(channels)
    )
    payload = predictors + qoa_slices(channels, SLICE_SAMPLES) * full
    if partial:
        payload += qoa_slices(channels, partial)
    return struct.pack(">IHH", channels << 24 | sample_rate, samples, len(payload) + 8) + payload


def qoa_file(channels, sample_rate, samples):
    if channels not in (1, 2) or not 0 < sample_rate <= 0xffffff or not 0 < samples <= 0xffffffff:
        raise ValueError("invalid QOA fixture format")
    return struct.pack(">4sI", b"qoaf", samples) + b"".join(
        qoa_frame(frame, channels, sample_rate, min(FRAME_SAMPLES, samples - first))
        for frame, first in enumerate(range(0, samples, FRAME_SAMPLES))
    )
