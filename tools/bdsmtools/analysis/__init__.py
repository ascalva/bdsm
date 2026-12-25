# -- Tools / analysis: measurements on rendered sounds and on what a render records ----------------
# OBJECT:    the package of the measurements: each module turns signals or telemetry (the forces and
#            energies a render records beside its sound) into numbers, a table or a picture.
# INVARIANT: importing the package loads none of its modules, and only one of them runs the
#            engine: substep_table.py, which imports bdsmcore when it renders.
# ENFORCED:  structural (this file imports nothing); convention: the other modules take arrays.
# SEE:       docs/DESIGN.md, "Testing and acceptance criteria"; the tests of the modules, in
#            tests/python: test_features.py, test_t9.py, test_substep.py, test_render.py.
"""Feature extractors used by the tests: every audio claim needs a number from here.

    features.py        a partial's frequency, decay and amplitude; contact times; the spectral
                       centroid; the loudness
    t9.py              sympathetic resonance: how much of a struck string's energy a held one takes
                       up, and how much a damper takes away (the acceptance test T9)
    substep_table.py   how wrong a hammer contact is when it is computed K times per sample; writes
                       the table from which the core's substep_count() gives a key its K
    plots.py           a spectrogram as a picture, for listening reviews

Not here: the renders themselves (bdsmtools.render), and the fitting of a model to recordings
(bdsmtools.calibrate, not written yet).
"""
