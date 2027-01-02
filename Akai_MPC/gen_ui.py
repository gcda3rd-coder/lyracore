# SPDX-License-Identifier: AGPL-3.0-or-later
# Lyricore Vocal Suite - Copyright (C) 2026 the Lyricore authors (see AUTHORS).
# Writes Akai_MPC/Lyricore/ui.json (the MPC touch pages) from the page lists below and the shared parameter
# table (Shared_Parameters/generated/parameters.json). Widgets follow the parameter type: switches for on/off
# and short choice lists, a knob with a menu for long lists, knobs for values. Rows of four = one Q-Link row.
#   python3 Akai_MPC/gen_ui.py [--check]
import json, os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
PARAMS = json.load(open(os.path.join(ROOT, "Shared_Parameters", "generated", "parameters.json")))["parameters"]
BY_NAME = {p["name"]: p for p in PARAMS}

E = "empty"
PAGES = [
    ("MAIN", ["Preset", "Mode", "Auto Input", "Bypass",
             "Character", "Key", "Scale", "Pitch Corr",
             "Retune Spd", "Humanize", "Vocal Amt", "Dry/Wet",
             "Input Gain", "Reverb Mix", "Delay Mix", "Output Gain"]),
    ("MORPH", ["Morph", "Morph Slot", E, E,
              "Morph Angle", "Morph Depth", "Morph Int", "Morph Glide"]),
    ("PITCH", ["Pitch Corr", "Character", "Key", "Scale",
              "Retune Spd", "Humanize", "Transition", "Strength",
              "Tune Mode", "Formant Keep", "Range Low", "Range High",
              "Transpose", "Fine Tune", "Formant", "Fmt Shift"]),
    ("PITCH 2", ["Tune Sound", "Voice Range", E, E]),
    ("CLEAN UP", ["Cleanup", "Noise Red", "NR Sense", "NR Smooth",
                 "Hum Freq", "Hum Remove", "Room Noise", "Floor Guard",
                 "Gate Thresh", "Gate Range", E, E,
                 "De-Reverb", "DeVerb Amt", "DeVerb Tail", "DeVerb Sens"]),
    ("EQ", ["EQ", "Low Cut", "LowCut Slope", E,
           "High Cut", "HiCut Slope", E, E,
           "B1 Type", "B1 Freq", "B1 Gain", "B1 Q",
           "B2 Type", "B2 Freq", "B2 Gain", "B2 Q"]),
    ("EQ 2", ["B3 Type", "B3 Freq", "B3 Gain", "B3 Q",
             "B4 Type", "B4 Freq", "B4 Gain", "B4 Q"]),
    ("DYN EQ", ["Dynamic EQ", "DEQ Attack", "DEQ Release", E,
               "DEQ1 Freq", "DEQ1 Q", "DEQ1 Thresh", "DEQ1 Range",
               "DEQ2 Freq", "DEQ2 Q", "DEQ2 Thresh", "DEQ2 Range"]),
    ("DE-ESS", ["De-Esser", "Ess Listen", "Ess Attack", "Ess Release",
               "Lo Ess Freq", "Lo Ess Thr", "Lo Ess Red", E,
               "Hi Ess Freq", "Hi Ess Thr", "Hi Ess Red", E]),
    ("HARSH", ["De-Harsh", "Harsh Amt", "Harsh Focus", "Harsh Sens",
              "Harsh Speed", E, E, E]),
    ("COMP", ["FET Comp", "FET Amount", "FET Ratio", "FET Mix",
             "FET Input", "FET Output", "FET Attack", "FET Release",
             "Opto Comp", "Opto Amount", "Opto Gain", "Opto Mix",
             "Opto Mode", "Comp Route", E, E]),
    ("COLOUR", ["Saturation", "Sat Type", "Drive", "Sat Mix",
               "Sat Tone", "Harmonics", "Sat AutoGn", E,
               "Parallel", "Par Blend", "Par Crush", "Par Drive",
               "Par Tone", E, E, E]),
    ("BODY", ["Body Shaper", "Thickness", "Chest", "Warmth",
             "Presence", "Air", "Clarity", "Brightness",
             "Density"]),
    ("RIDER", ["Vocal Rider", "Rider Mode", "Rider Tgt", "Rider Range",
              "Rider Sense", "Rider Speed", "Rider Gain", E]),
    ("DELAY", ["Delay", "Delay Mode", "Delay Sync", "Delay Mix",
              "Delay Time", "Delay Div", "Feedback", "Delay Width",
              "Delay LoCut", "Delay HiCut", "Delay Duck", "Delay Wow"]),
    ("REVERB", ["Reverb", "Reverb Type", "Reverb Mix", "Decay",
               "Pre-Delay", "Damping", "Rev Width", "Shimmer",
               "Rev LoCut", "Rev HiCut", "Reverb Duck", E]),
    ("SPACE", ["Smart Duck", "Duck Mode", "Duck Amount", "Duck Thresh",
              "Duck Sense", "Duck Rel", E, E,
              "Stereo", "Width", "Spread", "Mono Check",
              "Mono Below", "Centre Lock", "Mid Gain", "Side Gain"]),
    ("OUTPUT", ["Limiter", "Ceiling", "Lim Release", "Output Gain",
               "Mode", "Oversample", "Chain Order", "Gain Match",
               "Bypass", "Dry/Wet", "Vocal Amt", "Input Gain"]),
]

