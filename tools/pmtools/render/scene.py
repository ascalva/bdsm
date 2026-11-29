"""Scene files: load, validate against scenes/schema/scene.schema.json, merge events."""

from __future__ import annotations

import json
from dataclasses import dataclass
from pathlib import Path
from typing import Any

from .midi import NOTE_OFF, NOTE_ON, MidiFile

SCHEMA_ID = "pm-scene/1"


def _schema_path() -> Path:
    # Source checkout layout: <repo>/tools/render/scene.py -> <repo>/scenes/schema.
    here = Path(__file__).resolve()
    for parent in here.parents:
        candidate = parent / "scenes" / "schema" / "scene.schema.json"
        if candidate.exists():
            return candidate
    raise FileNotFoundError("scenes/schema/scene.schema.json not found")


def validate_scene(scene: dict[str, Any]) -> None:
    """Validate with jsonschema when it is installed (dev dependency); else basic checks."""
    try:
        import jsonschema
    except ImportError:
        if scene.get("schema") != SCHEMA_ID or "assembly" not in scene or "name" not in scene:
            raise ValueError("scene is missing schema/name/assembly") from None
        return
    schema = json.loads(_schema_path().read_text())
    jsonschema.validate(scene, schema)


@dataclass(frozen=True)
class SceneEvent:
    time_s: float
    kind: str  # "note_on", "note_off", "strike"
    note: int = 60
    velocity: int = 0
    speed_mps: float | None = None


def load_scene(path: str | Path) -> dict[str, Any]:
    scene = json.loads(Path(path).read_text())
    validate_scene(scene)
    return scene


def scene_events(scene: dict[str, Any], midi: MidiFile | None = None) -> list[SceneEvent]:
    """Scripted scene events plus MIDI note events, sorted by time."""
    events: list[SceneEvent] = []
    for ev in scene.get("events", []):
        events.append(
            SceneEvent(
                time_s=float(ev["time_s"]),
                kind=ev["type"],
                note=int(ev.get("note", scene["assembly"].get("note", 60))),
                velocity=int(ev.get("velocity", 0)),
                speed_mps=ev.get("speed_mps"),
            )
        )
    if midi is not None:
        for ev in midi.events:
            if ev.kind == NOTE_ON:
                events.append(SceneEvent(ev.time_s, "note_on", ev.data1, ev.data2))
            elif ev.kind == NOTE_OFF:
                events.append(SceneEvent(ev.time_s, "note_off", ev.data1, ev.data2))
    events.sort(key=lambda e: (e.time_s, 0 if e.kind == "note_off" else 1))
    return events
