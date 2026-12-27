#!/usr/bin/env python3
"""Filterlabor stdio MCP server. Python 3.9+, no dependencies or TCP listener."""
import argparse
import json
import math
import os
from pathlib import Path
import socket
import stat
import sys

SOCKET = Path.home() / "Library/Application Support/Filterlabor/MCP/live.sock"
VERSIONS = ("2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05")
TOOLS = {}


def tool(name, description, properties=None, required=(), write=False):
    schema = {"type": "object", "properties": properties or {}, "additionalProperties": False}
    if required:
        schema["required"] = list(required)
    TOOLS[name] = dict(name=name, description=description, inputSchema=schema,
                       annotations={"readOnlyHint": not write, "openWorldHint": False})


def string(description, length=96):
    return {"type": "string", "minLength": 1, "maxLength": length, "description": description}


def number(lo, hi, description, kind="number"):
    return {"type": kind, "minimum": lo, "maximum": hi, "description": description}


target = string("Use synth for Filterlabor or a live VST3 target from get_master_rack or get_instruments.")
address = {"target": target, "id": string("Exact parameter ID returned by list_parameters.")}
norm = number(0, 1, "Normalized VST3 or synth parameter position. Preview with get_parameter first.")
query = string("Optional case-insensitive substring of a name or ID.")
flag = {"type": "boolean"}
preset = number(236, 303, "Factory preset ID from list_presets.", "integer")
profile = string("Exact local rack profile name without .flrack or a folder.", 64)

tool("get_status", "Read the connected Filterlabor session, current drone, device rate and Evolution status.")
tool("get_audio_analysis", "Read stereo RMS, sample peaks in dBFS, correlation and protection before monitor mute. These are not LUFS or true peaks.")
tool("get_master_rack", "Read the processing order, bypass, trim, latency, faults and live VST3 target tokens. Refresh after changing the rack.")
tool("resume_master_rack", "Recall the previous session's installed plug-ins and settings only into an empty rack when can_resume is true.", write=True)
tool("set_monitor_mute", "Mute or unmute local monitoring without stopping audio processing. Only unmute when listening is requested.",
     {"muted": flag}, ("muted",), True)
tool("list_parameters", "Find synth or hosted VST3 controls. Returns IDs, display values, normalized positions and synth ranges.",
     {"target": target, "query": query, "offset": number(0, 100000, "Matching items to skip.", "integer"),
      "limit": number(1, 50, "Page size, default 20.", "integer")}, ("target",))
tool("get_parameter", "Read one parameter. Optional preview formats a normalized position without editing.",
     {**address, "preview": norm}, ("target", "id"))
tool("set_parameter", "Edit one parameter. Pass exactly one of normalized or value. Use normalized for plug-ins. Read back after a ramp. Check levels before raising gain.",
     {**address, "normalized": norm, "value": number(-1e9, 1e9, "Synth only, native units such as Hz. See list_parameters."),
      "expected": number(0, 1, "Reject if the current normalized position has changed."),
      "ramp_ms": number(0, 120000, "Fade continuous parameters over this time. Default 300 ms. Use 0 for an immediate edit.", "integer")},
     ("target", "id"), True)
tool("stop_ramps", "Stop remote parameter movements at their current positions.", write=True)
tool("set_bypass", "Bypass or engage one plug-in or the complete rack. This can cause a large level change.",
     {"target": string("Master or track effect token, or master for the complete master rack."), "bypass": flag}, ("target", "bypass"), True)
tool("set_master_trim", "Set input trim before the master effects in dB.", {"db": number(-24, 12, "Input trim (dB).")}, ("db",), True)
tool("list_presets", "List public factory drone presets. Use the IDs for selection or Evolution.", {"query": query})
tool("select_preset", "Replace the current drone with a factory preset. Playback state is preserved. Unsaved sound edits are lost.",
     {"preset": preset}, ("preset",), True)
tool("set_drone", "Start or stop the drone. Start only when playback is wanted.", {"playing": flag}, ("playing",), True)
tool("start_evolution", "Begin the existing parameter morph to a factory preset. Discrete choices can switch. Does not start playback.",
     {"preset": preset, "minutes": number(1, 60, "Duration in minutes.")}, ("preset", "minutes"), True)