VISIBLE = {
    "Delay Time": {"param": "Delay Sync", "index": 0},
    "Delay Div": {"param": "Delay Sync", "index": 1},
}


def control(name):
    if name == E:
        return {"widget": "empty"}
    if name == "Preset":
        return {"param": "Preset", "widget": "knob", "overlay": "menu"}
    p = BY_NAME[name]
    sc = p["scale"]
    if sc == "bool":
        c = {"param": name, "widget": "switch"}
    elif sc == "choice":
        c = {"param": name, "widget": "switch"} if len(p["choices"]) <= 4 else {"param": name, "widget": "knob", "overlay": "menu"}
    else:
        c = {"param": name, "widget": "knob"}
    if name in VISIBLE:
        c["visibleWhen"] = VISIBLE[name]
    return c


def build():
    pages = [{"name": n, "controls": [control(c) for c in cs]} for n, cs in PAGES]
    return {
        "kit": "cyan",
        "qlinkGroups": "rows",
        "style": {"background": "ff121417", "accent": "ff4ea1ff", "text": "ffffffff", "muted": "ff9aa3b2"},
        "pages": pages,
    }


def check(ui):
    problems = []
    shown = set()
    for pg in ui["pages"]:
        if len(pg["controls"]) > 16:
            problems.append(f"{pg['name']}: more than 16 controls")
        for c in pg["controls"]:
            if "param" in c:
                shown.add(c["param"])
    if len(ui["pages"]) > 32:
        problems.append("more than 32 pages")
    # desktop-only parameters (MIDI Guide, EQ bands 5-6) keep their defaults on the MPC and need no control there
    hidden = [p["name"] for p in PARAMS if p["name"] not in shown and p["name"] != "Meter View" and not p.get("desktopOnly")]
    if hidden:
        problems.append("not on any page: " + ", ".join(hidden))
    return problems


if __name__ == "__main__":
    ui = build()
    probs = check(ui)
    for p in probs:
        print("PROBLEM:", p)
    out = os.path.join(HERE, "Lyricore", "ui.json")
    text = json.dumps(ui, indent=1) + "\n"
    if "--check" in sys.argv:
        ok = os.path.exists(out) and open(out).read() == text
        print("ui.json up to date" if ok else "ui.json out of date: run Akai_MPC/gen_ui.py")
        sys.exit(0 if ok and not probs else 1)
    open(out, "w").write(text)
    print(f"wrote {out}: {len(ui['pages'])} pages")
    sys.exit(1 if probs else 0)
