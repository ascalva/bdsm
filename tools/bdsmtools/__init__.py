# -- Tools / bdsmtools: the offline side of the engine, in Python ----------------------------------
# OBJECT:    the Python package of what is done away from real time: rendering scenes to files,
#            measuring the renders, and computing the data the C++ core is built from or tested
#            against.
# INVARIANT: importing bdsmtools loads none of its packages, and not bdsmcore either, the engine's
#            Python module: what needs no engine runs where none was built.
# ENFORCED:  structural (this file imports nothing); convention: a module that needs bdsmcore
#            imports it inside the functions that use it.
# SEE:       docs/DESIGN.md, "Offline Python toolchain and data formats" (the plan); README.md,
#            "Render" (the commands); bindings/python (bdsmcore); tests/python (the tests).
"""Offline tools for the physical-modeling engine (installed as ``bdsmtools``).

The C++ core makes the sound, and Python reaches it through the module bdsmcore. These tools work
around it, where time does not press: they feed it scenes, measure what comes out, and do the
physics that is slow and needs doing only once.

Subpackages:
    render     scenes (an instrument and what is played on it), MIDI and WAV files, the
               ``bdsmrender`` command, and the scripts that write the listening sets
    analysis   measurements of sounds, for the tests and the listening reviews: partials, decay,
               contact times, centroid, loudness, sympathetic resonance, spectrograms; and the
               program that measures how finely each key's hammer contact must be stepped
    fem        the modes of vibrating bodies that have formulas: the analytic soundboards on which
               the piano stands today; and the file in which modes come to the engine
    body       the piano's body from its shape and its wood, by finite elements: a soundboard with
               ribs and bridges (ADR-0010)
    air        the air around a body: what it pushes back, and how it gets into the body's modes
    impedance  still empty: the bores of wind instruments (milestone M9, winds)
    calibrate  still empty: fitting the models to recordings (milestone M10)

``from bdsmtools import *`` brings in analysis and render only. The others are imported by name.
"""

__all__ = ["analysis", "render"]
