"""ZYGOTE TUNE factory preset library - authored table.

Every preset below was written by hand with a stated intent; this script only validates the
table and serialises it into versioned JSON files:

    Presets/Factory/<category-slug>/<category-slug>--<name-slug>.json

Each file carries the FULL parameter set (bypass excluded), composed in this order:
    1. COMMON   - the parameter defaults of Source/Parameters/ParameterLayout.cpp (createLayout)
    2. MODES    - the recommended settings of the preset's mode (mirror of applyModeDefaults)
    3. overrides written in the table below
For named scales the twelve note toggles are written exactly as applyScale() would write them
(the scale on the stored key); for "Custom" they come from the table.

Validation (any failure raises and nothing is written):
    - unknown parameter id, wrong type, out-of-range value, unknown choice name, duplicate name
      or file name, missing or non-ASCII text;
    - engine constraints: negative Retune (anticipation) only with High or Ultra quality and within
      its lookahead (High 100 ms, Ultra 200 ms); Custom scales need at least one note;
    - honesty: keyRequirement must mention Key / Custom / MIDI when the preset depends on them,
      Live and Ultra presets must state their latency trade-off in the limitations;
    - distinctness: two presets closer than MIN_DISTANCE in the weighted parameter distance below
      are rejected as near-duplicates;
    - drift: the mirrored mode table, scale table, voice names and parameter ranges are compared
      with the C++ sources when they are present.

Standard library only.  Run from the repository root:
    python Presets/Authoring/factory_presets.py
"""
from __future__ import annotations

import itertools
import json
import math
import re
import shutil
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "Presets" / "Factory"

SCHEMA = "zygote-tune-preset"
SCHEMA_VERSION = 1
AUTHOR = "ZygoteCode"
VERSION = "1.0.0"

# ------------------------------------------------------------------------------------------------
# Parameter model (mirror of Source/Parameters/ParameterLayout.cpp and ParameterLayout.h)
# ------------------------------------------------------------------------------------------------
MODE_NAMES = ["Natural", "Studio", "Live", "Modern", "Classic", "Hard Tune", "Robot", "Electronic",
              "Natural Vibrato", "Manual"]
QUALITIES = ["Live", "Standard", "High", "Ultra"]
VOICES = ["Wide (Any Voice)", "Bass", "Baritone", "Tenor", "Alto", "Soprano", "Falsetto / Head",
          "Rap / Spoken", "Experimental", "Custom (Calibrated)"]
ENGINES = ["Auto (Hybrid)", "Voice (PSOLA)", "Spectral (PV)", "HNM (Harmonic+Noise)"]
VIB_SYNC = ["Off", "1/1", "1/2", "1/4", "1/4T", "1/8", "1/8T", "1/16", "1/16T"]
CHORD_MODES = ["Off", "MIDI", "Manual"]
CHORD_TYPES = ["Major", "Minor", "Dominant 7", "Major 7", "Minor 7", "Diminished", "Augmented", "Sus2", "Sus4"]
KEYS = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]
CURVES = ["Exponential", "Smooth", "Linear"]
TRANSITIONS = ["Natural", "Quantize", "Glide", "Steps"]
SHAPES = ["Sine", "Triangle", "Square"]
MIDI_MODES = ["Off", "Target", "Target (Octave)", "Scale"]

# Scale degrees relative to the root (mirror of Source/DSP/HarmonicContext/Scales.h, same order).
SCALES = {
    "Chromatic": (0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11),
    "Major": (0, 2, 4, 5, 7, 9, 11),
    "Natural Minor": (0, 2, 3, 5, 7, 8, 10),
    "Harmonic Minor": (0, 2, 3, 5, 7, 8, 11),
    "Melodic Minor": (0, 2, 3, 5, 7, 9, 11),
    "Major Pentatonic": (0, 2, 4, 7, 9),
    "Minor Pentatonic": (0, 3, 5, 7, 10),
    "Blues": (0, 3, 5, 6, 7, 10),
    "Major Blues": (0, 2, 3, 4, 7, 9),
    "Dorian": (0, 2, 3, 5, 7, 9, 10),
    "Phrygian": (0, 1, 3, 5, 7, 8, 10),
    "Lydian": (0, 2, 4, 6, 7, 9, 11),
    "Mixolydian": (0, 2, 4, 5, 7, 9, 10),
    "Locrian": (0, 1, 3, 5, 6, 8, 10),
    "Phrygian Dominant": (0, 1, 4, 5, 7, 8, 10),
    "Whole Tone": (0, 2, 4, 6, 8, 10),
    "Diminished (H-W)": (0, 1, 3, 4, 6, 7, 9, 10),
    "Diminished (W-H)": (0, 2, 3, 5, 6, 8, 9, 11),
    "Augmented": (0, 3, 4, 7, 8, 11),
    "Double Harmonic": (0, 1, 4, 5, 7, 8, 11),
    "Hungarian Minor": (0, 2, 3, 6, 7, 8, 11),
    "In (Miyako-bushi)": (0, 1, 5, 7, 8),
    "Insen": (0, 1, 5, 7, 10),
    "Iwato": (0, 1, 5, 6, 10),
    "Yo": (0, 2, 5, 7, 9),
    "Hirajoshi": (0, 2, 3, 7, 8),
    "Custom": None,
}

FLOAT, INT, CHOICE, BOOL = "float", "int", "choice", "bool"
# id: (kind, range or choices, default) - in the order of createLayout(); "bypass" is never stored.
PARAMS = {
    "mode": (CHOICE, MODE_NAMES, "Studio"),
    "quality": (CHOICE, QUALITIES, "Standard"),
    "voice": (CHOICE, VOICES, "Wide (Any Voice)"),
    "engine": (CHOICE, ENGINES, "Auto (Hybrid)"),
    "key": (CHOICE, KEYS, "C"),
    "scale": (CHOICE, list(SCALES), "Chromatic"),
    "referenceHz": (FLOAT, (415.0, 466.0), 440.0),
    "transpose": (INT, (-24, 24), 0),
    "fineTune": (FLOAT, (-100.0, 100.0), 0.0),
    "retune": (FLOAT, (-200.0, 1000.0), 15.0),
    "retuneCurve": (CHOICE, CURVES, "Smooth"),
    "strength": (FLOAT, (0.0, 100.0), 100.0),
    "flex": (FLOAT, (0.0, 100.0), 0.0),
    "flexKnee": (FLOAT, (0.0, 50.0), 10.0),
    "confidenceGate": (FLOAT, (0.0, 100.0), 35.0),
    "transition": (CHOICE, TRANSITIONS, "Natural"),
    "transitionTime": (FLOAT, (0.0, 500.0), 80.0),
    "stabilizer": (FLOAT, (0.0, 100.0), 50.0),
    "vibrato": (FLOAT, (-100.0, 200.0), 100.0),
    "micro": (FLOAT, (-100.0, 200.0), 80.0),
    "sustainThreshold": (FLOAT, (100.0, 2000.0), 400.0),
    "shortNoteResponse": (FLOAT, (0.0, 100.0), 50.0),
    "naturalSustain": (FLOAT, (0.0, 100.0), 0.0),
    "pitchSustain": (FLOAT, (0.0, 100.0), 30.0),
    "humanize": (FLOAT, (0.0, 100.0), 0.0),
    "releasePreservation": (FLOAT, (0.0, 100.0), 0.0),
    "vibDepth": (FLOAT, (0.0, 200.0), 0.0),
    "vibRate": (FLOAT, (1.0, 10.0), 5.5),
    "vibShape": (CHOICE, SHAPES, "Sine"),
    "vibDelay": (FLOAT, (0.0, 2000.0), 250.0),
    "vibAttack": (FLOAT, (0.0, 2000.0), 350.0),
    "vibVariation": (FLOAT, (0.0, 100.0), 60.0),
    "formantShift": (FLOAT, (-1200.0, 1200.0), 0.0),
    "formantPreserve": (FLOAT, (0.0, 100.0), 100.0),
    "formantContrast": (FLOAT, (-100.0, 100.0), 0.0),
    "formantFreeze": (BOOL, None, False),
    "limiter": (BOOL, None, True),
    "limiterCeiling": (FLOAT, (-12.0, 0.0), -0.3),
    "midiMode": (CHOICE, MIDI_MODES, "Off"),
    "inputGain": (FLOAT, (-24.0, 24.0), 0.0),
    "outputGain": (FLOAT, (-24.0, 24.0), 0.0),
    "mix": (FLOAT, (0.0, 100.0), 100.0),
    "dynamicFlex": (FLOAT, (0.0, 100.0), 0.0),
    "stabHysteresis": (FLOAT, (0.0, 80.0), 40.0),
    "stabPersistence": (FLOAT, (0.0, 200.0), 60.0),
    "holdNote": (BOOL, None, False),
    "vibratoRateScale": (FLOAT, (0.5, 2.0), 1.0),
    "longNoteResponse": (FLOAT, (0.0, 100.0), 0.0),
    "durationSensitivity": (FLOAT, (0.0, 100.0), 50.0),
    "naturalness": (FLOAT, (0.0, 100.0), 100.0),
    "expressiveness": (FLOAT, (0.0, 100.0), 50.0),
    "pitchVariation": (FLOAT, (0.0, 100.0), 100.0),
    "transitionHumanize": (FLOAT, (0.0, 100.0), 50.0),
    "vibRelease": (FLOAT, (0.0, 1000.0), 80.0),
    "vibSync": (CHOICE, VIB_SYNC, "Off"),
    "chordMode": (CHOICE, CHORD_MODES, "Off"),
    "chordRoot": (CHOICE, KEYS, "C"),
    "chordType": (CHOICE, CHORD_TYPES, "Major"),
    "chordGravity": (FLOAT, (0.0, 100.0), 50.0),
    "midiVelocity": (BOOL, None, False),
    "midiChannel": (INT, (0, 16), 0),
    "customMinHz": (FLOAT, (40.0, 1000.0), 80.0),
    "customMaxHz": (FLOAT, (100.0, 2500.0), 1000.0),
    "vibratoOn": (BOOL, None, True),
    "outOfControl": (BOOL, None, False),
    "rescue": (BOOL, None, False),
    "rescueAmount": (FLOAT, (0.0, 100.0), 60.0),
    "rescueHold": (FLOAT, (0.0, 100.0), 60.0),
    "rescueLearn": (FLOAT, (0.0, 100.0), 100.0),
    "rescueGuide": (BOOL, None, False),
    **{f"note{n}": (BOOL, None, True) for n in range(12)},
}
NOTE_IDS = [f"note{n}" for n in range(12)]
NOT_STORED = {"customMinHz", "customMaxHz"}  # params::isExcludedFromPresets: the singer's calibrated range
COMMON = {pid: spec[2] for pid, spec in PARAMS.items()}

# Mirror of params::applyModeDefaults (ParameterLayout.cpp). Indices are mapped to choice names.
#                   retune curve strength flex stab trans tTime vib micro short natS pitS hum rel vDep vShp vVar
_MODE_TABLE = {
    "Natural":         (50, 1,  85, 10, 50, 0, 80, 100, 100,  30,  40,   0, 20, 50,  0, 0,  60),
    "Studio":          (15, 1, 100,  0, 50, 0, 80, 100,  80,  50,   0,  30,  0,  0,  0, 0,  60),
    "Live":            (15, 0, 100,  0, 50, 0, 60, 100,  80,  50,   0,   0,  0,  0,  0, 0,  60),
    "Modern":          ( 8, 1, 100,  0, 60, 1,  0,  60,  50,  60,   0,  50,  0,  0,  0, 0,  60),
    "Classic":         ( 5, 0, 100,  0, 50, 1,  0,  30,  30,   0,   0,   0,  0,  0,  0, 0,   0),
    "Hard Tune":       ( 0, 0, 100,  0, 70, 1,  0,   0,   0, 100,   0, 100,  0,  0,  0, 0,   0),
    "Robot":           ( 0, 0, 100,  0, 90, 1,  0,   0,   0, 100,   0, 100,  0,  0,  0, 0,   0),
    "Electronic":      ( 0, 0, 100,  0, 80, 3, 60,   0,   0, 100,   0, 100,  0,  0, 35, 2,   0),
    "Natural Vibrato": (20, 1, 100,  0, 50, 0, 80, 100, 100,  40, 100,  50, 10, 30,  0, 0,  60),
    "Manual":          (20, 0, 100,  0,  0, 0, 80, 100, 100,   0,   0,   0,  0,  0,  0, 0,   0),
}
_MODE_QUALITY = {"Live": "Live", "Natural": "High", "Studio": "High", "Natural Vibrato": "High"}  # others: Standard
_MODE_FORMANT = {"Electronic": 200.0}  # a mode never moves Formant; the presets of this one share a brighter colour


def _mode_values(row):
    (retune, curve, strength, flex, stab, trans, t_time, vib, micro, short, nat_s, pit_s, hum, rel,
     v_depth, v_shape, v_variation) = row
    return {
        "retune": float(retune), "retuneCurve": CURVES[curve], "strength": float(strength), "flex": float(flex),
        "stabilizer": float(stab), "transition": TRANSITIONS[trans], "transitionTime": float(t_time),
        "vibrato": float(vib), "micro": float(micro), "shortNoteResponse": float(short),
        "naturalSustain": float(nat_s), "pitchSustain": float(pit_s), "humanize": float(hum),
        "releasePreservation": float(rel), "vibDepth": float(v_depth), "vibShape": SHAPES[v_shape],
        "vibVariation": float(v_variation), "formantPreserve": 100.0,
    }


MODES = {name: {**_mode_values(row), "quality": _MODE_QUALITY.get(name, "Standard"), "formantShift": _MODE_FORMANT.get(name, 0.0)}
         for name, row in _MODE_TABLE.items()}

# Engine facts used by the validation (ZviaProcessor::lookaheadFrames x 2.5 ms hop; LiveShifter).
LOOKAHEAD_MS = {"Live": 0.0, "Standard": 20.0, "High": 100.0, "Ultra": 200.0}
ANTICIPATION_QUALITIES = ("High", "Ultra")  # authoring policy: anticipation needs a real lookahead
LIVE_ENGINE_KEEPS_FORMANTS = True           # since 0.5.0: an envelope filter puts them back after resampling

# ------------------------------------------------------------------------------------------------
# Shared texts
# ------------------------------------------------------------------------------------------------
LIVE = ("Live quality: no lookahead, so no anticipation, "
        "release preservation or short-note detection.")
HIGH = "High quality adds about 155 ms of latency: for mixing, not for monitoring while recording."
ULTRA = "Ultra quality adds about 255 ms of latency: for mixing and rendering only."

K_ANY = "Any key (chromatic)"
K_ANY_SCALE = "Any key (chromatic); set Key and Scale for in-key correction"
K_ANY_SNAP = "Any key (chromatic); set Key and Scale for in-key snapping"
K_ANY_RUNS = "Any key (chromatic); set Key and Scale for in-key runs"
K_RESCUE = "Set Key and Scale to the song by hand: an off-key voice does not reveal them"
K_GUIDE = "None: the melody comes from the Guide input (side-chain); Key and Scale help if they are known"
K_BEAT = "Any key (chromatic); setting Key and Scale to the beat keeps syllables in key"
K_SPEECH = "None: speech is not tuned to notes"
K_MIDI = "Needs MIDI notes on the track"
K_AUTO = "Works best once the key is set (FIND KEY does it by itself)"


def only_notes(*names: str) -> dict:
    """Note toggles of a Custom scale: exactly the named pitch classes (absolute, not key-relative)."""
    chosen = {KEYS.index(n) for n in names}
    return {f"note{i}": (i in chosen) for i in range(12)}


# ------------------------------------------------------------------------------------------------
# The library: (name, category, mode, overrides, description, intended source, intended result,
#               limitations, key requirement)
# ------------------------------------------------------------------------------------------------
P = []


def add(name, category, mode, overrides, description, source, result, limitations, key_requirement):
    P.append((name, category, mode, overrides, description, source, result, limitations, key_requirement))


NAT = "Natural Vocal Correction"
POP = "Pop & Contemporary"
RAP = "Rap & Hip-Hop"
RNB = "R&B & Soul"
ROCK = "Rock & Alternative"
ELEC = "Electronic"
LONG = "Long Notes & Vibrato"
SHORT = "Short Notes & Fast Phrases"
FORM = "Formant & Timbre"
VOICE = "Voice Types & Ranges"
SPOKEN = "Spoken Voice"
CRE = "Creative & Experimental"
TECH = "Technical"
RESC = "Rescue & Off-Key Singers"
CATEGORIES = [NAT, POP, RAP, RNB, ROCK, ELEC, LONG, SHORT, FORM, VOICE, SPOKEN, CRE, TECH, RESC]

# ---------------------------------------------------------------- Natural Vocal Correction -------
add("Transparent Correction", NAT, "Natural",
    dict(strength=90, flex=18, flexKnee=12, releasePreservation=75),
    "Corrects only audible pitch errors and leaves everything inside an 18-cent tolerance exactly as sung.",
    "Lead vocals in any style where the tuning itself must never be noticed.",
    "Clearly off notes glide onto pitch within about 50 ms; vibrato, scoops and small natural drifts stay untouched.",
    "Small deviations are kept on purpose. In chromatic mode a note sung more than 50 cents off is moved to the neighbouring semitone.",
    "Any key (chromatic); set Key and Scale to avoid snaps to out-of-key notes")
add("Gentle Correction", NAT, "Natural",
    dict(retune=80, strength=55, flex=0, humanize=20),
    "Removes a little over half of every pitch error instead of all of it.",
    "Capable singers who need their intonation tightened slightly, not fixed.",
    "Every note moves closer to pitch while the singer's own intonation character stays audible.",
    "At 55 % strength a badly off note is only half corrected; use Transparent Correction or a stronger preset for that.",
    K_ANY)
add("Natural Female Lead", NAT, "Natural",
    dict(voice="Alto", retune=45, strength=90, flex=12, confidenceGate=30, naturalSustain=70),
    "Natural correction with the pitch search limited to 130-850 Hz, the usual range of female lead vocals.",
    "Female pop, indie and acoustic lead vocals between roughly C3 and G#5.",
    "Fewer octave errors and less latency than the wide range, with vibrato and phrasing intact.",
    "Notes above about G#5 are outside the search range: choose Soprano or Wide (Any Voice) for very high lines.",
    K_ANY)
