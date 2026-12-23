"""Regression tests using synthetic SysEx generated in memory."""

import math
import struct
import unittest

from convert import build, decode, serum, wave


def fixture():
    w = list(struct.unpack(">12H", b"Test Patch".ljust(24))) + [0] * 232
    w[13], w[14], w[15], w[16] = 0x2848, 0x050D, 0x800E, 0x035A
    w[167] = w[183] = 16383
    w[221], w[222], w[223], w[224] = 4096, 6025, 8192, 8192
    w[-1] = -sum(w) % 65536
    return (
        bytes.fromhex("f0 04 0c 04 08")
        + bytes(18)
        + b"".join(bytes((64 + (x >> 12), (x >> 6) & 63, x & 63)) for x in w)
        + b"\xf7"
    )


class TestConverter(unittest.TestCase):
    def test_patch(self):
        name, p = decode(fixture())
        self.assertEqual(name, "Test Patch")
        self.assertEqual((p["oct1"], p["oct2"], p["slope"]), (0, 0, 24))
        raw, _ = build(name, p)
        h, t = serum.decode_preset_bytes(raw)
        self.assertEqual(h["presetName"], name)
        self.assertGreater(t["Oscillator0"]["plainParams"]["kParamVolume"], 0)
        self.assertEqual(t["ModSlot0"]["source"], [3, 0])
        self.assertTrue(serum.convert_preset_bytes(raw))

    def test_invalid(self):
        b = bytearray(fixture())
        b[-2] ^= 1
        for bad in [b, b[:-1], bytes(756), fixture() * 2]:
            with self.assertRaises(ValueError):
                decode(bad)

    def test_cycles(self):
        for v in [-1, 0, 384, 6112, 6240, 11248, 11368, 16383]:
            for osc in range(2):
                samples = wave(v, osc)
                self.assertEqual(len(samples), 2048)
                self.assertLess(abs(math.fsum(samples) / 2048), 1e-6)
                self.assertAlmostEqual(max(map(abs, samples)), 0.94, places=5)

    def test_warm(self):
        name, p = decode(fixture())
        p.update(
            osc2_on=1, osc2=9000, amp_attack=12000, env_amount=3000, frequency=8700
        )

        def state(warm):
            return serum.decode_preset_bytes(build(name, p, warm=warm)[0])[1]

        a, b = state(False), state(True)
        self.assertEqual(a["Env0"], b["Env0"])
        self.assertEqual(a["Oscillator2"], b["Oscillator2"])
        self.assertEqual(
            a["Oscillator1"]["plainParams"]["kParamFine"],
            b["Oscillator1"]["plainParams"]["kParamFine"],
        )
        self.assertLess(
            a["ModSlot0"]["plainParams"]["kParamAmount"],
            b["ModSlot0"]["plainParams"]["kParamAmount"],
        )
        self.assertLess(b["ModSlot0"]["plainParams"]["kParamAmount"], 0)
