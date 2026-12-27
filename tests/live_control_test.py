"""Offline cross-process test, optionally with installed FabFilter and Youlean VST3s."""
from contextlib import ExitStack
from pathlib import Path
import json
import math
import os
import select
import subprocess as sp
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
BROADCAST = "--broadcast" in sys.argv
BINARY = Path(sys.argv[1]).resolve()


def start(stack, *args):
    process = sp.Popen(args, stdin=sp.PIPE, stdout=sp.PIPE, text=True, bufsize=1)
    def finish():
        if process.poll() is None:
            process.terminate()
            try:
                process.wait(timeout=3)
            except sp.TimeoutExpired:
                process.kill()
                process.wait()
    stack.callback(finish)
    return process


def read(process):
    assert select.select([process.stdout], [], [], 12)[0], "no response"
    line = process.stdout.readline()
    assert line, "unexpected EOF"
    return line


def test(path, stack):
    server = start(stack, sys.executable, "-I", "-S", str(ROOT / "mcp/filterlabor.py"),
                   "--socket", str(path / "live.sock"))
    seq = 0

    def rpc(method, params=None):
        nonlocal seq
        seq += 1
        server.stdin.write(json.dumps(dict(jsonrpc="2.0", id=seq, method=method, params=params or {})) + "\n")
        server.stdin.flush()
        result = json.loads(read(server))
        assert result["id"] == seq, result
        return result["result"]

    def call(tool, expect_error=False, **args):
        reply = rpc("tools/call", {"name": tool, "arguments": args})
        assert reply["isError"] == expect_error, (tool, args, reply)
        return None if expect_error else json.loads(reply["content"][0]["text"])

    assert rpc("initialize", {"protocolVersion": "2025-11-25"})["serverInfo"]["name"] == "filterlabor"
    server.stdin.write('{"jsonrpc":"2.0","method":"notifications/initialized"}\n')
    tools = rpc("tools/list")["tools"]
    assert len(set(t["name"] for t in tools)) == len(tools)
    print("MCP handshake,", len(tools), "tools", flush=True)
    call("get_status", True)
    host = start(stack, str(BINARY), "--serve", str(path), *(["--broadcast"] if BROADCAST else []))
    assert read(host).strip() == "ready"
    assert (path / "live.sock").stat().st_mode & 0o077 == 0
    assert (path / "live.sock").stat().st_uid == os.getuid()
    assert call("get_status")["sample_rate"] == 48000
    assert call("set_monitor_mute", muted=True)["monitor_muted"]
    if not BROADCAST:
        assert call("get_master_rack")["can_resume"]
        assert call("resume_master_rack")["trim_db"] == -1
        assert not call("get_master_rack")["can_resume"]
    call("resume_master_rack", True)
    assert len(call("list_presets")["presets"]) == 68
    preset = call("list_presets", query="Vowel Mist")["presets"][0]["preset"]
    assert not call("select_preset", preset=preset)["playing"]
    assert call("set_drone", playing=True)["playing"]
    cutoff = {"target": "synth", "id": "cutoff"}
    assert call("list_parameters", target="synth", query="cutoff")["count"] > 0
    before = call("get_parameter", **cutoff)
    call("set_parameter", True, **cutoff, value=25000)
    call("set_parameter", True, **cutoff, normalized=1.1)
    call("set_parameter", True, **cutoff, value=300, expected=0.1234)
    call("set_parameter", **cutoff, value=810, ramp_ms=220, expected=before["normalized"])
    time.sleep(.45)
    assert abs(call("get_parameter", **cutoff)["value"] - 810) < .1
    call("set_parameter", **cutoff, value=1600, ramp_ms=3000)
    call("stop_ramps")
    assert call("get_status")["ramps"] == 0
    call("set_parameter", **cutoff, normalized=before["normalized"], ramp_ms=0)
    assert abs(call("get_parameter", **cutoff)["value"] - before["value"]) < .1
    time.sleep(.65)
    meter = call("get_audio_analysis")
    assert -120 < meter["peak_left_dbfs"] <= 0 and not meter["guarded"], meter
    assert not call("set_monitor_mute", muted=False)["monitor_muted"]
    print("Synth ramp and restore, meter", meter, flush=True)
    assert call("start_evolution", minutes=2, preset=236)["evolving"]
    assert not call("stop_evolution")["evolving"]
    assert call("set_master_trim", db=-3)["trim_db"] == -3
    assert call("set_bypass", target="master", bypass=True)["bypass"]
    assert not call("set_bypass", target="master", bypass=False)["bypass"]
    call("save_master_profile", True, name="../escape")
    gain = {"target": "synth", "id": "gain"}
    call("set_parameter", **gain, value=-5.63190365, ramp_ms=0)
    saved = call("save_master_profile", name="Live test")
    assert abs(saved["global_gain_db"] + 5.63190365) < 1e-5
    call("set_parameter", **gain, value=-18, ramp_ms=0)
    call("save_master_profile", True, name="Live test")
    assert "Live test" in call("list_master_profiles")["profiles"]
    old = call("get_master_rack")
    rack = call("load_master_profile", name="Live test")
    assert rack["trim_db"] == -3
    assert rack["global_gain_db"] == saved["global_gain_db"] == call("get_parameter", **gain)["value"]
    if not BROADCAST:
        assert not call("get_live_studio")["on_air"]
        assert not call("get_live_studio")["syphon"]
        assert not call("get_instruments")["tracks"]
        assert not call("get_sequence")["playing"]
        call("start_sequence", True)
        call("set_instrument", True, target="missing", note=48)
        call("panic_instruments")
        call("save_user_preset", True, name="../escape")
        assert call("save_user_preset", name="My test")["preset"] == "My test"
        call("save_user_preset", True, name="My test")
        assert "My test" in call("list_user_presets")["presets"]
        call("select_preset", preset=236)
        assert call("load_user_preset", name="My test")["preset"] == "My test"
        call("start_conductor", True, dwell=5)
        assert call("start_conductor", interval=10, depth=40, dwell=0)["automatic"]
        old_value = call("get_parameter", **cutoff)["value"]
        time.sleep(3.6)
        moved = call("get_parameter", **cutoff)["value"]
        assert abs(old_value - moved) > .01, (old_value, moved)
        call("set_parameter", **cutoff, value=745, ramp_ms=0)
        time.sleep(.65)
        assert abs(call("get_parameter", **cutoff)["value"] - 745) < .1
        assert not call("stop_conductor")["automatic"]
        call("save_live_profile", name="Drift")
        call("save_live_profile", True, name="Drift")
        call("start_conductor", dwell=60, fade=10)
        call("stop_conductor")
        assert call("load_live_profile", name="Drift")["dwell"] == 0
        assert call("crossfade_preset", preset=298, seconds=10)["crossfading"]
        call("select_preset", True, preset=237)
        call("stop_conductor")
        time.sleep(.85)
        assert not call("get_live_studio")["crossfading"]
        assert call("get_status")["preset"] == "My test"
        assert call("crossfade_preset", preset=298, seconds=10)["crossfading"]
        end = time.monotonic() + 24
        meters = []
        while call("get_live_studio")["crossfading"]:
            assert time.monotonic() < end
            meters.append(call("get_audio_analysis")["peak_left_dbfs"])
            time.sleep(.4)
        assert min(meters) > -120 and max(meters) <= 0, meters
        assert call("get_status")["preset_id"] == 298
        assert call("get_parameter", **gain)["value"] == saved["global_gain_db"]
        print("Drift, manual override, user preset, live profile, crossfade cancel and hand-off passed", flush=True)
    if BROADCAST:
        assert len(rack["slots"]) == 4
        track = call("get_instruments")["tracks"][0]
        track = call("set_instrument", target=track["target"], pan=-.25, hall=.375, solo=True,
                     channel=4, db=-27, fx_bypass=True)["tracks"][0]
        assert track["pan"] == -.25 and track["hall"] == .375 and track["solo"] and track["fx_bypass"]
        call("set_instrument", True, target=track["target"], hall=1.5)
        target = track["target"]
        full = [dict(step=i + 1, pitch=60, length=1, velocity=75) for i in range(96)]
        assert call("set_sequence", bpm=60, bars=6, target=target, notes=full)["tracks"][0]["notes"] == full
        call("set_sequence", True, target=target, notes=full + full[:1])
        chord = [dict(step=1, pitch=p, length=8, velocity=54) for p in (60, 64, 67, 71)]
        assert not call("set_sequence", bpm=90, bars=1, loop=True, target=target, notes=chord)["playing"]
        call("set_sequence", True, target=target, notes=chord + chord)
        call("set_sequence", True, target=target, notes=[dict(chord[0], velocity=0)])
        call("set_sequence", True, target=target, notes=[dict(chord[0], length=17)])
        call("set_sequence", True, target="missing", notes=[])
        assert call("get_sequence")["tracks"][0]["notes"] == chord
        assert call("start_sequence")["playing"]
        time.sleep(.5)
        assert call("get_sequence")["step"] > 1
        assert call("set_sequence", target=target, notes=chord[:2])["playing"]
        assert not call("stop_sequence")["playing"]
        assert call("start_sequence")["playing"]
        call("panic_instruments")
        assert not call("get_sequence")["playing"]
        call("set_sequence", target=target, notes=[])
        call("start_sequence", True)
        print("Sequencer chord, transport, live editing, validation and panic passed", flush=True)
        fx = track["effects"][0]["target"]
        assert call("set_bypass", target=fx, bypass=True)["tracks"][0]["effects"][0]["bypass"]
        assert not call("get_master_rack")["slots"][0]["bypass"]
        query = "Band 1 Frequency"
        item = next(p for p in call("list_parameters", target=fx, query=query)["parameters"] if p["name"] == query)
        addr = {"target": fx, "id": item["id"]}
        before = call("get_parameter", **addr)["normalized"]
        call("set_parameter", **addr, normalized=.44, ramp_ms=0)
        assert math.isclose(call("get_parameter", **addr)["normalized"], .44, abs_tol=.0001)
        call("set_parameter", **addr, normalized=before, ramp_ms=0)
        print("Instrument mixer, independent track FX and parameter access passed", flush=True)
        call("get_parameter", True, target=old["slots"][0]["target"], id="0")
        for slot, query in zip(rack["slots"], ["Band 1 Frequency", "Threshold", "Gain"]):
            token = slot["target"]
            params = call("list_parameters", target=token, query=query)["parameters"]
            item = next(p for p in params if p["name"] == query)
            address = {"target": token, "id": item["id"]}
            pos = item["normalized"]
            value = max(0, pos - .01) if pos > .01 else pos + .01
            preview = call("get_parameter", **address, preview=value)
            call("set_parameter", **address, normalized=value, expected=pos, ramp_ms=200)
            time.sleep(.35)
            edited = call("get_parameter", **address)
            assert math.isclose(edited["normalized"], value, abs_tol=.0001), (edited, value)
            call("set_parameter", **address, normalized=pos, ramp_ms=0)
            restored = call("get_parameter", **address)
            assert restored["display"] == item["display"]
            print(slot["name"], query, item["display"], edited["display"], restored["display"], flush=True)
            assert preview["preview"] == edited["display"]
        assert call("set_bypass", target=token, bypass=True)["slots"][2]["bypass"]
    assert not call("set_drone", playing=False)["playing"]
    print("Live control checks passed", flush=True)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="fl-", dir="/private/tmp") as tmp, ExitStack() as stack:
        test(Path(tmp), stack)