tool("stop_evolution", "Stop Evolution, preserving the current sound.", write=True)
tool("list_master_profiles", "List .flrack files in Filterlabor's Master-Profiles directory.")
tool("load_master_profile", "Replace the rack and recall the saved global gain if present. Loads installed plug-ins. Unsaved rack changes are lost.",
     {"name": profile}, ("name",), True)
tool("save_master_profile", "Save the current rack and global gain as a new local profile. Cannot overwrite files.",
     {"name": profile}, ("name",), True)
local_name = {"name": string("Local display name, no path or extension.", 48)}
tool("list_user_presets", "List saved user drone presets.")
tool("save_user_preset", "Save current drone settings under a new name. Stop automation first.", local_name, ("name",), True)
tool("load_user_preset", "Recall a user drone preset. Replaces unsaved sound edits, leaves the master unchanged.", local_name, ("name",), True)
tool("get_live_studio", "Read Conductor, live profile names, encoder state and dropped samples. Video and direction settings apply at next start.")
tool("load_live_profile", "Recall local direction and video settings. Does not start playback or broadcast.", local_name, ("name",), True)
tool("save_live_profile", "Save direction and video settings to a new profile, excluding stream keys.", local_name, ("name",), True)
secs = number(10, 240, "Crossfade duration in seconds.", "integer")
tool("start_conductor", "Vary the playing drone gently. Optional arguments update live settings. Dwell 0 stays on this preset. For journeys, presets replace unsaved edits.",
     {"depth": number(1, 100, "Variation amount in percent.", "integer"),
      "interval": number(10, 600, "Typical seconds between small edits.", "integer"),
      "dwell": number(0, 3600, "0 for subtle mode, 60 to 3600 seconds between preset transitions for a journey.", "integer"),
      "fade": secs}, write=True)
tool("stop_conductor", "Stop drift and ease out of a running Conductor crossfade.", write=True)
tool("crossfade_preset", "Crossfade the playing drone to a factory preset using two engines. This replaces unsaved drone edits.",
     {"preset": preset, "seconds": secs}, ("preset",), True)
note_fields = {"step": number(1, 256, "1-based sixteenth note, 16 steps per bar.", "integer"),
               "pitch": number(0, 127, "MIDI note, 60 is middle C.", "integer"),
               "length": number(1, 256, "Duration in sixteenth notes.", "integer"),
               "velocity": number(1, 127, "Note-on velocity.", "integer")}
tool("get_sequence", "Read the shared 4/4 transport and notes of all loaded instrument tracks.")
tool("set_sequence", "Edit tempo or loop settings, or replace one track using target and notes together. "
     "Use equal steps for chords. Empty notes clear that track. Edits apply live. Does not start playback.",
     {"bpm": number(30, 180, "Quarter notes per minute.", "integer"),
      "bars": number(1, 16, "Shared length in 4/4 bars.", "integer"), "loop": flag,
      "target": string("Instrument target from get_instruments."),
      "notes": {"type": "array", "maxItems": 96, "items": {"type": "object", "properties": note_fields,
                 "additionalProperties": False, "required": list(note_fields)}}}, write=True)
tool("start_sequence", "Start or restart the instrument sequencer from step 1. This can produce sound.", write=True)
tool("stop_sequence", "Stop the sequencer and release its notes on all four tracks.", write=True)
tool("get_instruments", "Read mixer settings, MIDI channels and VST3 target tokens for instruments and track effects.")
tool("set_instrument", "Control a loaded instrument. A held MIDI note sounds until released. Use note -1 for release.",
     {"target": target, "db": number(-60, 0, "Track level in dB."), "mute": flag,
      "pan": number(-1, 1, "Balance from left to right, 0 is centre."),
      "hall": number(0, 1, "Ambient reverb fraction from dry to fully wet."),
      "solo": flag, "fx_bypass": flag,
      "channel": number(1, 16, "Incoming MIDI channel.", "integer"),
      "note": number(-1, 127, "Hold one note, -1 releases it.", "integer")}, ("target",), True)
tool("panic_instruments", "Release held notes and send all-notes-off and all-sound-off on instrument tracks.", write=True)


def encode(obj):
    return json.dumps(obj, ensure_ascii=False, allow_nan=False, separators=(",", ":"))


