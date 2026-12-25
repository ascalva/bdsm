# ADR-0020: The name

- Status: accepted on 2026-12-24, in the owner's words (section 1).
- Decides: what the project is called, in texts and in the code.
- Changes no design decision, no number and no bit of sound.

## 1. The name

The project is the **Bounded Dissipative Solver and Modeler**, BDSM for short. The owner decided: "the project slug can be bdsm, but
the project name can be the expanded name, in the readme the full name with the acronym can be shown", and for the code: "every
reference or name that uses pm core, pm, pm engine should be changed to bdsm". The README says what each of the four words stands for.

## 2. How it is written

| Where | Form |
| --- | --- |
| titles, and the first mention in a text | Bounded Dissipative Solver and Modeler (BDSM) |
| after that | BDSM, without an article |
| the plug-ins | BDSM Piano, BDSM Kit, BDSM Winds, BDSM Resonator FX |
| addresses, codes, file names | `bdsm` |
| C++ | namespace `bdsm`, includes `"bdsm/..."`, macros and CMake options `BDSM_...`, targets `bdsm_...` |
| Python | `bdsmcore`, `bdsmtools`, the command `bdsmrender`, the package `bdsm` |
| formats | `bdsm-scene/2`, `bdsm-piano-state/1`; computed modes in `.bdsmt` files, whose first bytes are `BDSMTAB` |

The plug-ins' maker has the full name, and their settings lie in a folder with the short one. Their codes stay placeholders until the
first release (`plugin/identity.cmake`).

## 3. What was there before

Until 24 December 2026 the project was called PM Engine, with `pm` as the prefix in its code. Commits, the titles of old pull requests and
links to them keep that name, and the repository's old address forwards. No repository is ever opened under it again, since that would
end the forwarding. Scenes, saved states and mode tables with the old names are not read any more; none was ever released.