add("Natural Male Lead", NAT, "Natural",
    dict(voice="Tenor", retune=50, strength=90, flex=15, stabilizer=65),
    "Natural correction with the pitch search limited to 90-600 Hz, the usual range of male lead vocals.",
    "Male pop, rock and acoustic lead vocals between roughly F#2 and D5.",
    "Stable tracking of chest and mixed voice; vibrato and slides stay natural.",
    "Below F#2 or above D5 the search range runs out: use Baritone or Bass for low parts and Falsetto / Head for high falsetto.",
    K_ANY)
add("Soft Vocal Correction", NAT, "Natural",
    dict(retune=80, strength=100, flex=25, flexKnee=25, humanize=35),
    "A wide, soft-edged tolerance: correction fades in gradually the further a note drifts.",
    "Vocals that should keep their looseness but lose the obviously sour notes.",
    "No audible threshold between untouched and corrected notes; small errors remain, large ones are pulled in smoothly.",
    "Singing that is consistently 15-20 cents flat or sharp stays slightly off by design.",
    K_ANY)
add("Intimate Vocal", NAT, "Natural",
    dict(retune=70, flex=15, confidenceGate=20, stabilizer=65, naturalSustain=70, releasePreservation=90),
    "Natural correction that keeps working on breathy, quiet, close-miked singing.",
    "Whispery, breathy or very soft lead vocals recorded close to the microphone.",
    "Breathy notes are still corrected thanks to a low confidence gate; breaths and note tails stay natural.",
    "Pure whispers have no pitch and pass unprocessed. The low gate can let noisy frames be corrected: raise Confidence Gate if breaths chirp.",
    K_ANY)
add("Expressive Vocal", NAT, "Natural",
    dict(retune=55, strength=85, flex=20, shortNoteResponse=0, humanize=50, naturalSustain=85, releasePreservation=90),
    "Guides only the note centres and leaves scoops, falls, bends and vibrato as performed.",
    "Soulful, emotional performances where pitch movement is part of the delivery.",
    "Expressive gestures pass untouched while held notes are nudged onto pitch slowly.",
    "Out-of-tune bends that stay inside the 20-cent zone are kept, intentional or not.",
    K_ANY)
add("Subtle Studio Tune", NAT, "Studio",
    dict(retune=35, strength=90, flex=10, humanize=20),
    "Everyday studio tuning, a touch lighter than the Studio mode defaults.",
    "Pop, rock and singer-songwriter leads that need dependable but unnoticed tuning.",
    "Most notes settle on pitch quickly, with natural vibrato and a soft approach into each note.",
    "Fast runs keep part of their wobble; use a Short Notes preset for melismatic passages.",
    K_ANY_SCALE)
add("Warm Natural Tune", NAT, "Natural",
    dict(strength=85, formantShift=-80, releasePreservation=75),
    "Natural correction plus a slight downward formant shift for a warmer vowel colour.",
    "Thin or bright vocals that need transparent tuning and a little more body.",
    "Unnoticeable tuning and a subtly darker, fuller timbre at the same pitch.",
    "The -80 cent formant shift is deliberately subtle and does not replace EQ; consonants keep their original colour.",
    K_ANY)
add("Light Pitch Stabilization", NAT, "Natural",
    dict(retune=120, strength=50, flex=30, micro=70, naturalSustain=0, pitchSustain=50),
    "Steadies wobble and drift without snapping notes onto the grid.",
    "Shaky or drifting held notes from singers whose note choice is otherwise right.",
    "Less fine wobble and less drift on held notes; note centres are only lightly pulled.",
    "Not a tuning fix: with 50 % strength and a 30-cent zone, wrong notes stay wrong.",
    K_ANY)
add("Natural Vibrato", NAT, "Natural Vibrato",
    dict(sustainThreshold=500),
    "The Natural Vibrato mode: note centres are corrected while vibrato is kept and fully restored on long notes.",
    "Singers whose vibrato is part of their identity and must survive tuning.",
    "Each note's centre lands on pitch while vibrato rate and depth stay as sung.",
    "Vibrato is recognised between about 4 and 8 Hz and from about 10 cents depth; slower wobbles are treated as drift and corrected.",
    K_ANY_SCALE)
add("Preserved Portamento", NAT, "Natural",
    dict(stabilizer=80, shortNoteResponse=0, releasePreservation=80),
    "Lets slides between notes pass as sung and corrects only once the new note has settled.",
    "Vocals with long scoops, slides and portamento: soul, country, ballads.",
    "Glides keep their shape and timing; arrival notes are tuned gently.",
    "The high stabilizer switches notes later, so quick runs are under-corrected.",
    K_ANY)
add("Indie Folk Vocal", NAT, "Natural",
    dict(retune=90, retuneCurve="Exponential", strength=70, flex=22, humanize=45, naturalSustain=100, releasePreservation=100),
    "Light, loose correction that keeps cracks, fall-offs and imperfect sustains.",
    "Indie folk, acoustic and lo-fi singer-songwriter vocals.",
    "Sour notes are softened while the raw, unpolished character stays.",
    "Leaves audible pitch imperfections on purpose; not meant for polished productions.",
    K_ANY)
add("Jazz Ballad", NAT, "Natural",
    dict(quality="Ultra", retune=100, strength=65, flex=25, confidenceGate=30, stabilizer=70, humanize=50, naturalSustain=100, releasePreservation=90),
    "Very gentle correction that respects blue notes, bends and wide vibrato.",
    "Jazz ballads, standards and torch songs with expressive, chromatic phrasing.",
    "Only clearly sour note centres move; bluesy inflections and vibrato remain.",
    ULTRA + " Blue notes sung more than 25 cents away from a semitone are still pulled slightly.",
    "Any key (chromatic): a scale would remove the blue notes")
add("Classical Voice", NAT, "Natural",
    dict(quality="Ultra", retune=150, strength=70, flex=20, stabilizer=75, sustainThreshold=600, naturalSustain=100, pitchSustain=40, humanize=40, releasePreservation=90),
    "Barely-there correction for trained voices with wide operatic vibrato.",
    "Classical, operatic and art-song vocals.",
    "Long-note centres are steadied underneath the vibrato; vibrato extent, rate and phrasing are untouched.",
    ULTRA + " A very wide vibrato can make the first few hundred milliseconds of a note waver before it is recognised.",
    "Any key (chromatic); set Key and Scale for tonal repertoire")
add("Choir Part", NAT, "Natural",
    dict(retune=40, strength=95, flex=8, stabilizer=65, vibrato=60, naturalSustain=0, pitchSustain=60, humanize=10),
    "Accurate centres and a straighter tone so separately recorded choir parts blend.",
    "One singer per track recording choir, a cappella or harmony parts.",
    "Parts lock to pitch with 40 % less vibrato, so stacked chords sound cleaner.",
    "Monophonic only: a track with several singers at once cannot be tracked reliably.",
    "Any key (chromatic); set Key and Scale if the part has no chromatic passing notes")
add("Acoustic Live Performance", NAT, "Live",
    dict(retune=45, strength=85, flex=15, confidenceGate=40, stabilizer=55, micro=100, naturalSustain=50),
    "Natural, low-latency correction for singing on stage or while recording.",
    "Live acoustic sets, worship and singer-songwriter performances; monitoring while tracking.",
    "About 3 ms of latency with gentle, unobtrusive correction of off notes.",
    LIVE + " Instrument bleed into the vocal microphone can confuse tracking.",
    "Any key (chromatic); set Key and Scale before the show for in-key correction")

# ---------------------------------------------------------------- Pop & Contemporary -------------
add("Modern Pop", POP, "Modern",
    dict(quality="High", retune=-15, transition="Natural", vibrato=70, naturalSustain=40, pitchSustain=60),
    "Current pop tuning that lands every note on time with 15 ms of anticipation instead of lag.",
    "Contemporary pop lead vocals that should sound tight and finished.",
    "Precise, polished pitch without audible slewing into notes; vibrato slightly reduced, long notes centred.",
    HIGH,
    K_ANY_SNAP)
add("Tight Pop Lead", POP, "Modern",
    dict(retune=6, stabilizer=65, vibrato=50, micro=40, shortNoteResponse=70, pitchSustain=70),
    "Audibly tight pop tuning just short of the hard-tune effect.",
    "Up-tempo pop, dance-pop and electro-pop leads.",
    "Notes snap within a few milliseconds and steps between notes are clean, with some vibrato left.",
    "Quantized transitions turn slides into steps; for a natural result use Polished Pop Vocal.",
    K_ANY_SNAP)
add("Polished Pop Vocal", POP, "Studio",
    dict(retune=18, vibrato=90, micro=70, naturalSustain=30, pitchSustain=50, humanize=15, releasePreservation=60),
    "The standard commercial pop polish: accurate but still human.",
    "Pop and contemporary leads at any tempo.",
    "Notes settle quickly on pitch with natural vibrato and steady long notes.",
    "Melismas keep some of their wobble; a Short Notes preset tightens runs further.",
    K_ANY_SCALE)
add("Radio Vocal", POP, "Studio",
    dict(retune=14, flex=0, shortNoteResponse=50, sustainThreshold=300, vibrato=80, micro=55, naturalSustain=0, pitchSustain=90, releasePreservation=40),
    "Radio-ready consistency: every held note locked dead-centre, vibrato kept but controlled.",
    "Chart pop, adult contemporary and singles that need a finished, consistent lead.",
    "Rock-steady long notes from 300 ms on and quick, clean note starts.",
    "The strong sustain lock can make long notes sound static on slow ballads; lower Pitch Sustain there.",
    K_ANY_SCALE)
add("Contemporary Female Lead", POP, "Studio",
    dict(voice="Soprano", retune=16, flex=3, confidenceGate=30, shortNoteResponse=55, vibrato=90, pitchSustain=55),
    "Tight contemporary tuning with the pitch search set to 180-1300 Hz for high female leads.",
    "Female pop and R&B-pop leads that belt or flip high, up to about E6.",
    "Reliable tracking of high belts and head voice with polished, natural-sounding tuning.",
    "Notes below about F#3 fall outside the range: use Alto or Wide (Any Voice) for low female parts.",
    K_ANY_SCALE)
add("Contemporary Male Lead", POP, "Studio",
    dict(voice="Tenor", retune=16, flex=3, stabilizer=55, shortNoteResponse=55, vibrato=90, pitchSustain=55),
    "Tight contemporary tuning with the pitch search set to 90-600 Hz for male leads.",
    "Male pop and R&B-pop leads in chest and mixed voice.",
    "Polished, natural-sounding tuning with steady long notes and clean note starts.",
    "Falsetto above about D5 leaves the search range: use Falsetto / Head or Wide (Any Voice) for those parts.",
    K_ANY_SCALE)
add("Bright Pop", POP, "Modern",
    dict(retune=8, vibrato=65, pitchSustain=60, formantShift=100),
    "Tight pop tuning with a +100 cent formant lift for a brighter, younger sheen.",
    "Pop leads that sound dull or heavy in a bright mix.",
    "Quick, clean tuning and a lighter, more forward vowel colour at the same pitch.",
    "Only voiced sounds are formant-shifted; on already bright voices the lift can turn thin, so lower Formant Shift.",
    K_ANY_SNAP)
add("Smooth Pop", POP, "Studio",
    dict(retune=30, transition="Glide", transitionTime=90, micro=70),
    "Every note change becomes a silky 90 ms glide.",
    "Smooth, legato pop and soft-pop vocals.",
    "Seamless, uniform transitions between notes with gentle tuning in between.",
    "Glide replaces the singer's own transitions, so sharp, rhythmic note changes are softened too.",
    K_ANY)
add("Tight Background Vocals", POP, "Modern",
    dict(retune=4, stabilizer=75, vibrato=20, micro=25, naturalSustain=0, pitchSustain=100, releasePreservation=20),
    "Very tight, nearly straight-toned tuning so stacked background vocals lock into one sound.",
    "Background vocals, oohs and aahs, unison stacks.",
    "Clean, locked stacks with minimal vibrato and wobble.",
    "Too tight for lead vocals; several layers processed identically can sound synthetic, so vary the takes.",
    "Any key (chromatic); set Key and Scale for in-key stacks")
add("Layered Pop Vocals", POP, "Studio",
    dict(retune=15, stabilizer=60, vibrato=55, micro=60, naturalSustain=0, pitchSustain=70, releasePreservation=40),
    "Moderately tight tuning with reduced vibrato so doubled takes blend without sounding robotic.",
    "Lead doubles, octave layers and pop vocal stacks.",
    "Layers that sit together with matching centres but a human texture.",
    "Timing differences between layers are not corrected.",
    K_ANY)
add("Country Lead", POP, "Studio",
    dict(retune=25, flex=8, stabilizer=55, shortNoteResponse=10, naturalSustain=55, pitchSustain=60, releasePreservation=85),
    "Tight centres with the scoops, cries and fall-offs of country singing kept.",
    "Country, Americana and Nashville-style pop leads.",
    "Polished pitch on held notes while approaches from below and fall-offs stay natural.",
    "A scoop that ends flat is corrected only once the note settles, so it can be heard briefly.",
    K_ANY_SCALE)
add("K-Pop Precision", POP, "Modern",
    dict(quality="High", retune=-8, stabilizer=35, vibrato=45, micro=35, pitchSustain=80),
    "Very precise, agile tuning for dense idol-pop vocal lines and fast melodic hooks.",
    "K-pop and J-pop leads, sung-rap hooks and bright group vocals.",
    "Exact pitch on every syllable, clean quantized steps and controlled vibrato.",
    HIGH + " The agile stabilizer can flicker on very wide vibrato; raise Note Stabilizer if it does.",
    K_ANY_SNAP)
add("Latin Pop", POP, "Modern",
    dict(transition="Natural", stabilizer=40, vibrato=80, micro=60, shortNoteResponse=80, sustainThreshold=300, releasePreservation=50),
    "Tight modern tuning that still lets quick ornaments and melismas through.",
    "Latin pop, bachata-pop and urbano-pop sung leads.",
    "Polished centres with fast, natural note changes and lively ornaments.",
    "Ornaments pass because correction eases off during fast pitch movement, so a sloppy slide passes as well.",
    K_ANY_SCALE)
add("Musical Theatre", POP, "Natural Vibrato",
    dict(retune=35, flex=8, stabilizer=55, sustainThreshold=350, shortNoteResponse=50, pitchSustain=70, humanize=10, releasePreservation=70),
    "Clear, centred belts and diction-driven notes with the singer's vibrato intact.",
    "Musical theatre, cast recordings and Broadway-style pop.",
    "Belted long notes lock to pitch under natural vibrato; quick, lyric-driven notes are tuned cleanly.",
    "Spoken lines between sung phrases are corrected too; automate Mix or bypass for dialogue.",
    K_ANY_SCALE)
add("Pop Ballad", POP, "Studio",
    dict(retune=30, shortNoteResponse=30, sustainThreshold=650, naturalSustain=80, pitchSustain=40, humanize=45, releasePreservation=80),
    "Polished note starts and natural, breathing long notes for slow songs.",
    "Pop ballads and slow, emotional songs with long sustained notes.",
    "Clean tuning on the way into notes; long notes keep their natural movement and fade-outs.",
    "Notes shorter than 650 ms are treated as regular notes and corrected at the faster speed.",
    K_ANY_SCALE)
add("Stage Pop Live", POP, "Live",
    dict(retune=12, flex=0, confidenceGate=45, stabilizer=55, vibrato=80, micro=70, shortNoteResponse=50),
    "Tight, polished pop tuning at about 3 ms latency for stage and in-ear monitoring.",
    "Live pop shows and tracking sessions where the singer hears the tuned voice.",
    "Consistent, radio-like pitch with no audible delay.",
    LIVE + " Stage bleed can cause glitches: keep the microphone close.",
    "Any key (chromatic); set Key and Scale for each song for in-key snapping")
add("Harmony Stack", POP, "Studio",
    dict(scale="Major", retune=20, stabilizer=70, vibrato=40, micro=50, naturalSustain=0, pitchSustain=80),
    "In-key, steady harmony parts with reduced vibrato so chords blend.",
    "Stacked harmony lines (thirds, fifths, counter-melodies), one singer per track.",
    "Each harmony part locks to the song's scale, so stacked chords sound clean.",
    "Stored as C Major: set Key and Scale first, or harmony notes snap to the wrong degrees. Monophonic parts only.",
    "Set Key and Scale to the song (stored as C Major)")

# ---------------------------------------------------------------- Rap & Hip-Hop ------------------
add("Modern Rap", RAP, "Studio",
    dict(quality="Standard", voice="Rap / Spoken", retune=25, strength=70, flex=25, confidenceGate=40, stabilizer=40, shortNoteResponse=60, sustainThreshold=300),
    "Light pitch control that keeps rapped lines in key without making them sound sung.",
    "Contemporary rap verses with a melodic tone.",
    "Rapped syllables sit better with the beat while the speech-like contour stays.",
    "Rap pitch rarely sits on notes, so stronger settings make verses sound sung. Monophonic vocals only.",
    K_BEAT)
add("Tight Rap", RAP, "Modern",
    dict(voice="Rap / Spoken", retune=8, transition="Natural", stabilizer=50, shortNoteResponse=85, sustainThreshold=250),
    "Firm, fast correction that pins rapped syllables to the nearest notes.",
    "Melodic rap verses and hooks that should sound clearly tuned.",
    "Tight, in-key delivery with crisp syllable starts.",
    "Tuning is audible by design; not for laid-back or spoken-style verses.",
    K_BEAT)
add("Trap Vocal", RAP, "Hard Tune",
    dict(voice="Rap / Spoken", confidenceGate=30, stabilizer=55, sustainThreshold=250),
    "The hard-tuned trap sound: instant snaps on every syllable, set up for rap range and quick flows.",
    "Trap verses and hooks sung or half-sung over 808s.",
    "Robotic, stepped pitch with clean jumps on fast triplet flows.",
    "In chromatic mode a voice sitting between notes snaps to out-of-key semitones; set Key and Scale for the classic sound.",
    "Set Key and Scale to the beat for the classic effect (chromatic works)")
add("Melodic Rap", RAP, "Modern",
    dict(voice="Tenor", retune=5, transition="Natural", stabilizer=50, vibrato=40, micro=40, shortNoteResponse=80, naturalSustain=30, pitchSustain=80),
    "Glossy, almost hard-tuned sound for half-sung rap, with smooth slides kept.",
    "Melodic rap, sung-rap hooks and emo-trap verses.",
    "Clearly tuned notes that still slide naturally between pitches.",
    "Natural transitions let off-key slides through; choose Auto-Tuned Rap for hard steps.",
    "Set Key and Scale to the beat for in-key notes (chromatic works)")