def validate(name, args):
    if not isinstance(name, str) or name not in TOOLS or not isinstance(args, dict):
        raise ValueError("Unknown tool or invalid arguments")
    schema = TOOLS[name]["inputSchema"]
    if set(schema.get("required", [])) - args.keys() or args.keys() - schema["properties"].keys():
        raise ValueError("Missing or unexpected argument")
    for key, value in args.items():
        spec = schema["properties"][key]
        t = spec["type"]
        if t == "array":
            good = isinstance(value, list) and len(value) <= spec["maxItems"] and all(
                isinstance(n, dict) and n.keys() == note_fields.keys() and all(
                    type(n[k]) is int and s["minimum"] <= n[k] <= s["maximum"] for k, s in note_fields.items()
                ) for n in value
            )
        elif t == "string":
            good = isinstance(value, str) and 1 <= len(value) <= spec["maxLength"] and "\x00" not in value
        elif t == "boolean":
            good = isinstance(value, bool)
        else:
            good = (type(value) in (int, float) and (t == "number" or type(value) is int)
                    and spec["minimum"] <= value <= spec["maximum"] and math.isfinite(value))
        if not good:
            raise ValueError("Invalid " + key)
    if name == "set_sequence" and (not args or ("target" in args) != ("notes" in args)):
        raise ValueError("Edit transport settings or pass both target and notes")
    if name == "set_parameter" and ("value" in args) == ("normalized" in args):
        raise ValueError("Pass either normalized or value")


def call(path, name, args):
    validate(name, args)
    try:
        info = path.lstat()
        if info.st_uid != os.getuid() or not stat.S_ISSOCK(info.st_mode) or info.st_mode & 0o077:
            raise ValueError("Unexpected socket owner, type or permissions")
        with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as conn:
            conn.settimeout(12)
            conn.connect(str(path))
            conn.sendall((encode({"tool": name, "args": args}) + "\n").encode())
            with conn.makefile("rb") as stream:
                raw = stream.readline(262144)
        if not raw.endswith(b"\n"):
            raise ValueError("Incomplete response. Check status before repeating edits.")
        reply = json.loads(raw)
    except (FileNotFoundError, ConnectionRefusedError) as exc:
        raise ValueError("Open Filterlabor standalone and enable Studio > Master > MCP.") from exc
    if "error" in reply:
        raise ValueError(reply["error"])
    return reply


def rpc(req, path):
    if not isinstance(req, dict) or req.get("jsonrpc") != "2.0" or not isinstance(req.get("method"), str):
        return {"jsonrpc": "2.0", "id": None, "error": {"code": -32600, "message": "Invalid Request"}}
    if "id" not in req:
        return None
    response = {"jsonrpc": "2.0", "id": req["id"]}
    method, params = req["method"], req.get("params", {})
    if not isinstance(params, dict):
        response["error"] = {"code": -32602, "message": "Invalid params"}
    elif method == "initialize":
        version = params.get("protocolVersion")
        response["result"] = {"protocolVersion": version if version in VERSIONS else VERSIONS[0],
                              "serverInfo": {"name": "filterlabor", "version": "1.0.0"},
                              "capabilities": {"tools": {"listChanged": False}}}
    elif method == "ping":
        response["result"] = {}
    elif method == "tools/list":
        response["result"] = {"tools": list(TOOLS.values())}
    elif method == "tools/call":
        try:
            output = encode(call(path, params.get("name"), params.get("arguments", {})))
            failed = False
        except (ValueError, OSError, RecursionError) as exc:
            output, failed = str(exc), True
        response["result"] = {"content": [{"type": "text", "text": output}], "isError": failed}
    else:
        response["error"] = {"code": -32601, "message": "Method not found"}
    return response


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--socket", type=Path, default=SOCKET)
    parser.add_argument("--call", choices=TOOLS)
    parser.add_argument("arguments", nargs="?", default="{}")
    options = parser.parse_args()
    if options.call:
        try:
            print(encode(call(options.socket, options.call, json.loads(options.arguments))))
        except (ValueError, OSError) as exc:
            parser.error(str(exc))
        return
    for line in sys.stdin.buffer:
        try:
            result = rpc(json.loads(line), options.socket)
            if result is not None:
                print(encode(result), flush=True)
        except (ValueError, RecursionError):
            print(encode({"jsonrpc": "2.0", "id": None, "error": {"code": -32700, "message": "Parse error"}}), flush=True)


if __name__ == "__main__":
    main()
