# -- Tools / mics: what the engine needs to know to make a microphone's filters, computed offline --
# OBJECT:    the package that turns a soundboard and the air around it into the two files from which
#            the engine makes the filters of a microphone at any place.
# INVARIANT: nothing here runs in the engine or needs it: the modules compute with numpy and scipy
#            and do not import bdsmcore, the engine's Python module.
# ENFORCED:  structural (this file imports nothing); convention for the modules.
# SEE:       ADR-0007 (the microphones: why, and the formulas; its part 13 for those that move);
#            bdsmtools.fem (the soundboard); bdsmtools.air (what the same air does to the board);
#            core's output/mic_builder.hpp and output/mic_filters.hpp (what the engine makes of the
#            files); the tests, tests/python/test_mics_*.py.
"""Live microphones: the part that is worked out once.

A microphone can be dragged while notes ring. For every new place the engine needs new filters, from
the forces on the bridges to the sound at that place, some 60 times a second. That is possible
because most of the work does not depend on the place. It is done here, once for each board and each
state of the lid, and ends in two files.

    shapes.py     the board's modes with their shapes: the file that board_table.py leaves
    body.py       the same for a computed board, from the two files that body/table.py leaves
    outline.py    the line around such a board with few corners, and as convex polygons
    patterns.py   the few ways in which the bridges move, onto which the forces are gathered
    bands.py      up to 14 kHz, where sound goes straight: the board's answer to a sound field
    fields.py     below, where sound bends round the lid: the file that the solver of the air leaves
    air.py        what the board gives to the point sources that stand for the piano there
    case.py       the walls: rim, lid and floor
    kinds.py      how eight generic microphones differ from an ideal one
    packing.py    large matrices in 8 and 16 bits
    make.py       the command that puts the files together, and what is in them
"""
