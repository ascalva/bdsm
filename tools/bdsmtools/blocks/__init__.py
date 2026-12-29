# -- Tools / blocks: the full soundboard, played in blocks of 32 samples ---------------------------
# OBJECT:    the package that makes, from a whole soundboard's table, the numbers with which the
#            engine can play every mode of it live, and that proves them.
# INVARIANT: every mode that the engine steps for the full board is in a block table, up to a
#            frequency that is chosen, each at its own frequency, decay and level, and the others by
#            what they give at rest; nothing here changes the whole board's table.
# ENFORCED:  test: tests/python/test_blocks.py; every table that is written has been through
#            check.py, proof.py and felts.py (make.py), or its recipe says that it has not.
# SEE:       docs/adr/0012 (why there is a board between the simple one and the full one, and how
#            good it has to be: section 9); bdsmtools.fem.mode_table (the whole board's table).
"""The full soundboard, played in blocks of 32 samples.

The full board has some 8,000 modes, and each of 472 rows (236 strings, up and down and across)
pushes all of them and is moved by all of them. Taken sample by sample, as the engine's FullBoard
does it, that is several times more than a computer can do while somebody plays. But the bridges
move in smooth curves, modes of neighboring frequencies have shapes and courses that are alike, and
what the board answers within 32 samples can be worked out once and for all. So the same modes can
be played with a small part of the work, almost exactly. How much "almost" is, check.py says; that
no mode can ever give energy, proof.py proves.

The way of a table through this package, which is also the order in which to read it:

    stepped.py      the whole board at one sample rate, as the engine has it when it goes sample by
                    sample: the numbers that all others are measured by; and how its highest modes
                    become a spring
    courses.py      one mode over a block of 32 samples; references, anchors, resistances
    points.py       the points on the bridges that carry the motion of all rows
    design.py       what may be chosen (`Spec`); patterns along the bridges and in time; every
                    number that is played
    strings.py      a piano's strings, with the felts of their dampers, as the engine steps them
    closing.py      the loop with the strings, and what its rounding asks of the resistances
    play.py         the numbers at work, in plain numpy
    table.py        the file and what is in it
    check.py        the 18 limits of ADR-0012 9, two more for the lowest octaves, and those for a
                    board that all strings hold along themselves
    many_digits.py  the balance of energy of one mode, with 60 digits
    proof.py        the same for every mode, and for all that is not a mode
    growth.py       how many motions of some strings on a board grow under felts that hear the
                    bridge a block late
    felts.py        what such felts can give back of what the board takes
    make.py         the command that goes all this way

    uv run python -m bdsmtools.blocks.make WHOLE.bdsmt
"""
