# -- Tools / fem: the modes of vibrating bodies, computed offline ----------------------------------
# OBJECT:    the package that computes a body's modes away from real time: their frequencies and
#            damping, their shapes where other parts push on the body, and what each one radiates.
# INVARIANT: nothing here runs in the engine or needs it: the modules compute with numpy and scipy
#            and do not import bdsmcore, the engine's Python module.
# ENFORCED:  structural (this file imports nothing); convention for the modules.
# SEE:       docs/DESIGN.md, "Offline Python toolchain and data formats" (the plan); ADR-0004 (the
#            full modal board, from the generator here until finite elements replace it);
#            core/src/assemblies/board_standin.cpp (the C++ side of the simple board);
#            tests/python/test_board_standin.py, test_bridged_board.py and test_mode_table.py.
"""Modes of vibrating bodies: two soundboards now, FEM modal analysis to come (M10).

    board_standin.py    the simple soundboard, on which the piano can be played live: a rectangular
                        plate whose modes are known in closed form, with bridges and mics; the
                        Python reference of the C++ generator
    standin_tables.py   the tables on which ADR-0002 rests the bridge, computed on that board

    plate_functions.py  the same plate's modes, thin or thick, as building blocks for a board that
                        has no closed form
    bridge_beam.py      a bridge: its curve on the board, its wood, its section
    bridged_board.py    the full soundboard (ADR-0004): plate and bridges together, their modes, and
                        what every string's place on the bridge does
    near_field.py       what the modes send to a microphone, near or far
    board_table.py      the command that computes the full board, with its air (bdsmtools.air) if
                        one wants it, and writes its table
    mode_table.py       the table's file (.bdsmt), for this body and any other

Not implemented yet: the finite elements (FEM), with the library scikit-fem, at milestone M10
(materials and calibration). They are for plates, membranes, bars and shells whose modes have no
closed form, above all a real soundboard, with its ribs and its bridge as bodies of their own. The
body is cut into small elements, its modes are solved for, and what the engine needs of them goes
into the same kind of table.
"""
