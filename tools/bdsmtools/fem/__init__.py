# -- Tools / fem: the modes of vibrating bodies, computed offline ----------------------------------
# OBJECT:    the package that computes a body's modes away from real time: their frequencies and
#            damping, their shapes where other parts push on the body, and what each one radiates.
# INVARIANT: nothing here runs in the engine or needs it: the modules compute with numpy and scipy
#            and do not import bdsmcore, the engine's Python module.
# ENFORCED:  structural (this file imports nothing); convention for the modules.
# SEE:       docs/DESIGN.md, "Offline Python toolchain and data formats" (the plan); ADR-0004 (the
#            full modal board, from a generator of its own until finite elements replace it);
#            core/src/assemblies/board_standin.cpp (the C++ side of today's board);
#            tests/python/test_board_standin.py.
"""Modes of vibrating bodies: an analytic soundboard now, FEM modal analysis to come (M10).

    board_standin.py    the soundboard the piano stands on today: a rectangular plate whose modes
                        are known in closed form, with bridges and mics; the Python reference of
                        the C++ generator
    standin_tables.py   the tables on which ADR-0002 rests the bridge, computed on that board

Not implemented yet: the finite elements (FEM), with the library scikit-fem, at milestone M10
(materials and calibration). They are for plates, membranes, bars and shells whose modes have no
closed form, above all a real soundboard, with its ribs and its bridge as bodies of their own. The
body is cut into small elements, its modes are solved for, and their frequencies, damping, shapes at
the points where other parts push, and radiation weights are written to mode tables (.bdsmt files)
for the core to load.

ADR-0004's full board is to come before that, and is not here yet either: a plate with an explicit
bridge, a maple beam glued along the points where the strings land. Its generator goes into this
package too (the ADR's question 1).
"""
