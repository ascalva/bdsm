# ADR-0010: The concert grand, and a piano's body computed from its shape and its wood

- Status: accepted on 2026-12-24, proposed the day before: questions 1 to 3 as recommended; 4 and 5, which are
  smaller, were decided on the 23rd (section 11). A design with a working prototype; nothing of it is in the engine
  yet.
- Decides: what the second piano, the concert grand, is made of and when it comes; how soundboard, ribs, bridges, rim,
  case and frame become the tables that the engine plays; with which tools; in which steps; how we know that it is
  right; what a computed board for the first piano, the Steinway B, would need.
- Builds on: ADR-0004 (the full board: every mode, every string at its own place on the bridge), ADR-0012 (the live
  board, made from the same table), ADR-0002 (Q7, the rim), ADR-0005 (how modes are stepped), ADR-0006 (the strings),
  the physics roadmap (4.2 to 4.4, questions 12, 13 and 15).
- Leaves to others: the way from the board to the microphones (ADR-0007), the air and the lid (ADR-0008), the tables
  of strings that are not alike all along, such as wound ones with bare ends (ADR-0006, section 6), the strings' pull
  along themselves (ADR-0009).
- Evidence: `artifacts/adr0010/`, on this machine only; its `INDEX.md` names the script behind every number,
  `SOURCES.md` every published one. "Estimate" means composed from measured parts.

## 1. In one page

**Two grands.** There will be two grands to choose from; you decided that on 23 December 2026. The first is a Steinway
B, the second a concert grand. In scenes and in the plug-in they have neutral names after their length in centimeters,
`grand_211` and `grand_274`; the makers are named only where a number comes from them. The B has its own strings. Its
soundboard was at first the plate you chose by ear (ADR-0012, question 6): a rectangle, calculated by a formula, with
one factor on its stiffness that stands for the ribs, the curved rim and the bass bridge as well as one number can.
Since 26 December 2026 it is a computed one too, scaled from the concert grand's (section 7). The concert grand is the
subject of this ADR. Its soundboard is *computed* from the shape, the ribs, the bridges and the wood of a real one. So
its own resonances decide which notes sing and which fall fast, as on every real piano.

**What the concert grand is made of:**

| Part | Where its numbers come from |
| --- | --- |
| Soundboard with ribs and bridges | the drawing, the sizes and the weights of a grand built in Hamburg, published in a dissertation, with measurements on that very instrument |
| 243 strings: length, wire, winding and pull, key by key | a published table of a Hamburg grand of 2.74 m. They belong to that bridge: with them all hammers stand in one line, to a centimeter or two (section 7) |
| Hammers | the engine's, with its strike points for grands, which are fractions of each string's own length |
| The arch of the board | since 26 December 2026: measured on a Hamburg concert grand, in its rim (section 6) |
| Rim, case, iron frame | not yet: steps 2 and 3 (section 10) |
| Lid, air, microphones | ADR-0007 and ADR-0008; they get this board's shape |

**You can hear it,** as far as it is, in `artifacts/adr0010/renders/listen/`: the first eleven bars of Bach's Prelude
in C three times, equally loud. First today's strings on the plate you chose, then the same strings on the concert
grand's board, then the whole concert grand. The microphones are ADR-0007's, with the lid on its long stick, the rim
and the floor, and without a room: close over the strings in `prelude_lid_close.wav`, two meters from the rim on the
audience's side in `prelude_lid_2m.wav`. They replace `prelude_three.wav` of 23 December. There the boards sounded as
if set into an endless wall, without lid, rim and floor, and that made the grand darker than it is.

*From the first take to the second* only the board changes. The grand's board rings longer, most of all in the upper
half: the typical note from C4 to B4 needs 1.6 seconds to fall by 20 dB instead of 0.8, from C5 to B5 1.0 instead of
0.3. It is quieter, by about 4 dB, which the files make up for. Equally loud, it is fuller in the bass and clearer
above. Around 125 Hz it has 6 to 7 dB more, around 1 kHz 3 to 4, around 2 kHz 1 to 2, and around 250 and 500 Hz about
the same (2 dB less at 250, from two meters). Around 4 kHz it has 3 dB more close to the strings and 1 dB less from
two meters. *From the second take to the third* the strings change, and much less is different, at most 1 dB in any
octave up to 4 kHz. The longer and tighter strings have purer overtones (at C3 the twentieth is 37 cents sharp instead
of 92), and the last chord fades a little faster.

Beside measured pianos neither board wins on every count (section 6). The concert grand is closer in how hard its
bridge is to move, in how fast the partials from 400 Hz to 3.2 kHz die away, and in how a note begins, where the
plate's highs come too early. The plate is closer below 400 Hz, where the grand's partials ring too long. That the
concert grand rings longer is as it should be in part: it is larger, so its bridge is harder to move. For a piano of a
Steinway B's size the plate is about right in this (section 6).

**The idea.** Cut the body into small pieces, each simple enough to calculate, and let the computer join them: the
method of *finite elements*. Out come the body's *modes*, the patterns in which it can vibrate, each with a frequency,
a decay and a shape. That is exactly what the engine already plays. The slow part is done once, offline; the piano
then loads a table, as it loads today's.

**How right it is.**

| | Computed | Measured on the same instrument |
| --- | --- | --- |
| The first three resonances of the board in its rim, without strings | 59, 87 and 124 Hz | 56 to 59, 80 to 84 and 114 to 120 Hz |
| The next four, to which nothing was fitted | 147, 170, 206 and 234 Hz | 151, 174, 211 and 246 Hz |
| The same with the strings holding the bridge | 72, 98 and 136 Hz | 74 to 76, 98 to 106 and 136 to 149 Hz |
| How much force it takes to move the bridge at B3, below and above 1 kHz | 2,200 and 2,100 kg/s | 2,300 and 1,900 kg/s |
| The same at F2 | 1,300 and 2,400 kg/s | 1,300 and 2,100 kg/s |
| How far a high sound (3 to 4 kHz) runs over the board until a third of it is left | 0.79 m | 0.85 m |

Two numbers were set by these measurements: where the rim holds the board (first row), and how much the board loses
beside what its woods lose (last row). All others are published or, in a few cases, assumed (section 7). What fits
least: at A♯6 the computed bridge is 1.6 times too hard to move, and between 1 and 1.6 kHz sound runs too far over the
board, 3.1 m instead of 2.1. What is still missing is the arch of the board and the strings' pressure on it, the rim's
own motion, the frame and the air. They come in steps.

**Amended 2026-12-26.** The first three rows lay a board without air beside one that was measured in air. Section 6 puts
that right and adds the arch and the strings' steel, which were missing. With them the seven resonances of the first two
rows lie at 55, 86, 124, 153, 175, 211 and 240 Hz, and the first three with strings at 68, 104 and 150 Hz.

**What it costs.** Once, a night of computing: about seven hours on two cores, with up to 13 GB of memory (estimates).
The table takes about 1.4 GB, nearly all of it for the microphones. This board has 13,415 modes, the plate 7,835, so a
render takes about 1.7 times as long. And the concert grand plays *offline first*: its live board needs a little more
than the four fast cores that ADR-0012 gives it on your Mac (section 5).

**What was asked** (section 11). You said yes to all three on 24 December 2026:

| | Question | Recommended, and decided |
| --- | --- | --- |
| 1 | When does the concert grand come? With its computed board alone, as soon as the full board plays; or with rim and frame in M10? | The board alone, soon: a branch about as large as a step of M3. M3 does not wait for it |
| 2 | A computed board for the Steinway B too? Not all of its sizes are published. The bridge follows from its strings; the rest can be scaled from the concert grand | Yes, right after the concert grand: half a day's work and a night of computing (estimates). It would be the right kind of board, though not that very piano's; and being smaller, it should also play live |
| 3 | At 96 kHz, may the computed board's modes end at 21.6 kHz, as at 48? You approved modes up to 43.2 kHz there (ADR-0004) | Yes |

Two smaller questions, which change nothing that you would hear, were settled on 23 December under your permission for
minor changes: the tools are our own elements, so there is no new dependency, and the large tables are computed on
your Mac. And one thing needs no decision now: which measurements you could make or find (section 8).

## 2. What the body does, and what has to be calculated

A string by itself is nearly silent. It pulls at the bridge, the bridge moves the soundboard, and the board moves the
air. Three things about the board decide what you hear:

- **How easily the bridge moves where a string crosses it.** That sets how fast the string gives its energy away, so
  how loud and how long the note is. It changes from note to note, because the board has resonances, and each mode
  moves some places of the bridge more than others.
- **How the bridge joins the strings**: the two-stage decay of a unison and the halo under the pedal.
- **How the board's motion becomes sound** at a place in the room. That is ADR-0007's subject; it needs the shape of
  every mode.

