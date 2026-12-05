import argparse
import bisect
import os
import struct
import subprocess
from pathlib import Path

TRACKS = (("v1mono", "wmav1", 16000, 1, "32k", "0.5", 3200),
          ("v2stereo", "wmav2", 48000, 2, "128k", "0.5", 3200),
          ("v2seek", "wmav2", 44100, 2, "96k", "2.0", 3200),
          ("v2fragment", "wmav2", 44100, 2, "96k", "0.5", 256))
MICROSOFT = (("v2ms128", 44100, 2, 128000, "2.0", 8, None),
             ("v2mslimit", 44100, 2, 352800, "0.5", 8, 8223))
SIGNAL = "aevalsrc=0.25*sin(2*PI*(997*t+43*t*t))|0.2*sin(2*PI*2111*t):s={rate}"
NOISY_SIGNAL = ("aevalsrc=0.25*sin(2*PI*(997*t+43*t*t))+0.06*(2*random(0)-1)|"
                "0.2*sin(2*PI*2111*t)+0.06*(2*random(1)-1):s={rate}")
FILE_PROPERTIES = bytes.fromhex("a1dcab8c47a9cf118ee400c00c205365")
STREAM_PROPERTIES = bytes.fromhex("9107dcb7b7a9cf118ee600c00c205365")
PREROLL_MS = 3100
PAYLOAD_OVERHEAD = 31
EXP_VLC_AND_BIT_RESERVOIR = 3


def encode(path, codec, rate, channels, bitrate, seconds, packet_bytes, env, signal=SIGNAL):
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "lavfi", "-i", signal.format(rate=rate),
                    "-t", seconds, "-ac", str(channels), "-packet_size", str(packet_bytes), "-c:a", codec,
                    "-b:a", str(bitrate), "-fflags", "+bitexact", "-flags:a", "+bitexact", "-map_metadata", "-1",
                    "-metadata", "title=Reference", "-metadata", "artist=Codec Fixture", str(path)],
                   env=env, check=True)


def codec_packets(path, env):
    return subprocess.check_output(["ffmpeg", "-v", "error", "-i", str(path), "-map", "0:a:0", "-c", "copy",
                                    "-f", "data", "-"], env=env)


def compressed_fixture(output, env):
    source = output / "v1mono.wma"
    payload = codec_packets(source, env)
    data = bytearray(source.read_bytes())
    packet_at = struct.unpack_from("<Q", data, 16)[0] + 50
    body = b"".join(bytes([128]) + payload[index:index + 128] for index in range(0, len(payload), 128))
    payload_header = struct.pack("<BBIBB", 1, 0, 3100, 1, 32)
    padding = 3200 - (13 + len(payload_header) + len(body))
    packet = b"\x82\x00\x00\x10\x5d" + struct.pack("<HIH", padding, 0, 512)
    packet += payload_header + body + bytes(padding)
    if len(packet) != 3200 or len(data) != packet_at + 3200:
        raise ValueError("the compressed-payload fixture must fit one ASF packet")
    data[packet_at:] = packet
    (output / "v1compressed.wma").write_bytes(data)


def decoded(path, env):
    return subprocess.check_output(["ffmpeg", "-v", "error", "-i", str(path), "-f", "f32le", "-"], env=env)


def frame_samples(rate):
    return 512 if rate <= 16000 else 1024 if rate <= 22050 else 2048


def frame_bits(tool, path):
    lines = subprocess.check_output([str(tool), "--frame-bits", str(path)], text=True).split()
    return int(lines[0]), [int(line) for line in lines[1:]]


def source_block_align(source):
    return struct.unpack_from("<H", source, source.find(STREAM_PROPERTIES) + 24 + 66)[0]


def frame_stream(packets, align, used):
    if len(packets) != align * len(used):
        raise ValueError("the source must hold one frame in each codec packet")
    bits = "".join(format(byte, "08b") for byte in packets)
    return "".join(bits[index * align * 8:index * align * 8 + count] for index, count in enumerate(used))


def superframe(index, bits, count, offset, layout):
    size, offset_bits = layout
    if not 0 < count <= 15 or offset >= 1 << offset_bits:
        raise ValueError(f"superframe {index} cannot hold {count} frames from bit {offset}")
    head = f"{index % 16:04b}{count:04b}{offset:0{offset_bits}b}"
    return int((head + bits).ljust(size * 8, "0"), 2).to_bytes(size, "big")


