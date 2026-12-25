# -- Tools / impedance: the bores of wind instruments (not written yet) ----------------------------
# OBJECT:    the place of the tool that will turn the shape of a wind instrument's bore into the
#            data the core needs to play it.
# INVARIANT: it holds no code yet, so nothing depends on it.
# ENFORCED:  structural (there is nothing to import).
# SEE:       docs/DESIGN.md, "Wind assembly" (the model) and "Offline Python toolchain and data
#            formats" (this tool).
"""Transfer-matrix bore impedance and vector fitting (milestone M9). Not implemented yet.

For the wind instruments, which milestone M9 brings. A reed, or a player's lips, feel the air column
in front of them through its input impedance Z_in(omega): the pressure at the mouthpiece per unit of
the flow into it, both of them oscillating at omega [Pa s/m^3]. The tool is to compute it from the
bore's shape and to put it into a form the core can run:

- a transfer matrix for each piece of the bore (cylinder, cone, open or closed tone hole, bell),
  which relates pressure and flow at its two ends; multiplied together, with the radiation at the
  open end, they give Z_in for one fingering;
- vector fitting (Gustavsen and Semlyen 1999), by the library scikit-rf or by code of the project's
  own, which fits Z_in with 10 to 30 pairs of poles, under the condition that the result is passive:
  it never gives back more energy than was put in.

Every pair of poles is then a mode, so the core can load the bore as it loads any vibrating body,
through a port that gives pressure for flow.

Neighbors: bdsmtools.fem, the same task for solid bodies.
"""