add("Aggressive Rap", RAP, "Studio",
    dict(quality="Standard", voice="Rap / Spoken", retune=40, strength=50, flex=30, confidenceGate=55, stabilizer=60, shortNoteResponse=50, micro=100, naturalSustain=0, pitchSustain=0, humanize=0),
    "Minimal, glitch-safe pitch control for shouted, high-energy delivery.",
    "Aggressive rap, grime and hype verses with shouts and a harsh tone.",
    "Pitched shouts are steadied slightly; harsh, noisy syllables are left alone.",
    "Rough or distorted syllables have low pitch confidence and stay uncorrected by design.",
    K_ANY)
add("Auto-Tuned Rap", RAP, "Hard Tune",
    dict(scale="Natural Minor", confidenceGate=25, stabilizer=75),
    "The classic auto-tune effect for rap hooks: hard snaps to the notes of a minor key.",
    "Sung rap hooks and melodic verses over minor-key beats.",
    "Unmistakable stepped auto-tune character locked to the beat's scale.",
    "Stored as C Natural Minor: set Key (and Scale, if the beat is major) or notes snap to the wrong pitches.",
    "Set Key and Scale to the beat (stored as C Natural Minor)")
add("Robotic Rap", RAP, "Robot",
    dict(voice="Rap / Spoken", scale="Custom", confidenceGate=20, **only_notes("C", "G")),
    "Snaps every syllable to just two notes, root and fifth, for a flat, machine-like flow.",
    "Rap verses and ad-libs that should sound robotic.",
    "A two-note, monotone robot delivery with hard steps.",
    "Custom notes are absolute pitch classes (C and G): click the keyboard to move them. Shifts of up to about 4 semitones colour the voice more than normal tuning.",
    "Custom notes C and G: re-click the keyboard to use the beat's root and fifth")
add("Deep Rap", RAP, "Studio",
    dict(quality="Standard", voice="Bass", retune=30, strength=70, flex=25, confidenceGate=50, stabilizer=55, shortNoteResponse=60, sustainThreshold=300, micro=100, releasePreservation=80),
    "Light rap tuning with the pitch search set to 55-350 Hz for very low voices.",
    "Deep, low-register rap vocals.",
    "Fewer octave errors and steadier tracking on low, gravelly delivery.",
    "Notes above about F4 (350 Hz) fall outside the range; use Modern Rap for higher hooks.",
    K_BEAT)
add("High Rap", RAP, "Studio",
    dict(quality="Standard", voice="Alto", retune=20, strength=80, flex=20, stabilizer=45, shortNoteResponse=70, sustainThreshold=280),
    "Rap tuning with the pitch search set to 130-850 Hz for high, bright voices.",
    "High-pitched rap vocals and female rap verses.",
    "Reliable tracking of high delivery without octave drops.",
    "Notes below about C3 (130 Hz) fall outside the range; low ad-libs need Modern Rap or Deep Rap.",
    K_BEAT)
add("Vocal Doubles", RAP, "Modern",
    dict(voice="Rap / Spoken", transition="Natural", stabilizer=55, vibrato=40, micro=40, shortNoteResponse=80, naturalSustain=0, pitchSustain=80, releasePreservation=20),
    "Tighter-than-lead tuning so rap doubles and stacks match the main take.",
    "Rap double tracks, stacked hook vocals and emphasis doubles.",
    "Doubles with matching pitch centres that thicken the lead without pitch smear.",
    "Timing differences are not corrected; align the doubles first.",
    "Any key (chromatic); use the same Key and Scale as the lead")
add("Drill Vocal", RAP, "Studio",
    dict(quality="Standard", voice="Rap / Spoken", retune=15, strength=85, flex=15, transition="Glide", transitionTime=120, stabilizer=60, shortNoteResponse=60, vibrato=80),
    "Gliding pitch between notes for the sliding melodies of drill.",
    "UK and NY drill verses and melodic drill hooks.",
    "Notes connect with 120 ms slides that echo the 808 glides, with firm tuning in between.",
    "The glide applies to every note change, including quick syllables; shorten Transition Time for fast flows.",
    "Set Key and Scale to the beat for in-key slides (chromatic works)")
add("Emo Rap", RAP, "Modern",
    dict(quality="High", retune=-10, transition="Natural", vibrato=70, naturalSustain=60, releasePreservation=70),
    "Tight, emotional tuning that keeps vibrato and voice breaks on long notes.",
    "Emo rap and melodic trap with sung, emotional hooks.",
    "Notes land exactly on time (10 ms anticipation) while held notes keep their vibrato and cracks.",
    HIGH + " Record with Live Rap Tracking and switch to this preset for the mix.",
    "Set Key and Scale to the beat for in-key notes (chromatic works)")
add("Reggaeton", RAP, "Modern",
    dict(voice="Tenor", retune=3, vibrato=30, micro=30, shortNoteResponse=100, sustainThreshold=300),
    "Fast, glossy auto-tune for reggaeton and urbano vocals, just short of fully robotic.",
    "Reggaeton, dembow and Latin trap sung verses and hooks.",
    "Tight, stepped pitch with a little vibrato left on held notes.",
    "In chromatic mode a note sung far off can snap to an out-of-key semitone; set Key and Scale.",
    K_ANY_SNAP)
add("Afrobeats", RAP, "Modern",
    dict(voice="Tenor", retune=15, transition="Glide", transitionTime=50, stabilizer=50, vibrato=70, micro=60, shortNoteResponse=50),
    "Smooth, glossy auto-tune with short glides for laid-back melodic vocals.",
    "Afrobeats, afro-pop and amapiano sung vocals.",
    "Notes melt into each other through 50 ms glides with polished, relaxed tuning.",
    "Glides apply to every note change; very percussive syllabic lines may sound smeared.",
    K_ANY_SCALE)
add("Rap Ad-libs", RAP, "Hard Tune",
    dict(confidenceGate=25, stabilizer=60, formantShift=120),
    "Hard-tuned, slightly brightened ad-libs that stand apart from the lead.",
    "Rap ad-libs, yelps and hype vocals on their own track.",
    "Snappy, tuned ad-libs with a lighter colour that separates them from the main vocal.",
    "Shouted or unpitched ad-libs have no stable pitch and pass mostly uncorrected.",
    "Set Key and Scale to the beat for in-key snaps (chromatic works)")
add("Live Rap Tracking", RAP, "Live",
    dict(voice="Rap / Spoken", retune=10, confidenceGate=40, stabilizer=45, vibrato=80, micro=70, shortNoteResponse=70),
    "Low-latency rap tuning for recording with the effect in the headphones.",
    "Rap and melodic rap tracking sessions; live rap performances.",
    "About 3 ms of latency with tight syllables the artist can perform against.",
    LIVE + " Re-process with a mixing preset afterwards for the best quality.",
    "Set Key and Scale to the beat before recording (chromatic works)")

# ---------------------------------------------------------------- R&B & Soul ---------------------
add("Smooth R&B", RNB, "Studio",
    dict(retune=28, stabilizer=35, shortNoteResponse=50, naturalSustain=60, humanize=20, releasePreservation=60),
    "Silky R&B tuning that follows runs and keeps vibrato on held notes.",
    "R&B leads with melismas, slides and smooth sustained notes.",
    "Polished, in-tune runs and warm, natural long notes.",
    "The fastest runs are only partly corrected; use Rapid Runs for maximum precision.",
    K_ANY_RUNS)
add("Modern R&B", RNB, "Modern",
    dict(quality="High", retune=12, transition="Natural", stabilizer=35, vibrato=80, micro=60, shortNoteResponse=80, naturalSustain=70, pitchSustain=40, releasePreservation=60),
    "Contemporary R&B polish: runs snap into place quickly, held notes stay airy and natural.",
    "Modern R&B and alt-R&B leads with fast runs and breathy sustains.",
    "Tight, glossy runs with natural vibrato and breath on long notes.",
    "The fast note response can make small, deliberate bends sound corrected; raise Flex Tune to keep them.",
    K_ANY_RUNS)
add("Soul Lead", RNB, "Natural",
    dict(retune=50, strength=85, confidenceGate=45, stabilizer=55, naturalSustain=80, releasePreservation=85),
    "Supportive correction for powerful, gritty soul singing with big vibrato.",
    "Soul, blues-soul and retro-soul lead vocals.",
    "Held notes are centred gently; grit, bends and vibrato remain.",
    "Very raspy notes have low pitch confidence and are left uncorrected.",
    "Any key (chromatic): blue notes need it")
add("Soft R&B", RNB, "Natural",
    dict(retune=35, strength=95, flex=8, confidenceGate=22, stabilizer=45, shortNoteResponse=40, naturalSustain=70, humanize=20, releasePreservation=85),
    "Gentle but precise tuning for breathy, intimate R&B with soft runs.",
    "Soft R&B, bedroom R&B and airy, falsetto-heavy leads.",
    "In-tune soft runs and breathy notes without a processed edge.",
    "The low confidence gate lets noisy frames be corrected; raise it if breaths chirp.",
    K_ANY_RUNS)
add("Expressive Soul", RNB, "Natural Vibrato",
    dict(quality="Ultra", retune=70, strength=75, flex=20, confidenceGate=45, stabilizer=50, pitchSustain=30, humanize=40, releasePreservation=90),
    "Maximum-quality, light-touch correction for big, expressive soul performances.",
    "Gospel-soul and powerhouse soul vocals with growls, bends and wide vibrato.",
    "Only clearly off centres are moved; every bend, growl and vibrato survives.",
    ULTRA,
    "Any key (chromatic): blue notes need it")
add("Melodic R&B", RNB, "Studio",
    dict(retune=20, stabilizer=40, shortNoteResponse=85, sustainThreshold=350, vibrato=90, micro=70, naturalSustain=85, humanize=35, releasePreservation=70),
    "Snappy, precise runs and natural, breathing sustains for melodic R&B hooks.",
    "Melodic R&B leads and sung hooks that mix quick runs with long notes.",
    "Runs and note starts lock quickly; long notes relax into natural vibrato.",
    "Notes shorter than 350 ms get the fast treatment, so slow bends inside them are corrected.",
    K_ANY_RUNS)
add("Slow Vibrato", RNB, "Natural Vibrato",
    dict(vibrato=20, naturalSustain=0, vibDepth=35, vibRate=4.6, vibDelay=400, vibAttack=600, vibVariation=25),
    "Replaces most of the singer's vibrato with a slow, wide, lazy vibrato on held notes.",
    "R&B and neo-soul long notes that should sway slowly.",
    "A relaxed 4.6 Hz vibrato blooms after 400 ms on sustained notes; short notes stay straight.",
    "The added vibrato moves pitch only; voices with a strong natural vibrato keep a faint second movement.",
    K_ANY)
add("Natural Runs", RNB, "Natural",
    dict(flex=20, stabilizer=25, shortNoteResponse=0),
    "Lets runs and melismas flow as sung while keeping held notes in tune.",
    "R&B, gospel and pop vocals with frequent runs.",
    "Runs keep their natural shape and timing; only notes held long enough are corrected.",
    "Off notes inside fast runs are mostly left as sung; use Rapid Runs to tighten them.",
    "Any key (chromatic); set Key and Scale for in-key landings")
add("Gospel Runs", RNB, "Studio",
    dict(quality="Ultra", retune=15, flex=8, stabilizer=30, shortNoteResponse=80, naturalSustain=80, pitchSustain=60, releasePreservation=80),
    "Tightens big, wide-range gospel runs and centres the belted notes they land on.",
    "Gospel, worship and soul leads with long melismatic runs.",
    "Runs land cleaner without losing speed; belted landing notes are centred under natural vibrato.",
    ULTRA + " Deliberate blue-note bends inside runs may be straightened.",
    K_ANY_RUNS)
add("Worship Live Lead", RNB, "Live",
    dict(retune=25, confidenceGate=50, stabilizer=60, naturalSustain=60),
    "Supportive, natural low-latency correction for leading worship and gospel live.",
    "Worship leaders and gospel soloists on stage or through church sound systems.",
    "About 3 ms of latency; off notes are guided in while vibrato and runs stay natural.",
    LIVE + " Choir and band bleed into the microphone can confuse tracking.",
    "Any key (chromatic); set Key and Scale for each song")
add("Falsetto Hooks", RNB, "Studio",
    dict(voice="Falsetto / Head", retune=15, confidenceGate=22, stabilizer=45, shortNoteResponse=60, naturalSustain=50, releasePreservation=75),
    "Polished tuning for airy falsetto hooks, with the pitch search set to 200-1400 Hz.",
    "R&B and pop falsetto hooks, ad-libs and head-voice runs.",
    "Breathy falsetto notes are tracked reliably and tuned cleanly without octave drops.",
    "Chest-voice notes below about G3 (200 Hz) fall outside the range; use a separate preset for them.",
    K_ANY_RUNS)

# ---------------------------------------------------------------- Rock & Alternative -------------
add("Rock Lead", ROCK, "Studio",
    dict(retune=30, flex=10, confidenceGate=50, stabilizer=65, shortNoteResponse=15, naturalSustain=50, pitchSustain=50, releasePreservation=60),
    "Firm but natural tuning for rock lead vocals, with grit-safe pitch tracking.",
    "Rock and pop-rock lead vocals, clean to moderately gritty.",
    "Held notes centred; scoops and end-of-note vibrato kept; rough syllables left alone.",
    "Heavily distorted or screamed notes have low pitch confidence and stay uncorrected.",
    K_ANY_SCALE)
add("Aggressive Rock", ROCK, "Studio",
    dict(quality="Standard", retune=15, confidenceGate=55, stabilizer=70, shortNoteResponse=60, vibrato=80, pitchSustain=60),
    "Fast, firm correction on the pitched parts of an aggressive, shouted rock vocal.",
    "Hard-hitting rock and punk vocals with shouted lines.",
    "Tight centres on sung notes; shouts and noise bursts pass untouched.",
    "The high confidence gate skips raspy notes; lower it on cleaner voices to correct more.",
    K_ANY)
add("Alternative Vocal", ROCK, "Natural",
    dict(retune=50, strength=100, flex=30, flexKnee=5, confidenceGate=45, naturalSustain=70, releasePreservation=80),
    "Keeps the slightly-off character of alternative singing and fixes only real misses.",
    "Alternative, indie rock and shoegaze-style vocals.",
    "Anything within 30 cents of the note stays as sung; notes beyond that are corrected fully.",
    "Hard-edged tolerance: a note drifting across the 30-cent edge starts being corrected quite suddenly.",
    K_ANY)
add("High Energy Vocal", ROCK, "Modern",
    dict(retune=10, transition="Natural", confidenceGate=50, stabilizer=55, vibrato=80, micro=70, shortNoteResponse=80, pitchSustain=70),
    "Tight, fast tuning that keeps up with energetic, up-tempo singing.",
    "Pop-rock, power-pop and pop-punk choruses.",
    "Quick, confident pitch on every syllable with clean note starts.",
    "Fast correction straightens slow bends into notes; choose Rock Lead to keep them.",
    K_ANY_SCALE)
add("Gritty Vocal", ROCK, "Natural",
    dict(retune=40, strength=90, flex=10, confidenceGate=60, stabilizer=75, humanize=0),
    "Pitch correction that steers around rasp and distortion instead of glitching on it.",
    "Raspy, gravelly or distorted voices: blues-rock, southern rock, grunge.",
    "Clean parts of notes are centred; rough, noisy parts keep their natural pitch.",
    "The more distorted the voice, the less is corrected; screamed notes are skipped entirely.",
    K_ANY)
add("Hard Rock", ROCK, "Studio",
    dict(quality="Standard", retune=20, confidenceGate=50, stabilizer=65, shortNoteResponse=50, sustainThreshold=350, naturalSustain=60, pitchSustain=80),
    "Locks belted, high sustained notes while leaving screams and grit alone.",
    "Hard rock and arena rock leads with high belts and long held notes.",
    "Big sustained notes stay centred with their vibrato; rough passages pass untouched.",
    "With the wide search range, screams far above the normal range can be tracked an octave off; narrow Voice if that happens.",
    K_ANY_SCALE)
add("Metal Lead", ROCK, "Studio",
    dict(retune=25, confidenceGate=55, stabilizer=70, sustainThreshold=450, naturalSustain=100, pitchSustain=60),
    "Precise centres and fully preserved operatic vibrato for clean metal vocals; growls are skipped.",
    "Power, symphonic and progressive metal clean leads.",
    "High sustained notes lock under full vibrato; harsh vocals pass without artefacts.",
    "Fry screams and growls are excluded by the confidence gate, so they are never corrected.",
    K_ANY_SCALE)
add("Tight Metal", ROCK, "Modern",
    dict(retune=6, transition="Natural", confidenceGate=55, stabilizer=70, shortNoteResponse=90, vibrato=40, micro=40, naturalSustain=0, pitchSustain=100),
    "Very tight modern metal clean vocals with screams excluded from correction.",
    "Metalcore and modern metal clean choruses, often stacked.",
    "Locked, polished choruses that cut through down-tuned guitars.",
    "Audible as tuning by design; harsh vocals on the same track are skipped, not processed.",
    K_ANY_SNAP)
add("Vintage Rock", ROCK, "Natural",
    dict(quality="Standard", retune=120, retuneCurve="Exponential", strength=60, flex=25, humanize=50),
    "Minimal correction that keeps the loose, human pitch of classic rock records.",
    "Retro, classic and garage rock vocals.",
    "Only the sourest notes are softened; the performance still sounds untuned.",
    "Leaves plenty of natural pitch variation; not for modern, polished productions.",
    K_ANY)
add("Live Rock Stage", ROCK, "Live",
    dict(voice="Tenor", retune=15, confidenceGate=60, stabilizer=70, micro=100),
    "Low-latency, bleed-tolerant tuning for loud rock stages.",
    "Live rock and pop-rock vocals with loud amps and drums near the microphone.",
    "About 3 ms of latency; sung notes are tightened while bleed and screams are ignored.",
    LIVE + " The 90-600 Hz search range resists bleed but misses notes above D5; loud bleed still lowers reliability.",
    "Any key (chromatic); set Key and Scale for each song")
add("Shoegaze Haze", ROCK, "Hard Tune",
    dict(stabilizer=60, mix=50),
    "Blends a hard-tuned copy 50/50 with the original voice for a shimmering, doubled haze.",
    "Shoegaze, dream pop and alternative vocals meant to sit inside the guitars.",
    "A thick, slightly phasey double without a second take.",
    "The shimmer comes from phasing between the two voices; on notes sung perfectly in tune it almost disappears.",
    K_ANY)
