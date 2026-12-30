# ADR-0012: A better soundboard for live playing

- Status: accepted (2026-12-23). You approved all six questions as recommended (section 14). This is a design; nothing
  in it is built yet.
- Decides: a third soundboard for BDSM Piano, for live playing, between today's simplified board and the full board of
  ADR-0004: what it computes, what it leaves out and how much that changes, what it costs, how you choose it, and when
  it is good enough. It also gives all three better placeholder data (question 6).
- Rests on: ADR-0004 (the full board; its question 6, as amended on 2026-12-22, leaves room for "another board you
  approve"), ADR-0003 (the parallel engine), ADR-0001 3.4 (how a string hangs on the board), and the study of
  2026-12-22 (`artifacts/m3/hybrid-board/`), whose claims were checked again here.
- Written in the same days, and named where they touch this one: ADR-0007 (microphones), ADR-0014 (changes while notes
  ring), ADR-0016 (a touch stays in its string). Nothing here needs them.
- Evidence: `artifacts/adr0012/`, on this machine only. Its `INDEX.md` names the script behind every number. Times are
  from this M2 Pro while it was busy (load 23 to 29) unless they say otherwise. "Estimate" means composed from
  measured parts.

## 1. In short

**The idea.** A soundboard vibrates in thousands of patterns, its *modes*. Each has a frequency and a decay of its
own. The strings never touch the modes directly: they press on the bridge, a stiff bar of maple glued to the board. In
the *full board* each of the 234 strings pushes on each of 9,298 modes, up and down and sideways, and feels every one
of them back, 48,000 times a second. That is what makes it right, and what makes it too slow to play.

But the bridge can't bend sharply. Even at 10 kHz it moves as a smooth wave about 11 cm long, while neighboring treble
strings stand 6 mm apart. So it is enough to compute its motion at 140 *shared points*, and to let each string read
the smooth curve between them at its own place. That is the *live board*. Up to 10 kHz it keeps every mode of the full
board, with its exact frequency and decay. Above, where about a hundred modes answer at any pitch, each key gets 32
modes of its own that stand for their sum. All this takes 9% of the full board's arithmetic.

**What you would hear.** Notes that ring as long as on the full board, with its color. On today's *simplified board*
they fade too fast: a C4 falls by 40 dB in 1.8 seconds instead of 3.2. In numbers, each board against the full one
("typically" means the median):

| | Simplified board (today) | **Live board (new)** | Full board (offline) |
| --- | --- | --- | --- |
| Modes | 227 up to 1.5 kHz, a statistical stand-in above | all 2,735 up to 10 kHz, and 32 for each key by itself | 9,298, up to 21.6 kHz |
| What a string feels | one motion shared by 3 to 33 neighbors | the bridge at its own place, from a smooth curve | the bridge at its own place |
| How long partials ring, below 10 kHz | typically 47 to 63% too short (up-down motion), 26 to 60% off (sideways) | typically within 1%, 95 of 100 within 5% | the reference |
| Above 10 kHz, where partials last less than a second | typically 28 to 29% off | typically within 1.1% (up-down) and 3.8% (sideways), 95 of 100 within 5% and 20% | the reference |
| Level of each third octave below 9 kHz, five notes and a chord | typically 1.7 to 6.0 dB off, at most 6.9 to 23 | typically 0.4 dB off or less, at most 1.2 (above 9 kHz up to 7.3, in C7 and C8) | the reference |
| The pedal's halo: how loud the other keys' strings ring after a second, below 8 kHz | typically 5 dB off below 2 kHz, 25 to 39 dB too weak above | typically 0.01 to 0.2 dB off | the reference |
| Time per sample (a sample lasts 20.8 µs) in a test program that plays strings and board, with as much work for the strings as in the engine; two runs | 16.2 and 15.9 µs on four cores | 17.3 and 18.5 µs on seven cores | at least 65 µs on eight cores (estimate) |

These are today's data. With the better ones of question 6 the simplified board's notes no longer fade faster than the
full board's. But its partials still ring typically 15 to 130% too long or too short, and its halo stays 16 to 23 dB
too weak above 2 kHz.

You can hear it: `artifacts/adr0012/renders/listen/` has C2, C4, C6, C7, C8 and a chord with the pedal down, each on
the three boards.

**The rule it breaks.** You asked for the accurate model, so ADR-0003 2.1 allows no model with fewer modes or a
coarser bridge than the full one. The live board is such a model. It therefore needed your explicit yes, which it has,
and a fence: it is made for live playing, and an offline render uses it only if you ask for it by name. The full board
stays the reference that every accuracy test compares with, and the default for offline renders. The simplified board
stays too, for a laptop or a session that can't spare the cores.

**What it costs.** Most of this Mac. The strings need four of its eight performance cores, as with the simplified
board. The board itself needs three more with question 6's stiffer plate, and four with today's plate or with the four
microphones of ADR-0007, if you accept that ADR. So at best one core is left for the host program, such as Live, and
with the microphones none. Both groups of threads work at the same time: in the test program a sample takes only 1.1
to 2.6 µs longer than with the simplified board. The board's work is the same whether you play one note or thirty. At
96 kHz the live board does not run.

Other tracks suffer from that. Beside one more real-time thread that kept a core half busy, as another track might,
471 of 2,500 buffers came late on the simplified board, 419 on the live board with seven cores (758 with question 6's
plate, in a second run), and 1,314 with eight. Until the strings are faster you would freeze the piano's track on
either board. After that the simplified board leaves four cores to other tracks, the live board one or none. So on
this Mac the live board is for playing the piano by itself.

**When you could play it.** Not at once. Today no board plays the whole piano live: the strings of 48 keys are too
slow even while they rest, and a hard chord takes up to 35 µs a sample. Both are being worked on. With the fastest
strings tried so far I estimate 19 to 20.5 µs of a sample's 20.8, with all 88 hammers at rest, two microphones as the
engine has them today and a moving pedal. That is still 2 to 3 µs too long, because the slowest buffers take about 15%
more than the usual ones. So I propose to build the live board in two halves: first what the full board needs as well,
and the rest when the strings are fast enough (7.2, section 11).

**Can the full board itself ever run live?** Not on this Mac, and not by cleverer programming alone. Its modes need
418 billion multiply-adds a second, and all eight performance cores together make at most 170. Exact shortcuts were
looked for and not found (ADR-0004 6.10). Section 7.3 says what a larger machine could do.
*(2026-12-28:)* that holds for a program that asks every mode in every sample. ADR-0021 has another form of the full
board, which does run live on this Mac.

**Two kinds of plate.** The modes can be computed for a *thin* plate, whose wood only bends, or for a *thick* one,
whose wood also shears, as real wood does. You chose the thick one for the full board, and now for the live one as
well (question 2).

**On all three boards the notes still die too fast.** That is not the boards' form but their data, which are
placeholders. Around middle C a note falls by 20 dB in 0.3 seconds on the simplified board and in 0.6 on the full one.
On a small upright five such notes took 2.3 seconds on average. Two new numbers make this better until ADR-0010
computes real data: question 6, with Appendix D.

**Your answers of 2026-12-23**, all as recommended (section 14 has the questions in full):

| | Question | Answer |
| --- | --- | --- |
| 1 | Add the live board as described, as an approximation for live playing? | Yes |
| 2 | Make it from the thick plate, like the full board, or from the thin one, which has 45% fewer numbers and could leave a core free even with ADR-0007's four microphones? | The thick one. What you play is then what you render |
| 3 | Today each string hangs on one point of the board. May it hang on up to four shared points and on its key's own modes? You asked to be asked before that rule changes (the port contract of ADR-0001). | Yes. Without it there is no live board |
| 4 | Which board does a new project start with? | The simplified one. Once the live board has passed the tests of section 9, you decide with the measurements whether it becomes the default |
| 5 | When is it built? | In M3, after P4, in two halves; the second waits until the strings are fast enough. M3 is complete without it |
| 6 | Which data should the boards and the strings have until computed and measured ones come? | The corrected ones: a plate seven times as stiff, and a quarter of the strings' own loss |

## 2. Why there is a middle ground

**What a string feels.** A string loses its energy mostly through the bridge. How fast depends on the bridge's
*mobility* where the string lands: the velocity that a force of one newton gives it there, at that frequency. A mobile
bridge drains the string quickly and loudly; a stiff one lets it ring. The mobility changes from place to place and
from frequency to frequency, because each mode of the board adds its own share. That is what gives each partial of
each note a decay of its own. The bridge also joins the strings: those of one key, which gives the piano its two-stage
decay, and those of different keys, which gives the pedal its halo.

**What the simplified board does to this.** It cuts the bridge into 16 segments of 13 to 14 cm. All strings of a
segment, 3 to 33 of them, feel its average motion. And it has no bridge of its own, only the bare board, which below 2
kHz moves 1.3 to 3.1 times too easily without one (ADR-0004 4.6). So its partials fade two to three times as fast as
they should in the up-down motion, and a quarter faster in the sideways motion.

**Why the full board is slow.** There are 234 strings with two directions each, up-down (*vertical*) and sideways
(*horizontal*). That makes 468 rows in the board's table, and there is a column for each of the 9,298 modes. Every
sample the program reads this table twice, once to pass the strings' forces to the modes and once to pass the modes'
motion back. That makes 8.7 million multiply-adds per sample.

**Where it can be saved: in the rows, not in the modes.** The bridge is stiff, so neighbors move almost alike. On the
treble bridge, where the landing points are 6.4 mm apart (median):

| Near | 1 kHz | 2 kHz | 5 kHz | 10 kHz | 16 kHz |
| --- | --- | --- | --- | --- | --- |
| Mean wavelength of the bridge's motion along its length | 464 mm | 323 mm | 180 mm | 106 mm | 76 mm |
| Strings per wavelength | 72 | 50 | 28 | 17 | 12 |

A smooth wave is known from about four points per wavelength, so 468 rows describe it many times over. Engineers who
join vibration models along a common edge call this *interface reduction*
([a review, 2019](https://www.osti.gov/biblio/1478217-interface-reduction-hurty-craig-bampton-substructured-models-review-improvements);
[interpolation along the edge, 2007](https://saemobilus.sae.org/content/2007-01-2333)).

## 3. The form

### 3.1 Shared points

Write $g_{in}$ for how far mode $n$ moves string $i$'s end. The board's table holds these numbers; $i$ counts the 468
rows. The full board's bridge moves string $i$ with the velocity $v_i = \sum_n g_{in}\,\dot q_n$, where $\dot q_n$ is
the velocity of mode $n$, and passes the string's force $F_i$ on to mode $n$ as $g_{in}F_i$. The live board uses, in
both places,

$$
g_{in} \;\approx\; \sum_j W_{ij} \sum_k P^{(b)}_{jk}\,\hat g_{kn} .
$$

Read it from the right. Modes are sorted into bands of frequency, and $\hat g_{kn}$ is the motion of mode $n$ at point
$k$ of its band $b$. $P^{(b)}$ carries the motion from the band's own points, which are few, to the finest set of
points, which all bands share. $W$ gives string $i$'s value from the points next to it. $P$ and $W$ are the same kind
of thing, smooth interpolation by cubic *B-splines*: curves made of cubic pieces, on which each value depends on the
four nearest points only. There is one curve per bridge (bass and treble) and per direction.

So a force takes three steps on its way in, string to points, points to band, band to modes, and the motion takes the
same steps back. Only the last step is large.

### 3.2 How many points

Low modes bend the bridge gently and need few points; high ones need more (thick plate, both bridges and both
directions together):

| Band, kHz | 0-0.7 | 0.7-1.4 | 1.4-2.3 | 2.3-3.5 | 3.5-5 | 5-6.5 | 6.5-8 | 8-10 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Modes | 105 | 123 | 178 | 266 | 381 | 435 | 497 | 750 |
| Points | 60 | 72 | 72 | 84 | 96 | 120 | 120 | 132 |
| Largest misfit allowed at the strings (root mean square, relative) | 0.8% | 1% | 1.5% | 2% | 3% | 4% | 6% | 10% |

Modes times points, summed over the bands: 298,000 products each way, 6.8% of the full board's 4,351,000. With the
smaller steps around them it is 9% of the full board's arithmetic (A.3). The misfits rise with frequency on purpose,
because the last band alone holds a third of the products (section 13 has the price of a finer one).

The bands' points are *nested*: every band's curve is read at the one finest set, 23 points on the bass bridge and 47
on the treble bridge per direction, 140 in all. That matters for the *solve*. Within a sample the strings push the
board and the board pushes back, so both must be found together, from a system of equations with one unknown for each
point where strings and board meet. That is 140 unknowns here. Eight separate sets of points would make it 756, and
the full board has 468.

**Note of 2026-12-25: what lies between the points is fitted to the modes** (approved under the owner's permission of
2026-12-23 for minor changes). The full board now has its table: the bridges of the model B, glued to the plate along
their whole foot, with the instrument's air under the open lid, 2,383 modes below 10 kHz. On it the recipe above keeps
every limit of section 9, but it takes 172 shared points and 319,000 products each way, because the B's treble bridge
is 2.09 m long and carries 204 strings.

So many points are needed only because a smooth curve is laid through them. A curve made of cubic pieces knows nothing
of the board. But the motions of the bridge below 10 kHz are known, there are 2,383 of them, and what a point between
two others does is nearly settled by them. The form of 3.1 stays as it is,

$$
g_{in} \;\approx\; \sum_j W_{ij} \sum_k P^{(b)}_{jk}\,\hat g_{kn} ,
$$

with shared points $j$ and each band's own points $k$, and $\hat g_{kn}$ is still the motion of mode $n$ at point $k$.
Only the weights $W$ and $P$ are new: they are no longer those of B-splines but the ones that suit the modes best.

They are found in three steps for each bridge and direction. Write the motions of all its strings side by side, one
column for each mode. The *singular value decomposition* of that matrix lists the shapes it is made of in the order of
their strength, and no other set of so few shapes comes closer to it. That says how many points are needed: as many as
there are shapes that count. Then the points are chosen, so that all others follow from them by weights that are never
above 1.05. The same is done once more for every band, with the shared points in place of the strings. (The strings
themselves still read a fine smooth curve by four numbers each. Its 184 points follow from the 128 shared ones, which
are among them.)

| Band, kHz | 0-0.7 | 0.7-1.4 | 1.4-2.3 | 2.3-3.5 | 3.5-5 | 5-6.5 | 6.5-8 | 8-10 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Modes | 59 | 68 | 108 | 187 | 309 | 393 | 479 | 780 |
| Points | 48 | 48 | 60 | 72 | 84 | 96 | 108 | 96 |
| Largest misfit allowed at the strings | 0.3% | 0.5% | 0.8% | 1.2% | 2.5% | 5% | 10% | 20% |

| On this table | Shared points | Products each way | Pass, direct sums and solve, multiply-adds a sample (A.3) |
| --- | --- | --- | --- |
| Smooth curves through the points, as above | 172 | 319,000 | 830,000 |
| **Weights fitted to the modes** | **128** | **225,000** | **557,000** |

The strings' group gains the most. The direct sums (6.1) and the solve are its work, they grow with the square of the
number of shared points, and 45% of them is gone.

All 17 limits of section 9's tests 1 to 4 are kept with a fifth of each to spare, at 44.1, 48, 88.2 and 96 kHz. They
look at a string and its own key, or at a sum over all others; they do not say how well one string hears another. So
the tool now also compares the mobility $Y_{ij}$ between every two strings, in both directions, at twelve frequencies
from 60 Hz to 9.9 kHz. The error is taken as a part of $\sqrt{\mathrm{Re}\,Y_{ii}\;\mathrm{Re}\,Y_{jj}}$, what the two
strings feel of the board by themselves:

| Error between two strings | Median | 95 of 100 | Worst |
| --- | --- | --- | --- |
| Smooth curves | -49.7 dB | -28.8 dB | 4.6 dB |
| **Fitted weights** | **-52.5 dB** | **-29.1 dB** | **1.3 dB** |

This is what asks for the small misfits of the low bands. With 1.8% in the lowest and 22% in the highest, section 9
would be satisfied with 124 shared points, but then 95 of 100 pairs come within -25.1 dB only. Where the modes lie far
apart, one of them can be all that a string hears of the others, and an error in it is heard by itself.

Nothing else changes: not the split, the bands, what lies above 10 kHz (3.3), the schedule of section 6 or the choice
between the boards. That the board cannot make energy (3.5, A.1) never depended on what the weights are, only on forces
and motions taking the same ones. Where this ADR speaks of 140 shared points, there are 128 now. The tool is built
(`tools/bdsmtools/fem/live_board.py`, section 11's step 1).

### 3.3 Above 10 kHz

Above 10 kHz the board has a mode every 2 Hz, and each of them is about 270 Hz wide. So about a hundred modes answer
at once at any frequency, and what a string feels is their sum: a mobility that changes only slowly with frequency. No
single mode matters any more. And the keys need not hear each other up there: what other strings pick up from a note's
partials above 10 kHz is 40 dB below the note after a quarter of a second (median).

So these modes are replaced key by key. For each key and each direction (up-down and sideways) there are 16 *local
modes*, which only that key's strings feel:

- **14 broad modes for the sum.** The modes from 10 to 16.5 kHz are sorted into 14 slices of frequency. Each slice
  becomes one broad mode, felt by each string as strongly as the slice's modes together.
- **2 give modes for what happens far below.** Under a slow push the bridge gives way like a spring, by some
  millionths of a millimeter per newton, most under the string itself and less under the next string of the key. The
  strings of a key are tuned one cent apart, and this *give* moves them against each other by tenths of a cent. In the
  top two octaves that decides how their motions mix and how long each of them lasts. The full board has its give from
  its modes above 10 kHz and from the *residual spring*, by which ADR-0004 (its question 5) stands for the modes
  beyond the table's end. Here the broad modes supply part of it and the two give modes the rest. They lie at 21.6
  kHz, above everything heard, and die in 10 ms.

Without the give modes the decay times of these mixed motions between C6 and C8 are off by 5.4% (median, 2 to 5 kHz),
with them by 1.0%.

The local modes cost almost nothing, because each touches one to three strings instead of the whole bridge. What is
lost is the fine structure. A string's mobility is typically 4 to 8% off in a single slice, and a struck key is 0.4 to
0.9 dB too loud above 10 kHz. Few notes have an important partial up there: C7 from its fifth on, C8 from its third,
at 13.5 kHz.

### 3.4 Where the numbers come from

They are computed offline, in a few seconds, by the tool that makes the board's table, and stored beside the full
board's. For each band the tool fits $\hat g$ by least squares at the strings' landing points and takes the fewest
points that stay within the misfit of 3.2. The local modes are sums over the table. So the live board is not tied to
today's table: the tables of a computed body (ADR-0010) will go through the same tool, and a plate or wood of your own
has both boards at once.

The rule was tried on the four tables we have: the thick and the thin plate, each with the two extreme cases that
ADR-0004 computes for the glue between bridge and board (its *bounds*; 4.4). It needs 149,000 to 298,000 products and
is equally close on all four, but for the sideways motion from 8 to 10 kHz, where the second glue bound is twice as
far off (2.1% in the median).

### 3.5 It cannot create energy

A model of a passive object must never give out more energy than it was given, or it may start to howl. The live board
can't, however bad the numbers in $W$, $P$ and $\hat g$ might be.

The reason is that forces and motions pass through the *same* numbers in opposite directions, so the power that the
strings give is the power that the modes receive (A.1). The points between them store nothing and lose nothing, like
an ideal lever. The local modes are coupled the same way, each to its key's strings. And all modes are stepped by
today's update, whose energy balance ADR-0001 proves for any weights. A bad fit would give a wrong board, never an
active one.

Checked on the thick table: the maps pass power both ways to $10^{-16}$. No pattern of forces on the 468 rows gets
energy out of the board at any of 60 frequencies from 20 Hz to 23 kHz (the real part of the mobility matrix has no
negative eigenvalue). And the engine's own energy audit closes to $9\cdot10^{-15}$ in every live render of 4.5.

### 3.6 What is left out altogether

The modes from 16.5 to 21.6 kHz, 3,352 of them, are not there as modes: our strings have no partial above 16 kHz, and
what those modes do below is in the give modes. So is the residual spring. With the give modes no partial below 10 kHz
lies more than 0.04 cent from the full board's, and none above more than 0.4 cent.

The give modes also mend something that this work turned up. Stepped as ADR-0004 (3.3) has it, the residual spring
rings just below 24 kHz for seconds to hours after each note. Nobody hears that, but a piano that does it never comes
to rest. The full board should get its spring from such modes too (section 10, Appendix B.3).

## 4. How close it is

Everything here compares two boards made from the same table, so it shows what the live board's form costs and nothing
else. The full board has its residual spring. The numbers are for the thick plate; the other tables give the same
picture, and so do a piano tuned up to a semitone higher or lower and the corrected data of question 6 (4.4).

### 4.1 Decay and pitch of every partial

All partials below 16 kHz of all 234 strings, 11,311 in each direction, each string by itself. The error of the decay
time, median / 95th percentile:

| | below 2 kHz | 2-5 kHz | 5-8 kHz | 8-10 kHz | 10-16 kHz |
| --- | --- | --- | --- | --- | --- |
| live board, up-down | 0.1 / 0.5% | 0.2 / 1.1% | 0.3 / 1.5% | 0.7 / 3.2% | 1.1 / 4.5% |
| live board, sideways | 0.1 / 0.5% | 0.4 / 1.9% | 0.5 / 3.1% | 0.9 / 4.3% | 3.8 / 20% |
| the same, only C6 to C8, the worse direction | 0.4 / 1.3% | 0.8 / 2.5% | 1.1 / 3.7% | 3.3 / 6.5% | 7.8 / 22% |
| 16 segments on the same board, up-down | 13 / 68% | 30 / 89% | 27 / 84% | 20 / 59% | 14 / 44% |
| 16 segments on the same board, sideways | 9 / 69% | 42 / 162% | 66 / 138% | 52 / 114% | 33 / 71% |

The largest error of any partial is 16% below 10 kHz and 70% above. The two rows with 16 segments use the full board's
own modes and bridge, so they show the harm of sharing one motion among neighbors, apart from everything else that is
simple about today's board.

In the top octave the lowest partials decide. From C7 to C8 the first ones ring within 1.3% as long as on the full
board, the second within 3.2%, the third within 7.1% (up-down motion).

### 4.2 The two-stage decay

The strings of one key move together through the bridge. That gives a fast decay at first and a slow one after it, and
it depends on small differences between large numbers. So it was checked by itself, with the engine's own tuning: the
three strings of a key lie at 0, +1 and −1 cent. All strings of a key are set going together, and the table compares
the times in which their energy falls by 20 and by 60 dB (error, median / 95th percentile):

| | below 2 kHz | 2-5 kHz | 5-8 kHz | 8-10 kHz | 10-16 kHz |
| --- | --- | --- | --- | --- | --- |
| live board, 20 dB | 0.05 / 0.3% | 0.2 / 1.1% | 0.2 / 1.3% | 0.8 / 4.5% | 1.9 / 7.1% |
| live board, 60 dB | 0.05 / 0.4% | 0.2 / 1.3% | 0.3 / 1.8% | 0.7 / 4.9% | 1.9 / 8.0% |
| the same, only C6 to C8 | 0.2 / 0.5% | 0.6 / 1.6% | 1.0 / 2.5% | 2.5 / 6.3% | 4.4 / 17% |
| 16 segments on the same board, 20 dB | 9.8 / 48% | 42 / 98% | 49 / 127% | 41 / 109% | 26 / 82% |

A microphone weighs the motions differently: some hardly sound. The time in which the *sound* falls by its first 10
dB, at four microphones, is off by 0.2 / 2.5% below 8 kHz, and from C6 to C8 by 0.9 / 7.5%.

### 4.3 At the microphones, and under the pedal

The level at a microphone was compared for each string and each third octave, at four positions, two at 2.5 m and two
at 25 cm. The worst of the four positions and two directions, median / 95th percentile, dB:

| | below 2 kHz | 2-5 kHz | 5-8 kHz | 8-10 kHz | 10-16 kHz |
| --- | --- | --- | --- | --- | --- |
| live board | 0.02 / 0.3 | 0.09 / 0.6 | 0.3 / 1.5 | 0.4 / 2.8 | 1.3 / 6.5 |
| the same, only C6 to C8 | 0.2 / 0.6 | 0.2 / 1.2 | 0.6 / 2.1 | 0.8 / 4.5 | 2.9 / 9.9 |
| 16 segments on the same board | 1.4 / 8.5 | 3.9 / 12 | 8.4 / 16 | 14 / 20 | 9.7 / 19 |

When the pedal lifts the dampers, strings of other keys ring along at the partials they share with the note played.
That halo was computed with all strings of the piano coupled at once. One key is set going, and after one second the
energy in the strings of all other keys is compared (92 struck partials; median error / largest, dB):

| | below 2 kHz | 2-5 kHz | 5-8 kHz | 8-10 kHz |
| --- | --- | --- | --- | --- |
| live board | 0.01 / 0.1 | 0.06 / 0.3 | 0.2 / 0.3 | 1.4 / 3.3 |
| 16 segments on the same board | 1.3 / 9.2 | 3.8 / 12 | 7.7 / 12 | 5.9 / 10 |
| simplified board | 4.7 / 23 | 25 / 50 | 39 / 50 | 14 / 55 |

On the simplified board next to nothing gets from key to key between 2 and 8 kHz. Its notes die too fast to feed the
halo, and above 1.5 kHz its 16 segments know nothing of each other.

### 4.4 How large is that?

*For the ear.* In listening tests with synthesized plucked strings, changes of the decay time by 25 to 40% went
unnoticed (Järveläinen and Tolonen, [JAES 2001](https://www.aes.org/e-lib/browse.cfm?elib=10173), whose limits
Lehtonen and others quote as 75 and 140% of the true time; Appendix D has their paper). Below 10 kHz the live board
stays at least five times below that for 95 of 100 partials.

*Against what we don't know.* The full board's own data are placeholders until a body is computed (ADR-0010) and
measured. Two of the choices behind them show how much is open: the glue between bridge and board, for which ADR-0004
computes two extreme cases, because the truth lies between them; and the plate theory. How far apart are two full
boards that differ in one of these, next to the live board's error? Difference of the decay times, median:

| Up-down; sideways | below 2 kHz | 2-5 kHz | 5-8 kHz | 8-10 kHz | 10-16 kHz |
| --- | --- | --- | --- | --- | --- |
| **live board against full** | 0.1%; 0.1% | 0.2%; 0.4% | 0.3%; 0.5% | 0.7%; 0.9% | 1.1%; 3.8% |
| one extreme of the glue against the other | 25%; 11% | 11%; 4.9% | 5.8%; 2.3% | 4.1%; 2.2% | 2.7%; 2.1% |
| thin plate against thick | 20%; 31% | 7.1%; 18% | 4.1%; 8.7% | 2.9%; 6.3% | 2.4%; 5.1% |

Below 2 kHz the live board's error is more than a hundred times smaller than what we don't know about the full board,
from 2 to 8 kHz at least four times smaller, and from 8 to 10 kHz at least twice. Only above 10 kHz, for the sideways
motion, is it larger than the glue's share.

*With other data.* The live board copies whatever is wrong with the data, and today's let the notes die too fast
(question 6, Appendix D). With the corrected ones its own error is much the same: in the five bands 0.1 / 0.6%, 0.2 /
1.1%, 0.6 / 3.5%, 1.5 / 6.4% and 3.7 / 20% (the worse direction, median / 95th percentile), as small after a blow, and
in the halo at most 0.2 dB in the median below 8 kHz. Only its levels from C6 to C8 scatter more, by 0.5 / 4.9 dB from
5 to 8 kHz. So what this section says of the live and the full board holds for both sets of data. What it says of the
simplified board does not. With the corrected data its partials below 10 kHz are typically 15 to 46% off in the
up-down motion, not 47 to 63%, and 42 to 130% in the sideways motion, not 26 to 60%. The renders of 4.5 are all made
with today's data.

### 4.5 The renders

Five notes and a chord, rendered on all three boards with the engine's own strings, hammers and contacts (a copy of
the core in which a board may have 480 ports and modes up to 23.5 kHz; velocity 80, for the chord 75 to 80). In the
chord all 234 strings are free. First microphone, unless said otherwise:

| | C2 | C4 | C6 | C7 | C8 | chord |
| --- | --- | --- | --- | --- | --- | --- |
| Time to fall by 40 dB, full board, s | 6.1 | 3.2 | 1.9 | 1.0 | 0.58 | 5.8 |
| ... live board | 6.1 | 3.2 | 1.9 | 1.0 | 0.58 | 5.8 |
| ... simplified board | 4.7 | 1.8 | 0.78 | 0.90 | 0.63 | 4.5 |
| Third octaves below 9 kHz, live against full, dB, median / largest | 0.01 / 0.1 | 0.04 / 0.2 | 0.07 / 0.4 | 0.4 / 1.2 | 0.3 / 0.5 | 0.02 / 0.3 |
| ... simplified against full | 4.2 / 12 | 3.6 / 12 | 6.0 / 23 | 5.7 / 9.1 | 3.5 / 9.4 | 1.7 / 6.9 |
| Loudness of the first 1.5 s, live against full, dB | +0.00 | −0.01 | +0.00 | +0.04 | +0.04 | +0.00 |
| ... simplified against full | +1.8 | +1.9 | −5.5 | +4.0 | +1.9 | +0.8 |
| Difference of the two sounds, live and full, against the sound itself, dB | −52 | −47 | −44 | −27 | −32 | −47 |
| ... simplified and full | +3 | +1 | −3 | +3 | +4 | +2 |

Third octaves count if they hold a partial of the note and lie within 60 dB of its strongest one; both microphones.
Above 9 kHz the live board's are up to 1.4 dB off for C4, 7.3 for C7 and 6.9 for C8. "The difference of the two
sounds" is one render minus the other, sample by sample, over the first second. At −45 dB, what the live board gets
wrong is 180 times smaller than the sound itself. For C7 and C8 it is 23 and 42 times smaller, because more of their
sound lies high up.

**To listen:** `artifacts/adr0012/renders/listen/`. `C4_all_three.wav` plays the simplified, the live and the full
board in turn. There is one such file per note and for the chord, with spectrograms beside them.

## 5. Which plate

ADR-0004 chose the thick plate for the full board (its question 2), because wood shears as well as it bends. The shear
puts the modes closer together, up to four times at the top of the band. The live board saves on points, not on modes,
so part of that difference stays:

| | Modes below 10 kHz | Products each way | Points in the solve | Time per sample | Time the board's three threads need |
| --- | --- | --- | --- | --- | --- |
| Thick plate | 2,735 | 298,000 | 140 | 17.3 µs | 17.6 µs |
| Thin plate | 1,608 | 163,000 | 138 | 17.1 µs | 11.4 µs |

What speaks for the thin plate is the last column. Its three board threads have a third of their time to spare, nearly
enough for ADR-0007's four microphones (7.2). But on the live board each plate is close to *its own* full board, and
the two are different instruments: their decay times differ by 20 to 30% in the median below 2 kHz (4.4). With the
thin plate you would play one piano and render another. Question 6's plate, which is a thick one, brings part of the
same relief.

**The choice (question 2): the thick plate**, from the same table as the full board.

## 6. The calculation, sample by sample

### 6.1 Blocks of four samples, one block ahead

The strings and the board must be solved together in every sample. Nothing may arrive late: that is DESIGN.md's rule
against unit delays inside a cluster, its word for a coupled system. But the board's modes do not all have to be
*visited* in every sample. A mode is a simple thing: if nobody pushes it, its motion for the next few samples is known
in advance. And if somebody pushes it at sample $k$, what that adds at the shared points one, two or seven samples
later is a fixed small matrix, the same for ever. So:

- **The pass.** Every four samples the program goes through all modes once. It takes the forces of a past block into
  them, step by step with today's update, and reads off how the shared points would move in a coming block if nobody
  pushed any more.
- **The direct sums.** What the strings did since then is added at the points directly:
  $u(k) = u_{\text{free}}(k) + \sum_{d=1}^{D} M_d\,f(k-d) + M_0 f(k)$, where $f(k)$ are the forces on the 140 points
  at sample $k$, $u$ is the points' motion, and $M_d$ is the board's answer $d$ samples after a push. $D$ is 4, 5, 6
  and 7 for the four samples of a block. The last term is the force of the present sample, which the solve finds
  together with the strings.

```text
samples   |   block b-1   |    block b    |   block b+1   |
strings   |   play b-1    |    play b     |   play b+1    |  four threads, sample by sample
board     |  pass for b   |  pass for b+1 |  pass for b+2 |  three threads, a block at a time
  takes in   forces of b-2   forces of b-1   forces of b
```

The pass for block $b+1$ needs the forces up to the end of block $b-1$ only, so it runs while the strings play block
$b$. This is called *look-ahead*. It is not a delay: every force acts on the bridge in the sample in which it arises,
through $M_0$, and in every later one, through $M_1$ to $M_7$ and then through the modes. The gain is twofold. The
large tables are read once in four samples instead of four times, and the board's work moves to cores that the strings
do not use. The local modes are no part of the pass: they are few, and the strings' threads step them together with
the strings.

*Is it the same computation?* In exact arithmetic yes. In double precision the sums are rounded in another order.
Against a computation with 32 digits the prototype was off by at most $5\cdot10^{-13}$ of any quantity's peak after 62
ms in which the pedal lifts all dampers, in blocks as well as sample by sample (A.2). I propose a plain bound: over
one second every quantity within $10^{-11}$ of its peak, contact forces within $10^{-9}$ (section 9, test 7). That is
220 and 180 dB down. Longer blocks are no gain: with eight samples the pass saves 3 µs of one thread's time, and the
direct sums cost 10 more.

### 6.2 Two groups of threads

The chip has its eight performance cores in two *core clusters* of four. Threads on one cluster can meet in 0.1 to
0.15 µs, threads on both need about three times that. That is why the engine runs at most four threads, all on one
cluster (PROGRESS.md, P3.6). The live board gives each cluster a job of its own:

- *The strings' group*, the audio thread and three workers, plays sample by sample. It collects the strings' forces on
  the points, solves, and moves the strings on. The local modes are its work too.
- *The board's group*, three workers on the other cluster, or four, runs the pass one block ahead, and between its
  pieces adds the direct sums of two and more samples ago.

As a rule neither group waits for the other. The strings publish each sample's forces when they have them, and the
board's group publishes each block's free motion well before it is needed.

*Three or four threads for the board?* Three leave the eighth core free for the host, as ADR-0003 (5.5) wants it, and
that matters beside other tracks: next to another busy real-time thread one buffer in six came late with three, but
more than half with four. But three have little room. With today's plate they have nothing to spare: in two runs 93 of
5,000 buffers came late, with four none. With question 6's plate they have a quarter of their time to spare, which
ADR-0007's microphones would use up (7.2). So the engine takes three threads where they are enough and four otherwise,
and the plug-in shows how many cores the live board takes.

The strings' group always has four threads. If it had three, one of the board's threads would take the core left free
beside them, and the groups would mix. On a chip whose clusters have five or six cores the same can happen beside
four, so there the numbers must be tried anew.

*Waking.* The audio thread wakes its own three workers at the start of a buffer, as today, and the board's group 20 µs
later, because macOS gives the cores away in the order of waking (7.1). The second wake is one more system call of
about 5 µs in each buffer. The engine's rules allow one so far; Appendix B has the changed sentences.

*Same bits.* Every sum has one fixed order, so the result does not depend on the number of threads in either group,
nor on who is late. In the prototype eleven combinations, from one thread for everything to four and four, gave
identical bits, also with every thread stopped at random for up to a millisecond.

*Late threads.* If the board's group comes late or not at all, the strings' group does its pieces as well, as ADR-0003
5.4 has it for every late worker. That costs time, never correctness. (The prototype only waits.)

Appendix A.4 says how this fits the engine's two schedules and how a hammer feels this board, A.5 how the pedal, the
microphones and sleep do.

**Amended 2026-12-23 by ADR-0017 (not built yet).** The strings' group goes in blocks as well, of 16 samples, and
meets twice a block; within a sample it meets only while hammers or loud strings are in play. The board's group stays
as described here, and its blocks of four with it.

## 7. Time

A sample lasts 20.83 µs at 48 kHz.

### 7.1 Measured: the prototype

The prototype (`kernel/`, C++ with NEON, everything in double) plays the whole closed loop: 468 string ends with
18,300 partials (up to 16 kHz, at most 96 each), the local modes, the solve, the pass and the direct sums. It has no
hammers and no microphones. Its threads are real-time threads in work intervals of their own, as the engine's, and
every buffer starts at its own time, as in an audio callback. "4 + 3" means four threads for the strings and three for
the board. In the first column all strings hang on a board of the simplified kind: 300 modes on 16 segments, as in the
engine's own measurements.

Every sample got 14 µs of extra arithmetic for the strings' threads to share. That makes them at least as heavy as the
engine's: 16.2 µs in the first column, where the engine measured 14.3. Medians of five rounds of 1.3 seconds each,
buffers of 128 samples unless said otherwise, in µs per sample and as a share of its duration:

| | Simplified kind of board, 4 threads | Live board, 4 + 3 | Live board, 4 + 4 | Thin plate, 4 + 3 |
| --- | --- | --- | --- | --- |
| **A sample** | 16.2 (78%) | 17.3 (83%) | 17.1 (82%) | 17.1 (82%) |
| ... in a second run, half an hour later | 15.9 (76%) | 18.5 (89%) | 18.3 (88%) | – |
| ... the longest of 2,000 buffers | 17.4 | 21.1 | 18.0 | 18.1 |
| ... while every damper of the piano moves | – | 18.6 (89%) | 18.5 (89%) | – |
| ... in buffers of 32 samples | 16.3 (78%) | 18.2 (88%) | 17.6 (84%) | – |
| Late buffers in the two runs | 0 of 5,000 | 93 of 5,000 | 0 of 5,000 | 0 of 2,500 |
| ... beside one more real-time thread, busy half of the time | 471 of 2,500 | 419 of 2,500 | 1,314 of 2,500 | – |
| ... beside two, busy 30% of the time | 506 of 2,500 | 395 of 2,500 | 1,343 of 2,500 | – |

*Who sets the pace.* With four threads for the board, the strings' group: the board's is done after 12.2 µs. With
three, both need about the same, 17.6 µs for the board's group, and in each buffer the later of the two decides. The
thin plate's group is done after 11.4 µs, and still the whole takes 17.1: a lighter board gives its threads room, but
does not make a sample much shorter.

*One group is not enough.* Four threads that do both jobs need 23 µs, and one thread needs 81.

*Which cores.* macOS decides that. If all threads wake at the same moment, it deals them out over both clusters as
they come, and such mixed groups are a quarter slower (16.0 µs instead of 13.0, 4 + 4 without the extra arithmetic).
If the board's group wakes 20 µs after the strings' group, one cluster is already taken and it gets the other: the
groups kept apart in 29,850 of 29,880 buffers.

*Neighbors.* A host has real-time threads of its own. Beside one that is busy half of the time, or two that are busy
30%, one buffer in six came late with three threads for the board, and one in five on the simplified kind of board.
That is the strings' weight, not the board's. With four threads for the board more than half came late.

### 7.2 Estimated: the engine with the live board

The engine's own strings were measured with a light board, on four threads (PROGRESS.md, P3.6), and again with this
week's cheap hammers at rest (P2, not merged yet). In that scene every key runs at the sample rate. In the real piano
48 of the 88 keys run their hammer contact at a multiple of it (ADR-0002 6), and their strings take a slower path even
at rest. The assembled piano was measured on one core only. What four threads make of it is an estimate, from what
they save on the scene. With what the prototype shows for the live board (`budget/budget.py`), in µs per sample:

| Four threads for the strings, all 88 hammers | Simplified board | Live board, 4 + 3 | Live board, 4 + 4 | Live board with question 6's plate, 4 + 3 |
| --- | --- | --- | --- | --- |
| The scene at rest (first column measured) | 16.1 (77%) | 18.7 (90%) | 17.1 (82%) | 17.1 (82%) |
| ... in a hard chord before P4: the first 32 samples of contact; the later ones (first column measured) | 35; 24 | 36; 25 | 36; 25 | 36; 25 |
| The assembled piano at rest, as it is today (one core, measured: 75) | 31 to 34 | 32 to 35 | 32 to 35 | 32 to 35 |
| ... with cheap resting hammers (one core: 70) | 29 to 32 | 30 to 33 | 30 to 33 | 30 to 33 |
| ... and with cheap resting strings on the 48 keys, a prototype (one core: 39) | 16 to 18 | 19 to 20 | 17 to 19 | 17 to 19 |
| **... and every damper moving** | 17 to 18 | 20 | 19 to 20 | 19 to 20 |

The live columns include two microphones as the engine has them today, and 0.9 µs for handing out the board's work
piece by piece, as the engine's threads do (from ADR-0003 5.4). They rest on the first run; the second would put them
up to 1.5 µs higher. The plug-in's simplified board costs somewhat more than the first column's, which has no
high-band elements and no delay network.

**What is missing.** Test 9 allows the slowest buffer 95% of its time. While the dampers moved, the slowest buffer
took about 15% more than the median one, here and in the engine's own runs. So the median may be 17.2 µs, and the last
row is 2 to 3 µs too long. These can bring them:

- *ADR-0016*, which you approved on the same day, lets the dampers act inside their own strings. The solve then does
  not change while the pedal moves, which saves 1.3 µs.
- *Question 6's plate* has 1,884 modes instead of 2,735. The board's group then needs 13.4 µs with three threads,
  where today's plate took 18.0 in the same minutes. With today's plate three threads can't pass the test at all. The
  new plate gives them room but does not make a sample shorter: in the second run 25 of 2,500 buffers still came late
  while the dampers moved, and 758 beside a busy neighbor.
- *The strings.* With four threads and the simplified board the whole piano at rest must come down to 14.4 µs, or to
  15.8 with ADR-0016. The estimate now is 16 to 18.
- *A hard chord* is over the limit on every board until P4 gives the contacts a schedule of their own. What P4 leaves
  of it is not known; ADR-0003 (10) estimates 86 to 105% on the simplified board.

*Microphones.* With ADR-0007, if you accept it, the board's group computes the microphones too. Four of them, the
number the plug-in is to start with, take 12.2 µs a sample if one thread does it all (58% of a core); two take 8.6,
and four in that ADR's cheapest setting 7.2. The board's threads share this work. With today's plate on four threads,
for example, the board takes 12.2 µs, the handing out of work 0.9 and the microphones 12.2 / 4, together 16.1. The
board's group, µs per sample; where there are two numbers, they are from the first and the second run:

| | No microphones | Two | Four, cheapest setting | Four |
| --- | --- | --- | --- | --- |
| Today's plate, four threads | **13.1**; **14.6** | **15.2**; 16.7 | **14.9**; 16.4 | **16.1**; 17.6 |
| Today's plate, three threads | 18.5; 18.9 | 21.4; 21.8 | 20.9; 21.3 | 22.5; 23.0 |
| Question 6's plate, four threads | **11.3** | **13.4** | **13.1** | **14.3** |
| Question 6's plate, three threads | **14.3** | 17.2 | 16.7 | 18.4 |
| Thin plate, three threads | **12.3** | **15.2** | **14.7** | 16.4 |

Test 9 allows 17.2 µs for the whole. The board's group should stay a microsecond below that (bold), because two groups
that need the same time wait for each other. So with four microphones the live board takes all eight performance cores
of this Mac. Question 6's plate then has room to spare, and today's is at the limit. On three threads question 6's
plate reaches the limit with two microphones, or with four in the cheapest setting, whose errors ADR-0007 gives (its
4.5). Four at full quality do not fit there.

*A computed board.* ADR-0010's first computed grand has 3,589 modes below 10 kHz, almost a third more than today's
table. For four threads that is about 17 µs with the handing out of work, and 20 with four microphones (estimates):
too much, unless the shared points end at 8 kHz.
**Note of 2026-12-24:** that first grand was replaced by one with published sizes: about 3,120 modes, 18 and 21 µs
(ADR-0010, section 5).

Two things only a quiet Mac can settle: the longest buffer, because other programs caused some of these, and whether
the two groups keep a cluster each through an hour beside a DAW. The prototype can run for ten minutes on the
measurement night (`kernel/ten_minutes.sh`).

**Amended 2026-12-23 by ADR-0017 (not built yet).** With the strings in blocks the slower of the two groups takes, by
estimate, 14.2 µs a sample at rest, 11.3 while ten loud notes ring, 15.2 while the pedal moves and 17.6 in ten hard
blows without the pedal; with damped strings kept by their own partials 11.3, 11.3, 15.2 and 12.3 (ADR-0017, section
4).

### 7.3 The full board, live?

*On this Mac: no.* The thick full board needs 2 × 4.35 million multiply-adds per sample for its modes, 418 billion a
second. Its direct sums on 468 points add another 58 billion or more. One performance core did 21 billion a second in
the pass measured above, so all eight make at most 170. That is about a third of what the thick board needs and three
quarters of what the thin one does (159 + 58 billion). The chip's matrix units, which only Apple's Accelerate library
can use, don't change that. Two threads got 107 billion a second out of them on the thick table and 212 on the thin
one, and only in blocks of 16 samples, whose direct sums take 247 billion by themselves. *(2026-12-28:)* ADR-0021
needs far less, because strings and board settle once for 32 samples.

*On a larger one: the thin one perhaps, the thick one only on the largest.* In blocks of 8 to 16 samples the thin
board needs 290 to 420 billion with its direct sums and the solve, the thick one 550 to 680. A matrix unit of an M4
was measured at about 250 billion in double (["Hello SME!", 2024](https://arxiv.org/abs/2409.18779)). A machine with
two performance clusters would have about 500, one with four about 1,000, before any loss.

## 8. Choosing a board

**In the plug-in**, two settings, both saved with the project, because the board is part of the sound:

- *Soundboard while playing*: **simplified** (in a new project, question 4) or **live**.
- *Soundboard for offline bounces*: **full** (the default) or **as played**.

Changing the board is a Tier C change (DESIGN.md, "Parameters"): the new plan is compiled off the audio thread and
swapped in between two blocks, while the notes ring on. How that goes without a click is ADR-0014's matter (its 4.3).
The plug-in shows how many cores the live board takes, and it never changes boards by itself. If the live board misses
its deadline, or if the machine has fewer than eight performance cores, the plug-in says so beside the setting and
leaves the choice to you.

*(2026-12-28, ADR-0021:)* there is a third choice while playing, **full, live**: the full board in blocks of 32
samples, at 44.1 and 48 kHz. *Full* among the bounces, and in a scene, stays the exact step.

*(2026-12-30, ADR-0009, question 10:)* beside the soundboard stands a switch for **the metal in the bass**, which only
*full, live* has. It is on in a new project, for both grands, and off in one that was saved before there was the
switch, so that it sounds as it did. A bounce of what is played has the metal in the form that is played.

*(2026-12-30, measured the evening before:)* the live board wants the computer almost for itself. Two builds of the plug-in
played on it by turns on an M2 Pro, a minute each, while Ableton Live was open beside them and at rest, its engine at 58%
of a core. In the piece `typical` 957 to 1,338 of 11,250 buffers of 256 samples came late in four runs, every eighth to
twelfth. In `dense` it was 1 and 4 of 11,250, and with buffers of 128 samples 6 and 11 of 22,500. In an earlier night with
Live closed none came late. The full board, on six threads instead of seven, kept up on the same evening. So where its files
are there, the full board is the better choice for playing too, not only for the sound. Nothing is changed for the live one.

**In a scene file**, one new key beside the plate's own (`assembly.board` in `scene.schema.json`):

```json
{ "schema": "bdsm-scene/2", "assembly": { "type": "piano", "board": { "model": "live" } } }
```

`"model"` is `"simplified"`, `"live"` or `"full"`. Without the key, `bdsmrender` uses `"full"` once the full board
exists. `bdsmrender --board live` overrides the file, so one scene can be rendered on all three.

*(2026-12-26, since the first piano has its own computed soundboard, ADR-0010 7:)* a second key, `"body"`, says what the
live or the full board is computed of. `"own"`, the default, is the piano's own soundboard. `"plate"` is ADR-0004's, whose
sizes stand in the scene (`plate`, `bridges`). The own board's table takes hours. So a render looks for it in
`tables/generated`, and if it isn't there it stops and says how to make it. The live table of the own board doesn't hold
every limit of section 9 yet. It is a first version that you play all the same, so a render plays it too and names the
limits that it misses. On the plate such a table is still refused.

## 9. When it is good enough

Tests 1 to 5 compare the live board with the full one on the same table. A pair such as 1 / 5% means: the median
within 1%, 95 of 100 within 5%. The limits are the measured values with room for other tables. "Measured here" is the
worst of our tables, question 6's included. Tests 1 to 4 also run in the table tool, which refuses a table that fails
them.

| # | Test | Passes when | Measured here |
| --- | --- | --- | --- |
| 1 | Decay of every partial of every string, both directions, per band of 4.1 | below 8 kHz 1 / 5%, from 8 to 10 kHz 3 / 10%, above 5 / 25%. C6 to C8 by themselves: 2 / 6%, 6 / 12%, 10 / 30% | 0.8 / 3.5% below 8 kHz, 2.1 / 6.4%, 3.8 / 20%; C6 to C8 1.7 / 5.2% below 8 kHz, 5.1 / 8.3%, 8.3 / 24% |
| 2 | Pitch of the same | all within 0.2 cent below 10 kHz | at most 0.11 cent |
| 3 | Two-stage decay after a blow, all keys with two or three strings, with their tuning: the times in which the strings' energy falls by 20, 40 and 60 dB, and in which the sound at four microphones falls by 10 dB | energy below 8 kHz 1 / 5%, also for C6 to C8 by themselves; from 8 to 10 kHz 2 / 10%, C6 to C8 4 / 15%. Sound below 8 kHz 1 / 5%, C6 to C8 2 / 12% | energy below 8 kHz 0.2 / 1.5%, C6 to C8 0.8 / 4.0%; from 8 to 10 kHz 1.0 / 8.9% and 3.5 / 13%; sound 0.2 / 3.3% and 1.1 / 9.9% |
| 4 | Levels at the microphones, per string and third octave; the pedal's halo after one second | levels below 8 kHz 0.5 / 2 dB, C6 to C8 by themselves 1 / 6 dB; all keys from 8 to 10 kHz 1 / 5 dB; halo below 8 kHz: median within 0.5 dB | levels below 8 kHz 0.3 / 1.5 dB, C6 to C8 0.6 / 4.9; from 8 to 10 kHz 0.5 / 4.0; halo at most 0.2 dB |
| 5 | The attack and the whole sound: C2, C4, C6, C7, C8 and a pedaled chord, rendered on both | loudness within 0.1 dB; third octaves that hold a partial, below 9 kHz: median within 0.5 dB, the largest within 2 dB; level from 0 to 5, 5 to 20 and 20 to 50 ms within 0.2 dB; spectral centroid of the first 50 ms within 3% | 0.04 dB; 0.4 and 1.2 dB; 0.10 dB; 1.8% |
| 6 | Energy | DESIGN.md's energy test (T3) closes within $10^{-9}$ with contacts, pedal and all; no pattern of forces gets energy out of the board beyond $10^{-12}$ of the most it takes in | $9\cdot10^{-15}$ in the live renders, which run sample by sample; none |
| 7 | Exactness of the blocks | over one second with contacts and a pedal movement, every quantity of ADR-0003's accuracy gate within $10^{-11}$ of its peak, contact forces within $10^{-9}$, against a double-double reference | $5\cdot10^{-13}$ over 62 ms, with a pedal movement, without hammers. Two double-precision runs that round differently were $1.5\cdot10^{-12}$ apart after 0.64 s |
| 8 | Same bits | the scenes of the engine's thread test (T21) on the live board: 1 to 4 threads in each group, the board's group late or missing, any buffer size | same bits for eleven combinations of threads, also with every thread stopped at random and with the pedal moving (prototype) |
| 9 | Time, on this Mac with nothing else running, 48 kHz, buffer 128, all 88 keys, four microphones (ADR-0007's, if it is accepted), with P4 and the cheaper strings in place | ten minutes of playing with the pedal: no buffer above 95% of its time; an hour in Live without a dropout. For question 4 the late buffers beside other tracks in Live are counted as well, on the simplified board too | by 7.2's estimate 2 to 3 µs a sample too long |
| 10 | Your ears | you prefer it to the simplified board, and don't miss the full one while playing | 4.5 |

**Amended 2026-12-23 by ADR-0017 (not built yet).** Test 9 is run with the strings in blocks; P4 is not built.

**Added 2026-12-27: the Steinway B's own board.** The numbers above are the thick plate's. A piano's own board is now
the one computed for it (section 8), and the B's, with its crown and the steel of the strings behind the bridge
(ADR-0010), has a live table: 1,972 modes on 100 shared points, 166,000 products a sample. It is a first version. The
tool checks 18 limits: the 17 of tests 1 to 4, and one on how strongly any string feels any other. This table holds
ten of them:

| Test | The B's live table | Limits | |
| --- | --- | --- | --- |
| 1, decay below 8 kHz, from 8 to 10, above | 0.6 / 2.4%, 1.4 / 5.7%, 3.5 / 10%; C6 to C8 1.7 / 4.5%, 3.6 / 9%, 5 / 12% | as above | all six held |
| 2, pitch | 0.17 cent | 0.2 | held |
| 3, energy after a blow, below 8 kHz and from 8 to 10 | 0.85 / 7%, 2.6 / 10%; C6 to C8 2.5 / 11%, 4.4 / 12% | 1 / 5%, 2 / 10%; 1 / 5%, 4 / 15% | all four missed |
| 3, sound after a blow | 1.1 / 14%; C6 to C8 3.3 / 17% | 1 / 5%; 2 / 12% | both missed |
| 4, levels below 8 kHz, and the halo | 0.32 / 1.7 dB, C6 to C8 0.31 / 1.8 dB; 0.08 dB | as above | all three held |
| 4, levels from 8 to 10 kHz | 1.2 / 4.5 dB | 1 / 5 dB | missed |
| any string at any other: median, 95 of 100, worst | -47 / -26 / 11 dB | -49 / -28 / 5 dB | missed |

The cause is one: a bridge of solid wood gives way under each string by itself, and the strings of a key, which stand
4 mm apart, feel that. The table has two broad modes for each key to stand for it, and a key with three strings needs
three. (With three, a table of the same board without its crown held 14 limits.) The bridge of the thick plate is
stiffer there. The table stays as it is, to be played with while the full board is being made fast enough.

**On music** the misses are small. The first 13 s of a prelude, all strings with their dampers, were played on both
tables. The live board is as loud as the whole one within 0.02 dB in every octave from 63 Hz to 2 kHz, 0.12 dB louder
at 4 kHz, 0.16 dB softer at 8 kHz and 0.55 dB softer at 14 kHz. In stretches of 50 ms, 95 of 100 lie within 0.5 dB up
to 2 kHz, 0.8 dB at 4 kHz, 0.9 dB at 8 kHz and 2.1 dB at 14 kHz. The difference of the two lies 34 dB below the music.

## 10. What changes in the approved texts

Appendix B has every sentence that changes, with its new text. In short: ADR-0003 2.1 names the live board as the one
exception to "no reduced-order models"; ADR-0001 3.4 lets a string hang on several points; DESIGN.md allows a second
wake of workers per buffer, for the board's group, and CLAUDE.md will when that group is built; DESIGN.md gets the
live board beside the simplified one, one test row and a mention in M3. "No unit delays inside a cluster" holds as it
is. With today's plate, or with ADR-0007's four microphones, the live board also breaks ADR-0003's rule that one
performance core stays free for the host (5.5).

Two corrections concern the full board and are needed with or without the live one. ADR-0004 3.3 and ADR-0005 5.4
write the residual spring's part in the solve with half its value. And the spring must be carried by modes with a
little loss, because by the trapezoidal rule it rings at 24 kHz almost for ever (3.6).

## 11. Order of work

After P2 (cheap hammers at rest, being built now), the cheaper strings of the 48 keys, and P4 (the engine's second
schedule, S2, and the contacts), because the live board uses S2's barrier and needs the time they save (7.2). Each
step ends with its tests:

1. **The table tool**: the fit, the local modes, tests 1 to 4 on every table. Offline, Python; needs the full board's
   table generator (ADR-0004 Q1).
2. **Strings on several points**: the attachment in the coupled system, the local modes, the 140-point solve, contacts
   through it; the sample-by-sample form, tests 5 and 6. From here the live board renders offline, slowly.

*Then a measurement decides.* The full board needs steps 1 and 2 as well, and if it is started before P4 they can come
with it. (It was, on 2026-12-23: step 1 comes with the full board's own table generator.) The rest serves live playing
only. It waits until the whole piano at rest, on the simplified board, four threads and a quiet Mac, takes at most
14.4 µs a sample (15.8 with ADR-0016; 7.2).

3. **The block form**, on one thread: the pass and the direct sums; test 7.
4. **Two groups**: the second pool, the schedule, late workers; test 8, benchmarks.
5. **The plug-in's setting and the scene key**; the measurements of test 9; then your ears, and your decision on the
   default (question 4).

**Amended 2026-12-23 by ADR-0017 (not built yet).** P4 is not built. The second half, steps 3 to 5, follows step 6 of
ADR-0017's section 8, and the measurement before it is made with the strings in blocks. Steps 1 and 2 do not wait for
them.

## 12. Risks

1. **Time.** By today's estimate the live board misses test 9 by 2 to 3 µs (7.2), and every figure comes from a busy
   Mac. If the strings do not get fast enough, live playing on this Mac stays with the simplified board. If only the
   board's group is too slow, shared points that end at 8 kHz save a quarter of its work; a fourth thread helps only
   where ADR-0007's microphones have not taken it.
2. **Other music at the same time.** Beside another busy real-time thread one buffer in six came late with three
   threads for the board and one in five on the simplified board, but more than half with four board threads, which
   ADR-0007's microphones need (7.1, 7.2). Until the strings are faster, the answer is to freeze the piano's track,
   and then with the full board.
3. **macOS decides where threads run.** The later wake kept the groups apart in 99.9% of the buffers, but beside busy
   neighbors only in 52 to 91%, and nothing guarantees it. Mixed, the live board is a quarter slower.
4. **Coming tables.** A board with real ribs has more modes at high frequencies (7.2), and it may need more points.
   The tool measures it. More modes cost in proportion up to 10 kHz only.
5. **96 kHz.** A sample lasts half as long there, and the live board does not fit. It runs at 44.1 and 48 kHz; above
   that, live playing uses the simplified board.
6. **A second model to keep right.** Every later change to the board (rim rows, wood morphs, the lid) must reach both
   boards. Both come from one table and one tool, and test 1 compares them each time.

## 13. Alternatives

| Alternative | Why not |
| --- | --- |
| Only the simplified board until faster machines come | Its decays are 47 to 63% off, and its pedal halo is 25 to 39 dB too weak above 2 kHz (4.3). With question 6's data the notes last longer, but the halo stays 16 to 23 dB too weak |
| More segments, or one point per key, instead of a curve | A segment moves as one piece, so the error falls only slowly: 64 segments miss by 1 to 8% in the median, one point per key by 1 to 5%, with four and five and a half times the live board's products |
| Half the error between 5 and 10 kHz (3% misfit, 168 points) | 0.4 µs more per sample with four threads for the board, and too much for three. The tool can still make it |
| Shared points up to 16 kHz | 816,000 products instead of 298,000, for partials that last 0.8 s |
| The modes above 10 kHz on a few single points of the bridge | Below 10 kHz these modes act as springs, and strings half a meter apart would then share one: the coupling between keys is two to three times as far off, at a tenth more products |
| Fewer modes: drop quiet ones | Every mode loads some string, and without it that string's notes ring too long. Modes are cheap once the rows are few |
| Lower precision in the pass | You decided for double on 2026-12-07. The time is arithmetic, not memory, so it would gain less than two times |
| A recorded or convolved board | One-way: the strings would not feel it, so there would be no two-stage decay and no halo |
| The graphics processor | Its round trip is longer than a sample, and the coupling is needed in every sample |

## 14. Questions for you

Questions 1 to 6 were answered on 2026-12-23. The answers come first; each question below keeps its text as asked.

**Your answer (2026-12-23).** On all six, together with three other designs: "and i approve the remaining questions
you had". Before that, on question 6, after listening to the Prelude with both sets of data: "on the prelude, today
then new, the second newer version sounds significantly better to my ears". So everything is approved as recommended,
and with it the ADR and all that it does not ask:

| Q | Answer (2026-12-23) |
| --- | --- |
| 1 | Approved: the live board as an approximation for live playing, inside its fence, with the tests of section 9 as the measure of "good enough" and the text changes of Appendix B. CLAUDE.md's sentence on waking workers changes only when the second group of threads is built, and you will be asked for its exact wording then |
| 2 | Approved: the thick plate, from the full board's own table |
| 3 | Approved: a string may hang on up to four shared points and on its key's local modes. This changes the port contract of ADR-0001 3.4 |
| 4 | Approved: a new project starts with the simplified board. Once the live board has passed section 9, you decide with the measurements whether it becomes the default |
| 5 | Approved: in M3 after P4, steps 3 to 5 only when the strings are fast enough, and M3 complete without them. The table tool (step 1) comes with the full board, whose work has begun. *2026-12-23, with ADR-0017: P4 is not built; steps 3 to 5 follow the strings' blocks* |
| 6 | Approved: both numbers, the plate seven times as stiff in bending at the same weight and a quarter of the strings' own loss. New work uses them from now on; the engine's defaults and references follow in one change of their own |

1. **Add the live board, as an approximation for live playing?** It departs from "accurate model only" (ADR-0003 2.1),
   inside a fence: the full board stays the reference and the offline default, and the simplified board stays as the
   lighter choice. Included are the tests of section 9 as the measure of "good enough". Test 7 sets a fixed bound,
   because ADR-0003's rule, that a new rounding be at least as exact as the old, has no old one here. Included are
   also the text changes of Appendix B, among them CLAUDE.md's sentence on waking workers (a second time per buffer),
   ADR-0003's rule of one free core (with today's plate, or with ADR-0007's four microphones, none is left) and the
   two corrections of section 10. *Choices:* yes; yes, with other limits; no, keep only the simplified board (the
   corrections are needed all the same). *I recommend yes.*
2. **Which plate does the live board use?** *Choices:* the thick one, the full board's own; the thin one, which is
   another instrument, but whose board threads need 11.4 µs instead of 17.6, so that even with ADR-0007's four
   microphones one core could just stay free. *I recommend the thick one:* what you play is then what you render.
   Question 6's plate, which is a thick one, brings part of the same relief.
3. **May a string read its bridge motion from up to four shared points and from its key's local modes?** Today's rule
   hangs each string on one port (ADR-0001 3.4). The new rule contains the old one, and energy still passes without
   loss (3.5). *I recommend yes. Without it there is no live board.*
4. **Which board does a new project start with, for playing?** *Choices:* the simplified one, and once the live board
   has passed section 9 you decide with the measurements, among them one beside other tracks in Live, whether it
   becomes the default; the simplified one for good; the live one from the start. *I recommend the first.* A default
   that takes seven or all eight performance cores would be wrong for a project with other tracks.
5. **When is it built?** *Choices:* in M3 after P4, steps 3 to 5 only when the strings are fast enough (section 11),
   and M3 complete without them; all of it right after P4; after M3. *I recommend the first:* the full board needs
   steps 1 and 2 anyway, and the measurement in between costs nothing.
6. **Which data should the boards and the strings have until ADR-0010 computes a board and ADR-0006 brings the
   strings' law?** Today's placeholders let the notes die too fast, on every board (Appendix D). Two numbers, taken
   from published measurements, make that better. A quarter of the strings' own loss brings a single string near what
   was measured, on every board. A plate seven times as stiff in bending, at the same weight, gives all three boards
   about as many modes below 1 kHz as real ones have. It lengthens the simplified board's notes three to five times.
   On the live and the full board it nearly doubles them below C4 and changes little above. It also takes a quarter of
   the work off the live board's threads. Beside a real concert grand today's notes ring 0.6 to 0.7 times as long over
   their first six seconds, with both numbers 1.1 to 1.4 times. Not everything gains: on the live board A4 and C6 fall
   faster than today, and on the live and the full board partials above 400 Hz ring too long until ADR-0006's law
   comes. You approved today's data (ADR-0002 B18), and every reference render and check value with a board or a
   string in it would be made anew once. This question does not depend on the others. *Choices:* both numbers; only
   the strings'; today's data until the computed ones. *I recommend both.*

## Appendix A: derivations

### A.1 One sample, and why power is preserved

*Notation.* $f\in\mathbb R^{140}$: forces on the points. $u$: their velocities. $e_b = P^{(b)\mathsf T}f$: forces on
band $b$'s points. Mode $n$ of band $b$ receives $\varphi_n = \sum_k \hat g_{kn}e_{b,k}$ and has the velocity $\nu_n$.
The strings' ends move with $v$ and give the forces $F$, so $f = W^{\mathsf T}F$. The local modes of all keys have the
velocities $\ell$ and the weights $L$: string $i$ moves with $v = Wu + L\ell$, and local mode $m$ receives
$\sum_i L_{im}F_i$. $L_{im}$ is zero unless $m$ belongs to string $i$'s key and direction. There, for a broad mode,
$L_{im}^2 = \sum_n g_{in}^2$ over the modes $n$ of its slice. The two give modes hold the two largest eigenvectors of
the *missing give* of the key's strings in that direction: the static give of the full board's modes above 10 kHz and
of its spring, minus what the 14 broad modes give. Each is scaled so that its mode gives way by its eigenvalue; a
negative eigenvalue is left out. The table holds the missing give itself, and the engine makes the modes from it,
because they lie at 0.449 of its own sample rate.

*Power, in every sample.* Let a bar mean the average over a step, as in ADR-0001. $W$, $P$, $\hat g$ and $L$ do not
change within a step, so $\bar v = W\bar u + L\bar\ell$ and $\bar u = \sum_b P^{(b)}\hat g_b\,\bar\nu_b$. Then

$$
F^{\mathsf T}\bar v \;=\; f^{\mathsf T}\bar u + (L^{\mathsf T}F)^{\mathsf T}\bar\ell
\;=\; \sum_n \varphi_n\bar\nu_n + \sum_m (L^{\mathsf T}F)_m\bar\ell_m .
$$

The left side is what the strings give, the right side what the modes receive. Each mode turns $T\varphi_n\bar\nu_n$
into stored energy plus a loss that is never negative (ADR-0001 2.3). So the energy of strings and modes together
changes only by the players' work minus losses. Nothing in this used how good the fit is. For a steady tone the same
identity reads $\operatorname{Re}Y(\omega) = \sum_n a_n(\omega)\,r_nr_n^{\mathsf T}$ with $a_n\ge 0$: a sum of
squares, which has no negative eigenvalue.

*The solve.* Let $u_f$ and $\ell_f$ be the motions without this sample's forces, $M_0$ and
$D = L\,\mathrm{diag}(b_m)L^{\mathsf T}$ the points' and the local modes' answers within the sample ($D$ couples only
the strings of one key), and $F = -(Zv + r)$ the strings' relation, with $Z$ diagonal. Then $F = -(Z'Wu + r')$ with
$Z' = (1+ZD)^{-1}Z$ and $r' = (1+ZD)^{-1}(ZL\ell_f + r)$, one to three equations per key and direction, and
$u = u_f + M_0W^{\mathsf T}F$ gives

$$
u \;=\; u_f - \mathcal T\,W^{\mathsf T}(Z' W u_f + r'),\qquad
\mathcal T = \big(M_0^{-1} + W^{\mathsf T}Z'W\big)^{-1},
$$

ADR-0001 3.4's equation with $W$ in place of the single weights. $\mathcal T$ is symmetric and positive. Per sample it
costs one product of 140 × 140, split by rows among the strings' threads. It changes only when $Z$ does.

### A.2 Blocks

Left alone, a mode goes from $(q,\nu)$ to $A(q,\nu)$ in each step; $A$ is today's update. A force $\varphi$ in step
$k$ adds $\varphi\,b$ to the state at the end of that step and $\varphi\,A^{d}b$ to the state $d$ steps later. Let
$x(k_0)$ be the state at the start of step $k_0$. Summing over modes, the points' velocity at the end of step $k$ is

$$
u(k) = \underbrace{c^{\mathsf T}A^{k-k_0+1}x(k_0)}_{\text{read in the pass}}
 + \sum_{j=k_0}^{k-1} M_{k-j}f(j) + M_0f(k),\qquad
M_d = \sum_b P^{(b)}\hat g_b\,\mathrm{diag}(c_n^{\mathsf T}A_n^{d}b_n)\,\hat g_b^{\mathsf T}P^{(b)\mathsf T},
$$

for any earlier step $k_0$. With blocks of four and one block of look-ahead, $k_0$ is the start of the block before,
so $d$ runs to 7. The $M_d$ depend on the board alone; pedals and tension change $Z$, never $M_d$. In the pass each
mode takes its four forces step by step with the engine's own update, so its state is rounded exactly as today's; only
the reading ahead uses the closed form.

*Checked* (`kernel/exact.cpp`, `kernel/long.cpp`). The closed loop of all 468 string ends and the board, with up to 12
partials for each string and nonlinear stops on a few of them, against the same loop in double-double (32 digits):
over 960 samples (20 ms) nothing was off by more than $8\cdot10^{-15}$ of its peak, and over 3,000 samples (62 ms),
while the real dampers lift, by no more than $5\cdot10^{-13}$, in blocks and sample by sample alike. The error grows
with time: two runs in double precision that round differently were $1.5\cdot10^{-12}$ apart after 0.64 s. ADR-0003's
gate allows a change no larger error than the computation it replaces. The live board replaces nothing, and its two
forms take turns at being the better one, hence the plain bound of 6.1.

### A.3 Work per sample

In multiply-adds: the pass 2 × 298,000; the direct sums on average 5.5 matrices of 140 × 140, 108,000; the solve
20,000; the maps about 14,000; the local modes about 29,000. Together 767,000, against the full board's 8,703,000 in
its tables alone: 9%.

### A.4 The engine's two schedules, and the hammers

ADR-0003 4.3 has two orders for the work of a sample. In **S1**, as built, the threads meet three times a sample
(*joins*): after the strings' free terms, after the solve, and at the sample's end. The live board keeps these three,
as a piano without sub-stepped keys has today. Its board has no phase of its own in the strings' group, because the
solve itself gives the points' motion at the end of the sample. In **S2**, which P4 builds, the live board needs one
point where all threads meet, a *barrier*, when all strings' contributions are in, and three *events*, on which only
those wait who need the result. The prototype works this way.

*Contacts* stay where S2 puts them, on the audio thread after the barrier. A push that enters string $i$ during the
sample moves the end of string $j$ in the same sample through the points and, within a key, through the local modes.
In place of ADR-0001 3.5's term stands the matrix

$$
E^{\mathsf T}\,W\mathcal T W^{\mathsf T}E + DE,\qquad E = (1+ZD)^{-1},
$$

which follows from A.1 by varying $r$ alone. $W$ has four entries per string, so an entry of the first part takes 16
products, and $E$ and $D$ join only the strings of one key and direction. A key whose contact runs in steps finer than
a sample (ADR-0002 6) solves the board again after each of its passes. There only the points of the keys in contact
are needed, and the full product is done once, after the last pass. ADR-0016 would make all this simpler: a hammer's
push then stays inside its own string during the sample.

**Amended 2026-12-23 by ADR-0017 (not built yet).** S2 is not built. The strings' group has one parallel part per
block of 16 samples. In between the audio thread solves the shared points sample by sample, and a hammer stays inside
its own string (ADR-0016).

### A.5 Pedals, notes, microphones, sleep

**The pedal.** A damper's push reaches the bridge within the same sample only through the small rest that the string's
partials leave of it (ADR-0016 2.1). So a damper changes its string's stiffness at the bridge, $Z$, by at most ten
millionths (`kernel/t_damper.cpp`), and the matrix of the solve need not be inverted while dampers move. The last
$\mathcal T$ stays in use, and its result is corrected once a sample. With $h$ for the right-hand side and $\Delta S$
for the change of $W^{\mathsf T}Z'W$ since $\mathcal T$ was made,

$$
x_0 = \mathcal T h,\qquad x = x_0 - \mathcal T\,(\Delta S\,x_0) .
$$

The error is $(\mathcal T\,\Delta S)^2$, the square of a very small change: $3\cdot10^{-15}$ of the motion
(`kernel/t_correct.cpp`). While the pedal moves this costs one more product of 140 × 140 and one more meeting of the
threads per sample, and 7 µs at each control tick (32 samples) for the keys' matrices. A note-on or note-off moves one
key's dampers. Then $\Delta S\,x_0$ is zero except at that key's 8 to 10 points, and the second product takes 1,400
multiply-adds instead of 19,600. When the dampers have come to rest, a new inverse is made at leisure.

- **Changes of tension** (M4) change $Z$ more, by up to a few hundredths. Two corrections serve a change of up to 50
  cents on every string at once, three a semitone, and an inverse at every tick any change; an inverse of 140 × 140
  takes about 60 µs on four threads.
- **Buffers.** The blocks of four sit on the stream's own grid. A host's buffer may end inside one, and the bits don't
  depend on the buffer size.
- **The microphones** are treated like the points: the pass reads their signal ahead from the modes, and each has
  direct sums of its own, 140 numbers for each of the last samples. So they come without delay, whatever the buffer.
  Each broad local mode has a weight of its own at each microphone, fitted so that a push at the key's strings is as
  loud in every slice as on the full board, on average over the slice; the give modes are silent. Two microphones cost
  about 2% more work (estimate, not in the timings). With ADR-0007 the board's modes drive no microphones at all. The
  board's threads then compute that ADR's filters, which take the strings' forces and hold the full board, whichever
  board the strings stand on. Then the errors of 4.3 are only what the changed decays leave of them.
- **Forces from outside the strings.** One that presses on the bridge acts on the points, like a string's. One that
  presses on the board elsewhere, such as the case's knock, goes into the modes in the pass and reaches the points and
  the microphones through direct sums of its own, 140 numbers for each of the last samples. Without them it would be
  felt five to eight samples late.
- **Energy audits.** An audited sample is booked in the pass, per band and sample, one block later.
- **Sleep.** When every string sleeps and the board is quiet, both groups park.

## Appendix B: the sentences that change

Line numbers are those of `main` at 38d15c4. In the ADRs the old sentences stay, and the new text is added beside them
as a dated note, as earlier amendments were.

All of this was put into the documents on 2026-12-23, except two things:

- *CLAUDE.md's sentence on waking workers, and its copy in DESIGN.md (line 731), stay as they are.* They only have to
  change when the second group of threads is built. You will be asked for the exact wording then.
  **Done on 2026-12-26:** you approved the wording, and both lines have it: "one worker wake per block on the audio
  thread for each group of workers (a second group only with the live board, ADR-0012)".
- *The corrections of the full board's spring* (DESIGN.md line 71, ADR-0004 3.3, ADR-0005 5.4 and risk 12) come with
  the full board's own work, on its branch.

### B.1 DESIGN.md and CLAUDE.md

| Line | Today | New text |
| --- | --- | --- |
| 228 | "Per sample the host system has two rows per string (468 for 234 strings, plus rim rows at M10)." | "Per sample the host system of the full board has two rows per string (468 for 234 strings, plus rim rows at M10); that of the live board (ADR-0012) has one per shared point, about 140, and each string reads its port's motion from at most four of them and from its key's local modes." |
| 229, after "loss factor 0.01-0.03." | (none) | add, with question 6: "Until those tables come, the stand-in's plate takes seven times these stiffnesses at the same weight, because a plain rectangle with smeared ribs has too many modes and gives way too easily at the bridge (ADR-0012, question 6)." |
| 230, last sentence | "Until the full board runs in real time, the plugin keeps the simplified board (16 bridge segments, high-band elements and feedback delay network) for live playing; offline renders use the full board by default (ADR-0004, amended 2026-12-22)." | "The full board is the reference, and offline renders use it by default. For live playing the plugin has two lighter boards, and the player chooses (ADR-0012): the live board, which keeps the full board's modes up to 10 kHz and carries the bridge's motion by about 140 shared points, with a few broad modes per key above, an approximation made for live playing, used offline only when asked for by name; and the simplified board (16 bridge segments, high-band elements and feedback delay network), for machines with fewer than eight performance cores and for projects that need their cores for other tracks. New projects start with the simplified board." |
| 547 | "... one wake of parked workers per block on the audio thread, from one reviewed function ..." | "... one wake of parked workers per block on the audio thread for each group of workers (a second group only with the live board, ADR-0012), from one reviewed function ..." |
| 570, T5 | "... at most one wake per block on the audio thread ..." | "... at most one wake per block and group of workers on the audio thread ..." |
| 731, and the same line in CLAUDE.md: later, see above | "... except the one per-block worker wake on the audio thread ..." | "... except one worker wake per block on the audio thread for each group of workers ..." |
| 552, at the end of the first sentence's paragraph | "... and the output is bit-identical for any thread count, one included (ADR-0003)." | add: "On the live board the sums over strings run in eight groups fixed by the plan, added in one order, and a second group of threads advances the board's modes in blocks of four samples, one block ahead; the forces of the samples in between reach the shared points directly, so no coupling is delayed (ADR-0012)." |
| after 587 | (none) | "T23 \| Live board \| against the full board on the same table: the decay, pitch, two-stage decay, level, halo and attack limits of ADR-0012 section 9; its blocks over one second within 1e-11 of a double-double reference (contact forces 1e-9); T3 and T21 on its scenes" |
| 598, M3 | "... the parallel cluster step, the SIMD layer (scalar and NEON), ..." | "... the parallel cluster step, the live board (ADR-0012), the SIMD layer (scalar and NEON), ..."; its definition of done stays as it is (question 5) |
| 71, with the full board's work | "Synthetic, non-modal elements (the port springs; ADR-0002's high-band elements while they remain) ... use the bilinear design without pole matching instead" | "... (ADR-0002's high-band elements while they remain) ..."; and after that sentence: "The port springs are carried by modes just below 0.45 of the sample rate that fall by 60 dB in 10 ms, because a bilinear spring would ring at half the sample rate (ADR-0012)." |

Four more lines had been out of date since ADR-0004 and were corrected in the same edit: 163 ("the 16-segment bridge
(Piano) is the design case": "the simplified board's 16 segments are the design case"), 191 ("coupled to one
soundboard through 16 bridge segments": "coupled to one soundboard through its bridge"), 203 ("its own bridge degree
of freedom on each segment": "its own port at the string's landing point") and 660 ("16-segment reduction": "the
parallel engine (ADR-0003); the live board's shared points (ADR-0012)").

### B.2 ADR-0003

What the live board asks of the parallel engine, in the numbering of ADR-0003 section 15: host rows as a quantity of
the plan (requirement 2: 140 instead of 32); work items that span rows (3: a string reads four); a kind of job that
runs one block ahead in a second pool, with a wake of its own (6 and 12, new); memory per group (7: 2.4 MB of weights
and 1.1 MB of direct matrices for the board's group, 0.2 MB for the solver on the strings' side, each well inside its
cluster's 16 MB cache); audits booked late (9). The sentences:

| Place | Today | Note to add |
| --- | --- | --- |
| 1.1, 226-230 | "No approximation and no change of physics: ..." | "One exception, made for live playing: ADR-0012's live board, which you approved as an approximation of the full board." |
| 1.1, 237 | "Nothing is simplified upfront." | "The live board of ADR-0012 is an addition for live playing. The full board stays the reference and is built all the same." |
| 2.1, 419 | "and the multi-sample forms of 4.10 are worse" | "The live board's blocks (ADR-0012 6.1) are a multi-sample form of its own. They change rounding only, and are held over one second to $10^{-11}$ of each quantity's peak (contact forces $10^{-9}$) against double-double instead of the gate's comparison, because there is no older computation to compare with." |
| 2.1, 546-555, "Excluded" | "... fast-math, truncated or reduced-order models." | "Except ADR-0012's live board: a reduced-order form of the full board, made for live playing, offline only when asked for by name, and never a test's reference. Its look-ahead is not a lag: every force acts in its own sample." |
| 2.2, table | $R_{0,H,h}$ and the board's effort: "the row's strings in string order" | "Live board: eight groups of strings fixed by the plan, each group's strings in string order, the groups in group order; the pass's pieces in piece order." |
| 4.1, 1142 | "String $s$ hangs on host row $h(s)$ with weight $w_s$" | "Live board: on up to four rows with weights $W_{sj}$ and on its key's local modes; $Z_H$ becomes the matrix $W^{\mathsf T}Z'W$ (ADR-0012 A.1)." |
| 4.2, 1168 | "The unit is the row ... owned whole by one participant" | "Live board: the units are the groups of strings and strips of rows." |
| 4.3, at its end | (none) | "Live board: ADR-0012 6.2 and A.4. Three joins under S1, one barrier and three events under S2, and a second group of participants that runs the board one block ahead." |
| 4.10, 1648 and 1665-1667 | "Multi-sample forms (not now)"; "Both are Level 1 at best and cost more work than the synchronizations they save" | "That holds for the strings. For the live board a block form pays, for another reason: the board's tables are read once in four samples, and its work moves to other cores (ADR-0012 6.1)." |
| 5.3, 2029 | "the audio thread wakes parked workers at most once per block" | "Once per group of workers: with the live board a second time, for the board's group, one or two samples after the first (ADR-0012 6.2, 7.1)." |
| 5.5, 2078 | "Caps: at most the cores of one performance cluster ... at least one performance core left to the host" | "Per group: the live board has two, each on a core cluster of its own. With three threads for the board one core of the chip stays free; with four, which today's plate and ADR-0007's four microphones need, none." |
| 5.5, 2092 | "More than one cluster only where a quiet machine shows that a larger scene ... gains from it ... Not in M3's defaults." | "The live board is such a scene (ADR-0012 7.1): on one cluster it does not fit into a sample, on two it does. It is never chosen without the player's setting." |
| 5.7, 2212-2214; 8, 2719-2723; 9.1, 2783 | "... is not simplified: it renders offline"; "never a reason to simplify the model"; "Nothing in the model is simplified to fit." | "The live board of ADR-0012 is your exception, beside the full model and not instead of it. An offline bounce gives a live run's bits when it is set to 'as played'." |
| 15.3, requirement 12, 4220 | "Kept possible: more than one cluster by default" | "ADR-0012's live board uses two." |
| 12, 3120, 3132, 3140 | the rows on a one-block lag, on 5-8 threads across both clusters and on multi-sample closed forms | "Rejected for the strings' step. ADR-0012's board group is not a lag, meets the strings twice a sample instead of three times, and saves reads of the board's tables." |

### B.3 ADR-0004

| Place | Today | Note to add |
| --- | --- | --- |
| 1.1, 200; 2, 422-425 | "Nothing is simplified upfront."; "The accurate model is not simplified to fit" | "ADR-0012 adds an approximation beside it, made for live playing." |
| 1.2, 269-276 | "... it stays in the plugin for live playing"; "With per-string ports the piano does not run in real time ..." | "ADR-0012 adds the live board, which is meant to; its test 9 decides." |
| 3.3, 704, with the full board's work | "its instantaneous part, $(2/T)C_\text{res}$, joins $Y_H$ at plan time" | "Correction, for as long as the spring is stepped by the trapezoidal rule: $(4/T)C_\text{res}$. By that rule a force $f$ in one step gives a spring the mean velocity $(2/T)C(f-s)$, with $s$ its force before the step. Twice the mean velocity is the sum of the velocities at the step's start and end, so the end velocity takes $(4/T)C$ of the force. $Y_H$ gives the flows at the step's end (ADR-0001 3.4), so this value belongs there. With the other one the lossless spring would act as a damper." |
| 3.3, 706-708, with the full board's work | "It is lossless and passive ..., its energy ... joins the board's." | "And it hardly comes to rest: the string's end and the board are two masses with this spring between them, and by the trapezoidal rule they swing on it just below half the sample rate for seconds to hours (ADR-0012 3.6). About 300 modes just below 0.45 fs are to carry it instead, one for each of its directions, with the spring's give and a decay time of 10 ms: passive like every mode, and below 10 kHz within 0.004 cent and 1% in decay time of the ideal spring for every partial." |
| 4.6, 1669-1675 | "This ADR therefore proposes no lighter port model for real time." | "ADR-0012 has one, on your question of 2026-12-22: the same modes and landing points, with the bridge's motion carried by shared points." |
| 5.3, 1885-1888 | "... then the Level-1 forms one at a time ..." | "The live board's block form is ADR-0012's, with its own bound." |
| 6.10, 2453-2458 | "No exact gain" | "An inexact one: ADR-0012." |
| 10, risk 5, 2708 | "Per-string ports do not run in real time on the M2 Pro at 48 kHz yet" | "Nor will they on this machine, by arithmetic alone (ADR-0012 7.3). The live board is meant to; ADR-0012's test 9 decides." |
| 11, 2807 | "A lighter port model in real time, per-string ports offline ... Amended 2026-12-22: until then the plugin plays live on the simplified board" | "Taken up by ADR-0012, with your approval, for live playing; offline only when asked for by name." |
| 11, 2815 | "... truncating the weights' rank"; "Approximations" | "Excluded for the full board. The live board does something close to it (ADR-0012)." |
| 12, Q6, 3138-3143 | "It stays in the plugin as the board for live playing, until the full board or another board you approve runs live." | "ADR-0012's live board is that other board. The simplified board stays as the lighter choice; removing it later is still a new question." |

### B.4 ADR-0001 and ADR-0005

| Place | Today | Note to add |
| --- | --- | --- |
| ADR-0001 3.4, 463-466 | "String $s$ hangs on host port $h(s)$ with weight $w_s$: $v_{b,s} = w_s f_{h(s)}$ at all times" | "On the live board a string hangs on up to four ports and on its key's local modes: $v_{b,s} = \sum_j W_{sj} f_j + (L\ell)_s$, and port $j$ receives $-\sum_s W_{sj}\bar R_s$ (ADR-0012 A.1). The invariant and the solve keep their form with $W$ in place of $w$." |
| ADR-0001 3.4, 507-509 | "they cancel exactly, so the attachment is lossless by construction" | "With several ports they cancel to rounding." |
| ADR-0005 4.3 | the spring of every board table | "On the live board its share above 10 kHz is carried by the give modes (ADR-0012 3.3)." |
| ADR-0005 5.4, 1281, with the full board's work | "its instantaneous part $(2/T)C$ joins $Y_H$ at plan time" | "Corrected in ADR-0004 3.3: $(4/T)C$, and modes with a little loss in place of the spring." |
| ADR-0005 9, risk 12, 1978, with the full board's work | "**The trapezoidal spring's pole at $z = -1$.** Nyquist content in the solved efforts can drive it resonantly; this belongs to ADR-0004 6.9's implementation" | "It does ring (ADR-0012 3.6). Modes with a little loss take the spring's place, and the risk is gone." |

## Appendix C: evidence, and the study's claims

`artifacts/adr0012/INDEX.md` lists every script with its output, and `artifacts/adr0012/review/` what independent
checks of this design found. The claims of the study of 2026-12-22 that this ADR rests on were computed again with new
code (`form/f0_study_claims.py`). They hold, with four differences. The study's shared points needed 129,000 products
on the thin plate and stopped at 8 kHz; the form here goes to 10 kHz with 163,000. The study's blocks were 8 to 16
samples long; blocks of 4 are enough, because the pass runs ahead on cores of its own. The strings on four threads
take 14.3 µs, not 25.4. And the accurate form, which the study did not time, is timed in section 7.

## Appendix D: the data behind the boards and the strings

This is question 6. It concerns all three boards, not only the live one.

**What was measured on real pianos.** Five kinds of numbers can be read.

- *One string alone.* The fundamental of a single string of E♭4 fell at first by about 8 dB a second, then by less
  than a quarter of that ([Weinreich, KTH lecture](https://www.speech.kth.se/music/5_lectures/weinreic/motion.html)).
  The first part is the up-down motion, the second the sideways one. A string of 28 cm between two fixed ends, without
  a piano, lost 3.7 dB a second in its first partial at 810 Hz, its supports' share included
  ([Ege and Chaigne 2007](https://arxiv.org/abs/1101.4511)).
- *Whole notes.* On a small upright the sound fell by 20 dB in 3.8 s (C3), 3.4 (D3), 1.7 (C4), 3.3 (D4), 3.5 (F♯4),
  0.7 (G4) and 2.3 (A4): 2.7 s on average, with large differences between neighbors
  ([Wogram, KTH lecture](https://www.speech.kth.se/music/5_lectures/wogram/decay.html)).
- *Two pianos, note by note.* Cheng, Dixon and Mauch
  ([2015](https://webspace.eecs.qmul.ac.uk/s.e.dixon/pub/2015/ChengDixonMauch-ICASSP2015-Decay.pdf)) measured how fast
  1,511 partials of all 88 notes of a recorded piano fall between 0.2 and 2.2 s after the strike. Lehtonen and others
  ([2007](https://aaltodoc.aalto.fi/server/api/core/bitstreams/45796fb4-439f-4994-9353-c554f63d304c/content)) laid a
  straight line through the first six seconds of five notes of a Yamaha concert grand. The second table below puts our
  boards through both procedures.
- *The bridge's impedance*, the inverse of its mobility: about 1,000 kg/s on average between 100 Hz and 1 kHz
  (Wogram); 1,000 to 2,000 at the bridge near a rib (Giordano, who found 600 to 700 on the panel between the ribs,
  away from the bridge); 800 computed for another upright (Ege and Boutillon). All as reviewed in
  [Ege and Boutillon 2012](https://ar5iv.arxiv.org/html/1210.5688) and
  [their second paper](https://ar5iv.arxiv.org/html/1210.5109). All of these are uprights. A concert grand's bridge is
  harder to move: Conklin's curves at E2 and C6, drawn again in the first of the two papers, lie on average at 2,500
  to 3,600 kg/s between 200 Hz and 1 kHz (read off the figures).
- *How many modes a board has.* That upright's board has 0.05 to 0.06 per hertz below 1 kHz. Concert grands have more:
  0.07 to 0.08 computed for a Steinway D ([Boutillon and others 2012](https://arxiv.org/abs/1210.3948)), 0.1 counted
  up to 350 Hz on a Fazioli F278, its board glued into the rim but without strings
  ([Corradi and others 2017](https://miccoli.faculty.polimi.it/preprints/soundboard-20160727.pdf)). The Fazioli's
  modes 1, 2, 3 and 8 lie at 43, 46, 61 and 104 Hz, those of another concert grand's bare board at 49, 67, 89 and 184
  Hz ([Conklin, KTH lecture](https://www.speech.kth.se/music/5_lectures/conklin/howdoes.html)).

**What our boards do** (`data/stiffer.py`, `data/full_stiff.py`; the full board today with its two bounds for the
glue, with the new plate with the first; notes struck at velocity 75, computed partial by partial):

| | Impedance at the bridge, G2 to B4, 100 Hz to 1 kHz | Modes per hertz below 1 kHz; the eighth mode | One string, C3 to B4, median: up-down, sideways | Whole notes, time to fall by 20 dB, median of the octaves from C2, C3, C4 and C5 |
| --- | --- | --- | --- | --- |
| **Measured** | about 1,000 kg/s on uprights, 2,500 to 3,600 on a concert grand | 0.05 to 0.06 on an upright, 0.07 to 0.1 on concert grands; 104 and 184 Hz | 8 dB/s, under 2 (E♭4 only) | C3 and D3 3.8 and 3.4 s; C4 to A4 0.7 to 3.5 s, on average 2.3 |
| Simplified board, today | 410 | 0.16; 76 Hz | 16, 6.7 | 0.6, 0.6, 0.3, 0.1 s |
| ... with the strings' number only | the same | the same | 13, 3.1 | 0.8, 0.6, 0.4, 0.1 s |
| ... with both numbers | 1,010 | 0.061; 183 Hz | 5.1, 1.4 | 4.1, 1.6, 1.0, 0.5 s |
| Full and live board, today | 780 to 1,180 | 0.16; 78 to 86 Hz | 11 to 13, 5.5 | 1.3 to 2.2, 0.8 to 1.3, 0.6, 0.3 to 0.4 s |
| ... with the strings' number only | the same | the same | 7.3 to 8.8, 2.1 to 2.2 | 2.2 to 4.1, 1.2 to 1.7, 0.7, 0.3 to 0.5 s |
| ... with both numbers | 1,210 | 0.064; 177 Hz | 7.2, 1.3 | 4.6, 2.0, 0.8, 0.4 s |
| ADR-0010's first computed grand, with the strings' number | 1,870 | 0.075; 184 Hz | 3.4, 1.3 | 5.2, 3.0, 0.7, 1.1 s |

Single notes scatter widely around these medians: the middle 80% of those from C3 to B4 by a factor of 3 to 11, the
seven measured ones by a factor of 5. The quick calculation of the notes agrees with the engine's own renders within 5
dB over the first second from C2 to C6. Where a curve is flat its times can come out too long, by up to 78%
(`data/validate.py`).

**Note of 2026-12-24:** the grand of the last row was drawn after photographs. ADR-0010 replaced it by one with
published sizes; its numbers stand there, in section 6.

Beside the two pianos that were measured note by note (`data/decays88.py`, `data/lehtonen.py`; 1 means like the real
piano):

| | First two seconds: how fast the partials below 1.6 kHz fall | First six seconds: how long whole notes ring; how long their first partials |
| --- | --- | --- |
| Simplified board, today | 1.5 | 0.58; 0.74 |
| ... with both numbers | 0.91 | 1.06; 1.37 |
| Full board, today | 0.94 | 0.59; 0.68 |
| ... with both numbers | 0.60 | 1.15; 1.27 |
| ... with the new plate and the strings' law of ADR-0006 | 0.86 | 1.11; 1.28 |

Today a note is gone after 0.6 to 0.7 of the time it should take, on both boards. With the two numbers it takes 1.1 to
1.4 times as long as it should, which is nearer. On the simplified board the first two seconds come right as well. On
the full board, and so on the live one, the partials then fall too slowly in these two seconds, above all from 400 Hz
on. A real string loses clearly more the higher the partial, which today's formula hardly knows and ADR-0006's law
does. The ratios are good to about 20%: the engine's own sound files fall 1.1 to 1.2 times as fast as this quick
calculation says (`data/decays88_wav.py`).

So the two numbers do different things. The strings' number brings one string near what was measured, on every board.
The plate brings the impedance and the number of modes near those of real boards, and with them the length of the
simplified board's notes. On the live and the full board it lengthens the notes below C4 and changes little above. Not
every note gains. In the engine's renders with both numbers A4 falls by 20 dB in 0.30 s on the live board, where it
takes 0.62 today, and C6 in 0.16 instead of 0.27; C3, C4 and E♭4 take two to four times as long as today.

The board also pulls the loud part of a note off pitch. On the simplified board 90 of 100 keys lie within 28 cents
today and within 13 with both numbers, on the full board within 14 and 8 (`data/pitch.py`).

**Where the difference comes from.** Three things:

1. *The plate has too many modes.* Our placeholder is a rectangle of 2.1 by 1.45 m with weak ribs. A grand's board
   fills about two thirds of that, and its ribs make it some 90 times as stiff across the grain as the bare panel,
   where our data say 10. So ours has one and a half to three times as many modes per hertz as real boards, and every
   partial finds one that takes its energy. On a real board many partials of the lower notes fall between two modes,
   where the bridge hardly moves, and those notes sing.
2. *The simplified board has no bridge.* It lets the strings press on the bare plate. The bar of maple makes the full
   board two to three times harder to move at the same place (ADR-0004 4.6).
3. *The strings lose too much by themselves.* The table gives a string of E♭4 an own loss of 4.8 dB a second (its
   constant $b_1$). Air friction takes 0.7 (Stokes' solution for a thin cylinder, `data/own_loss.py`), and Weinreich's
   slow stage, which holds everything a string loses sideways, is under 2. The physics roadmap (its 5.1) came to the
   same from the loss mechanisms in the literature: alone, C4's fundamental should last 31 to 83 s, where the table
   gives 14. The placeholders look like values fitted to whole piano tones, which contain the board's share already;
   here the board takes its share once more.

**The correction**, two numbers until better data come:

- **The plate seven times as stiff in bending**, at the same weight (its three moduli; the panel's give in shear
  stays). This one number makes up for the weak ribs and the large rectangle together. It brings the impedance and the
  number of modes to what was measured on uprights, and the first modes near Conklin's: on the simplified board modes
  1, 2, 3 and 8 then lie at 43, 62, 88 and 183 Hz. A concert grand has more modes and yet a bridge that is harder to
  move; no single factor gives both, and ADR-0010's computed board comes closer. The simplified board keeps its form,
  with 81 modes up to 1.5 kHz instead of 227. That fits an upright's density, a concert grand would have 110 to 150,
  and ADR-0002's B18 asked for 200 to 300. The table of the full and the live board is made anew with it.
- **The strings' $b_1$ a quarter**: 1.2 dB a second for E♭4, between the air's share and Weinreich's limit, and 54 s
  for C4's fundamental. The measurements leave room between a quarter and a half: Weinreich's string and the first 20
  dB of a note ask for a quarter or less, the string without a piano and the Yamaha's tails for something between the
  two (`data/strings_number.py`). With a half, notes would be 5 to 35% shorter. I take the quarter because ADR-0006's
  law, which comes from the wire itself and is proposed for M4, gives C4's fundamental almost the same, 60 s. For the
  wound strings of the bass I found no measurement without the piano, so there the quarter is a guess. On the full
  board C2 then rings 1.2 to 1.6 times as long as the Yamaha's, and with ADR-0006's law 1.3 to 1.8 times. Only that
  law will also mend the bass's highest partials, which ring too long today.

*What stays wrong.* In the octave from C4 whole notes still fall two to three times as fast as on Wogram's upright.
The measurements do not fit each other there either: three strings that start together fall three times as fast as
one, so Weinreich's 8 dB a second would make 24 for the note, and Wogram's five notes fell by about 9. And by
ADR-0010's computation a board with real ribs has more modes above 2 kHz than the corrected plate, because its panel
moves between them. Both are ADR-0010's matter. The partials above 400 Hz that ring too long on the live and the full
board are ADR-0006's.

**What the answer changes.** A dated note at ADR-0002's row B18 and at the strings' table; the defaults, which stand
in four places (the plate's in the core, in its Python reference and in the scene files' schema, the strings' in
`piano_tables.cpp`); every reference render and check value with a board or a string in it, made anew once. The delay
network that stands for the simplified board above 1.5 kHz gets a least length: with a third of the modes its 32 lines
would be too short to differ from each other at 44.1 kHz. The through-thickness shear of the thick plate's table is a
number of its own and does not change. ADR-0004's counts change: the full board has 7,835 modes instead of 9,298. Its
decay times and levels are made anew with its table; what it decided does not hang on them. The live board gets 1,884
modes below 10 kHz instead of 2,735, on 130 points instead of 140, and passes the tests of section 9 (4.4). In
DESIGN.md's test T9 the held C3, which must ring no more than 40 dB below the struck C4, would ring 7 dB below it on
the simplified board instead of 3 (`data/t9.py`). Notes get up to 9 dB louder in their first tenth of a second, which
the output gain can take back. ADR-0010 replaces the plate, and ADR-0006 the strings' number.

**To listen:**

- `artifacts/m3/piano/adr0012/passage_today.wav` and `passage_proposed.wav`: the first eleven bars of Bach's Prelude
  in C (BWV 846), with pedal, on the whole piano as it is assembled today, with its simplified board. Both are brought
  to the same loudness; by themselves the corrected data are 6 dB louder.
- `artifacts/adr0012/renders/listen/data/`: C3, C4, E♭4, A4 and C6 on the simplified and the live board, and a chord
  on the simplified one, each first with today's data and then with the corrected ones.
