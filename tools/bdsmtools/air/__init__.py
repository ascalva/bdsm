# -- Tools / air: what the air does to a body that moves in it, computed offline -------------------
# OBJECT:    the package that puts the air into the modes of a vibrating body before the engine
#            ever sees them.
# INVARIANT: nothing here runs in the engine or needs it: the modules compute with numpy and scipy
#            and do not import bdsmcore, the engine's Python module.
# ENFORCED:  structural (this file imports nothing); convention for the modules.
# SEE:       ADR-0008 (the instrument's air: why, and the formulas); ADR-0007 (what the microphones
#            hear through it); bdsmtools.fem (the bodies); tests/python/test_air_answers.py,
#            test_air_fold.py and test_air_board_table.py.
"""The air around an instrument, for the tables that the engine reads.

    answers.py      what the air pushes back when a board moves: the file in which the solver of the
                    air leaves it, and its values on a body's modes
    fold.py         a body and its air as one set of modes, which takes the place of the body's own
    check_fold.py   the command that holds the real soundboard with its air against the numbers of
                    ADR-0008

Not here yet: the solver that computes the answers. It comes with the microphones that hear the
board through the same air (ADR-0007). Until then the answers are files made by the test programs
of ADR-0008, 200 MB for each state of the piano's lid. They are not in the repository. So a table
with air cannot be made again from the repository alone; the table names the file that it was made
with by its SHA-256.
"""