add("Power Ballad", ROCK, "Studio",
    dict(retune=30, confidenceGate=45, sustainThreshold=500, naturalSustain=80, pitchSustain=70, releasePreservation=75),
    "Big, centred sustains with natural vibrato for rock and power ballads.",
    "Rock ballads and anthems with long belted notes.",
    "Long notes lock to pitch while keeping their vibrato and natural fade-outs.",
    "Notes shorter than 500 ms get no sustain lock; quick passages are corrected like Rock Lead.",
    K_ANY_SCALE)

# ---------------------------------------------------------------- Electronic ---------------------
add("EDM Lead", ELEC, "Modern",
    dict(retune=3, stabilizer=70, vibrato=30, micro=30, sustainThreshold=300, naturalSustain=0, pitchSustain=100, releasePreservation=10, formantShift=80),
    "Very tight, bright lead vocal that holds dead-centre through long notes into the drop.",
    "EDM, big-room and festival toplines.",
    "Glossy, locked pitch with a slightly brighter tone that cuts through synths.",
    "Clearly processed by design; expressive slides are flattened into steps.",
    "Set Key and Scale to the track for in-key snapping (chromatic works)")
add("Dance Vocal", ELEC, "Studio",
    dict(retune=15, stabilizer=55, shortNoteResponse=60, naturalSustain=60, pitchSustain=70),
    "Tight but soulful tuning for big dance vocals, with vibrato kept on the long notes.",
    "House, disco and dance-pop vocals with powerful held notes.",
    "Confident, polished pitch on hooks and natural vibrato on sustained notes.",
    HIGH,
    K_ANY_SCALE)
add("Future Pop", ELEC, "Modern",
    dict(quality="High", retune=-40, transition="Natural", vibrato=30, micro=30, naturalSustain=0, pitchSustain=100, formantShift=60),
    "Glassy, frictionless tuning with 40 ms anticipated transitions and a light formant lift.",
    "Future bass, future pop and melodic electronic toplines.",
    "Notes flow into each other ahead of time, with locked, polished centres.",
    HIGH + " Anticipation smooths every note change, including deliberate stabs.",
    "Set Key and Scale to the track for in-key notes (chromatic works)")
add("Synth Vocal", ELEC, "Electronic",
    dict(transition="Glide", transitionTime=40, vibDepth=0, vibShape="Sine", formantShift=150),
    "Turns the voice into a monophonic synth lead: hard pitch, 40 ms portamento, no vibrato.",
    "Electronic, synth-pop and electro vocals that should behave like an instrument.",
    "Perfectly steady notes joined by short, smooth glides and a brighter colour.",
    "Natural vibrato and micro-variation are removed completely; the voice sounds synthetic by design.",
    "Set Key and Scale to the track (chromatic works)")
add("Robotic Electronic", ELEC, "Robot",
    dict(transition="Steps", transitionTime=30, confidenceGate=15, stabilizer=95, formantShift=-150),
    "A dark, machine-like voice with instant pitch and a quick staircase between notes.",
    "Electro, techno and industrial vocals or spoken lines.",
    "Completely flat notes, stepped transitions and a darker, metallic colour.",
    "The low confidence gate keeps the effect continuous but can produce artefacts on noisy or breathy syllables.",
    "Any key (chromatic); set Key and Scale for in-key steps")
add("Extreme Quantization", ELEC, "Hard Tune",
    dict(scale="Major Pentatonic", confidenceGate=10, stabilizer=100),
    "Hard snapping to only five notes per octave for exaggerated, stair-stepped melodies.",
    "Electronic and experimental vocals where the effect is the point.",
    "Melodies collapse onto pentatonic notes with big, abrupt jumps.",
    "Stored as C Major Pentatonic: set Key to the track. Notes can land up to about 2 semitones away from what was sung.",
    "Set Key to the track's root (stored as C Major Pentatonic)")
add("Hard Tuning", ELEC, "Hard Tune", dict(),
    "The Hard Tune mode: zero retune time, quantized steps and no vibrato.",
    "Any vocal meant to carry the unmistakable hard-tuned sound.",
    "Instant, stepped pitch changes and perfectly flat notes.",
    "Every slip becomes a clearly audible wrong note in chromatic mode; set Key and Scale.",
    "Set Key and Scale to the song for the classic sound (chromatic works)")
add("Formant Shifted", ELEC, "Electronic",
    dict(transition="Quantize", vibDepth=0, vibShape="Sine", formantShift=500),
    "Hard-tuned vocal with a +500 cent formant shift: same notes, a much smaller, cartoon-bright voice.",
    "Electronic, hyperpop and dance vocal hooks and chops.",
    "A tiny, bright, stylised voice locked to the notes.",
    "Shifts this large blur vowel identity; consonants keep their original colour.",
    "Set Key and Scale to the track (chromatic works)")
add("Synthetic Lead", ELEC, "Electronic", dict(),
    "The Electronic mode: hard pitch, staircase transitions, a square-wave trill vibrato and a +200 cent formant lift.",
    "Synth-pop, electro and experimental vocal leads.",
    "A buzzy, unmistakably synthetic lead with stepped glides and a pulsing square vibrato.",
    "The square vibrato is clearly audible on every held note; set Vibrato Depth to 0 to remove it.",
    "Set Key and Scale to the track for in-key steps (chromatic works)")
add("Hyperpop", ELEC, "Hard Tune",
    dict(transition="Steps", transitionTime=25, confidenceGate=15, formantShift=350),
    "Hard tune with a +350 cent formant lift and glitchy 25 ms note staircases.",
    "Hyperpop, digicore and glitch-pop vocals.",
    "A bright, cartoonish, hyper-processed voice with stuttering note changes.",
    "Extreme by design: artefacts on breaths and noisy syllables are part of the sound.",
    "Set Key and Scale to the track (chromatic works)")
add("Trance Vocal", ELEC, "Studio",
    dict(retune=10, flex=0, vibrato=40, micro=50, sustainThreshold=300, naturalSustain=0, pitchSustain=100, releasePreservation=90),
    "Ethereal, straight-toned long notes with soft, natural fade-outs.",
    "Trance, progressive and melodic house vocals with long sustained lines.",
    "Perfectly centred, calm sustains with reduced vibrato and untouched note tails.",
    "Reduced vibrato can sound sterile on a dry vocal; it is meant to sit in reverb.",
    "Set Key and Scale to the track for in-key correction (chromatic works)")
add("Anticipated Hard Tune", ELEC, "Hard Tune",
    dict(quality="High", retune=-8),
    "Hard tune whose steps ramp over 8 ms and land exactly on the note change, with no lag.",
    "Hard-tuned leads that should sound tight but less clicky.",
    "The hard-tune character with smoother, perfectly timed note changes.",
    HIGH + " Use Hard Tuning or Live Hard Tune for tracking.",
    "Set Key and Scale to the song for the classic sound (chromatic works)")
add("Live Hard Tune", ELEC, "Hard Tune",
    dict(quality="Live", confidenceGate=30, stabilizer=75),
    "The hard-tune effect at about 3 ms latency for stage and for recording with the effect on.",
    "Live hard-tune performances and tracking sessions where the artist hears the effect.",
    "Instant, stepped pitch with no perceptible delay.",
    LIVE + " Microphone bleed can trigger wrong notes: keep the microphone close.",
    "Set Key and Scale for each song before the show (chromatic works)")
add("Classic Effect", ELEC, "Classic", dict(),
    "The Classic mode: a 5 ms exponential slew into quantized notes with a little vibrato left.",
    "Pop and dance vocals that want the first-generation pitch-effect sound.",
    "Distinctive warbly steps with slightly softer edges than zero retune.",
    "The leftover vibrato can warble between notes when the voice sits near a semitone boundary; set Key and Scale.",
    "Set Key and Scale to the song (chromatic works)")
add("Electro Staircase", ELEC, "Electronic",
    dict(transitionTime=250, vibDepth=0, vibShape="Sine", formantShift=0),
    "Every note change climbs or falls through each semitone in between over 250 ms.",
    "Electro, synthwave and experimental vocal hooks with wide intervals.",
    "Audible pitch staircases connecting the notes, like a stepped synth glide.",
    "Only intervals of two semitones or more produce audible steps; notes shorter than the staircase are smeared.",
    "Any key (chromatic steps); with a Key and Scale it climbs through scale notes")
add("Lo-fi Chill Vocal", ELEC, "Natural",
    dict(quality="Standard", formantShift=-100, vibDepth=12, vibRate=1.2, vibDelay=0, vibAttack=0, vibVariation=60),
    "Gentle tuning plus a slow, uneven tape-wow pitch drift and a darker colour.",
    "Lo-fi hip-hop, chillhop and bedroom-pop vocals.",
    "A relaxed, slightly wobbly, warm vocal that sounds like it came off an old tape.",
    "The wow is a synthetic pitch drift that restarts with each phrase; it does not add tape noise or saturation.",
    K_ANY)
add("MIDI Robot Lead", ELEC, "Robot",
    dict(midiMode="Target (Octave)", confidenceGate=10, formantShift=-100),
    "A robotic, vocoder-like lead that sings exactly the MIDI notes you play.",
    "Electronic leads, robot hooks and talk-box-style lines driven from a keyboard.",
    "Flat, machine-like notes that follow the MIDI melody, octave included.",
    "Needs MIDI routed to the plug-in; without held notes it falls back to Key and Scale. This is pitch shifting, not a vocoder: the voice's own timbre remains.",
    K_MIDI)
add("Ambient Vocal Pad", ELEC, "Studio",
    dict(retune=40, transition="Glide", transitionTime=300, vibrato=0, micro=0, naturalSustain=0, pitchSustain=100, formantShift=-100, releasePreservation=100),
    "Frozen, motionless notes joined by slow 300 ms glides, for pad-like vocal textures.",
    "Ambient, cinematic and downtempo vocal beds and long held vowels.",
    "Perfectly still pitch, slow swells between notes and a darker, softer colour.",
    "Vibrato and wobble are removed entirely, which sounds unnatural on an exposed lead.",
    K_ANY)

# ---------------------------------------------------------------- Long Notes & Vibrato -----------
add("Sustained Natural", LONG, "Natural",
    dict(sustainThreshold=600, naturalSustain=100, pitchSustain=20, humanize=40, releasePreservation=85),
    "Long notes keep all their natural movement; only their centre is guided gently.",
    "Vocals with many long notes that sound lifeless when tuned.",
    "Held notes breathe with vibrato and micro-variation while staying close to pitch.",
    "Drift inside long notes is corrected only slowly, because humanize slows the response on sustains.",
    K_ANY)
add("Long Note Stabilizer", LONG, "Natural",
    dict(sustainThreshold=450, pitchSustain=75, humanize=0),
    "Locks the centre of long notes to the target while leaving vibrato alone.",
    "Sustained notes that drift flat or sharp as the singer runs out of breath.",
    "Drift-free held notes with untouched vibrato; shorter notes keep the Natural mode response.",
    "A wobble slower than about 4 Hz is treated as drift and flattened.",
    K_ANY)
add("Controlled Vibrato", LONG, "Studio",
    dict(sustainThreshold=350, vibrato=70, micro=70, naturalSustain=0, pitchSustain=60),
    "Trims vibrato depth by 30 % and steadies the centre so long notes sound controlled.",
    "Singers whose vibrato is slightly too wide or wobbly for the style.",
    "A tamer vibrato around a stable centre.",
    "Depth is scaled, not regularised: an irregular vibrato stays irregular, only smaller.",
    K_ANY)
add("Deep Vibrato", LONG, "Natural Vibrato",
    dict(vibrato=0, naturalSustain=0, pitchSustain=80, vibDepth=70, vibRate=5.6, vibDelay=350, vibAttack=500, vibVariation=25),
    "Replaces the natural vibrato with a deep, operatic 70-cent vibrato that blooms on held notes.",
    "Straight-toned or shallow-vibrato voices that need a big, classical vibrato.",
    "Sustained notes develop a wide, regular vibrato after 350 ms; short notes stay straight.",
    "The synthetic vibrato moves pitch only: the loudness and timbre pulsing of a real vibrato is not created.",
    K_ANY)
add("Vibrato Reduction", LONG, "Studio",
    dict(vibrato=35, micro=75, naturalSustain=0),
    "Removes about two thirds of the natural vibrato for a straighter tone.",
    "Vocals whose vibrato clashes with a modern, straight-toned style or with stacked parts.",
    "Much flatter sustained notes, with the note shapes otherwise intact.",
    "Vibrato is recognised from about 10 cents depth; shallower wobble counts as the fine fluctuation of the voice.",
    K_ANY)
add("Vibrato Enhancement", LONG, "Natural Vibrato",
    dict(vibrato=160, naturalSustain=0),
    "Exaggerates the singer's own vibrato by 60 %, keeping its natural rate and shape.",
    "Voices with a pleasant but shallow vibrato.",
    "A fuller, more noticeable vibrato that still sounds like the singer.",
    "Only existing vibrato is enhanced: straight tones stay straight (use Deep Vibrato for those).",
    K_ANY)
add("Stable Long Notes", LONG, "Studio",
    dict(retune=18, sustainThreshold=300, micro=40, naturalSustain=0, pitchSustain=100, humanize=0),
    "Long notes locked dead-centre with the fine wobble removed and the vibrato kept.",
    "Modern pop, gospel and musical theatre sustains that must be rock-solid.",
    "Perfectly steady held notes from 300 ms on, with the singer's vibrato still present.",
    "Removing fine fluctuation from long notes can sound slightly synthetic on exposed, dry vocals.",
    K_ANY)
add("Expressive Sustains", LONG, "Studio",
    dict(retune=20, shortNoteResponse=60, naturalSustain=100, pitchSustain=0, humanize=80, releasePreservation=100),
    "Accurate note starts and free, natural long notes with untouched fade-outs.",
    "Emotional performances where held notes swell, drift and fade on purpose.",
    "Clean entries into notes; sustains keep their natural movement and endings.",
    "Deliberate drifts on long notes stay largely uncorrected: humanize slows the response on sustains by up to about 7 times.",
    K_ANY)
add("Straight Tone Sustains", LONG, "Studio",
    dict(sustainThreshold=300, vibrato=0, micro=30, naturalSustain=0, pitchSustain=100, humanize=0),
    "Completely straight, vibrato-free long notes for a pure, blended tone.",
    "Choral, early-music, a cappella and ambient vocals that need a straight tone.",
    "Vibrato and wobble removed; held notes perfectly steady.",
    "Removing all vibrato from a singer who relies on it heavily can sound unnatural.",
    K_ANY)
add("Late Vibrato Bloom", LONG, "Natural Vibrato",
    dict(vibrato=50, naturalSustain=0, vibDepth=40, vibRate=5.8, vibDelay=700, vibAttack=800, vibVariation=20),
    "Starts long notes nearly straight and lets a 40-cent vibrato bloom only after 700 ms.",
    "Ballad and musical-theatre sustains that should open into vibrato late.",
    "The classic straight-then-vibrato shape on held notes, regardless of how they were sung.",
    "The natural vibrato is only halved, so a singer with a strong vibrato will not start fully straight.",
    K_ANY)
add("Hard Attack, Natural Sustain", LONG, "Hard Tune",
    dict(sustainThreshold=350, naturalSustain=100, stabilizer=65),
    "Hard-tuned note starts that relax into the singer's natural vibrato on long notes.",
    "Melodic rap, pop and R&B hooks mixing quick notes with long held ones.",
    "Snappy, effected onsets and short notes; sustained notes regain their vibrato after 350 ms.",
    "Notes shorter than 350 ms never reach the natural phase and stay fully hard-tuned.",
    "Set Key and Scale to the song (chromatic works)")
add("Natural Note Endings", LONG, "Studio",
    dict(retune=25, naturalSustain=60, humanize=20, releasePreservation=100),
    "Studio tuning that lets every note end exactly as sung: falls, sighs and tails included.",
    "Vocals whose note endings sound unnaturally pinned to pitch after tuning.",
    "Correction fades out over the last 80 ms of each note, which the 100 ms lookahead sees coming.",
    "Pitch drops at the ends of notes are kept even when they were not intended.",
    K_ANY_SCALE)
add("Subtle Vibrato Add", LONG, "Studio",
    dict(naturalSustain=0, vibDepth=18, vibRate=6.0, vibDelay=450, vibAttack=400, vibVariation=30),
    "Adds a faint 18-cent vibrato late in long notes that are sung straight.",
    "Straight-toned pop singers whose long notes feel too static.",
    "A hint of movement towards the end of held notes without changing the performance.",
    "The added vibrato moves pitch only; where the singer already has a deeper vibrato nothing changes.",
    K_ANY)

# ---------------------------------------------------------------- Short Notes & Fast Phrases -----
add("Fast Melisma", SHORT, "Studio",
    dict(retune=15, stabilizer=25, shortNoteResponse=70),
    "Tunes melismatic passages note by note without smearing them.",
    "Melismas on a single syllable in pop, R&B and gospel.",
    "Wherever the voice dwells inside the melisma, the note is pulled to pitch quickly; the line keeps its flow.",
    "Notes shorter than about 40 ms stay close to how they were sung.",
    "Any key (chromatic); set Key and Scale for in-key landings")
add("Rapid Runs", SHORT, "Modern",
    dict(quality="High", retune=3, transition="Quantize", stabilizer=15, shortNoteResponse=100, vibrato=80, micro=70),
    "Maximum precision on very fast runs: the target follows every note and snaps to it at once.",
    "Fast pop, R&B and gospel runs that must sound perfectly in tune.",
    "Each note of the run lands exactly on pitch without slowing the run down; vibrato is kept.",
    "Runs become stepped and precise, which can sound processed on slow passages; the low stabilizer can flicker on wide vibrato.",
    "Set Key and Scale to the song so runs land on scale notes (chromatic works)")
add("Tight Short Notes", SHORT, "Studio",
    dict(quality="Standard", retune=50, sustainThreshold=200, shortNoteResponse=100, naturalSustain=60, humanize=30),
    "Instant correction for the first 200 ms of every note, slow natural correction after that.",
    "Choppy, syllabic melodies with lots of short notes: pop verses, rhythmic hooks.",
    "Short notes are dead-on; longer notes relax into a slower, natural response.",
    "After 200 ms notes relax to a slow response, so long notes that drift are corrected gradually.",
    K_ANY_SCALE)
