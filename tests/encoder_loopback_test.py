"""A local RTMP receiver for the encoder built with FILTERLABOR_LOOPBACK_TEST."""
from pathlib import Path
import argparse
import json
import math
import socket
import struct
import subprocess as sp
import tempfile
import time

rates = {720: 8000, 1080: 14000, 1440: 21000, 2160: 42000}
parser = argparse.ArgumentParser()
parser.add_argument("binary", type=Path)
parser.add_argument("--particles", action="store_true")
parser.add_argument("--height", type=int, choices=rates, default=720)
parser.add_argument("--kbps", type=int, help="Override the recommended rate for a specific ingest configuration")
args = parser.parse_args()
binary = args.binary.resolve()
particles = args.particles
height = args.height
width = height * 16 // 9
kbps = rates[height] if args.kbps is None else args.kbps
assert binary.name == "encoder_loopback_test"
# Refuse to run a production helper, even if it was renamed.
assert b"rtmp://127.0.0.1:" in binary.read_bytes() and b"youtube.com" not in binary.read_bytes()
with tempfile.TemporaryDirectory() as tmp:
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        port = sock.getsockname()[1]
    receiver = "rtmp://127.0.0.1:%d/live2/test" % port
    dest = str(Path(tmp) / "ingest.flv")
    server = sp.Popen(["ffmpeg", "-v", "error", "-listen", "1", "-i", receiver,
                       "-c", "copy", "-f", "flv", dest], stderr=sp.PIPE)
    try:
        # Exactly three seconds at 48 kHz. A low-level test signal makes
        # channel swaps or a silent audio stream detectable in the recording.
        header = struct.pack("=6i4096s", 0x464c5331, 48000, height, kbps, 2 if particles else 1, 1, str(port).encode())
        tone = b"".join(struct.pack("=ff", .02 * math.sin(i * .05), .01 * math.sin(i * .07)) for i in range(48000))
        if particles:
            data = bytearray(struct.pack("=d", 36.0))
            pcm = tone * 3
            for offset in range(0, len(pcm), 512 * 8):
                block = pcm[offset:offset + 512 * 8]
                data += struct.pack("=2i7fi", len(block) // 8, 3, 0, 0, 0, 0, 0, .5, .5, 1) + block
        else:
            data = bytes((84, 48, 27, 255)) * height * width + tone * 3
        time.sleep(.45)
        start = time.monotonic()
        progress = sp.check_output([binary], input=header + data, timeout=16)
        print("Encoder elapsed (including startup): %.2f s" % (time.monotonic() - start))
        assert progress == b".+++", progress
        server.wait(timeout=10)
        probe = json.loads(sp.check_output(["ffprobe", "-v", "error", "-show_streams", "-show_format", "-of", "json", dest]))
        streams = {s["codec_type"]: s for s in probe["streams"]}
        v, a = streams["video"], streams["audio"]
        assert (v["codec_name"], v["width"], v["height"]) == ("h264", width, height)
        assert v["r_frame_rate"] == "30/1" and v["color_space"] == "bt709", v
        assert (a["codec_name"], int(a["sample_rate"]), a["channels"]) == ("aac", 44100, 2)
        assert 2.95 < float(probe["format"]["duration"]) < 3.2
        raw = sp.check_output(["ffmpeg", "-v", "error", "-i", dest, "-vn", "-f", "f32le", "-"])
        frames = list(struct.iter_unpack("=ff", raw))
        rms = [math.sqrt(sum(pair[ch] ** 2 for pair in frames) / len(frames)) for ch in range(2)]
        assert .012 < rms[0] < .016 and .006 < rms[1] < .008, rms
        if particles:
            packet_sizes = sp.check_output(["ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries",
                                            "packet=size", "-of", "csv=p=0", dest])
            measured = sum(map(int, packet_sizes.splitlines())) * 8 / 3000
            print("Video %.1f Mbit/s" % (measured / 1000))
            assert .84 < measured / kbps < 1.16, (measured, kbps)
            pixels = sp.check_output(["ffmpeg", "-v", "error", "-i", dest, "-an", "-vf", "scale=160:90",
                                      "-fps_mode", "passthrough", "-pix_fmt", "gray", "-f", "rawvideo", "-"])
            size = 160 * 90
            assert len(pixels) == 90 * size, len(pixels)
            first, last = pixels[10 * size:11 * size], pixels[-size:]
            movement = sum(abs(a - b) for a, b in zip(first, last)) / size
            assert max(first) > 40 and max(last) > 40 and movement > .5, (max(first), max(last), movement)
            print("90 particle frames, mean luma change", movement)
        print("Local RTMP ingest passed", v["r_frame_rate"], a["codec_name"], probe["format"]["duration"], rms)
    finally:
        if server.poll() is None:
            server.terminate()
            server.wait(timeout=3)
