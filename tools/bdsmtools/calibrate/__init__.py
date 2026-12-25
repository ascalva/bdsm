# -- Tools / calibrate: fitting the models to recordings (not written yet) -------------------------
# OBJECT:    the place of the tool that will find the parameters of an instrument's model from
#            recordings of a real one.
# INVARIANT: it holds no code yet, so nothing depends on it.
# ENFORCED:  structural (there is nothing to import).
# SEE:       docs/DESIGN.md, "Offline Python toolchain and data formats" (this tool);
#            core/src/assemblies/piano_tables.cpp (the placeholder values it is to replace).
"""Calibration against reference recordings (milestone M10). Not implemented yet.

The piano's strings, hammers and felts have placeholder values today, of the size the literature
gives for a concert grand (core/src/assemblies/piano_tables.cpp). At milestone M10 (materials and
calibration) this tool is to follow the partials of recorded notes and to fit, note by note,

- f0, the fundamental a string would have without its stiffness, and B, the inharmonicity: how far a
  stiff string's partials lie above the multiples of f0 (f_n = n f0 sqrt(1 + B n^2));
- the decay of each partial, and the two stages, first fast and then slow, in which a piano's note
  dies away.

The recordings are to be permissively licensed ones (for example the Salamander Grand Piano, CC-BY)
or the project's own.

Neighbors: bdsmtools.analysis.features measures a single partial (measure_partial), for the tests.
"""