add("Fast Rap Phrases", SHORT, "Studio",
    dict(quality="Standard", voice="Rap / Spoken", retune=15, strength=80, flex=15, confidenceGate=45, stabilizer=30, shortNoteResponse=90, sustainThreshold=200, micro=90),
    "Keeps up with double-time flows: syllables are tuned within milliseconds of settling.",
    "Fast rap, chopper and double-time melodic flows.",
    "Tuned, articulate syllables without smearing between them.",
    "Laid-back or spoken flows sound sung with this much correction; use Modern Rap for those.",
    K_BEAT)
add("Quick Pitch Correction", SHORT, "Studio",
    dict(quality="Standard", retune=8, flex=0, shortNoteResponse=50),
    "Fast, general-purpose correction that still keeps vibrato and natural transitions.",
    "Any vocal that needs quick, firm tuning without the hard-tune effect.",
    "Notes reach pitch within about 10 ms while vibrato and slides stay natural.",
    "Fast correction straightens slow bends and drifts; use a Natural preset for very expressive takes.",
    K_ANY_SCALE)
add("Fast Note Transitions", SHORT, "Modern",
    dict(retune=25, transition="Quantize", stabilizer=40, vibrato=100, micro=80, shortNoteResponse=30, pitchSustain=30),
    "Note changes jump straight to the new pitch while the notes themselves keep a natural response.",
    "Vocals with sluggish, smeared transitions between notes.",
    "Crisp, immediate note changes with vibrato and natural tuning inside each note.",
    "Deliberate slides are replaced by instant steps for up to 150 ms after each note change.",
    "Any key (chromatic); set Key and Scale for in-key steps")
add("Precise Staccato", SHORT, "Studio",
    dict(retune=10, transition="Quantize", confidenceGate=30, stabilizer=30, shortNoteResponse=100, releasePreservation=0),
    "Exact pitch on short, detached notes, with no easing during their quick onsets and endings.",
    "Staccato lines, vocal stabs, chopped hooks and percussive syllables.",
    "Every short note is corrected from its first stable moment to its very end.",
    "Quick onset slides and end falls are corrected too, which can sound stepped on slower material.",
    K_ANY_SCALE)
add("Vocal Ornamentation", SHORT, "Natural",
    dict(quality="Ultra", retune=80, flex=15, stabilizer=50, shortNoteResponse=0, naturalSustain=80, releasePreservation=80),
    "Keeps turns, mordents, grace notes and trills intact while tuning the main notes.",
    "Ornamented singing: Middle Eastern, Indian, Celtic, baroque and gospel embellishments.",
    "Ornaments pass as sung; the notes they decorate are tuned slowly and gently.",
    ULTRA + " Microtonal ornaments are kept, but microtonal main notes are pulled to the nearest semitone.",
    "Any key (chromatic); microtonal scales are not supported")
add("Scat Lines", SHORT, "Studio",
    dict(retune=30, strength=80, flex=12, confidenceGate=30, stabilizer=30, shortNoteResponse=50, naturalSustain=60, humanize=30),
    "Responsive but light tuning for fast, chromatic jazz scat lines.",
    "Scat solos, bebop vocal lines and vocalese.",
    "Fast chromatic lines are cleaned up without sounding processed; bends survive.",
    "Chromatic by design, so a confidently sung wrong note is tuned, not fixed.",
    "Any key (chromatic): bebop lines need every semitone")
add("Pentatonic Riffs", SHORT, "Studio",
    dict(scale="Minor Pentatonic", retune=8, stabilizer=25, shortNoteResponse=90),
    "Fast riffs and runs land only on minor pentatonic notes, the vocabulary most soul and gospel riffs use.",
    "R&B, soul, gospel and blues-rock riffs and ad-lib runs.",
    "Quick, clean riffs where every note that lingers snaps to a pentatonic degree.",
    "Stored as C Minor Pentatonic: set Key first. Passing notes outside the pentatonic (2nd, 6th, major 3rd) are pulled to a neighbour.",
    "Set Key to the song's root (stored as C Minor Pentatonic)")

# ---------------------------------------------------------------- Formant & Timbre ---------------
add("Natural Formants", FORM, "Natural",
    dict(retune=50, strength=90, flex=10, formantPreserve=80),
    "Natural correction in which the formants follow 20 % of every pitch change, as resonances do in real singing.",
    "Vocals that need larger corrections or a transposition and should not sound masked.",
    "Small corrections sound identical to full preservation; large shifts move the timbre slightly with the pitch.",
    "Based on listener preference for natural pitch-formant co-variation found in speech research, not yet benchmarked on singing; use Formant Preservation for strict timbre identity.",
    K_ANY)
add("Formant Preservation", FORM, "Studio",
    dict(retune=20, flex=0, confidenceGate=40, stabilizer=60, micro=100, naturalSustain=0, pitchSustain=0, humanize=0),
    "Strict spectral-envelope preservation with plain, firm correction, for transpositions and large corrections.",
    "Vocal parts transposed with Transpose, or takes that need big pitch moves without a timbre change.",
    "Pitch moves while vowels, resonances and the singer's identity stay where they were.",
    "Preservation covers voiced sound only; very large shifts (around an octave) still add some roughness from the resynthesis.",
    "Any key (chromatic); set Transpose to the interval you need")
add("Warm Formants", FORM, "Studio",
    dict(formantShift=-120),
    "Studio tuning with the formants lowered by 120 cents for a warmer, rounder vowel colour.",
    "Bright, thin or nasal vocals.",
    "A fuller, warmer timbre at exactly the same pitch.",
    "A shift of this size changes colour rather than identity; consonants keep their original colour.",
    K_ANY_SCALE)
add("Bright Formants", FORM, "Studio",
    dict(formantShift=120),
    "Studio tuning with the formants raised by 120 cents for a brighter, more open vowel colour.",
    "Dull, dark or muffled vocals.",
    "A lighter, more present timbre at exactly the same pitch.",
    "Can emphasise harshness on already bright voices; consonants keep their original colour.",
    K_ANY_SCALE)
add("Dark Formants", FORM, "Studio",
    dict(retune=30, formantShift=-220),
    "Formants lowered by 220 cents, just beyond the typical just-noticeable change in vocal-tract length.",
    "Vocals that need a clearly darker, moodier colour for a dark arrangement.",
    "A noticeably darker, heavier voice that still sounds like the same singer.",
    "Vowels lose some brightness and clarity; a shift this size is audible to most listeners.",
    K_ANY_SCALE)
add("Deep Formants", FORM, "Studio",
    dict(formantShift=-400),
    "Formants lowered by 400 cents: the voice sounds like it comes from a much bigger body.",
    "Character parts, deep doubles and voices that should sound larger.",
    "A deep, big voice that keeps the original melody.",
    "At this size the singer's identity changes and vowels become less distinct.",
    K_ANY_SCALE)
add("Character Shift", FORM, "Studio",
    dict(formantShift=300),
    "Formants raised by 300 cents for a smaller, younger-sounding character at the same pitch.",
    "Character vocals, animation, game voices and stylised doubles.",
    "A clearly different, smaller voice singing the original notes.",
    "Identity changes noticeably by design; consonants keep their original colour.",
    K_ANY_SCALE)
add("Experimental Formants", FORM, "Natural",
    dict(formantPreserve=0, vibDepth=100, vibRate=3.0, vibShape="Triangle", vibDelay=0, vibAttack=100, vibVariation=30),
    "A slow, wide synthetic vibrato with the formants following it, so the timbre sweeps like a moving throat.",
    "Sound design, experimental vocals and psychedelic textures.",
    "A wah-like, swaying voice whose pitch and resonances move together at about 3 Hz.",
    "The +/-100 cent pitch sway is obvious by design and makes lyrics harder to follow.",
    K_ANY)
add("Formants Follow Pitch", FORM, "Studio",
    dict(formantPreserve=0),
    "Formant preservation off: every correction and transposition moves the timbre with the pitch.",
    "Creative tuning and tape-style pitch effects, especially together with Transpose.",
    "The old resampling character: higher notes sound smaller, lower notes bigger.",
    "Corrections themselves shift the timbre slightly; with Transpose the voice changes size audibly.",
    K_ANY_SCALE)
add("Octave Down Double", FORM, "Studio",
    dict(retune=15, flex=0, transpose=-12, mix=50),
    "Adds a formant-preserved copy one octave below, blended 50/50 with the original.",
    "Hooks, chants and choruses that need weight from a single take.",
    "A thick octave double whose lower voice keeps the singer's timbre.",
    "The original half of the blend stays uncorrected and consonants are not doubled; octave shifts add some resynthesis roughness.",
    "Any key: the double is always one octave below")
add("Octave Up Double", FORM, "Studio",
    dict(retune=15, flex=0, transpose=12, mix=50),
    "Adds a formant-preserved copy one octave above, blended 50/50 with the original.",
    "Choruses and hooks that need a bright octave layer from a single take.",
    "A shimmering octave double whose upper voice keeps the singer's timbre instead of sounding like a chipmunk.",
    "The original half of the blend stays uncorrected and consonants are not doubled; octave shifts add some resynthesis roughness.",
    "Any key: the double is always one octave above")

# ---------------------------------------------------------------- Voice Types & Ranges -----------
add("Low Register", VOICE, "Studio",
    dict(voice="Baritone", retune=30, flex=8, confidenceGate=40, stabilizer=65, releasePreservation=60),
    "Studio tuning with the pitch search set to 70-450 Hz for low passages and low voices.",
    "Low-register lines from any singer, baritone leads and low harmonies.",
    "Stable tracking without octave jumps on low, dark notes.",
    "Notes above about A4 (450 Hz) fall outside the range.",
    K_ANY_SCALE)
add("Mid Register", VOICE, "Studio",
    dict(voice="Tenor"),
    "The Studio mode with the pitch search set to 90-600 Hz, covering the middle range of most voices.",
    "Lines that stay in the middle register, roughly F#2 to D5.",
    "Studio-quality tuning with fewer octave errors and less latency than the wide range.",
    "High falsetto and very low notes fall outside the range; switch Voice for those passages.",
    K_ANY_SCALE)
add("High Register", VOICE, "Studio",
    dict(voice="Soprano", retune=20, confidenceGate=40, stabilizer=60, pitchSustain=50),
    "Studio tuning with the pitch search set to 180-1300 Hz for high passages.",
    "High lines and belts from any singer, roughly F#3 to E6.",
    "No octave drops on high notes and steadier long notes.",
    "Notes below about F#3 fall outside the range; large corrections on very high notes are more audible.",
    K_ANY_SCALE)
add("Falsetto", VOICE, "Natural",
    dict(voice="Falsetto / Head", retune=45, flex=10, confidenceGate=22, stabilizer=65, releasePreservation=80),
    "Gentle correction for breathy falsetto and head voice, with the pitch search set to 200-1400 Hz.",
    "Falsetto passages, head-voice lines and airy high harmonies.",
    "Breathy high notes are tracked and corrected without octave drops or chirps.",
    "Chest-voice notes below about G3 (200 Hz) fall outside the range; very airy notes with little pitch content stay uncorrected.",
    K_ANY)
add("Mixed Voice", VOICE, "Studio",
    dict(retune=30, confidenceGate=30, stabilizer=70, shortNoteResponse=20, micro=65, naturalSustain=60, releasePreservation=70),
    "Steady correction through the passaggio, where mixed voice tends to wobble and crack.",
    "Pop and musical-theatre lines that move between chest, mix and head voice.",
    "No flicker between notes at register transitions and less fine wobble; vibrato kept on held notes.",
    "The strong stabilizer reacts later to genuine quick note changes around the break.",
    K_ANY_SCALE)
add("Vocal Fry", VOICE, "Natural",
    dict(retune=50, confidenceGate=60, stabilizer=70, shortNoteResponse=0, releasePreservation=90),
    "Leaves fry onsets and endings alone and corrects only the clearly pitched part of each note.",
    "Pop, rock and R&B vocals with creaky fry starts and fry tails.",
    "No glitches or wrong-octave jumps on fry; the sung note in between is tuned naturally.",
    "Fry itself is never corrected: it has no stable pitch to correct.",
    K_ANY)
add("Deep Voice", VOICE, "Natural",
    dict(voice="Bass", retune=50, flex=12, confidenceGate=45, naturalSustain=70),
    "Natural correction with the pitch search set to 55-350 Hz for bass voices.",
    "Bass singers, deep crooners and very low harmony parts.",
    "Solid tracking of low fundamentals without octave confusion.",
    "Notes above about F4 (350 Hz) fall outside the range; low, gravelly notes with low confidence stay uncorrected.",
    K_ANY)
add("High Female Lead", VOICE, "Natural Vibrato",
    dict(voice="Soprano", confidenceGate=30, stabilizer=65, sustainThreshold=450, pitchSustain=60),
    "Vibrato-preserving correction for high female leads, with the pitch search at 180-1300 Hz.",
    "Soprano and high mezzo leads in pop, musical theatre and crossover.",
    "High belts and head voice lock to pitch under their natural vibrato.",
    "Notes below about F#3 fall outside the range; use Wide (Any Voice) for songs with very low verses.",
    K_ANY_SCALE)
add("High Male Lead", VOICE, "Studio",
    dict(voice="Alto", retune=20, confidenceGate=40, stabilizer=55, pitchSustain=60),
    "Studio tuning for high male voices, with the pitch search set to 130-850 Hz.",
    "High tenor leads in rock, pop and R&B that reach up to about G#5.",
    "No octave drops on high belts and falsetto, and steady sustained notes.",
    "Notes below about C3 (130 Hz) fall outside the range; use Mid Register for low verses.",
    K_ANY_SCALE)
add("Countertenor", VOICE, "Natural Vibrato",
    dict(quality="Ultra", voice="Falsetto / Head", retune=60, strength=85, flex=12, confidenceGate=28, humanize=30),
    "Light, vibrato-preserving correction for countertenors and classical falsettists.",
    "Countertenor and male alto voices in classical, early and sacred music.",
    "Centred notes with the singer's vibrato and airy tone fully intact.",
    ULTRA + " Notes below about G3 (200 Hz) fall outside the range.",
    "Any key (chromatic); set Key and Scale for tonal repertoire")
add("Belting", VOICE, "Studio",
    dict(retune=20, confidenceGate=45, stabilizer=65, sustainThreshold=300, naturalSustain=50, pitchSustain=85),
    "Locks loud belted notes, which tend to go sharp or flat, from 300 ms on.",
    "Belted chest-voice notes in pop, gospel and musical theatre.",
    "Powerful sustained notes that stay centred while their vibrato develops.",
    "Shouted or strained notes with low pitch confidence are left as sung.",
    K_ANY_SCALE)
add("Register Breaks", VOICE, "Natural",
    dict(retune=45, confidenceGate=25, stabilizer=25, releasePreservation=60),
    "Follows deliberate jumps between chest and head voice without lagging or flickering.",
    "Yodel-style flips, stylistic voice cracks and wide register leaps.",
    "The target jumps with the voice, so a flip is corrected on its new note straight away.",
    "The low stabilizer can make a wide vibrato flip between neighbouring notes in chromatic mode.",
    K_ANY_SCALE)
add("Young Voice", VOICE, "Natural",
    dict(voice="Soprano", confidenceGate=25),
    "Gentle natural correction for young and children's voices, with the pitch search at 180-1300 Hz.",
    "Children's and young singers' solos, and youth choirs recorded one voice per track.",
    "Kind, unobtrusive correction that keeps a young voice sounding natural.",
    "Breathy notes are corrected thanks to the low gate, which can also let noisy frames through.",
    K_ANY)
add("Baritone Crooner", VOICE, "Natural",
    dict(voice="Baritone", stabilizer=65, naturalSustain=80, releasePreservation=80),
    "Natural correction for smooth baritone crooning, with the pitch search at 70-450 Hz.",
    "Crooners, jazz and swing baritones and lounge vocals.",
    "Warm, sliding baritone lines stay natural; long notes keep their vibrato.",
    "Notes above about A4 (450 Hz) fall outside the range.",
    K_ANY)

# ---------------------------------------------------------------- Spoken Voice -------------------
# Speech is never pulled onto notes: low Strength and a wide Flex zone keep the correction near zero
# (in chromatic mode no note is ever more than 50 cents away). These presets work through Micro
# Variation (jitter) and Vibrato (regular tremor), with Natural Sustain and Humanize off.
add("Podcast", SPOKEN, "Natural",
    dict(quality="Standard", voice="Rap / Spoken", retune=200, strength=20, flex=45, confidenceGate=45, vibrato=80, micro=70, naturalSustain=0, humanize=0, releasePreservation=100),
    "Smooths fast pitch jitter in conversational speech without pulling it onto notes.",
    "Podcast hosts and guests, interviews and talk content.",
    "A slightly smoother, steadier voice with its natural intonation unchanged.",
    "Subtle by design: speech melody is kept, so a monotone, strained or rough delivery is not fixed.",
    K_SPEECH)
add("Voice-over", SPOKEN, "Natural",
    dict(voice="Rap / Spoken", retune=150, strength=25, flex=40, confidenceGate=40, vibrato=60, micro=55, naturalSustain=0, humanize=0, releasePreservation=100),
    "A steadier, more polished read: tremor and jitter clearly reduced, intonation untouched.",
    "Commercial, explainer and corporate voice-over.",
    "A calmer, more controlled-sounding voice without audible processing.",
    "Only tremor regular enough to be recognised as vibrato (about 4-8.5 Hz) is reduced; irregular shakiness is only partly smoothed.",
    K_SPEECH)
add("Broadcast", SPOKEN, "Live",
    dict(voice="Rap / Spoken", retune=250, strength=15, flex=45, confidenceGate=50, vibrato=75, micro=75, naturalSustain=0),
    "Real-time speech smoothing at about 3 ms latency for on-air use.",
    "Radio presenters, live streams and broadcast microphones.",
    "A steadier on-air voice with no perceptible delay.",
    LIVE + " Without lookahead the smoothing can slightly flatten very fast inflections.",
    K_SPEECH)
add("Dialogue", SPOKEN, "Natural",
    dict(quality="Ultra", voice="Rap / Spoken", retune=250, strength=10, flex=50, confidenceGate=50, vibrato=70, micro=80, naturalSustain=0, humanize=0, releasePreservation=100),
    "Jitter and tremor smoothing on a fully centred analysis, so the intonation of a line is never flattened.",
    "Film, game and drama dialogue, ADR and character lines.",
    "Steadier lines whose phrasing and emotional inflection stay exactly as performed.",
    ULTRA,
    K_SPEECH)
