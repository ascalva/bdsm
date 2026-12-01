"""Offline tools for the physical-modeling engine (installed as ``pmtools``).

Subpackages:
    render     scene loading, MIDI and WAV I/O, the ``pmrender`` CLI
    analysis   feature extractors used by tests (partials, decay, centroid, loudness)
    fem        modal analysis of plates, membranes, bars (M10)
    impedance  transfer-matrix bores and vector fitting (M9)
    calibrate  partial tracking and fitting against recordings (M10)
"""

__all__ = ["analysis", "render"]
