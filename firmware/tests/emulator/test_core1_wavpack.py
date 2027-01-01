import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

from core1_bench import core1, stream_decode


def check(program, name, channels, bits, rate, total):
    data = (ROOT / "tests/fixtures/wavpack" / (name + ".wv")).read_bytes()
    blocks = stream_decode(program, data, channels, bits, end=len(data),
                           command=core1.COMMAND_WAVPACK_STREAM, rate=rate, total=total)
    position = 0
    for result, first, count, pcm, _ in blocks:
        if result == core1.RESULT_END:
            break
        if result != core1.RESULT_READY or first != position:
            raise AssertionError((name, result, first, position))
        for channel in range(channels):
            step = 47 if channel else 31
            scale = 257 if bits == 24 else 1
            expected = tuple(((i * step % 30001) - 15000) * scale
                             for i in range(first, first + count))
            if pcm[channel] != expected:
                raise AssertionError((name, first, channel))
        position += count
    if blocks[-1][0] != core1.RESULT_END or position != total:
        raise AssertionError((name, position, total))


if __name__ == "__main__":
    image = Path(sys.argv[1]).read_bytes()
    check(image, "normal", 2, 16, 44100, 1031)
    check(image, "high", 2, 24, 96000, 1031)
    check(image, "seek", 1, 16, 8000, 12001)