All three follow from the modes. Below about 1 kHz a piano board swings as a whole, like a plate that the ribs have
made stiff across the grain. Above that half a wave gets shorter than the distance between two ribs, and the board
falls apart into strips that vibrate between them ([Ege and Boutillon](https://ar5iv.arxiv.org/html/1210.5109)). No
formula covers both. Today's stand-in smears the ribs into the plate, which can only be right below 1 kHz. So ribs,
panel and bridges have to be calculated as what they are.

## 3. The model

### 3.1 The parts

| Part | How it is calculated | Step |
| --- | --- | --- |
| **Panel**: spruce, 9 mm in the middle, 6 mm at the edge | A thick plate that bends, shears and stretches, stiff along the grain and soft across it | 1 |
| **Ribs**: spruce, glued under the panel across its grain, thinner toward the ends | Solid wood through their height; they bend, shear and pull at the panel's surface. Their distances are those of a real grand, from 14 cm in the middle to 10 in the treble: that gathers the modes above 1 kHz in a few of the fields between them ([Ege, Boutillon and Rébillat 2013](https://arxiv.org/abs/1212.2323)) | 1 |
| **Bridges**: maple, 31 mm wide, 38 mm high in the treble and 52 in the bass | Solid wood through their height, along their real curve, the grain following it. The strings press on the top, so the bridge's own tilt and squeeze are in it. The bend that joins the two at the tail passes over the panel without touching it, as on the real board. The steel pins add their weight, 0.45 kg in all | 1 |
| **The strings behind the bridge**, between it and the hitch pins | Springs that hold the bridge (section 5) | 1 |
| **Arch and pressure**: the board is slightly arched, by one to one and a half centimeters once it is in the rim, and the strings press on it | The arch couples bending and stretching (written and tested); the pressure is a load in the wood that changes its stiffness. Both work against the rim, so the board is flat until the rim is there. (Since 26 December 2026 the arch is in, as it was measured: section 6) | 2 |
| **Rim and case**: a massive frame of laminated hardwood | Step 1 holds the board where it lies on the rim, 1.6 cm inside its edge (2.8 cm since 26 December 2026, section 6), in its place and against tilting (*clamped*). A real rim gives way a little; section 6 shows how much that matters. Step 2 puts the rim in as wood | 2 |
| **Iron frame** | Plates and beams of cast iron, joined to the rim and to both ends of the strings | 3 |
| **Lid, floor and air** | ADR-0007 and ADR-0008 | theirs |

### 3.2 Layers of wood

Where a rib runs under the panel and a bridge over it, the board is a stack of three layers. The prototype cuts the
board into flat triangles and says, for each triangle, how the motion runs *through* the stack: the panel's
cross-sections stay straight but may tilt (a thick plate); in a rib and in a bridge the motion is a curve of second
and third degree through their height, joined to the panel's surface. Everything in the plane of the board is a
polynomial of fifth or sixth degree in each triangle, so few and large triangles do. The energy of bending, stretching
and shearing is added up through the layers. Where a rib gets thinner toward its end, the layers follow the slope of
its back. Appendix A has the formulas.

**Checked against solid wood.** A piece of soundboard, 0.36 by 0.45 m and 8 mm thick, with two ribs, was also
calculated as solid wood in three dimensions. How much higher the layers' frequencies lie, median (largest):

| | up to 1 kHz | 1 to 3 kHz | 3 to 5 kHz | 5 to 8 kHz |
| --- | --- | --- | --- | --- |
| without a bridge | +1.1% (2.0) | +1.3% (2.0) | +0.6% (2.2) | +0.4% (1.6) |
| with a bridge | +1.2% (1.2) | +1.7% (3.4) | +1.2% (3.1) | +0.5% (2.1) |
| with a bridge, ribs also of third degree | +0.7% (0.7) | +0.8% (2.6) | +0.5% (1.5) | +0.1% (1.5) |

So the layers cost one or two percent in frequency, on this piece. Right under a force they are a little stiffer than
solid wood, which also dents: pressed on 5 mm of its length, the bridge's top gives way 12 to 19% too little. A second
test piece stands for ribs that get thinner: a strip of panel with one rib, against a side view in two dimensions
whose elements follow the taper. Its first three modes agree within 1.4%, and with smaller triangles within 0.6%. The
whole grand has not been calculated in three dimensions.

### 3.3 What wood loses

Each mode dies away because wood warms a little when it bends. Along the grain spruce loses little, across it four
times as much, and in shear three times as much: 0.51, 2.16 and 1.64% of the energy in each radian of the vibration,
which is about a sixth of a full swing
([Woodhouse, after measurements with McIntyre](https://euphonics.org/10-3-3-material-damping-and-complex-moduli/)).
How much of a mode's stiffness comes from which of these follows from its shape, and the prototype adds that up for
every mode. For maple I found nothing and assumed 0.7, 2 and 1.5%. The grand's modes then lose 1.0 to 1.5%.

Real boards lose more than their wood does. The grand of section 6, glued into its rim, lost 2.6 to 4.5% at its first
six resonances (read from the widths of the peaks in the published curves). The board of a Fazioli lost 0.8 to 2%
hanging free, and 1.6 to 8% in its rim
([Corradi and others 2017](https://miccoli.faculty.polimi.it/preprints/soundboard-20160727.pdf)). A finished upright
lost 1 to 3%, 2.3% on average ([Ege, Boutillon and Rébillat 2013](https://arxiv.org/abs/1212.2323)). Where the
additional part goes is not settled: into the rim, the glue, the strings' ends or the air. So the prototype adds 2% to
every mode, until step 2 calculates what the case takes and ADR-0008 what the air takes. (Since 26 December 2026: in
the strung piano the additional part goes into the other strings, section 6.) The table says so. How much
one adds is heard in the lower half of the keyboard: the typical note of the octave from C2 needs 6.2 s to fall by 20
dB, with 1% added 7.1 and with 3% 5.2; in the octave from C3 it is 2.8, 3.1 and 2.7 s. From C4 on it hardly counts:
there the board's resonances overlap, and how easily the bridge moves then no longer depends on how fast each of them
dies away.

Up to a few hundred hertz the loss shows in the widths of the resonances. Above 1 kHz they run into each other, but
there is another sign: the more a wave loses on its way, the faster the sound falls off with the distance from the
place that is driven. On the grand of section 6 that was measured up to 5 kHz, with about 1,300 microphones 10 cm
above the board and 15 driven places on the bridge. A falling exponential was fitted to it, $e^{-\kappa r}$ over the
distance $r$. I did the same with the computed modes. $\kappa$ per meter:

| | 0.5 to 1 kHz | 1 to 1.6 | 1.6 to 2.1 | 2.1 to 3 | 3 to 4.2 | 4.2 to 5 |
| --- | --- | --- | --- | --- | --- | --- |
| Measured | 0.44 | 0.48 | 0.51 | 0.94 | 1.18 | 1.32 |
| Computed, 1% added | 0.26 | 0.27 | 0.34 | 0.79 | 1.08 | 1.29 |
| **Computed, 2% added** | 0.31 | 0.32 | 0.42 | 0.92 | 1.27 | 1.48 |
| Computed, 4% added | 0.42 | 0.42 | 0.56 | 1.11 | 1.52 | 1.77 |
| Computed, by the rule below | 0.33 | 0.36 | 0.47 | 0.94 | 1.21 | 1.40 |

So from 2 to 5 kHz the 2% are right, give or take one, and the loss doesn't grow toward the highs. Below 2 kHz the
real board loses more, 5 to 6% in all. Part of that goes into the air; where the rest goes is open, and the rim is the
first suspect.

A recorded Steinway B speaks against growing losses too. Two microphones hear each of its notes, one over the bass
strings and one over the treble strings. How the difference between them changes with the string's place tells how
fast the highs die out on their way: by 2 ± 2 dB a meter from 1.5 to 3 kHz, 6 ± 1 from 3 to 6, and 4 ± 1 from 6 to
9.5. The computed grand has −1 ± 3, 8 ± 2 and 9 ± 2 (with lid, rim and floor, through ADR-0007's microphones). If the
added losses grew to 6% at 4 kHz and 8% at 8, it would have 0, 10 and 15.

**The rule for step 1.** What a mode gives the air can be calculated from its shape. It is 0.7 to 0.8% from 180 to 850
Hz, most between 850 Hz and 2.4 kHz, 1.2 to 1.5%, and 0.4 to 0.7% above (each face in an endless wall). So step 1
splits the loss: wood, glue and rim together take 2.5% at every frequency, and each mode's own sound comes on top.
That is the table's last row: closer to the measurement in all six bands. (Every other number in this text still has
the 2%, except in section 6 how strong the highs are and how a note begins. The two sums differ by at most 0.7%.) This
settles what ADR-0008 left open (its section 11): the wood's share is 2.5%. The plate you chose would give the air 3
to 4% from 600 Hz to 1.5 kHz, about three times as much as this grand, so ADR-0008 lets the air see its modes weakened
(5.1): its waves are faster than sound there, while ribs keep a real board's waves slower. The computed board needs no
such correction.

## 4. Every mode, and none missing

The body of a grand has thousands of modes in the audible range. A solver that finds "most" of them would leave holes
in the sound. So they are found in slices of frequency, 120 at a time, and counted: for any frequency a factorization
of the body's stiffness tells exactly how many modes lie below it (Sylvester's law of inertia). Two neighboring slices
must deliver just that many, or another slice is put in between. Where a coarser mesh hands over to a finer one, the
modes are joined by their number and not by their frequency: the two meshes put the same mode at slightly different
frequencies, and by frequency 30 modes would get lost at 10 kHz.

How many there are, and what it takes to find them (the concert grand):

| Elements, along and across the grain | Numbers to find | Modes below 1, 5, 10 and 21.6 kHz | One factorization | Memory for it |
| --- | --- | --- | --- | --- |
| 64 by 50 mm, fifth degree | 195,000 | 67, 953, 2,876 | 2 s | 0.5 GB |
| 45 by 35 mm, sixth degree | 442,000 | 67, 964, 3,086 | 5 s | 1.4 GB |
| 34 by 24 mm, sixth degree | 769,000 | 68, 966, 3,115, 13,124 | 9 s | 2.6 GB |
| 34 by 17 mm, sixth degree | 1,045,000 | 68, 966, 3,122, 13,415 | 17 s | 3.5 GB |

On a panel whose modes are known the second mesh is half a percent high at 10 kHz and the finest one half a percent at
21.6 kHz. For the whole table, 13,415 modes, the second mesh serves up to 10 kHz and takes about an hour. Above that
94 slices on the finest mesh take four minutes each, six hours in all. Both are estimates for two cores. The times are
measured, on an earlier version of the grand with matrices of about the same size.

**Amended 2026-12-26 (minor).** One mesh serves for all modes now, the third of the table. A coarser one for the modes
below 10 kHz saves half an hour of the concert grand's five hours of computing, and leaves a seam. It puts every mode
there 0.7% too high (0.63 to 0.76%, by the 143 modes that were calculated on both). Joined by number, no mode was lost
and none was there twice, but 95 modes stood between 9.9 and 10 kHz where there should be 54.

## 5. From modes to the engine's table

- **Where a string presses.** Each string gets the motion of the bridge's top, down and sideways: ADR-0004's port. It
  meets the bridge at its front pin, 10 mm before the bridge's middle, and its force is spread over the next 10 mm of
  wood, because a force at a single point would sink into the calculated wood without limit as the mesh gets finer.
  Both lengths are assumed. The table keeps the third direction too, along the string, for ADR-0009.
- **The strings behind the bridge.** Every string goes on from the bridge to its hitch pin. The engine doesn't have
  that part. It holds the bridge like a spring (the string's tension over its length), and it is part of the body
  here. I assume a third of the speaking length, from 6 to 30 cm. Since 26 December 2026 it ends 3 cm before the edge
  of the wood at the latest, and it also holds the bridge along itself, by its steel (section 6).
- **The strings that sound** are not in the body. The engine's strings push back at the bridge themselves. In the
  body's modes they would be counted twice.
- **What lies above the last mode** still gives way a little under a slow push. The table holds the board's complete
  static give, from one more solution of the same equations, and the engine carries what is missing by modes near the
  end of the band (ADR-0012 3.6).
- **The air** that the board has to push slows its low modes and takes energy from them. ADR-0008 has a tool that adds
  this to any board's table. For the grand the air has to be solved once, for its own outline.
- **The microphones.** ADR-0007 computes its filters from the motion of the panel's face, so the table needs that too:
  every mode on a grid fine enough for the waves that air can carry, 3 cm at low frequencies and 6 mm at 21.6 kHz.
- **How large the table is.** For the strings 13,415 modes with 729 numbers each (243 strings, three directions): 78
  MB. For the microphones about 1.3 GB. DESIGN.md has large tables computed by the build server. For this one that
  would take many hours in many pieces. So it is computed on your Mac, published with a release and found by its hash;
  the server checks small boards. GitHub takes files up to 2 GB.
- **The live board** (ADR-0012) is made from this table by the same tool as from today's. A board with real ribs has
  more modes above 1 kHz than the plate, because the panel moves between the ribs: about 3,120 below 10 kHz instead of
  1,884. The shared points hardly get more, about 150 instead of 130. So the live board's work is about 390,000
  products a sample each way, where question 6's plate has 202,000. By ADR-0012's measured times its threads then need
  18 µs of a sample's 20.8 if there are four, and 23 if there are three; ADR-0007's four microphones add 3
  (estimates). That ADR allows them 16.2. So four fast cores are not quite enough for this board, and clearly too few
  for its microphones as well.
- **A coarser setting for live playing.** On the live board a few broad modes per key stand for all modes from 10 kHz
  on (ADR-0012 3.3). If they begin at 8 kHz, the grand needs about 240,000 products: 13 µs on four threads, 16 with
  the microphones, and 16 on three threads. But then the prototype's table misses 11 of the 15 limits of ADR-0012,
  section 9. From C6 up, for example, the sound after a blow is off by 23% for one partial in twenty, where 12% is
  allowed. The plate misses nine of 17 in this setting and none in the approved one, so this is the setting's price
  and not the grand's.
- **So the concert grand plays offline first,** and the Steinway B live and offline. Step 1 times its live board on a
  quiet Mac, as approved and in the coarser setting. Should only the coarser one fit, it needs your yes, because it
  misses limits you approved.

**Amended 2026-12-26 (minor).** The live board's patterns are now fitted to the board band by band (ADR-0012, note at the
end of 3.2). With them the concert grand's live board takes 320,000 products a sample each way instead of 390,000, and
the board for the Steinway B 165,000, where the plate has 225,000. That comes from fewer modes below 10 kHz: 1,978 on
the B's board with its air, 2,383 on the plate.

## 6. How right it is

**The method** agrees with known answers wherever there are any: a thick plate, a shallow cap of a sphere, another
solver, a finer mesh. Appendix A.8 lists the checks.

**A caution.** All numbers for the grand in this section come from the coarsest mesh of section 4. Its modes are right
to about 1% up to 5 kHz. Near 10 kHz they lie about 5% too high, and one in thirteen is missing. The table that the
engine would play is computed on the finer ones.

**The same instrument, measured while it was built.** For a dissertation Niko Plath followed two concert grands
through a factory in Hamburg and measured the soundboard at every stage
([2019](https://ediss.sub.uni-hamburg.de/handle/ediss/6308)). It has the drawing with all ribs and the bridge, the
ribs' distances, section and taper, the thickness of the panel, the weights of the parts, and the places of 15 strings
on the bridge. The computed grand has these numbers (section 7). So it can be held against its own original:

| | Computed | Measured |
| --- | --- | --- |
| Glued into the rim, no strings: the first three | 59, 87 and 124 Hz | 56, 80 and 114 Hz with a shaker; 59, 84 and 120 Hz with a hammer at B3 |
| With strings and frame: the first three | 72, 98 and 136 Hz (only the strings' hold on the bridge, with [a Hamburg concert grand's own strings](https://www.moypiano.com/ptg/pianotech.php/2011-July/037900.html)) | 74, 98 and 136 Hz; when the piano was finished 76, 106 and 149 |

The first row has the one fitted number of this table: where the board is held. The drawing marks the rim's inner
edge, about 5 cm inside the edge of the wood. If the board were held along that line, against moving and against
tilting, its first three modes would lie at 71, 106 and 146 Hz; if it could tilt there, at 64, 91 and 131. The real
ones are lower than both: a rim gives way a little, and so does the glue. I hold the board against tilting, but 3.6 cm
farther out, 1.6 cm inside the edge of the wood. That was set by the first three resonances. The next ones follow by
themselves: 147, 170, 206 and 234 Hz computed, 151, 174, 211 and 246 measured with a hammer at F2. (One more, at 197
Hz, is 10 dB weaker at that place; the measured curve doesn't show it.)

The fitted number stands for two things at once: for a rim that gives way, and for the arch, which is left out. With
an arch of 11 m radius, as I read it off one drawn cross-section of the real board, and an edge that can't move at
all, the first mode would lie at 73 Hz instead of 59. If the edge could slide in the board's plane, the arch would
hardly count (2 Hz). Step 2 has to part them.

The strings behind the bridge are short and therefore stiff, and their length is assumed: with a quarter to half of
the speaking length the first three modes lie at 69 to 74, 95 to 100 and 134 to 138 Hz. A string also holds the bridge
along its own direction, by the stiffness of its steel. Step 1 leaves that out (it is ADR-0009's subject); with it the
three lie at 74, 108 and 151 Hz.

**Amended 2026-12-26: where the board is held, the arch, and the strings' steel.**

*A mistake.* The 3.6 cm above were found by laying modes that were calculated without air beside resonances that were
measured in it. Air moves with the board and makes it heavier: it lowers the first three modes by 8.4, 5.0 and 3.4%.
With the air counted, and with the arch below, the board is held 2.4 cm outside the rim's inner edge, which is 2.8 cm
inside the edge of the wood:

| In the rim, no strings, with air | The seven resonances, Hz | Apart (rms) |
| --- | --- | --- |
| Measured with a hammer | 59, 84, 120, 151, 174, 211, 246 | |
| Held 3.6 cm outside the rim's inner edge | 51, 80, 117, 142, 164, 199, 226 | 7.2% |
| Held 2.4 cm outside it | 55, 86, 124, 153, 175, 211, 240 | 3.1% |

(The one mode more that the measured curve doesn't show lies at 200 Hz now.)

*The arch* is in the calculation now, as it was measured. The same dissertation shows how high a board stands over its
whole surface when it is glued into its rim (Fig. A.9). It is not the cap of a sphere that I had read off one
cross-section. It is nearly a cylinder, 14 mm high, whose crest runs with the strings from the hammers toward the tail.
Across the strings the board bends with a radius of 14.8 m, along them with one of 88 m. The lowest mode is one long
half wave along that crest, and this arch does not raise it: with it the first three modes lie 3 to 4 Hz lower than on
a flat board. (The authors of the upright below calculated its lowest mode with an arch of 43 m radius and without one,
and got 88 Hz both times.) The strings press the board down with about 1.8 kN, by less than a millimeter. That moves none
of the first eight modes by more than 0.3 Hz.

*The strings' steel.* Between the bridge and its hitch pin every string is a short rod of steel. All of them together
hold the bridge along themselves with 314 MN/m; across themselves, by their tension, they hold it with 1.8. So the top of
the bridge can hardly move in the strings' direction, and every motion in which it rocks that way gets stiffer. With
air, arch and the whole strings, their speaking parts too, the first three modes lie at 68, 104 and 150 Hz. Measured
were 74, 98 and 136 with strings and frame, and 76, 106 and 149 on the finished piano.

*The speaking parts* of the strings have the same steel: 143 MN/m here, and 138 on the board for the Steinway B, where
300 lie behind the bridge. It is counted nowhere yet. The body leaves it out, because the engine's strings are to bring
it themselves (ADR-0009 6.2), and that is not built. It does little. On the Steinway B's board it moves the first two
modes by 0.4 and 1.0 Hz. The power that five notes from A0 to C6 can give to that board, up and down, changes by at most
0.4 dB in every band up to 500 Hz; nobody has looked above that. The speaking parts' *pull* is in the engine's strings
already. With every string counted as a spring it lifts the first mode by 2.5 Hz on the Steinway B's board and by 1.9 on
this one. A string is such a spring only far below its own pitch. Taken at the mode's own frequency it is 1.7 and 0.5
Hz, so that every first mode with strings in this section stands about 1 Hz too high.

*How long the silent ends are* is assumed, a third of the speaking length and 6 to 30 cm, and the first mode hangs on it:

| The first mode with air, arch and strings | Ends three quarters as long | As assumed | Half as long again |
| --- | --- | --- | --- |
| The board for the Steinway B; recorded: 78 to 83 Hz | 82.0 Hz | 79.5 Hz | 76.8 Hz |
| This one; measured: 74 Hz, on the finished piano 76 | 70.6 Hz | 68.1 Hz | 65.5 Hz |

(Computed on the coarser mesh for trying things out. On the finer one, which the finished tables have, the Steinway B's
board has 78 Hz where this has 79.5, and the concert grand's 67 where this has 68.)

The dissertation's pictures don't show the hitch pins, but the drawings set a limit, because the pins stand before the
rim. So no silent end goes farther than 3 cm before the edge of the wood, along its string from its own place on the
bridge. That shortens five strings here, those of the five lowest keys, to 26 cm at the least, and thirty on the
Steinway B's board, those of its ten lowest keys and of the six lowest on the treble bridge, to 14 cm at the least.
All of them had 30 cm before, and some ended beyond the wood's edge. On the Steinway B's board the correction raises
the lowest mode by half a hertz, and how easily the strings' places move changes by less than 0.3 dB in every third of
an octave from 80 to 800 Hz (mean over all strings). Here it moves the first three modes by less than 0.1 Hz.

For the upper 35 notes of this model a rebuilder gives the lengths of their own new design, from a quarter of the
speaking length to all of it ([Overs](https://overspianos.com.au/testa.html)). The assumed ones are 0.7 to 1.3 times
theirs, and equal to them in the median. For the tenor and the bass I found no numbers.

*What stays open.* The lowest mode is still 7% too low without strings and 8 to 10% with them (9 to 12% on the finer
mesh), and nothing in the board explains it. The rim as a part of the body (step 2) is the next thing to try.

**A rim of wood, tried on 26 December 2026.** Take the case as curved beams, with nothing in it fitted: a maple rim 8 cm
thick and 32 cm high, the belly rail, five braces and the keybed, 172 kg on three legs, and the board glued to it where
the glue ends. Such a case has as many modes as were measured on the Fazioli, 22 below 191 Hz where that has 20. On this
concert grand it is wrong. The measured curves have single peaks at 59, 84 and 120 Hz; the case splits them into six, at
43, 58, 74, 87, 91 and 129. How far the computed curve of the struck bridge lies from the measured one, 30 to 450 Hz:

| | at B3 | at F2 |
| --- | --- | --- |
| A rim that stands still, the board held where the glue ends | 8.2 dB rms | 8.7 |
| The case of beams, its wood losing 4% or 2% | 6.5 to 7.0 | 7.8 to 8.3 |
| **A rim that stands still, the board held 2.4 cm outside its inner edge** | **5.8** | **5.4** |

So this rim hardly moves, and the held line says well enough what it does. The case is no answer to the lowest mode
either, which it moves by 1 Hz at most. Rim and case as wood stay in step 2, in M10.

Two other pianos fit less closely, as other shapes do. A concert grand's bare board was measured at 49, 67, 89 and, as
the eighth, 184 Hz ([Conklin](https://www.speech.kth.se/music/5_lectures/conklin/howdoes.html)), where ours has 59,
87, 124 and 234. The board of a Fazioli F278, hanging free on a cable, has 39 modes below 386 Hz and ours 41, the
lowest at 12, 19 and 28 Hz there and at 15, 27 and 36 here
([Corradi and others 2017](https://miccoli.faculty.polimi.it/preprints/soundboard-20160727.pdf)). In its case it has
34 below 348 Hz where ours has 14, because the case moves with the board there. That is step 2's.

*An upright's board* was published with all its sizes
([Ege, Boutillon and Rébillat 2013](https://arxiv.org/abs/1212.2323)). The authors' own model is made of thin shells,
which can't shear, and has 28, 52, 93 and 167 modes below 722, 1,155, 1,728 and 2,733 Hz. Ours, simplified in the same
way, has 22 to 23, 43 to 46, 78 to 85 and 156 to 167; with wood as it is, soft in shear, 32, 65, 129 and 297. So thin
shells miss almost half of a board's modes at 2.7 kHz. One thing does not fit: our first seven modes lie 8 to 23%
above theirs. Where their bridges and bars run I could only read off a drawing.

**How hard the bridge is to move.** This number, the *impedance*, says how much force a string needs to move the
bridge at a given speed. On the grand in its rim it was measured with a small hammer, and a sensor sat on the bridge
about 1.5 cm beside the blow. Computed the same way, in kg/s (geometric means):

| | 200 to 500 Hz | 500 to 1,000 | 1 to 2 kHz | 2 to 3 kHz | 3 to 5 kHz |
| --- | --- | --- | --- | --- | --- |
| B3, measured | 2,200 | 2,300 | 2,000 | 1,800 | 1,400 |
| B3, computed | 2,100 | 2,300 | 2,200 | 2,000 | 1,800 |
| F2, measured | 1,000 | 1,900 | 2,000 | 2,200 | 2,700 |
| F2, computed | 1,100 | 1,900 | 2,400 | 2,500 | 2,600 |

There is also a map of 14 places along the bridge. From 200 Hz to 1 kHz the computed bridge is typically within a
factor of 1.2 of the measured one; at the worst place, A♯6, it is 1.6 times too hard to move. Nothing was fitted to
these numbers. Two cautions. Above 3 kHz the computed ones depend on the place to the centimeter (at B3 from 1,300 to
1,750). And the published curves are in decibels, with a zero that I had to assume; by another figure of the
dissertation the measured numbers may lie 15% lower than they stand here.

Question 6's plate, as you hear it today, has about 1,300 kg/s from C4 up, and 2,000 to 3,000 in the bass. So in the
middle and the treble it takes, up to 3 kHz, about one and a half times as much from the strings as this grand does.
For a smaller piano that is about right: the scaled board of a Steinway B (section 7) has 1,570 to 1,690 kg/s from F2
to B5 (200 Hz to 1 kHz), and the plate, with the glue line of its next table, 1,350 to 1,660. So the plate keeps the
bridges it was chosen with. Another concert grand was measured at E2: 2,500 kg/s below 1 kHz and 3,700 above it
(Conklin, read off his curves in [Ege and Boutillon](https://ar5iv.arxiv.org/html/1210.5688)); ours has 3,000 and
2,200 there. Uprights have about 1,000.

*An open question from ADR-0004* was whether a computed bridge gets easier to move above 2.5 kHz. Ours does. Counting
only the motion that takes energy from the strings, at their own places from G2 up, it has 2,000 kg/s from 2 to 3 kHz,
1,700 from 3 to 5, 1,200 up to 7.5 and 900 up to 9 kHz. The strings press near its front edge, and the bridge rocks:
in its middle the last three are 2,100, 1,600 and 1,200. The real bridge gets easier to move at B3 too, and at F2 it
doesn't.

**How strong the highs are.** On real pianos this differs widely. Where the microphones of two recorded grands stood,
close over the strings, the sound for a given force falls on a Steinway B by 5 dB at 2.5 kHz, 10 at 3.5 and 14 at 5
kHz, against the middle (260 to 1,480 Hz); on a Yamaha C5 it stays level within 2 dB up to 6 kHz. (Both read from
single notes with our strings and hammers, so they also depend on how hard one takes the hammers; ADR-0011 has that
question.) Our two boards are heard here by ADR-0007's exact microphones, with the lid on its long stick, the rim and
the floor. At those places both stay level up to 8.5 kHz like the Yamaha, the computed grand within 1.5 dB and the
plate within 2. Two meters from the rim, on the audience's side, the grand still does so within 4 dB, as does an
upright that was measured at 2 m ([Wogram](https://www.speech.kth.se/music/5_lectures/wogram/inputimp.html), read off
the drawing). There the plate is 5 dB too loud around 2.5 kHz and 8 dB too soft around 7.

That the plate does so well close to the strings is the work of ADR-0007 and ADR-0008. From about 500 Hz on its waves
are faster than sound, and fast waves are good loudspeakers. Left to itself the plate would give 5 to 12 dB more sound
than the grand from 630 Hz to 2.5 kHz, for the same force. So these two ADRs let the air see its fast modes weakened.
With that 2 to 4 dB are left close to the strings (8 around 630 Hz), and 2 to 7 at 2 m (11 around 2.5 kHz). The
computed board needs no such help.

**How a note begins.** A piano's sound takes a few milliseconds to build up, and a note whose highs are there at once
sounds plucked. ADR-0007's test 14 measures it at the places of the recorded Steinway's microphones: our loud notes
C4, E4, G4, C5, E5 and C6, and all loud notes from C4 to B6 of the two recorded grands (medians). The plate stands in
the case of ADR-0007, the computed board in a case along its own outline. In the octaves around 1 and 2 kHz both stay,
from the first millisecond on, within 2 dB of the range between the two real pianos. The octave around 4 kHz, in dB
against the loudest 4 ms of the note:

| Milliseconds after the beginning | 0.5 | 1 | 2 | 4 |
| --- | --- | --- | --- | --- |
| The Steinway B | −10 | −6 | −1 | +2 |
| The Yamaha C5 | −9 | −5 | −1 | +2 |
| Question 6's plate | −2 | +1 | +2 | +3 |
| **The computed board** | −7 | −3 | 0 | +3 |

On the plate the waves run so fast that all of it sounds almost at once. With ribs, and slower waves between them,
more than half of its lead is gone. What is left, 2 to 3 dB in the first half millisecond, is still open: the Steinway
B's own strings and other felts on the hammers change it by only about 1 dB.

**How long notes last.** Every note meets the board's resonances in its own way, so single notes scatter by a factor
of five and more, on real pianos as here. Even the typical note of an octave says little about one board: move all
resonances by one or two percent, as another plank of the same wood would, and it changes by up to a factor of two. So
each number here is the middle of the twelve notes on nine boards, whose resonances are moved by up to 4% either way;
in brackets the range of the nine. The strings are tuned unevenly, as you chose them on 2026-12-23. Time to fall by 20
dB, in seconds:

| | C2 to B2 | C3 to B3 | C4 to B4 | C5 to B5 | C6 to B6 |
| --- | --- | --- | --- | --- | --- |
| The old plate on the full board, the old losses in the strings | 1.3 (1.1 to 1.7) | 1.0 (0.8 to 1.1) | 0.54 (0.42 to 0.73) | 0.37 (0.34 to 0.46) | 0.22 (0.17 to 0.30) |
| Question 6's plate, the losses of ADR-0006 | 4.3 (3.3 to 5.7) | 2.1 (1.4 to 2.7) | 0.80 (0.61 to 1.31) | 0.31 (0.25 to 0.50) | 0.16 (0.13 to 0.20) |
| The computed board, the same strings | 6.2 (5.0 to 6.6) | 2.8 (2.5 to 3.3) | 1.6 (1.4 to 2.0) | 1.03 (0.85 to 1.18) | 0.38 (0.34 to 0.49) |
| **The concert grand**: the computed board, its own strings | 4.6 (3.7 to 5.1) | 2.7 (2.4 to 3.0) | 1.4 (1.3 to 1.9) | 0.95 (0.84 to 1.04) | 0.32 (0.26 to 0.40) |

The Prelude's grand is one of the nine, the unmoved one: with its own strings the three octaves of the list from C3 on
have 2.5, 1.3 and 1.0 s there, on the plate 2.1, 0.8 and 0.3. (The dissertation also gives the decay of every note of
the finished instrument, but not over which part of the fall it was read, so I leave it out.)

*Beside two real pianos* (ADR-0012, Appendix D, has the method; both comparisons are good to about 20%). On a grand of
which 1,511 partials were measured, those below 1.6 kHz fall in the first two seconds 1.2 times as fast as the concert
grand's and 1.1 times as fast as those of today's strings, on either board. On five notes of a Yamaha concert grand a
line through the first six seconds gives how long the whole tone takes to fall by 60 dB. The concert grand takes 1.03
times as long on average, the plate 0.98, but single notes take from 0.6 (C6) to 1.2 times as long (C4); our first
partials ring 1.25 times too long, the plate's 1.16. So these averages don't decide between the two.

*Beside the recorded Steinway B* the highs can be compared too. Ten loud notes from C3 to C7, 204 partials, the first
two seconds again; how fast they fall, in dB a second (medians):

| | up to 400 Hz | 400 to 800 | 800 to 1,600 | 1.6 to 3.2 kHz | above 3.2 kHz |
| --- | --- | --- | --- | --- | --- |
| The Steinway B | 12.4 | 10.6 | 9.0 | 11.7 | 14.5 |
| The grand with 1,511 partials, the same ones | 15.2 | 8.3 | 9.7 | 10.6 | 18.7 |
| Question 6's plate | 13.5 | 8.3 | 9.0 | 13.6 | 27.1 |
| The computed board, the plate's strings | 10.8 | 8.1 | 8.0 | 12.5 | 24.7 |
| **The concert grand** | 9.3 | 9.1 | 8.4 | 11.8 | 21.3 |

From 400 Hz to 3.2 kHz the concert grand stays within 10% of the middle between the two real pianos; the plate falls a
fifth too fast from 1.6 to 3.2 kHz. Below 400 Hz the concert grand's partials ring one and a half times as long as the
real ones. Part of that may be right: a concert grand is harder to move than a smaller one such as the Steinway B, and
holds its notes longer. Part is what is still missing, the rim that gives way, the frame and the air. Above 3.2 kHz
all of ours fall too fast, the concert grand 1.3 times, the plate 1.6. There the strings are at fault too: with
ADR-0006's constants the concert grand's lose 20 dB a second by themselves above 4.8 kHz (C3 to G3), where the
Steinway B loses 12 in all. Both recorded pianos say that a string loses less than those constants have it (23
December). They will be set anew, and then this table and the one before change.

**What the other strings take, 26 December 2026.** The falls above were calculated with the strings of one key alone on
the board. In a piano more than two hundred others hang on the same bridges, with their dampers down. A damped string is
no spring: what runs into it from the bridge ends in the felt. On average it takes energy as its wave impedance would,
the pull divided by the speed of the wave: 16 kg/s at A0, 6 at A1, 2 from F2 up. All of them together make 300 kg/s at 60
to 100 Hz and 410 at 200 to 300, where the bridge by itself has some 1,000 to 3,000.

That is enough to close the gap at low frequencies. What the bridge takes from the partials of A0 to B2, over what two
recorded grands ask for (a Steinway B and a Yamaha C5; twelve boxes of keys and frequencies, geometric mean):

| The Steinway B's board | below 150 Hz | 150 to 300 Hz |
| --- | --- | --- |
| The strings of one key alone | 0.54 | 0.52 |
| **All strings, dampers down** | **0.98** | **0.85** |
| With arch and steel: one key alone; **all strings** | 0.52; **0.85** | 0.49; **0.83** |

Above 300 Hz the others hardly count (1.0 to 1.15 times). The engine needs no change, because every string of a piano is
always on its bridge there. On single notes from A0 to E1 it falls as the sum over all strings says, within 0.1 dB a
second below 100 Hz and 0.2 up to 150 (medians); from the sum over one key it is 0.8 and 1.4 away. For the same reason a
damped string may not be left out to save time while others sound.

The concert grand's own measurement shows it too. When its bridge was struck after stringing, all strings were damped,
and the resonances had become wider. Here are the losses in percent, read from measured and computed curves by the same
fit, a sum of modes. (Tried on nine computed curves whose losses are known, it read 0.2 to 1.2 too much below 100 Hz.
Above, half of its readings were within 0.1 and the worst one 1.5 too low.)

| | 50 to 100 Hz | 100 to 160 | 160 to 250 | 250 to 420 |
| --- | --- | --- | --- | --- |
| Measured in the rim, no strings (at B3; at F2) | 5.1; 4.4 | 2.7; 1.5 | 5.1; 4.0 | 3.9; 4.9 |
| Computed, 2.5% and each mode's sound | 3.2; 3.9 | 3.0; 3.1 | 3.2; 3.1 | 3.9; 4.7 |
| **Measured, strung and damped (at F2)** | 20 | **7.3** | **5.2** | **4.4** |
| Computed, the strings as springs | 3.7 | 4.1 | 3.7 | 4.1 |
| **Computed, the strings damped** | 10 | **8.8** | **5.3** | **4.8** |

So the 2.5% of section 3.3 stay for wood, glue and rim together. Only the lowest resonance of the strung piano, at 75 Hz,
loses more than that explains.

**What moves the modes.**

| Change | First five modes | The first 24 modes, to 490 Hz, median |
| --- | --- | --- |
| Edge free to tilt (*hinged*) instead of held against it | −11, −15, −11, −18, −15% | −12% |
| Held half a centimeter farther out; 1 cm farther in | −3, −3, −2, −3, −3%; +6, +6, +5, +6, +5% | −3%; +6% |
| Edge free to slide in the board's plane as well | −35, −31, −23, −22, −21% | −18% |
| Arch as on the real board, radius 11 m, instead of a flat one | +23, +5, −2, 0, +2% | |
| The same with an edge that slides | +5, +2, +1, 0, 0% | |
| Ribs 4 mm lower | −10, −7, −5, −9, −8% | −5% |
| Panel 1 mm thinner | −3, −5, −4, −4, −4% | −4% |
| Bridges 4 mm lower | 0, 0, −3, +1, −1% | −1% |
| Bridge pins without weight | +3, +3, +2, +2, +2% | +1% |
| The bend between the bridges glued to the board | 0, +2, +1, +1, 0% | 0% |
| The panel's spruce 10% stiffer along the grain; across it | | +1.1%; +0.6% |

The edge matters more than anything else. It even decides what the arch does: an arch pushes against its supports, so
it counts only as far as the rim holds the edge in the board's plane. That is why step 2 brings both together.

## 7. The concert grand as a file of numbers, and a board for the Steinway B

The body is described by a file: the outline, the panel's thickness, the number, place and size of the ribs, the
bridges' curves and sections, the woods. Change a number, and the tool computes another instrument. For the wood it
doesn't even have to: the shares of 3.3 say at once how each mode's frequency moves when a wood's constant changes. If
the stiffness along the grain makes up half of a mode's stiffness, 10% more of it raises that mode by 2.5%. A control
in the plug-in that turns one wood into another can use this (DESIGN.md's *morph*), and so does the fit of section 8.

The concert grand, and where its numbers come from:

| Number | Value | Source |
| --- | --- | --- |
| Outline | 2.09 by 1.44 m, 2.05 m² with the part that lies on the rim | published: [Plath 2019](https://ediss.sub.uni-hamburg.de/handle/ediss/6308), Fig. 4.1, whose scale follows from the ribs' distances |
| Ribs | 17, 10 to 14 cm apart, 25 mm wide (the last four 21), 23.5 mm high, 4 mm at the ends | published: Figs. 3.3, 3.5 and 4.1, Eq. 3.1. Their wood is given the density that brings them to their published weight, 4.2 kg before the taper; the taper begins where it takes off what the balance says, a quarter |
| Panel | 9 mm, 6 mm at the edge | published; over how wide a band it gets thinner (8 cm) is chosen so that the whole board weighs 13.6 kg. Two were weighed, at 13.7 and 14.1 |
| Bridge | one piece for treble and bass, 31 mm wide, on its real curve | published: Fig. 4.1. The bend that joins the two parts at the tail does not touch the board (p. 106) |
| ... its height | 38 mm in the treble, 52 in the bass | its weight is published, 3.15 kg before its top is planed and notched; what planing takes away (10%) and the bass bridge's surplus are assumed |
| ... its pins | 0.45 kg in all | assumed (two of about 1 g for each string) |
| Where the strings cross the bridge | 88 places through 15 published ones; 20 keys on the bass bridge | published: Table 4.2 |
| How they press on it | from the front pin, 10 mm before the middle, over 10 mm | assumed |
| The strings themselves | 243, for every key the length, the wire, the winding and the pull; 208 kN in all | published: [a scaling table of a Hamburg grand of 2.74 m](https://www.moypiano.com/ptg/pianotech.php/2011-July/037900.html); it fits this bridge (below). The engine has a smaller piano's 234 strings today |
| The strings behind the bridge | a third of the speaking length, 6 to 30 cm, and at most to 3 cm before the edge of the wood; on a real piano every key has its own. The lowest mode hangs on it, by 3 Hz up or down (section 6) | assumed; in the upper 35 notes a rebuilder's lengths lie around it |
| The rim | holds the board 1.6 cm inside its edge; since 26 December 2026 2.8 cm | fitted to the first three modes; then to seven, with air (section 6) |
| The arch | left out until step 2; the real one is about 15 mm high in the rim. Since 26 December 2026: radius 14.8 m across the strings, 88 m along them, a little twisted | published; one drawn cross-section (Fig. 6.2) has 10 mm. Then the whole surface (Fig. A.9), its mean curvature |
| Spruce and maple, stiffness and weight | the averages of the Wood Handbook | published. A good board differs: the Fazioli's panel is a third stiffer along the grain |
| What the woods lose | 3.3 | spruce measured, maple assumed |

**Do the strings belong to this bridge?** The dissertation says where 15 strings cross the bridge, but not where they
begin. The hammers tell: all 88 hang on one rail. Go back from the bridge by the speaking length that the table gives,
forward again to the place where the hammer strikes, and the 15 hammers stand in one straight line, 1.0 cm from it on
average (rms) and 1.9 cm at most. So the lengths agree within 1 to 2%, except at C8, where a centimeter is a fifth of
the string. With the engine's strings of today the hammers would stand 14 cm off the line, with a Steinway B's 11.

**A board for the Steinway B?** *(question 2)* The first piano gets its real strings, but its soundboard is still a
formula. For a computed one its sizes are needed. This is what there is:

| Number | For the Steinway B |
| --- | --- |
| Its 236 strings | published, key by key ([Matthias 1990, as plotted by Bogucki and others 2025](https://doi.org/10.24425/aoa.2025.154818)) |
| Where they cross the bridge | follows from their lengths, because the hammers stand in one line. On the concert grand that gives every place within 2 cm along the string. The strings lean to the side as there, but the bass strings 7 to 8 degrees more: the lowest string of the long bridge is almost as long as the lowest of all, and otherwise the two bridges would collide |
| The outline | read off [a drawing of its case in plan](https://www.dimensions.com/element/steinway-grand-piano-model-b), less 7.5 cm of rim. The same source's concert grand, treated the same way, is the published soundboard to within 1.5 cm. The B's board has 64% of its area |
| The panel, and the distance of the ribs | published: [9 mm in the middle, 6 at the rim](https://steinway.co.uk/?p=1821); [12.2 cm on average](https://ar5iv.arxiv.org/html/1210.3948) |
| The bridges' width and height | the concert grand's. The paper just named calculated the impedance of both pianos from their true sizes, and the bridge's part in it differs by only 2% |
| How stiff the ribs make it | no sizes are published, but two signs agree: that paper's curves (the plate's part in the impedance is 0.72 of the concert grand's, the modes per hertz 0.76), and the resonances that the treble notes of a recorded B have in common (the strongest near 110 and 146 Hz). Both come out about right with ribs half as high as the concert grand's, and wrong with its own. This one number, fitted and not measured, stands for their width, height and taper together |
| The angle of the grain, how the rim holds the edge | taken from the concert grand. (Its edge was fitted anew on 26 December 2026; this board keeps the old value, now a fitted number of its own: below) |

So its board can be *scaled*: the bridge from the B's own strings, what is not published from the concert grand. The
file of numbers is written; once the tool stands, a night of computing makes the table (an estimate). It is honest if
it is called what it is. How hard such a bridge is to move, how sound runs along it and how long the typical note
lasts depend on panel, ribs and bridges, and for each of these there is a sign now. From F2 to B5 the scaled bridge is
15 to 20% easier to move than the concert grand's (200 Hz to 1 kHz). Which single note blooms and which one falls fast
depends on the exact frequencies, and those would be off by the few percent that the table at the end of section 6
shows. The recorded B can say how good it is (173 notes,
[University of Iowa](https://theremin.music.uiowa.edu/MISpiano.html)): by how fast its partials fall, and by how
strong its highs are at two places over the strings.

It should also be the first computed board that plays *live*. It is about a third smaller than the concert grand's and
has about a third fewer modes. So its live board would need 11 to 13 µs of a sample on four threads, and 14 to 16 with
four microphones (estimates); ADR-0012 allows 16.2.

To do it properly somebody has to measure one B: the outline and the angle of the grain; the ribs, one by one; the
bridges' curves, width and height; the places of a dozen strings; the first three resonances, by tapping. A ruler, a
camera and a small hammer do it in an afternoon, I estimate. Then measured numbers take the place of the scaled ones
in the file, and a night of computing follows.

**Decided 2026-12-26:** you heard two passages of music with the plate and with this board, and chose this board. It is
the soundboard of `grand_211` from now on, offline and live. Its file is `tools/bdsmtools/body/pianos/grand_211.json`;
the tool makes its table in two hours. The plate stays as a test case, and for comparing with older numbers. What this
board still lacks beside the recorded B is named, too: its lowest mode with strings and air lies at 69 Hz, the recorded
one's at 80, so low chords ring below 75 Hz where the real piano is nearly silent. An arch raises the lowest modes, and
a rim that gives way changes them (step 2); the arch is tried first.

**What came of it, 2026-12-26.** The arch is not what raises the lowest mode here: it moves it by less than 1 Hz. The
steel of the strings behind the bridge does (section 6). In the finished tables, with air and with the pull of the
speaking strings, the strings feel this board's resonances at:

| | First resonances, Hz |
| --- | --- |
| Recorded on a Steinway B | the lowest at 78 to 83, the next group at 107 to 125 |
| This board as it was chosen | 71.5, 111.5, 135.5, 170.5 |
| With arch and steel | 78, 124, 139, 175 |

So the lowest one reaches the lower end of the recorded ones, and the second stands at the upper end of its group instead
of in its middle. The board takes up much less below 72 Hz than above it, where the real one is nearly silent: 14 dB
less, against 3 dB before (mean from 40 to 72 Hz over the mean from 72 to 260, all strings pushed alike).

That rests on three numbers of this board that nobody has measured. One is assumed, the length of the strings behind the
bridge: with ends three quarters as long, or half as long again, the lowest resonance would lie 3 Hz higher or lower
(section 6). Two are fitted: the ribs' height, half of the concert grand's, and the line along which the rim holds the
board, 3.6 cm outside the rim's inner edge. That was the concert grand's value until its mistake was found. The right one
there, 2.4 cm, would put this board's lowest mode 7 Hz higher.

**Decided 2026-12-27:** you heard both passages again, on this board as it was chosen and then with arch and steel, and
chose it with them. That is the soundboard of `grand_211` from now on, offline and live. The file is the same,
`tools/bdsmtools/body/pianos/grand_211.json`; tables made from it before this change are no longer the B's. One
correction is younger than what you heard: the ends of thirty bass strings behind the bridge were longer than the case
has room for. Without that the lowest resonance lies at 78 Hz instead of 77.5, and no third of an octave from 80 to
800 Hz changes by as much as 0.3 dB.

## 8. Measuring, and fitting

*(roadmap questions 12 and 15)* What a photograph can't tell, a measurement can. The more of these there are, the
closer the computed piano comes to a real one. In the order of their use:

1. **The shape**, with a ruler, from below: outline, ribs (number, width, height, distance), thickness of the panel at
   the edge of a hole, the bridges' height and width, the pins, the lengths behind the bridge.
2. **Tapping.** A small hammer with a force sensor and an accelerometer on the bridge, at ten to twenty places, give
   the impedance and the frequencies and widths of the first thirty or so modes. The fit must then count the strings
   in, because they hold the bridge, across and along (section 6).
3. **Recordings of single notes**, neighbors damped, one string of a unison at a time: how fast each partial falls.

The fit then changes only what the ruler could not tell, the woods' constants and the rim's hold, until computed and
measured modes agree. It is least squares, with the changes that the shares of 3.3 predict. It says which numbers the
data settled and which not, and it is checked on notes it has not seen. Frequencies alone can't fix how heavy the
board is; the impedance can (roadmap 4.4).

## 9. Tools

The calculation has four parts: a mesh, the elements, a solver for large systems of equations, and a search for the
modes. Two ways:

| | A. Our own elements | B. scikit-fem with gmsh |
| --- | --- | --- |
| Mesh | our own, 170 lines; enough for a board, whose ribs are straight strips and whose bridges are smooth curves | gmsh, for any shape |
| Elements | our own: layers of wood, polynomials of fifth or sixth degree | scikit-fem brings the polynomials; the layers of wood would still be ours to write |
| Equations | the sparse solver that is part of macOS; elsewhere SciPy's, which we have: the same results for 2.2 times the memory and 2.3 times the time (measured on the coarsest mesh) | the same two |
| New dependencies | none | two: scikit-fem (BSD, already named in DESIGN.md) and gmsh (GPL, used as a separate program) |
| State | written and tested, about 1,400 lines | to be written |

I recommend A. Its price: the code is ours to maintain. gmsh would pay for a drum shell or a cymbal's bell; that can
be asked again when those come. The air around the body needs a method of its own (boundary elements). That is the
subject of ADR-0007 and ADR-0008, and nothing here depends on it.

## 10. Order of work, and tests

Each step ends with tables that the engine plays, so each can be heard.

| Step | What | When |
| --- | --- | --- |
| 1 | The concert grand as the second piano: panel, ribs, bridges and the strings behind them, the edge held; its 243 strings and their strike points. The tool, the piano's file, its tables for the full and the live board. A scene names which piano it plays, `grand_211` or `grand_274`. One branch, about as large as a step of M3, and a night of computing | As soon as the full board plays the Steinway B's table (question 1) |
| 1b | A scaled board for the Steinway B | Right after step 1 (question 2) |
| 2 | Rim, belly rail (the beam under the strings' front ends), keybed (the shelf that carries the keys) and case as wood (a first try says that they hardly count here, section 6); the arch (in since 26 December 2026) and the strings' pressure | M10 |
| 3 | The iron frame, and with it a second port at each string's near end, the one by the hammer. Through it the blow gets into frame and case: at least a part of the knock that two recorded grands have in their top two octaves, and ours has 5 to 11 dB too weak | M10 |
| 4 | The fit to a measured instrument | M10, or when there is one |

**Tests of step 1.** Each is a program in the tool's test suite; the large ones run on your Mac before a table is
published.

1. *A plate with a known answer.* 60 modes near 1, 3 and 8 kHz within 0.001%, 0.01% and 0.5% of the exact frequencies.
2. *Layers against solid wood.* The test piece of 3.2: the median within 2% in every band to 8 kHz.
3. *The parts of the finished board.* Taken from the assembled instrument piece by piece, every bridge is as stiff
   along its own curve as maple along its grain, every rib as spruce, within 1%, and each part weighs what its volume
   says. Lying free, the board has exactly six motions at 0 Hz: moved or tilted as a whole, nothing in it is strained.
   A strip of panel with one tapered rib agrees within 1.5% with a calculation that follows the taper. (In the
   prototype the grain of the treble bridge once ran in one direction all along the curve, 52 degrees wrong at C8, and
   once a mere tilt bent the tapered ribs. Both times all other tests passed.)
4. *None missing.* The number of modes between any two slices equals the count of section 4, for every table, and also
   across the place where two meshes meet.
   (Since 2026-12-26 there is one mesh, so this holds everywhere.)
5. *A finer mesh.* From the third mesh of section 4 to the fourth no mode below 5 kHz moves by more than 0.5% and none
   below 20 kHz by more than 2%, and the bridge's static give at the strings, each force spread over its 10 mm, by no
   more than 5% up and down and 10% sideways.
6. *The engine takes it.* The table passes every check that today's passes: no energy from nothing, the same bits on
   any number of threads.
7. *It is this piano.* Held against the measurements on its original (section 6): the first three modes in the rim,
   and those with the strings on, within 10%; the bridge's impedance, computed as it was measured, from 200 Hz to 1
   kHz within a factor of 1.7 at each of the 14 places and 1.25 typically, at B3 and F2 within 1.35 in every band to 5
   kHz; how the sound falls off over the board, from 2 to 5 kHz, within 15%. A wrong edge, a wrong wood or a forgotten
   part would move these numbers. Printed beside what was measured, but no pass or fail yet: how strong the partials
   of two recorded grands are close over the strings, how fast they fall, and how long the notes of each octave last.
   All of these also depend on the strings, the hammers and the air. For the finished body, with rim, frame and air,
   the first becomes a test: from 125 Hz to 8 kHz its levels lie between those of the two recorded pianos, give or
   take 4 dB in an octave.
8. *The shares.* Below 440 Hz the frequencies they predict for 10% more stiffness agree with recomputed ones within
   0.1%. (Higher up two modes that lie close can trade places.)

## 11. Questions and answers

The first three were yours by their nature: the order of work, the instrument you will hear, and an accuracy you had
approved. You answered them on 24 December 2026, all as recommended.

1. **When does the concert grand come?** DESIGN.md has computed boards in M10. *Choices:* (a) with its computed board
   alone, as the second piano, as soon as the full board plays the first one's table. M3 does not wait for it. You
   then have both grands offline and can compare them in music; live, this one has to wait (section 5). Rim, frame and
   arch follow in M10. (b) Everything together in M10. *I recommend (a).* The prototype is written, the later steps
   build on the same tool, and the board is the largest guess among today's data. It costs one branch, about as large
   as a step of M3, and a night of computing. **Decided: (a).**
2. **A computed board for the Steinway B too?** *Choices:* (a) a scaled one, right after the concert grand's: its
   bridge from its own strings, what is not published from the concert grand (section 7). You compare it with the
   plate, by ear and beside the recordings, and decide which of the two the B keeps. It should also play live, as the
   concert grand's board doesn't yet. (b) None until somebody has measured a B; it keeps the plate. *I recommend (a)*,
   under a name that says what it is. What ribs bring shows in the first millisecond of a note: on the concert grand's
   board the highs build up almost as on real grands, on the plate they stand 7 dB too high there (section 6). If you
   ever stand before a B with a ruler, its numbers replace the scaled ones. **Decided: (a).**
   **Decided 2026-12-26:** the B keeps the scaled board (section 7). **Decided 2026-12-27:** it has the arch, and the
   steel of the strings behind the bridge (section 7).
3. **At 96 kHz, may the computed board's modes end at 21.6 kHz, as at 48?** You approved every mode up to 43.2 kHz
   there (ADR-0004, question 5). For the computed grand these would be about 53,000 modes instead of 13,415. Computing
   them would take some 80 hours and more memory than this Mac has, and a render four times as long (all estimates).
   Nobody hears them, and no string has a partial up there. They only make the bridge's give a little more exact, and
   the table's static give carries that. *Choices:* (a) yes, for the computed board; (b) no, compute them all. *I
   recommend (a).* **Decided: (a).**

The last two are smaller: they change neither the sound nor the project's dependencies. They were decided as
recommended on 23 December 2026, under your permission to settle minor changes without asking.

4. **With which tools?** DESIGN.md names scikit-fem for this tool. *Choices:* (a) our own elements, on the equation
   solver of macOS or SciPy's: no new dependency, about 1,400 lines that exist as a prototype and are ours to
   maintain; (b) scikit-fem and gmsh: two dependencies, any shape; the layers of wood and the search for the modes
   would still be ours to write; (c) neither yet: then this ADR waits. *I recommend (a).* Nothing has been installed
   or downloaded. Only (b) would be a larger matter, because it adds dependencies. **Decided: (a).**
5. **Where do large tables come from?** DESIGN.md says that the build server makes them. This one takes a night on
   your Mac. *Choices:* (a) computed on your Mac and published with a release, about 1.4 GB, found by the hash of the
   piano's file; (b) on the build server, in many pieces: slower, and to be written. *I recommend (a).* **Decided:
   (a).** What is decided is only where the table is computed. Uploading 1.4 GB with a release is an act of its own,
   and you say yes to it when the time comes.

## Appendix A: formulas

**A.1 A stack of layers.** Let $f_a(x, y)$ be the unknown fields, each a displacement in one direction with a fixed
profile $\varphi_a(z)$ through the thickness: $u_c(x, y, z) = \sum_a \varphi_a(z) f_a(x, y)$ over the fields of
direction $c$. With $g = (f_a, \partial_x f_a, \partial_y f_a)$ for all fields, the six strains are
$\varepsilon = B(z)\, g$. The energy and the kinetic energy per area are

$$
\tfrac12\, g^\mathsf{T} C g, \quad C = \int B^\mathsf{T} D B\, dz, \qquad \tfrac12\, \dot f^\mathsf{T} m\, \dot f, \quad m_{ab} = \int \rho\, \varphi_a \varphi_b\, dz ,
$$

where $D$ is the wood's matrix of nine elastic constants, turned into the direction of its grain, and $m_{ab}$ joins
only fields of the same direction. The integrals over $z$ are exact.

**A.2 The fields.** The panel has five: $u$, $v$, $w$ and two rotations $\beta_x$, $\beta_y$ (profiles
$1, 1, 1, z, z$), with the stress across the thickness set to zero and the shear energy through the thickness
multiplied by 5/6. Ribs and bridges are solid wood, with the full three-dimensional law. The panel's motion goes
straight on through them, $u + z \beta_x$, $v + z \beta_y$, $w$, and their own unknowns are the *departures* from it,
in three directions, at two heights of a rib (a curve of second degree) and three of a bridge (third degree). At the
glued surface the departure is zero. The bend between the bridges is not glued, so its underside has a departure as
well. The bridge pins add their weight, spread over the top 10 mm of the bridge, and no stiffness. So an element has 5
fields where there is only panel, 11 over a rib, 14 under a bridge and 20 where both cross.

Departures matter where a rib gets thinner. Neighboring triangles then share the unknowns of a level that lies at two
different heights. If these were the displacements themselves, a board that is merely tilted would have bent ribs;
departures stay zero. The levels also slope: at a fixed height $z$ the profile $N_k(z)$ of a level changes from place
to place, $\partial_x N_k = -s\,(\tfrac12 \partial_x h + t\, \partial_x H)\, N_k'(z)$, with the panel's thickness $h$,
the rib's height $H$, $t$ from 0 at the glue to 1 at the back, and $s = \pm 1$ for ribs and bridges. The strains carry
this term. Where thickness or height change inside a triangle, its $C$ and $m$ are the means of three points.

**A.3 The arch.** The board's middle at rest is $z_0(x, y) = r^2 / 2R$, away from the strings toward the edge. A
deflection then stretches the sloping surface (Marguerre): $\varepsilon_{xx}$ gains $\partial_x z_0\, \partial_x w$,
$\varepsilon_{yy}$ gains $\partial_y z_0\, \partial_y w$, $\gamma_{xy}$ gains
$\partial_x z_0\, \partial_y w + \partial_y z_0\, \partial_x w$.

**Amended 2026-12-26 (minor).** Both boards have the arch
$z_0 = \tfrac12 (c_Y Y^2 + 2 c_{XY} X Y + c_X X^2)$, with $X$ along the strings and $Y$ across them, both from the
middle of the board, and $c_Y = 0.0675$, $c_X = 0.0113$, $c_{XY} = 0.0076$ per meter. That is the mean curvature of the
measured surface; the first eight modes agree with those of the whole surface within 0.4%. Inside a triangle the slopes
are those of the plane through its three corners on this surface, so a board that is moved or tilted as a whole is
strained nowhere.

**A.4 The equations.** Each field is a polynomial of degree 5 or 6 in each triangle, fixed by its values at the nodes
and continuous across edges. The integrals of products of these polynomials are computed once, exactly, on one
reference triangle. Summed over all triangles they give $K x = \omega^2 M x$, with $x$ all the values at the nodes.

**A.5 Finding the modes.** For a shift $\sigma$ the matrix $K - \sigma M$ is split into $L D L^\mathsf{T}$. The
Lanczos method with $(K - \sigma M)^{-1} M$ then finds the modes nearest to $\sigma$. The number of negative entries
of $D$ is the number of modes below $\sigma$ (Sylvester). Two neighboring slices overlap; where they do, they are cut
in the widest gap between two modes.

**A.6 Losses and shares.** With mass-normalized shapes, the share of an elastic constant $c$ in mode $n$ is
$s_{nc} = x_n^\mathsf{T}\, (\partial K / \partial \ln c)\, x_n / \omega_n^2$, and $\sum_c s_{nc} = 1$. The loss factor
is $\eta_n = \sum_c s_{nc}\, \eta_c$, and $\partial \ln f_n / \partial \ln c = s_{nc} / 2$.

**A.7 The ports.** String $s$ presses on the bridge's top along a line of 10 mm that starts at its front pin. Its
weights in mode $n$ are the shape's displacement there, down and across the strings, averaged over the line (four
Gauss points): $w_s$. The static give is $C = W^\mathsf{T} K^{-1} W$ with $W$ the same averages; what the kept modes
leave out is $C - \sum_n \varphi_n \varphi_n^\mathsf{T} / \omega_n^2$. The part of string $s$ behind the bridge,
tension $T_s$ and length $l_s$, adds $\sum_s (T_s / l_s)\, w_s w_s^\mathsf{T}$ to $K$ in both directions. Above the
bare modes this is a small problem of its own: the modes below 3 kHz mix by the eigenvectors of
$\mathrm{diag}(\omega_n^2) + \Phi^\mathsf{T} \mathrm{diag}(T_s / l_s) \Phi$; above, the springs change nothing that
counts.

**Amended 2026-12-26 (minor).** The static give follows the same rule. It changes by what the mixed modes hold of it:
$C + \sum_n (\varphi'_n \varphi_n'^\mathsf{T} / \omega_n'^2 - \varphi_n \varphi_n^\mathsf{T} / \omega_n^2)$, the
sum over the modes below 3 kHz and the dash for the mixed ones. So what the table's modes leave of it is what the bare
board's leave. Before, the give was that of springs under the whole body, while the modes above 3 kHz knew nothing of
springs. That is less by 0.04 to 0.64% of a string's own give, and it made what the modes leave slightly negative in one
or two directions (down to $-10^{-7}$ m/N). The engine leaves such directions out, so nothing was heard of it.

**Amended 2026-12-26 (minor).** The steel behind the bridge adds $\sum_s (E A_s / l_s)\, u_s u_s^\mathsf{T}$ to $K$, with
the motion $u_s$ of the bridge's top along the string, the section $A_s$ of its steel without the copper, and
$E = 202$ GPa. These springs are in the body's matrices from the start, so every mode and the static give have them. A
quarter of a wave along the string fits into the longest end at 4 kHz and into the shortest at 21; up to there such an
end is a spring. It loses nothing: a mode loses 2.5% of the energy that is not in the springs.

**A.8 The method against known answers.**

| Checked | Against | Result |
| --- | --- | --- |
| The elements | a thick plate of spruce, hinged, whose modes have a formula (4,281 below 9 kHz) | 60 modes near 1, 3 and 8 kHz within $5\cdot10^{-9}$, $2\cdot10^{-6}$ and 0.15% |
| The search | the same plate up to 1.2 kHz | all 301 modes, none twice |
| The mesh at high frequencies | panels of 9 and 6 mm with known modes | the coarsest mesh of section 4 0.5 to 1% high at 5 kHz and 8 to 10% at 10 kHz, the second 0.3 to 0.5% at 10 kHz, the finest 0.3 to 0.4% at 21.6 kHz |
| The arch | a shallow cap of a sphere, whose modes have a formula | 30 modes within 0.03% |
| The arch in the tool (26 December 2026) | a plate of 0.7 by 0.48 m, once as a dome of 10 m radius and once nearly a cylinder, 50 and 6.7 m: the formula for shallow shells | 12 modes within 0.1% |
| Springs on the body (26 December 2026) | the give of a body with three springs, calculated from the give of the bare one | $10^{-9}$ |
| Ribs that get thinner | a strip of panel with one tapered rib, as a side view in two dimensions whose elements follow the taper (written by the reviewer) | the first three modes within 1.4% with triangles of 50 mm, 0.6% with 20 mm |
| Motions without strain | the free board, ribs tapered | six at 0 Hz, as for any free body; the next at 15 Hz |
| The parts put together | the stiffness of every piece of bridge and rib along its own direction, against the wood's along the grain | 0.9995 to 1 |
| Solid wood | a second program, with elements of another kind, written by the reviewer: the test piece of 3.2 without a bridge | 60 modes to 4.7 kHz, typically within 0.2%, at most 0.8% apart |
| The shares | modes calculated anew with the panel 10% stiffer along the grain | 1.09% higher for 1.10% (median), at most 0.06% apart |
| The solver | another one, SciPy's | the same frequencies to $2\cdot10^{-11}$, the same count of modes |

## Appendix B: the sentences that change

Carried out on 24 December 2026, with your answers. L is the line in `docs/DESIGN.md` as it stood on 23 December, with
the texts of ADR-0006 to 0008 and ADR-0012 in it (b025b85).

| Where | Today | New |
| --- | --- | --- |
| L195 | "A grand piano is 88 keys driving about 230-240 strings, all coupled to one soundboard through its bridge." | adds: "There are two to choose from (ADR-0010): `grand_211`, with the strings of a Steinway B, and `grand_274`, a concert grand with its own strings and a computed body. A scene names which one it plays." |
| L233 | "(an explicit beam on the stand-in; a meshed body in the FEM board at M10), so each port's weights are the body's motion at the string's cap point (ADR-0004)" | "(an explicit beam on the stand-in; a body of its own in the finite-element board of ADR-0010), so each port's weights are the body's motion where the string presses on the cap (ADR-0004, ADR-0010)" |
| L235 | "Board modes are Mindlin (thick-plate) modes until the FEM tables (M10) replace them." | "Board modes are Mindlin (thick-plate) modes until the finite-element tables of ADR-0010 replace them: first the board with its ribs and bridges, in M10 the rim, the case and the frame." |
| L235 | "Keep every mode up to the top of the audio band (0.45 fs; ..." | adds, with question 3: "The computed board's modes end at 21.6 kHz at every sample rate (ADR-0010)." |
| L533 | "`tools/fem`: scikit-fem modal analysis of plates, membranes, bars and shells (the piano board: Reissner-Mindlin shells with orthotropic transverse shear and rotary inertia that keep their membrane degrees of freedom, ribs and the bridge as bodies; ADR-0004)." | "`tools/body`: the piano's body by finite elements of our own: layers of orthotropic wood, polynomials of fifth or sixth degree, ribs and bridges as bodies, on the sparse solver of macOS or SciPy's (ADR-0010). `tools/fem`: scikit-fem modal analysis of plates, membranes, bars and shells." |
| L542 | "Small tables are committed; large ones are generated in CI and cached." | "Small tables are committed. Large ones are computed by a script in the repository, published with a release and found by the hash of their input (ADR-0010)." |
| L627, M10 | "FEM tables for soundboard, shells, cymbals and bars; ..." | "FEM tables for the piano's rim, case and frame, for shells, cymbals and bars; ..." |
| L649 | "fem, air, impedance, calibrate, render, analysis (Python)" | "body, fem, air, impedance, calibrate, render, analysis (Python)" |
| M3's row | | adds "the concert grand with its computed soundboard (ADR-0010, step 1), for which M3 does not wait" |
| ADR-0004 Q5 | "Every mode to 0.45 fs at every rate, 96 kHz included, plus the residual compliance" | a note, with question 3: "For the computed board of ADR-0010 the modes end at 21.6 kHz at every rate." |
| ADR-0004, "What the bounds mean for M10's FEM tables", 1 to 3 | shell elements of 1.3 to 4.8 mm, or solid ones | a note: "ADR-0010 uses layered elements of high degree, 17 to 64 mm large, instead." |
| ADR-0004 4.6, "What M10's FEM tables need" | "At most 5-8 mm along the bridge and 3-4 elements through its height" | a note: "ADR-0010's elements are 17 to 64 mm large, of fifth or sixth degree in the plane and of third degree through the bridge's height. They were held against solid wood up to 8 kHz." |
| ADR-0012 7.2 | "ADR-0010's first computed grand has 3,589 modes below 10 kHz, almost a third more than today's table. For four threads that is about 17 µs with the handing out of work, and 20 with four microphones (estimates)" | a note: "Replaced by a grand with published sizes: 3,120 modes; 18 and 21 µs (ADR-0010, section 5)." |
| ADR-0012, Appendix D, the row of the first computed grand | "1,870", "0.075; 184 Hz", "3.4, 1.3", "5.2, 3.0, 0.7, 1.1 s" | a note: "This grand was drawn after photographs. ADR-0010 replaced it by one with published sizes; its numbers stand there, in section 6." |
