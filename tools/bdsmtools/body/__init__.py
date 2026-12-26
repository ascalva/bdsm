# -- Body / Package: a piano's body, computed from its shape and its wood --------------------------
# OBJECT:    the body of a piano, computed from its shape and its wood: the soundboard with its ribs
#            and bridges, cut into triangles, and every mode of it (ADR-0010).
# INVARIANT: none of its own; it exists so that its parts have a name.
# ENFORCED:  structural (no code).
# SEE:       wood.py, layers.py, stack.py (what a square meter of a board resists and weighs);
#            triangle.py, mesh.py (what moves in the plane); model.py, modes.py (the equations and
#            their solution); board_mesh.py, soundboard.py, pianos.py (a board from its parts, and
#            a certain one from its file); table.py (what the engine reads of it, and the command);
#            bindings/python/body_matrix.cpp (the C++ part); ADR-0010; docs/CODE-DOCS.md.
"""A piano's body by finite elements.

A soundboard is a thin panel with ribs glued under it and bridges on top. How it moves is decided by
its shape and its woods alone, so its modes can be calculated: at which frequencies it likes to
vibrate, in which shapes, and what each of them loses. That goes in steps, one file each:

    wood.py       how stiff wood is, along the grain and across, and what it loses
    layers.py     what a square meter of a pile of layers resists and weighs
    stack.py      the pile at one place of a soundboard: bridge, panel, rib
    triangle.py   polynomials on a triangle, and the integrals of their products
    mesh.py       a flat shape made of triangles, and the numbers of their nodes
    model.py      the equations of motion of the whole body, and its modes near a frequency
    modes.py      all its modes up to a frequency, slice by slice, counted
    board_mesh.py a soundboard cut into triangles along its ribs and bridges
    soundboard.py a soundboard from its parts, and what the strings and the losses need of it
    pianos.py     a certain piano's soundboard, from its file of numbers in pianos/
    table.py      the engine's table of it: with the strings behind the bridge, the loss, the air

The sums over thousands of triangles, and the sparse equations, are done by bdsmbody, a small module
in C++ (bindings/python/body_matrix.cpp).
"""