add("Spoken Pitch Stabilization", SPOKEN, "Natural",
    dict(voice="Rap / Spoken", retune=120, strength=40, flex=35, confidenceGate=40, vibrato=35, micro=40, naturalSustain=0, pitchSustain=40, humanize=0, releasePreservation=100),
    "The strongest speech steadier: tremor, jitter and wavering vowels reduced without singing the words.",
    "Shaky, trembling or unsteady speaking voices: nervous, elderly or emotional speakers.",
    "A noticeably steadier voice that keeps its intonation and character.",
    "Heavy smoothing can make a naturally lively voice sound flat; irregular shakiness is reduced less than regular tremor.",
    K_SPEECH)
add("Narration", SPOKEN, "Natural",
    dict(quality="Ultra", voice="Rap / Spoken", retune=300, strength=20, flex=45, confidenceGate=45, vibrato=70, micro=65, naturalSustain=0, humanize=0, releasePreservation=100, formantShift=-60),
    "Steady, calm narration with a slight downward formant shift for a warmer, more authoritative colour.",
    "Audiobooks, documentaries and long-form narration.",
    "An even, warm, unhurried voice that keeps the reader's phrasing.",
    ULTRA + " The -60 cent formant shift is subtle and applies to voiced sounds only.",
    K_SPEECH)
add("Presentation", SPOKEN, "Natural",
    dict(quality="Standard", voice="Rap / Spoken", retune=250, strength=10, flex=50, confidenceGate=50, vibrato=45, micro=80, naturalSustain=0, humanize=0, releasePreservation=100),
    "Calms the vocal tremor of nervous speakers while leaving everything else alone.",
    "Talks, lectures, webinars and e-learning recorded by non-professional speakers.",
    "A more confident-sounding voice, with less audible shake on held syllables.",
    "Tremor is reduced only where it is regular enough to be detected; laptop or room noise is not treated.",
    K_SPEECH)
add("Deeper Voice-over", SPOKEN, "Natural",
    dict(voice="Rap / Spoken", retune=150, strength=0, flex=50, vibrato=70, micro=70, naturalSustain=0, humanize=0, releasePreservation=100, transpose=-2, formantShift=-100),
    "Lowers the speaking pitch by two semitones and the formants by 100 cents for a bigger, deeper read.",
    "Voice-over, trailers and announcements that need more weight.",
    "A deeper, larger-sounding voice that still sounds natural, with jitter smoothed.",
    "People who know the voice will hear the change; noisy or reverberant recordings shift less cleanly.",
    "None: speech is not tuned to notes; the output is two semitones lower")
add("Voice Disguise", SPOKEN, "Natural",
    dict(quality="Standard", voice="Rap / Spoken", strength=0, naturalSustain=0, humanize=0, transpose=-4, formantPreserve=0),
    "Shifts the voice down four semitones with the formants following, the classic anonymous-witness sound.",
    "Interviews and documentaries where a speaker should not be recognised by ear.",
    "A lowered, altered voice that stays intelligible.",
    "Not secure anonymisation: a plain pitch shift can be reversed, so never rely on it to protect someone's identity.",
    "None: speech is not tuned to notes; the output is four semitones lower")

# ---------------------------------------------------------------- Creative & Experimental --------
add("Alien Voice", CRE, "Electronic",
    dict(transition="Steps", transitionTime=40, vibDepth=45, vibRate=9.5, vibShape="Sine", vibDelay=0, vibAttack=40, formantShift=650),
    "A small, eerie voice with a fast 9.5 Hz warble and stepped note changes.",
    "Sound design, sci-fi characters and experimental vocal hooks.",
    "An otherworldly, bright, trembling voice that still follows the melody.",
    "Formant shifts this large reduce vowel clarity; lyrics become harder to understand.",
    K_ANY)
add("Synthetic Voice", CRE, "Robot",
    dict(transition="Glide", transitionTime=70, stabilizer=85, vibDepth=30, vibRate=5.8, vibDelay=300, vibAttack=250, formantShift=80),
    "Imitates a singing synthesizer: perfect pitch, uniform 70 ms portamento and a regular, delayed vibrato.",
    "Vocal-synth-style pop, electronic and anime-inspired productions.",
    "A flawless, machine-made singing voice with the same vibrato on every long note.",
    "All natural pitch variation is replaced; the regularity that makes it sound synthetic is intentional.",
    "Set Key and Scale to the song (chromatic works)")
add("Extreme Robot", CRE, "Robot",
    dict(scale="Custom", confidenceGate=5, stabilizer=100, formantShift=-100, **only_notes("C")),
    "Forces every syllable onto a single note for a flat, monotone machine voice.",
    "Robot characters, spoken-word effects and experimental hooks.",
    "A fully monotone, mechanical delivery on C, in whichever octave is nearest.",
    "Corrections reach about six semitones, which adds strong resynthesis artefacts. The custom note is absolute: click the keyboard to choose another.",
    "Custom note C only: click the keyboard to choose another monotone note")
add("Artificial Vibrato", CRE, "Studio",
    dict(vibrato=0, naturalSustain=0, vibDepth=45, vibRate=5.5, vibDelay=250, vibAttack=350, vibVariation=40),
    "Replaces the natural vibrato with a synthetic one that varies slightly from note to note.",
    "Vocals with uneven or absent vibrato; creative vibrato design.",
    "A consistent 45-cent, 5.5 Hz vibrato on held notes, with seeded variation so it does not sound mechanical.",
    "The synthetic vibrato moves pitch only: the loudness and timbre pulsing of a real vibrato is not recreated.",
    K_ANY)
add("Pitch Glide", CRE, "Studio",
    dict(quality="Ultra", retune=-150, micro=100, naturalSustain=0, pitchSustain=0),
    "Long, swooping glides that start 150 ms before each note and arrive exactly on it.",
    "Creative hooks, ambient vocals and dramatic legato lines.",
    "Every note change becomes a smooth, anticipated portamento.",
    ULTRA + " Notes shorter than the glide never fully reach their pitch.",
    K_ANY_SCALE)
add("Formant Creature", CRE, "Hard Tune",
    dict(stabilizer=80, micro=200, formantShift=-800),
    "A huge, growling creature: formants dropped by 800 cents and the voice's fine wobble doubled.",
    "Monster, giant and creature voices for games, film and experimental music.",
    "A cavernous, rough, oversized voice that keeps the original melody.",
    "Extreme formant shifts blur vowels, so intelligibility drops sharply.",
    K_ANY)
add("Electronic Character", CRE, "Electronic",
    dict(transitionTime=50, confidenceGate=15, vibDepth=25, vibRate=8.0, formantShift=300),
    "A cartoon-robot character with a buzzing square-wave trill and brightened formants.",
    "Game and animation character voices, spoken or sung.",
    "A bright, buzzing, unmistakably electronic character that keeps the performance's timing.",
    "Speech is pulled onto notes as part of the effect; the low confidence gate can glitch on noisy syllables.",
    K_ANY)
add("Vocal Transformation", CRE, "Natural",
    dict(quality="Ultra", transpose=4, formantShift=300),
    "Moves pitch (+4 semitones) and formants (+300 cents) together for a convincing new voice.",
    "Voice transformation for characters, demos and experimental production.",
    "A believable, higher and smaller-sounding singer rather than a sped-up one.",
    ULTRA + " The melody comes out four semitones higher; set Transpose to 0 to change only the timbre.",
    "Any key; the output is four semitones above the sung pitch")
add("Minor Pentatonic Lock", CRE, "Studio",
    dict(scale="Minor Pentatonic", retune=20),
    "Natural-sounding correction that allows only the five notes of the minor pentatonic.",
    "Blues, rock, R&B and pop melodies built on the minor pentatonic.",
    "Every note lands on a pentatonic degree, so nothing can sound out of key.",
    "Stored as C Minor Pentatonic: set Key to the song. Melody notes outside the pentatonic (the 2nd and 6th) are moved to a neighbour.",
    "Set Key to the song's root (stored as C Minor Pentatonic)")
add("Blues Notes", CRE, "Natural",
    dict(scale="Blues", retune=50, strength=85, flex=20),
    "Gentle correction towards the blues scale, flat fifth included, with room for bends.",
    "Blues, blues-rock and soul vocals.",
    "Notes gravitate to blues-scale degrees while bends and blue inflections remain.",
    "Stored as C Blues: set Key to the song. A major third sung on purpose is pulled towards the minor third or the fourth.",
    "Set Key to the song's root (stored as C Blues)")
add("Phrygian Dominant", CRE, "Studio",
    dict(scale="Phrygian Dominant", retune=15, stabilizer=40),
    "Tight correction locked to the Phrygian dominant scale for flamenco and Middle-Eastern colours.",
    "Flamenco, Arabic pop, Bollywood-pop and metal melodies built on the flat second and major third.",
    "Melismas and held notes land on the scale's characteristic degrees.",
    "Stored as C Phrygian Dominant: set Key to the song. Quarter-tone (maqam) inflections are pulled to the nearest semitone.",
    "Set Key to the song's root (stored as C Phrygian Dominant)")
add("Hirajoshi Glide", CRE, "Hard Tune",
    dict(scale="Hirajoshi", transition="Glide", transitionTime=60),
    "Hard snaps to the five-note Hirajoshi scale, joined by short 60 ms glides, for a Japanese-inspired colour.",
    "Experimental, cinematic and electronic hooks.",
    "Melodies are forced onto Hirajoshi degrees and bend between them like plucked-string slides.",
    "Stored as C Hirajoshi in the Kostka and Payne form (sources disagree on this scale): set Key to taste. Notes far from the scale jump audibly.",
    "Set Key to the root you want (stored as C Hirajoshi)")
add("Whole Tone Dream", CRE, "Studio",
    dict(scale="Whole Tone", retune=30, transition="Glide", transitionTime=150),
    "Glides between the notes of the whole-tone scale for a floating, dreamlike ambiguity.",
    "Ambient, film and experimental vocals; dream sequences.",
    "Every note lands on a whole-tone degree, joined by slow 150 ms glides.",
    "Whole-tone melodies have no tonal centre, so ordinary pop melodies will sound deliberately strange.",
    "Any Key root works (stored as C Whole Tone); there are only two different whole-tone scales")
add("Major Triad Lock", CRE, "Robot",
    dict(scale="Custom", stabilizer=85, **only_notes("C", "E", "G")),
    "Snaps the voice to the three notes of a C major chord for an arpeggiator-like effect.",
    "Electronic hooks, vocal chops and creative layers over a single chord.",
    "Any melody becomes a robotic arpeggio of root, third and fifth.",
    "Custom notes are absolute (C, E, G): click the keyboard to move them to your chord. Snaps of up to about 3 semitones colour the voice.",
    "Custom notes C, E and G: re-click the keyboard for your chord")
add("Power Fifth Layer", CRE, "Studio",
    dict(retune=15, transpose=-7, mix=50),
    "Adds a parallel fifth below the voice, blended 50/50, for a power-chord vocal.",
    "Rock, metal and EDM hooks, chants and gang vocals.",
    "A thick, two-note vocal sound from a single take.",
    "A fixed interval, not diatonic harmony. The original half of the blend stays uncorrected, so tune the lead first if needed.",
    "Any key: the fifth is always seven semitones below")
add("Mirror Vibrato", CRE, "Natural Vibrato",
    dict(vibrato=-100, naturalSustain=0, outOfControl=True),
    "Inverts the natural vibrato around each note's centre: same depth, opposite phase. Runs on Out Of Control.",
    "Experimental sound design on vocals with a clear vibrato.",
    "An uncanny vibrato whose pitch movement no longer matches the voice's own loudness and timbre pulsing.",
    "Subtle on light vibrato and inaudible on straight tones; the effect depends entirely on the singer's own vibrato.",
    K_ANY)
add("Unstable Character", CRE, "Natural",
    dict(strength=0, vibrato=160, micro=200, naturalSustain=0, humanize=0),
    "Doubles the voice's fine pitch wobble and exaggerates its vibrato, with no tuning at all.",
    "Character voices (nervous, frail or comic) and warped lo-fi vocal effects.",
    "A shaky, unsteady voice that keeps the original notes and timing.",
    "Only existing wobble is amplified: a very steady voice changes little.",
    "Any key (no tuning applied)")
add("Pitched-Down Ad-libs", CRE, "Hard Tune",
    dict(transpose=-12, formantPreserve=0),
    "Drops the voice an octave with the formants following, for dark, demonic ad-libs.",
    "Trap and horrorcore ad-libs, hype lines and dark vocal effects.",
    "A deep, menacing, slowed-tape-style voice locked to the notes.",
    "An octave shift with formants following is deliberately unnatural and blurs vowels.",
    "Any key: the output is one octave below the sung pitch")
add("Chipmunk", CRE, "Studio",
    dict(transpose=12, formantPreserve=0),
    "The classic chipmunk effect: one octave up with the formants following.",
    "Comedy, novelty, cartoon and nostalgic sped-up vocal effects.",
    "A tiny, squeaky, sped-up-sounding voice at the original tempo.",
    "Intelligibility drops on fast lyrics; consonants are not shifted and can sound detached.",
    "Any key: the output is one octave above the sung pitch")
add("Micro-Pitch Doubler", CRE, "Manual",
    dict(strength=0, fineTune=12, mix=50),
    "Blends the voice with a copy 12 cents higher for a chorus-like thickening.",
    "Lead vocals and hooks that need width and thickness without a second take.",
    "A fuller, slightly shimmering voice with its tuning untouched.",
    "Without a time offset the blend phases more than a real double-track; add a short delay on a parallel channel for a wider result.",
    "Any key (no tuning applied)")
add("Uncanny Opposed Shift", CRE, "Natural",
    dict(transpose=5, formantShift=-400),
    "Raises the pitch by five semitones while lowering the formants: a big creature singing high.",
    "Horror, fantasy and surreal character vocals.",
    "An unsettling voice whose size and pitch contradict each other.",
    "Listeners judge opposed pitch and formant shifts as unnatural, which is the point; vowel clarity suffers.",
    "Any key: the output is five semitones above the sung pitch")
add("Theremin Voice", CRE, "Robot",
    dict(transition="Glide", transitionTime=250, stabilizer=80, vibDepth=30, vibRate=6.5, vibDelay=150, vibAttack=300, formantShift=200),
    "Slow 250 ms glides between perfectly steady notes and a wide 6.5 Hz vibrato, like a theremin.",
    "Retro sci-fi, lounge and experimental vocal melodies.",
    "A swooping, singing-saw-like voice with an even, electronic vibrato.",
    "Quick notes are swallowed by the long glides; best on slow melodies.",
    "Set Key and Scale to the song (chromatic works)")
add("Glitch Flutter", CRE, "Robot",
    dict(transition="Steps", transitionTime=10, confidenceGate=5, stabilizer=0),
    "Deliberately lets the target flip between neighbouring notes, turning vibrato into a stuttering glitch.",
    "Glitch, IDM, hyperpop and experimental vocals.",
    "Rapid, machine-like flutters wherever the voice wavers between notes.",
    "The effect depends on the singer's vibrato and wobble: a very steady voice produces few flutters.",
    K_ANY)

# ---------------------------------------------------------------- Technical ----------------------
add("Low Latency", TECH, "Live", dict(),
    "The Live mode: about 3 ms of latency for monitoring through the plug-in while recording.",
    "Tracking sessions and live performance where the singer hears the processed voice.",
    "Real-time, natural correction without perceptible delay.",
    LIVE + " A narrower Voice range lowers the latency further.",
    K_ANY_SCALE)
add("High Precision", TECH, "Studio",
    dict(quality="Ultra", retune=-30, flex=0, stabilizer=60, micro=100, naturalSustain=0, pitchSustain=50, humanize=0),
    "Ultra analysis with 30 ms anticipation: every note centre lands exactly on pitch, vibrato kept.",
    "Final mix and render passes where pitch accuracy matters most.",
    "Exact note centres with natural vibrato and no correction lag.",
    ULTRA,
    "Set Key and Scale to the song for in-key precision (chromatic works)")
add("Maximum Formant Preservation", TECH, "Natural",
    dict(quality="Ultra", retune=40, strength=100, flex=10, confidenceGate=50, stabilizer=70),
    "Settings that keep the singer's timbre as intact as possible: Ultra analysis, full envelope preservation, confident frames only.",
    "Timbre-critical vocals, exposed solo voice and large corrections.",
    "Corrected notes with the original vowel colour and minimal resynthesis artefacts.",
    ULTRA + " Frames with low pitch confidence are corrected less or not at all.",
    K_ANY)
add("Maximum Pitch Stability", TECH, "Studio",
    dict(confidenceGate=50, stabilizer=100, sustainThreshold=200, vibrato=80, micro=30, naturalSustain=0, pitchSustain=100),
    "Maximum note stabilizer and sustain lock: no flutter between notes and rock-steady centres.",
    "Vocals that warble or trill between adjacent notes; wide vibrato tracked in chromatic mode.",
    "One clear target per note, held firmly, with the fine wobble removed.",
    "A new note needs twice the usual evidence, so genuine fast note changes come late; not for runs.",
    "Set Key and Scale to the song: fewer allowed notes means even more stability (chromatic works)")
add("Manual Starting Point", TECH, "Manual", dict(),
    "The Manual mode: plain, predictable correction with every adaptive feature switched off.",
    "Engineers who want to build their own setting from a neutral base.",
    "A fixed 20 ms exponential correction; no stabilizer, sustain intelligence, humanize or release handling.",
    "Without the stabilizer a vibrato near a semitone boundary can flip between notes; raise Note Stabilizer if it does.",
    "Any key (chromatic); set Key and Scale as needed")
add("Chromatic Correction", TECH, "Studio",
    dict(quality="Standard", retune=35, flex=15, confidenceGate=40, stabilizer=85),
    "Safe correction to the nearest semitone for songs with unknown or changing keys.",
    "Chromatic melodies, modulating songs, jam sessions and quick fixes when the key is unknown.",
    "Notes outside a 15-cent tolerance move to their nearest semitone, with a strong stabilizer against flipping.",
    "Chromatic correction cannot tell a wrong note from a chromatic one: a note more than 50 cents off goes to the neighbouring semitone.",
    "None: works in any key (chromatic)")
