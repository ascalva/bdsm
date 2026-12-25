# -- Render / Overrides: a scene's free-form fields written onto a bdsmcore spec -------------------
# OBJECT:    apply_overrides, which sets the fields a scene names ("string": {"tension_n": 700}) on
#            the bdsmcore object they belong to; apply_string_overrides, the same for a string;
#            spec_fields, the names they may set.
# INVARIANT: a name that is no data field, a value of another kind than the field's, and a value the
#            binding refuses each raise SceneError naming the scene's field; nothing is rounded: a
#            number with a fraction never becomes an integer field.
# ENFORCED:  test: tests/python/test_render.py's "test_override_values_must_match_the_field_type",
#            "test_coupling_overrides_set_only_coupling_fields" (a string_key's overrides);
#            tests/python/test_piano.py's "test_a_scene_the_engine_refuses_names_the_field",
#            "test_a_loss_that_nothing_reads_is_refused" and
#            "test_bare_ends_that_nothing_reads_are_refused".
# SEE:       engine.py (a string_key's string, hammer, board, coupling); piano.py (a piano's keys).
"""Scene overrides of a bdsmcore spec object: which fields it has, and setting them safely.

A scene can change any field of a string or a hammer by its C++ name, without the schema listing
them: the schema would have to follow every change of the C++ structs. The price is that the names
and kinds must be checked here, against the object itself, when the scene is built.
"""

from __future__ import annotations

from collections.abc import Iterable
from typing import Any

from .scene import SceneError


def spec_fields(obj: Any) -> tuple[str, ...]:
    """The data fields of a bdsmcore spec object: its properties with a setter. Methods
    (speed_for_velocity) and read-only values (mu, f0) are not fields."""
    return tuple(
        sorted(
            name
            for name, v in vars(type(obj)).items()
            if isinstance(v, property) and v.fset is not None and not name.startswith("_")
        )
    )


def _is_json_number(value: Any) -> bool:
    """value is a JSON number: Python's bool is an int, JSON's true is not."""
    return isinstance(value, int | float) and not isinstance(value, bool)


def _same_kind(current: Any, value: Any) -> bool:
    """value can replace current: a bool for a bool, a number (not a bool) for a number, a
    list of numbers for a list (the binding checks its length; it took true as 1.0)."""
    if isinstance(current, bool):
        return isinstance(value, bool)
    if isinstance(current, int | float):
        return _is_json_number(value)
    if isinstance(current, list):
        return isinstance(value, list) and all(_is_json_number(v) for v in value)
    return True


def _json_kind(value: Any) -> str:
    """What a scene calls a value of this kind, for an error message."""
    if isinstance(value, bool):
        return "boolean"
    if isinstance(value, list):
        return "array of numbers"
    return {int: "integer", float: "number"}.get(type(value), type(value).__name__)


def apply_overrides(
    obj: Any, overrides: Any, path: str, allowed: Iterable[str] | None = None
) -> None:
    """Set each scene override on obj, a bdsmcore spec object, or raise SceneError naming it.
    allowed: the field names to accept (default: every data field of obj)."""
    if not isinstance(overrides, dict):
        raise SceneError(f"{path}: must be an object")
    names = tuple(allowed) if allowed is not None else spec_fields(obj)
    for name, value in overrides.items():
        where = f"{path}.{name}"
        if name not in names:
            raise SceneError(f"{where}: unknown field (known: {', '.join(names)})")
        current = getattr(obj, name)
        if not _same_kind(current, value):
            raise SceneError(f"{where}: must be of type {_json_kind(current)}, got {value!r}")
        if isinstance(current, int) and not isinstance(current, bool) and isinstance(value, float):
            if not value.is_integer():
                raise SceneError(f"{where}: must be an integer, got {value!r}")
            value = int(value)
        try:
            setattr(obj, name, value)
        except (TypeError, ValueError) as e:  # the binding's own checks (detune length)
            reason = str(e).splitlines()[0] if str(e) else type(e).__name__
            raise SceneError(f"{where}: {value!r} is not accepted ({reason})") from None


def apply_string_overrides(s: Any, overrides: Any, path: str) -> None:
    """apply_overrides for a string, which also refuses a loss that nothing would read: a string
    loses by the law of what it is made of (loss_law true, the piano's default) or by two fitted
    numbers, b1 and b2, and the constants of the other one change nothing. Turning the law off asks
    for both numbers, since the piano's strings have none of their own. (loss_winding is taken on a
    plain string too, where it does nothing: one block may set it for all keys.)

    In the same way it refuses what only a rod has (its shear modulus, its bare ends, a winding that
    stiffens it) on a string that is none. A wound string of the piano with rod false has its copper
    up to the pins and a core that it does not stiffen, which is all that the formula knows."""
    by_law, by_waves = s.loss_law, s.rod
    apply_overrides(s, overrides, path)
    for name in ("shear_pa", "bare_near_m", "bare_bridge_m", "winding_stiffens"):
        if name in overrides and not s.rod:
            raise SceneError(
                f"{path}.{name}: not read while the string's rod is false; set rod to true with it"
            )
    if by_waves and not s.rod:
        s.bare_near_m = s.bare_bridge_m = s.winding_stiffens = 0.0
    if by_law and not s.loss_law and not {"b1", "b2"} <= set(overrides):
        raise SceneError(
            f"{path}.loss_law: false needs b1 [1/s] and b2 [s] beside it, the two numbers by which "
            "the string then loses"
        )
    law = ("loss_q", "loss_bending", "loss_winding", "loss_ends_m_n")
    unread = ("b1", "b2") if s.loss_law else law
    for name in unread:
        if name in overrides:
            now, other = ("true", "false") if s.loss_law else ("false", "true")
            raise SceneError(
                f"{path}.{name}: not read while the string's loss_law is {now}; "
                f"set loss_law to {other} with it"
            )