def superframes(stream, ends, layout):
    size, offset_bits = layout
    room = size * 8 - 8 - offset_bits
    packed, at, done = [], 0, 0
    while at < len(stream):
        bits = stream[at:at + room]
        complete = bisect.bisect_right(ends, at + len(bits)) - done
        carried = at > 0 and (done == 0 or ends[done - 1] < at)
        count = complete if carried else complete + 1
        offset = ends[done] - at if carried else 0
        packed.append({"data": superframe(len(packed), bits, count, offset, layout), "count": count,
                       "start": done + 1 if carried else done, "straddle": done})
        at += len(bits)
        done += complete
    return packed


def asf_packets(number, data, send_ms, packet_bytes):
    chunk = packet_bytes - PAYLOAD_OVERHEAD
    packets = []
    for offset in range(0, len(data), chunk):
        piece = data[offset:offset + chunk]
        padding = chunk - len(piece)
        packets.append(b"\x82\x00\x00\x11\x5d" + struct.pack("<HIH", padding, send_ms, 0) + b"\x81" +
                       struct.pack("<BBIBII", 0x81, number & 255, offset, 8, len(data), send_ms + PREROLL_MS) +
                       struct.pack("<H", len(piece)) + piece + bytes(padding))
    return packets


def patch_header(header, body_bytes, packet_count, packet_bytes, block_align):
    properties = header.find(FILE_PROPERTIES) + 24
    play = struct.unpack_from("<Q", header, properties + 40)[0]
    preroll = struct.unpack_from("<Q", header, properties + 56)[0]
    struct.pack_into("<Q", header, properties + 16, len(header) + 50 + body_bytes)
    struct.pack_into("<Q", header, properties + 32, packet_count)
    struct.pack_into("<Q", header, properties + 40, play + (PREROLL_MS - preroll) * 10000)
    struct.pack_into("<Q", header, properties + 56, PREROLL_MS)
    struct.pack_into("<III", header, properties + 64, 2, packet_bytes, packet_bytes)
    stream = header.find(STREAM_PROPERTIES) + 24
    codec = struct.unpack_from("<H", header, stream + 54)[0]
    struct.pack_into("<H", header, stream + 66, block_align)
    struct.pack_into("<H", header, stream + 72 + (2 if codec == 0x160 else 4), EXP_VLC_AND_BIT_RESERVOIR)


def asf_file(source, packed, stamps, layout):
    block_align, packet_bytes = layout
    header_bytes = struct.unpack_from("<Q", source, 16)[0]
    header = bytearray(source[:header_bytes])
    data = bytearray(source[header_bytes:header_bytes + 50])
    body = [packet for number, entry in enumerate(packed)
            for packet in asf_packets(number, entry["data"], stamps[number], packet_bytes)]
    patch_header(header, packet_bytes * len(body), len(body), packet_bytes, block_align)
    struct.pack_into("<Q", data, 16, 50 + packet_bytes * len(body))
    struct.pack_into("<Q", data, 40, len(body))
    return bytes(header) + bytes(data) + b"".join(body)


def microsoft_fixture(output, track, tool, stamp, env):
    name, rate, channels, bitrate, seconds, frames_per_packet, packet_bytes = track
    source = output / "source" / f"{name}.wma"
    encode(source, "wmav2", rate, channels, bitrate, seconds, 3200, env, NOISY_SIGNAL)
    frame = frame_samples(rate)
    size = -(-bitrate * frame * frames_per_packet // (8 * rate))
    offset_bits, used = frame_bits(tool, source)
    stream = frame_stream(codec_packets(source, env), source_block_align(source.read_bytes()), used)
    ends = [sum(used[:index + 1]) for index in range(len(used))]
    packed = superframes(stream, ends, (size, offset_bits))
    stamps = [entry[stamp] * frame * 1000 // rate for entry in packed]
    target = output / f"{name}.wma"
    target.write_bytes(asf_file(source.read_bytes(), packed, stamps, (size, packet_bytes or size + PAYLOAD_OVERHEAD)))
    if decoded(target, env) != decoded(source, env):
        raise ValueError(f"ffmpeg decodes {name} differently from its one-frame source")
    print(f"{name}: {len(packed)} codec packets of {size} bytes, frame counts {[entry['count'] for entry in packed]}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--tool", type=Path, required=True)
    parser.add_argument("--stamp", choices=("start", "straddle"), default="start")
    args = parser.parse_args()
    (args.output / "source").mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, TMPDIR=str(args.output))
    for name, codec, rate, channels, bitrate, seconds, packet_bytes in TRACKS:
        encode(args.output / f"{name}.wma", codec, rate, channels, bitrate, seconds, packet_bytes, env)
    compressed_fixture(args.output, env)
    for track in MICROSOFT:
        microsoft_fixture(args.output, track, args.tool, args.stamp, env)


if __name__ == "__main__":
    main()