add("MIDI Controlled", TECH, "Studio",
    dict(midiMode="Target", retune=10, flex=0, stabilizer=30),
    "The voice is tuned to the MIDI notes being held, in whatever octave it is sung.",
    "Vocals with a known melody: play or draw it as MIDI on the track.",
    "Each note goes to the held MIDI pitch class, even where the singer chose a wrong note.",
    "Needs MIDI routed to the plug-in; when no note is held, correction falls back to Key and Scale.",
    K_MIDI)
add("Auto Key Starting Point", TECH, "Studio",
    dict(flex=6, confidenceGate=40, stabilizer=65, pitchSustain=40),
    "Balanced studio correction meant for a song whose key is unknown: press FIND KEY and let it listen.",
    "Any vocal whose key is unknown, analysed while the song plays.",
    "Chromatic correction at first, in-key correction once the key has been found.",
    "FIND KEY needs about 16 stable notes and a clear winner, and relative major and minor can still be confused.",
    K_AUTO)
add("MIDI Exact Notes", TECH, "Hard Tune",
    dict(midiMode="Target (Octave)", stabilizer=30),
    "Forces the voice onto the exact MIDI note held, octave included, at hard-tune speed.",
    "Creating harmony lines or new melodies from a vocal by playing MIDI notes.",
    "The voice sings exactly what is played on the MIDI track.",
    "Needs MIDI routed to the plug-in. The further the played note is from the sung one, the more processed the result sounds.",
    K_MIDI)
add("MIDI Chord Scale", TECH, "Studio",
    dict(midiMode="Scale", retune=20, stabilizer=55),
    "Held MIDI notes define the allowed notes, so correction follows the chords you play.",
    "Songs with changing harmony: hold the chord or the scale on a MIDI track.",
    "Notes snap only to the pitch classes being held, changing with every chord.",
    "Needs MIDI routed to the plug-in. Melody notes that are not chord tones are pulled to the nearest chord tone, so hold full scales for natural results.",
    "Needs MIDI notes on the track (chords or scale notes)")
add("Baroque Pitch A415", TECH, "Natural",
    dict(referenceHz=415.0),
    "Natural correction with the tuning reference at A4 = 415 Hz for baroque ensembles.",
    "Early-music and baroque performances tuned to A = 415 Hz.",
    "Notes are corrected to a 415 Hz grid instead of 440 Hz.",
    "Equal temperament only: historical temperaments are not modelled. Wrong for material tuned to 440 Hz.",
    "Any key (chromatic); the accompaniment must be tuned to A = 415 Hz")
add("Reference A432", TECH, "Natural",
    dict(referenceHz=432.0),
    "Natural correction with the tuning reference at A4 = 432 Hz.",
    "Bands, instruments and backing tracks tuned to A = 432 Hz.",
    "Notes are corrected to a 432 Hz grid, so the vocal matches the 432 Hz accompaniment.",
    "Use only when the accompaniment really is tuned to 432 Hz; otherwise every note ends up about 32 cents flat.",
    "Any key (chromatic); the accompaniment must be tuned to A = 432 Hz")
add("Analysis Only", TECH, "Manual",
    dict(strength=0, mix=0),
    "No audible processing: pitch analysis and key detection run while the dry signal passes through.",
    "Detecting a song's key or watching the pitch display before choosing a preset.",
    "Unchanged audio, the live pitch display and key detection.",
    "Still adds the Standard latency (about 65 ms), compensated by the host; switch Quality to Live for minimal delay.",
    "None: use it to find the key (FIND KEY)")
add("Key and Scale Correction", TECH, "Studio",
    dict(quality="Standard", scale="Major", retune=15, stabilizer=55),
    "Firm correction to the notes of a key and scale instead of all twelve semitones.",
    "Any tonal song once its key is known.",
    "Wrong-semitone snaps disappear: notes can only land on scale degrees.",
    "Stored as C Major: set Key and Scale first. Chromatic passing notes are pulled to the nearest scale note.",
    "Set Key and Scale to the song (stored as C Major)")
add("Bleed and Reverb Safe", TECH, "Studio",
    dict(retune=30, flex=8, confidenceGate=65, stabilizer=75, releasePreservation=80),
    "Conservative correction that acts only on clearly tracked notes, for recordings with bleed or room sound.",
    "Live recordings, rehearsal takes and vocals with headphone bleed, room reverb or background noise.",
    "Clean notes are tuned; frames confused by bleed or reverb tails are left alone instead of glitching.",
    "Noisy passages are corrected less, and heavy polyphonic bleed still makes tracking unreliable.",
    K_ANY_SCALE)
add("Custom Scale Starting Point", TECH, "Studio",
    dict(scale="Custom", **only_notes("C", "D", "E", "F", "G", "A", "B")),
    "A custom scale pre-filled with the white keys, ready to edit on the keyboard.",
    "Songs that need an unusual note set: altered scales, gapped modes, melodies avoiding certain pitches.",
    "Correction to exactly the notes enabled on the keyboard.",
    "Custom notes are absolute pitch classes and do not follow the Key setting; edit them on the keyboard.",
    "Custom scale: click the keyboard to choose the allowed notes")


# ---------------------------------------------------------------- Round 2: ZAPTE v2, engines -----
add("Scoop Remover", NAT, "Studio",
    dict(humanize=40, expressiveness=0, naturalness=60, pitchVariation=60, transitionHumanize=0),
    "Corrects the scoop at the start of every note while long notes keep a natural, gently corrected body.",
    "Singers who habitually slide up into notes when the slide is not wanted.",
    "Onsets land on the note; the lookahead takes the target from the stable part of the note, so the scoop never chooses the note.",
    "Intentional expressive scoops are removed too; raise Scoops (NATURALNESS page) to keep them.",
    K_ANY_SCALE)
add("Melisma Precision", SHORT, "Studio",
    dict(retune=8, shortNoteResponse=80, durationSensitivity=20, stabilizer=30, stabPersistence=30),
    "Fast runs are corrected note by note while sustained notes keep a slower, more natural response.",
    "Gospel and R&B runs, riffs and fast melismas.",
    "Each note of a run is centred quickly; the melisma detector eases the note stabilizer inside runs.",
    "Very fast runs below the analysis resolution (shorter notes than about 40 ms) stay as sung.",
    K_ANY_RUNS)
add("Drift Lock", LONG, "Studio",
    dict(pitchSustain=80, longNoteResponse=0, dynamicFlex=0, naturalness=0),
    "Locks the centre of long notes to the target so they never sag or creep, while the vibrato stays.",
    "Long held notes in ballads that slowly drift flat or sharp.",
    "Sustained notes stay on pitch for their whole length; vibrato and onsets are left alone.",
    "A note that is meant to bend slowly is held on the note; automate Pitch Sustain for intentional bends.",
    K_ANY_SCALE)
add("Long Note Natural", LONG, "Natural",
    dict(longNoteResponse=70, durationSensitivity=40, humanize=30, naturalness=100),
    "Corrects short notes firmly and lets long notes move more freely, up to nine times slower.",
    "Expressive singers whose sustained notes carry intentional movement.",
    "Fast, clean onsets and short notes; long notes keep their natural wander around the target.",
    "Long notes are corrected slowly by design; use Drift Lock when they must be exact.",
    K_ANY_SCALE)
add("MIDI Velocity Tune", TECH, "Studio",
    dict(midiMode="Target", midiVelocity=True, retune=10),
    "Each held MIDI note sets the target, and its velocity sets how strongly the voice is pulled to it.",
    "Precise MIDI-guided tuning where soft notes should be corrected gently and accented notes hard.",
    "Velocity 127 corrects fully, lower velocities proportionally less.",
    "Needs MIDI notes on the plug-in's track; without held notes the voice passes uncorrected in Target mode.",
    K_MIDI)
add("Chord-Aware Backing", POP, "Studio",
    dict(chordMode="MIDI", chordGravity=70, flex=10),
    "Held MIDI chords pull pitches between two notes towards chord tones, so backing vocals sit in the harmony.",
    "Backing vocals and harmonies over a chord track sent to the plug-in as MIDI.",
    "Ambiguous notes resolve to a chord tone instead of the nearest semitone; clear notes are unchanged.",
    "Needs MIDI chords on the plug-in's track; the chord context works with MIDI Mode Off.",
    K_MIDI)
add("Manual Chord Gravity", CRE, "Studio",
    dict(chordMode="Manual", chordRoot="A", chordType="Minor", chordGravity=100),
    "A fixed A minor chord attracts every pitch between two notes towards its chord tones.",
    "Drones, loops and one-chord sections where the harmony does not change.",
    "Notes between two semitones fall to A, C or E; notes clearly on another pitch stay there.",
    "The chord is fixed; change Chord Root and Type (MIDI & CHORDS tab) to match the song.",
    K_ANY)
add("Synced Vibrato 1/8", ELEC, "Electronic",
    dict(vibSync="1/8", vibDepth=40, vibDelay=150, vibAttack=200, vibRelease=60),
    "An artificial vibrato locked to the host tempo at eighth notes, fading out before each note ends.",
    "Electronic and pop productions where the vibrato should breathe with the groove.",
    "Vibrato cycles stay in time with the song at any tempo.",
    "Without a host tempo (Standalone) the vibrato falls back to the Rate control.",
    K_ANY_SNAP)
add("Vibrato Speed-Up", LONG, "Natural Vibrato",
    dict(vibratoRateScale=1.3, vibrato=115),
    "Resynthesises the singer's own vibrato 30 % faster and 15 % deeper.",
    "Sustained notes whose natural vibrato is slow or wobbly.",
    "A livelier vibrato with the singer's own shape.",
    "Works on detected vibrato only (after about 0.4 s of a note); straight notes are unchanged.",
    K_ANY_SCALE)
add("Hold Note Bends", CRE, "Studio",
    dict(holdNote=True, retune=0, strength=100),
    "Freezes the current target note, so wide bends, falls and vibrato are pulled back to one pitch.",
    "Riffs and bends that must stay anchored to a single note; automate Hold Note for the passage.",
    "Everything sung while Hold Note is on is corrected to the note that was active when it was switched on.",
    "Switch Hold Note off for the next note; left on, the whole take is pulled to one pitch.",
    K_ANY)
add("HNM Breathy Pop", POP, "Studio",
    dict(engine="HNM (Harmonic+Noise)", humanize=20, flex=8),
    "Moves only the harmonic part of the voice, so breath, air and consonants stay exactly as recorded.",
    "Airy, breathy pop vocals where the breath noise must not be shifted or smeared.",
    "Tuned harmonics with untouched breath and sibilance.",
    "The HNM engine adds about 10 ms of latency in Standard quality and uses more CPU.",
    K_ANY_SCALE)
add("Formant Sharpener", FORM, "Studio",
    dict(formantContrast=50, flex=6),
    "Sharpens the formant peaks of the voice by half again in dB for a more forward, articulate sound.",
    "Dull or distant vocals that need presence without an EQ boost.",
    "Vowels sound clearer and more defined; the Auto engine uses its spectral path while Contrast is not 0.",
    "Works with the Auto and Spectral engines only (not Voice, HNM or Live quality); strong settings can sound nasal.",
    K_ANY_SCALE)
add("Vowel Freeze", CRE, "Studio",
    dict(formantFreeze=True, retune=0, strength=100),
    "Holds the timbre of the first sustained vowel while the melody keeps moving.",
    "Sound design, vocal chops and pads where one vowel colour should stay across the phrase.",
    "Every note keeps the captured vowel; consonants take on its colour too.",
    "Works with every engine and quality; switch Freeze off and on to capture a new vowel.",
    K_ANY)
add("Spectral Safe", TECH, "Studio",
    dict(engine="Spectral (PV)", confidenceGate=45, strength=85),
    "Uses the phase-locked spectral engine throughout, for takes with bleed, room noise or doubled voices.",
    "Noisy or bleeding recordings where the period-based engine could produce artefacts.",
    "The whole spectrum is shifted coherently; uncertain frames are corrected less.",
    "On clean solo vocals the Auto engine (PSOLA on clean frames) is usually more transparent.",
    K_ANY_SCALE)


# ------------------------------------------------------------------------------------------------
# Composition and validation

# ------------------------------------------------------------------- Rescue & Off-Key Singers -------
add("Always a Little Flat", RESC, "Studio",
    dict(rescue=True, rescueAmount=20, rescueHold=40, scale="Major"),
    "For good singers whose whole take sits flat or sharp: Rescue learns by how much and moves everything back.",
    "Takes sung without hearing the track well, or against a different tuning.",
    "After a handful of notes every note goes to the one that was meant, not to its lower neighbour.",
    "The first few notes are judged before the singer is known: play the take once, then render.",
    K_RESCUE)
add("Off-Key Singer", RESC, "Studio",
    dict(rescue=True, rescueAmount=60, rescueHold=60, vibrato=70, micro=60, pitchSustain=60, scale="Major"),
    "Reads every syllable through the singer's habits and the key, and corrects to the note that was meant.",
    "Untrained singers who miss notes by more than a quarter tone.",
    "A melody that makes sense: one steady note per syllable, in key.",
    "Not mind reading: with errors near a semitone some notes stay a neighbour off. A guide melody settles them (Follow My Guide).",
    K_RESCUE)
add("Far Off Key", RESC, "Modern",
    dict(rescue=True, rescueAmount=100, rescueHold=85, retune=5, vibrato=0, micro=30, pitchSustain=90, scale="Major"),
    "Rescue at its strongest: the key decides more than the pitch, and every syllable is held on one note.",
    "Voices with no sense of pitch at all, when there is no guide to follow.",
    "Steady notes that belong to the song, however much the voice wanders.",
    "Many notes will be consonant rather than the original ones: for the real melody use a guide. Sounds tuned.",
    K_RESCUE)
add("Follow My Guide", RESC, "Studio",
    dict(rescue=True, rescueGuide=True, rescueAmount=60, rescueHold=60, vibrato=80),
    "The melody is taken from the Guide input: whatever is sung comes out as the guide's notes, in the singer's octave.",
    "Anybody, even completely off key, with the melody sung or played once on another track.",
    "The right note about 97 % of the time in our tests, even for singers who were right 32 % of the time.",
    "Needs a monophonic guide on the plug-in's side-chain input, no more than about 80 ms early or late. Timing is not corrected.",
    K_GUIDE)
add("Guided Hard Tune", RESC, "Hard Tune",
    dict(rescue=True, rescueGuide=True, rescueHold=80),
    "Hard tune that follows a guide: the famous effect on the melody you play, whatever is sung.",
    "Hooks and ad-libs shouted or spoken over a melody played on a synth.",
    "Instant, flat notes that are exactly those of the guide.",
    "Needs a monophonic guide on the plug-in's side-chain input. Shifts of many semitones colour the voice.",
    K_GUIDE)
add("Karaoke Rescue", RESC, "Live",
    dict(rescue=True, rescueAmount=70, rescueHold=70, vibrato=60, micro=60, pitchSustain=60, scale="Major"),
    "Rescue at about 3 ms of latency, for singing through it.",
    "Parties, streams and singers who need to hear themselves in tune while they sing.",
    "Off-key singing comes back in key, immediately.",
    LIVE + " The first notes of a singer are judged before the habits are known.",
    K_RESCUE)
add("Children Singing", RESC, "Natural",
    dict(rescue=True, rescueAmount=50, rescueHold=50, voice="Soprano", retune=30, strength=95, flex=0, scale="Major"),
    "A gentle Rescue in the range of children's voices.",
    "Nursery rhymes, school recordings and birthday songs.",
    "The tune is recognisable and the voice still sounds like a child singing.",
    "The search range starts at 180 Hz (F#3): use Wide (Any Voice) when an adult sings along.",
    K_RESCUE)

# ------------------------------------------------------------------- 0.5.0: vibrato, decision, chaos
add("No Vibrato At All", LONG, "Studio",
    dict(vibratoOn=False, pitchSustain=60),
    "The vibrato switch off: straight, steady notes, however wide or high the singer's vibrato is.",
    "Stacks, choirs and modern leads where any vibrato is in the way.",
    "Held notes stay flat on pitch; only a few cents of the natural movement remain.",
    "The voice still pulses in loudness and colour where it had a vibrato.",
    K_ANY_SCALE)
add("Straight High Notes", LONG, "Studio",
    dict(vibratoOn=False, voice="Soprano", retune=10, stabilizer=60, pitchSustain=80, micro=60),
    "High notes held dead straight, with the search range set for high voices.",
    "Belted and head-voice notes that wobble or break up when they are tuned.",
    "One clean note from start to end, without the target jumping inside a wide vibrato.",
    "The search range is 180-1300 Hz: use No Vibrato At All for lower voices.",
    K_ANY_SCALE)
add("Trained Singer Vibrato", LONG, "Studio",
    dict(vibDepth=50, vibRate=5.8, vibDelay=300, vibAttack=600, vibVariation=60, vibRelease=120),
    "Adds a 50-cent vibrato that opens up slowly and is as irregular as a trained singer's.",
    "Singers without a vibrato, or with a shy one, on ballads and long phrases.",
    "Held notes come alive after 300 ms; where the singer already has a vibrato that one is deepened instead.",
    "The added vibrato moves pitch only: the loudness and timbre pulsing of a real vibrato is not recreated.",
    K_ANY_SCALE)
add("Straight to the Note", POP, "Studio",
    dict(retune=8, stabilizer=60, pitchSustain=70, micro=60),
    "Decisive correction: slurs, scoops and drifts all end up on the note, with the voice still sounding sung.",
    "Modern leads where the singer slides around and every note has to be right.",
    "You hear the difference at once when you switch it on: every note is where it belongs.",
    "Set Key and Scale: a note sung half-way between two semitones can only be guessed otherwise.",
    K_ANY_SCALE)
add("Out Of Control", CRE, "Hard Tune",
    dict(outOfControl=True, stabilizer=0, vibrato=200, micro=100, naturalSustain=100, transition="Natural", retune=4),
    "The untamed note logic of the first versions: targets jump inside every vibrato and slurs slip through.",
    "Glitch vocals, sound design and happy accidents.",
    "A voice that breaks into fluttering steps wherever it moves.",
    "Not a correction: notes will be wrong on purpose. Steady singing changes little.",
    K_ANY)
add("Flipped and Doubled", CRE, "Natural Vibrato",
    dict(outOfControl=True, vibrato=-100, vibDepth=60, vibRate=7.5, vibDelay=0, vibAttack=50, vibShape="Triangle", vibVariation=80, stabilizer=10, retune=0),
    "The singer's vibrato upside down with a fast artificial one on top of it.",
    "Experimental vocals, horror and transitions.",
    "A shivering voice whose movements fight each other.",
    "Runs on Out Of Control; the effect depends on the vibrato of the singer.",
    K_ANY)


# ------------------------------------------------------------------------------------------------
class PresetError(ValueError):
    pass


def slug(text: str) -> str:
    return re.sub(r"[^a-z0-9]+", "-", text.lower()).strip("-")


def absolute_mask(degrees, root: int) -> int:
    mask = 0
    for d in degrees:
        mask |= 1 << ((d + root) % 12)
    return mask


def _check_value(where: str, pid: str, value):
    kind, spec, _ = PARAMS[pid]
    if kind == CHOICE:
        if not isinstance(value, str) or value not in spec:
            raise PresetError(f"{where}: '{pid}' = {value!r} is not one of {spec}")
    elif kind == BOOL:
        if not isinstance(value, bool):
            raise PresetError(f"{where}: '{pid}' must be true/false, got {value!r}")
    elif kind == INT:
        if isinstance(value, bool) or not isinstance(value, int):
            raise PresetError(f"{where}: '{pid}' must be an integer, got {value!r}")
        if not spec[0] <= value <= spec[1]:
            raise PresetError(f"{where}: '{pid}' = {value} outside {spec[0]}..{spec[1]}")
    else:
        if isinstance(value, bool) or not isinstance(value, (int, float)) or not math.isfinite(value):
            raise PresetError(f"{where}: '{pid}' must be a finite number, got {value!r}")
        if not spec[0] <= value <= spec[1]:
            raise PresetError(f"{where}: '{pid}' = {value} outside {spec[0]}..{spec[1]}")


def compose(entry) -> dict:
    """Validates one table entry and returns its complete, normalised parameter set."""
    name, category, mode, overrides, *_ = entry
    where = f"preset '{name}'"
    if mode not in MODES:
        raise PresetError(f"{where}: unknown mode {mode!r}")
    for pid in overrides:
        if pid in ("mode", "bypass") or pid in NOT_STORED:
            raise PresetError(f"{where}: '{pid}' must not be set in the overrides")
        if pid not in PARAMS:
            raise PresetError(f"{where}: unknown parameter id '{pid}'")
        _check_value(where, pid, overrides[pid])

    params = dict(COMMON)
    params.update(MODES[mode])
    params.update(overrides)
    params["mode"] = mode

    scale = params["scale"]
    if scale == "Custom":
        if not any(params[n] for n in NOTE_IDS):
            raise PresetError(f"{where}: a Custom scale needs at least one enabled note")
    else:
        if any(n in overrides for n in NOTE_IDS):
            raise PresetError(f"{where}: note toggles may only be set with the Custom scale")
        mask = absolute_mask(SCALES[scale], KEYS.index(params["key"]))
        for n in range(12):  # exactly what applyScale() writes for a named scale
            params[NOTE_IDS[n]] = bool((mask >> n) & 1)

    for pid in PARAMS:
        _check_value(where, pid, params[pid])
        kind = PARAMS[pid][0]
        if kind == FLOAT:
            params[pid] = round(float(params[pid]), 3)

    # Engine constraints -------------------------------------------------------------------------
    quality = params["quality"]
    if params["retune"] < 0:
        if quality not in ANTICIPATION_QUALITIES:
            raise PresetError(f"{where}: negative Retune (anticipation) needs High or Ultra quality, not {quality}")
        if -params["retune"] > LOOKAHEAD_MS[quality]:
            raise PresetError(f"{where}: Retune {params['retune']} ms exceeds the {quality} lookahead "
                              f"({LOOKAHEAD_MS[quality]:.0f} ms)")
    if quality == "Live" and not LIVE_ENGINE_KEEPS_FORMANTS:
        if params["formantShift"] != 0.0 or params["formantPreserve"] != 100.0:
            raise PresetError(f"{where}: formant controls have no effect with Live quality")
    return params


def check_texts(entry) -> None:
    name, category, mode, overrides, desc, source, result, limits, key_req = entry
    where = f"preset '{name}'"
    if category not in CATEGORIES:
        raise PresetError(f"{where}: unknown category {category!r}")
    for label, text, max_len in (("name", name, 40), ("description", desc, 160), ("intendedSource", source, 160),
                                 ("intendedResult", result, 160), ("limitations", limits, 260),
                                 ("keyRequirement", key_req, 110)):
        if not isinstance(text, str) or not text.strip() or text != text.strip():
            raise PresetError(f"{where}: {label} is empty or has stray whitespace")
        if not text.isascii():
            raise PresetError(f"{where}: {label} must be plain ASCII")
        if len(text) > max_len:
            raise PresetError(f"{where}: {label} is {len(text)} characters (max {max_len}); keep it concise")
    for label, text in (("description", desc), ("intendedSource", source), ("intendedResult", result),
                        ("limitations", limits)):
        if not text.endswith("."):
            raise PresetError(f"{where}: {label} must be a full sentence ending with a period")


def check_honesty(entry, params: dict) -> None:
    name, _, _, _, _, _, _, limits, key_req = entry
    where = f"preset '{name}'"
    if params["midiMode"] != "Off" and "MIDI" not in key_req:
        raise PresetError(f"{where}: MIDI mode is on, so keyRequirement must say that MIDI notes are needed")
    if params["scale"] == "Custom" and "Custom" not in key_req:
        raise PresetError(f"{where}: Custom scale, so keyRequirement must explain the custom notes")
    if params["scale"] not in ("Chromatic", "Custom") and "Key" not in key_req:
        raise PresetError(f"{where}: the preset stores a scale, so keyRequirement must ask for the Key")
    if params["quality"] == "Live" and "Live quality" not in limits:
        raise PresetError(f"{where}: Live quality presets must state the Live engine limits")
    if params["quality"] == "Ultra" and "255 ms" not in limits:
        raise PresetError(f"{where}: Ultra quality presets must state their latency")


# Weighted distance between two complete parameter sets: roughly "number of meaningful steps" apart.
MIN_DISTANCE = 1.75
_CHOICE_WEIGHT = {"mode": 0.25, "quality": 1.5, "voice": 1.5, "retuneCurve": 0.5, "transition": 1.0, "midiMode": 1.5}
_STEP = {"referenceHz": 4.0, "transpose": 1.0, "fineTune": 20.0, "strength": 25.0, "flex": 10.0,
         "confidenceGate": 20.0, "stabilizer": 25.0, "vibrato": 30.0, "micro": 30.0, "sustainThreshold": 200.0,
         "formantShift": 60.0, "formantPreserve": 30.0, "inputGain": 3.0, "outputGain": 3.0, "mix": 20.0}


def _effective_mask(p: dict) -> int:
    if p["scale"] == "Custom":
        return sum(1 << n for n in range(12) if p[NOTE_IDS[n]])
    return absolute_mask(SCALES[p["scale"]], KEYS.index(p["key"]))


def _retune_axis(ms: float) -> float:
    return math.copysign(math.log1p(abs(ms) / 5.0), ms)


def distance(a: dict, b: dict) -> float:
    d = sum(w for pid, w in _CHOICE_WEIGHT.items() if a[pid] != b[pid])
    if a["scale"] != b["scale"]:
        d += 0.5
    d += 0.25 * bin(_effective_mask(a) ^ _effective_mask(b)).count("1")
    d += abs(_retune_axis(a["retune"]) - _retune_axis(b["retune"]))
    d += sum(abs(a[pid] - b[pid]) / step for pid, step in _STEP.items())
    # Parameters that only matter in some contexts are compared only where they can be heard.
    if a["flex"] > 0 or b["flex"] > 0:
        d += abs(a["flexKnee"] - b["flexKnee"]) / 15.0
    glide_a, glide_b = a["transition"] in ("Glide", "Steps"), b["transition"] in ("Glide", "Steps")
    if glide_a and glide_b:
        d += abs(a["transitionTime"] - b["transitionTime"]) / 50.0
    elif glide_a or glide_b:  # a long glide differs more from an instant or natural transition
        d += (a["transitionTime"] if glide_a else b["transitionTime"]) / 100.0
    if a["retune"] > 0 or b["retune"] > 0:
        d += abs(a["shortNoteResponse"] - b["shortNoteResponse"]) / 30.0
    if a["retune"] > 0 or b["retune"] > 0 or min(a["micro"], b["micro"]) < 100:
        d += abs(a["humanize"] - b["humanize"]) / 30.0
    if any(p["vibrato"] != 100 or p["micro"] != 100 for p in (a, b)):
        d += abs(a["naturalSustain"] - b["naturalSustain"]) / 30.0
    if any(p["flex"] > 0 or p["strength"] < 100 or p["retune"] > 0 for p in (a, b)):
        d += abs(a["pitchSustain"] - b["pitchSustain"]) / 30.0
    if a["quality"] != "Live" or b["quality"] != "Live":
        d += abs(a["releasePreservation"] - b["releasePreservation"]) / 30.0
    d += abs(a["vibDepth"] - b["vibDepth"]) / 20.0
    if a["vibDepth"] > 0 and b["vibDepth"] > 0:
        d += abs(a["vibRate"] - b["vibRate"]) + (0.5 if a["vibShape"] != b["vibShape"] else 0.0)
        d += abs(a["vibDelay"] - b["vibDelay"]) / 200.0 + abs(a["vibAttack"] - b["vibAttack"]) / 200.0
        d += abs(a["vibVariation"] - b["vibVariation"]) / 30.0
    # Round-2 controls
    d += sum(w for pid, w in (("engine", 1.5), ("vibSync", 1.0), ("chordMode", 1.5)) if a[pid] != b[pid])
    d += sum(1.0 for pid in ("holdNote", "midiVelocity", "formantFreeze", "limiter") if a[pid] != b[pid])
    d += sum(w for pid, w in (("vibratoOn", 1.5), ("outOfControl", 2.0), ("rescue", 2.0)) if a[pid] != b[pid])
    if a["rescue"] and b["rescue"]:
        d += (1.5 if a["rescueGuide"] != b["rescueGuide"] else 0.0) + sum(abs(a[pid] - b[pid]) / 25.0 for pid in ("rescueAmount", "rescueHold", "rescueLearn"))
    d += abs(a["limiterCeiling"] - b["limiterCeiling"]) / 3.0
    d += abs(a["formantContrast"] - b["formantContrast"]) / 30.0
    d += 0.5 if a["midiChannel"] != b["midiChannel"] else 0.0
    d += abs(a["dynamicFlex"] - b["dynamicFlex"]) / 20.0 + abs(a["longNoteResponse"] - b["longNoteResponse"]) / 25.0
    d += abs(a["durationSensitivity"] - b["durationSensitivity"]) / 30.0
    d += abs(a["stabHysteresis"] - b["stabHysteresis"]) / 20.0 + abs(a["stabPersistence"] - b["stabPersistence"]) / 50.0
    d += abs(a["vibratoRateScale"] - b["vibratoRateScale"]) / 0.25
    if a["humanize"] > 0 or b["humanize"] > 0:
        d += sum(abs(a[pid] - b[pid]) / 30.0 for pid in ("naturalness", "expressiveness", "pitchVariation", "transitionHumanize"))
    if a["vibDepth"] > 0 and b["vibDepth"] > 0:
        d += abs(a["vibRelease"] - b["vibRelease"]) / 200.0
    if a["chordMode"] != "Off" or b["chordMode"] != "Off":
        d += abs(a["chordGravity"] - b["chordGravity"]) / 25.0 + (0.5 if (a["chordRoot"], a["chordType"]) != (b["chordRoot"], b["chordType"]) else 0.0)
    return d


# ------------------------------------------------------------------------------------------------
# Drift check against the C++ sources (read-only; skipped when the sources are absent)
# ------------------------------------------------------------------------------------------------
def check_mirror_against_source() -> list[str]:
    notes = []
    layout_cpp = ROOT / "Source" / "Parameters" / "ParameterLayout.cpp"
    layout_h = ROOT / "Source" / "Parameters" / "ParameterLayout.h"
    scales_h = ROOT / "Source" / "DSP" / "HarmonicContext" / "Scales.h"
    if not (layout_cpp.exists() and layout_h.exists() and scales_h.exists()):
        return ["C++ sources not found: mirror check skipped"]
    cpp, header, scales = (f.read_text(encoding="utf-8") for f in (layout_cpp, layout_h, scales_h))

    cxx_mode = {"HardTune": "Hard Tune", "NaturalVibrato": "Natural Vibrato"}
    rows = re.findall(r"case Mode::(\w+):\s*v = \{([^}]*)\};", cpp)
    if not rows:
        notes.append("applyModeDefaults table not found in ParameterLayout.cpp: mode mirror not verified")
    for cname, values in rows:
        name = cxx_mode.get(cname, cname)
        source_row = tuple(float(x) for x in values.split(","))
        if name not in _MODE_TABLE or tuple(float(x) for x in _MODE_TABLE[name]) != source_row:
            raise PresetError(f"MODES mirror differs from applyModeDefaults for mode {name}: {source_row}")
    if rows and len(rows) != len(_MODE_TABLE):
        raise PresetError("applyModeDefaults and the MODES mirror list different modes")

    m = re.search(r"modeNames\(\)\s*\{\s*return \{([^}]*)\};", cpp)
    if m and re.findall(r'"([^"]+)"', m.group(1)) != MODE_NAMES:
        raise PresetError("mode names differ from modeNames() in ParameterLayout.cpp")

    found_scales = re.findall(r'\{\s*"([^"]+)",\s*(?:detail::bits\s*\(\{([^}]*)\}\)|0)\s*\}', scales)
    if found_scales:
        names = [n for n, _ in found_scales]
        if names != list(SCALES):
            raise PresetError(f"scale names differ from Scales.h: {names}")
        for n, degrees in found_scales:
            if SCALES[n] is not None and tuple(int(x) for x in degrees.split(",")) != SCALES[n]:
                raise PresetError(f"scale '{n}' differs from Scales.h")
    else:
        notes.append("scale table not found in Scales.h: scale mirror not verified")

    voices = re.findall(r'\{\s*"([^"]+)",\s*[\d.]+,\s*[\d.]+\s*\}', header)
    if voices and voices != VOICES:
        raise PresetError(f"voice profiles differ from ParameterLayout.h: {voices}")

    checked = 0
    for pid, lo, hi, default in re.findall(
            r'make_unique<F> \(pid \(id::(\w+)\), "[^"]*", R \(([-\d.]+)f, ([-\d.]+)f[^)]*\), ([-\d.]+)f', cpp):
        kind, spec, dflt = PARAMS[pid]
        if (float(lo), float(hi), float(default)) != (spec[0], spec[1], dflt):
            raise PresetError(f"range or default of '{pid}' differs from createLayout()")
        checked += 1
    m = re.search(r"neg = ([\d.]+)f, pos = ([\d.]+)f", cpp)
    d = re.search(r'pid \(id::retune\), "[^"]*", retuneRange\(\), ([-\d.]+)f', cpp)
    if m and d and (-float(m.group(1)), float(m.group(2)), float(d.group(1))) != (*PARAMS["retune"][1], PARAMS["retune"][2]):
        raise PresetError("Retune range or default differs from createLayout()")
    for pid, choices, default in re.findall(
            r'make_unique<C> \(pid \(id::(\w+)\), "[^"]*", juce::StringArray \{([^}]*)\}, (\d+)', cpp):
        kind, spec, dflt = PARAMS[pid]
        if re.findall(r'"([^"]+)"', choices) != spec or spec[int(default)] != dflt:
            raise PresetError(f"choices or default of '{pid}' differ from createLayout()")
        checked += 1
    if checked < 25:
        notes.append(f"only {checked} parameter definitions recognised in createLayout(): partial range check")
    return notes


# ------------------------------------------------------------------------------------------------
def main() -> None:
    notes = check_mirror_against_source()

    names, files, descriptions = set(), set(), set()
    composed = []
    for entry in P:
        name, category, desc = entry[0], entry[1], entry[4]
        check_texts(entry)
        if name in names:
            raise PresetError(f"duplicate preset name '{name}'")
        names.add(name)
        file_name = f"{slug(category)}--{slug(name)}.json"
        if file_name in files:
            raise PresetError(f"preset '{name}' collides with another file name ({file_name})")
        files.add(file_name)
        if desc in descriptions:
            raise PresetError(f"preset '{name}' repeats another preset's description")
        descriptions.add(desc)
        params = compose(entry)
        check_honesty(entry, params)
        composed.append((entry, params, file_name))

    closest = (float("inf"), "", "")
    near = []
    for (ea, pa, _), (eb, pb, _) in itertools.combinations(composed, 2):
        dist = distance(pa, pb)
        if dist < closest[0]:
            closest = (dist, ea[0], eb[0])
        if dist < MIN_DISTANCE:
            near.append(f"  '{ea[0]}' ~ '{eb[0]}': {dist:.2f}")
    if near:
        raise PresetError("near-duplicate presets (distance < %.2f):\n%s" % (MIN_DISTANCE, "\n".join(near)))

    # Everything is valid: rewrite the output folder.
    if OUT.name != "Factory" or OUT.parent.name != "Presets":
        raise PresetError(f"refusing to clear unexpected folder {OUT}")
    if OUT.exists():
        shutil.rmtree(OUT)
    for (name, category, mode, overrides, desc, source, result, limits, key_req), params, file_name in composed:
        doc = {
            "schema": SCHEMA, "schemaVersion": SCHEMA_VERSION, "name": name, "category": category,
            "description": desc, "intendedSource": source, "intendedResult": result, "limitations": limits,
            "keyRequirement": key_req, "author": AUTHOR, "version": VERSION,
            "parameters": {pid: params[pid] for pid in PARAMS if pid not in NOT_STORED},
        }
        folder = OUT / slug(category)
        folder.mkdir(parents=True, exist_ok=True)
        with open(folder / file_name, "w", encoding="utf-8", newline="\n") as f:
            f.write(json.dumps(doc, indent=2, ensure_ascii=False) + "\n")

    counts = {c: 0 for c in CATEGORIES}
    for entry, _, _ in composed:
        counts[entry[1]] += 1
    print(f"{len(composed)} factory presets written to {OUT}")
    for c in CATEGORIES:
        print(f"  {c}: {counts[c]}")
    print(f"closest pair: '{closest[1]}' / '{closest[2]}' (distance {closest[0]:.2f}, minimum {MIN_DISTANCE})")
    for n in notes:
        print(f"note: {n}")


if __name__ == "__main__":
    main()
