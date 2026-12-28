# ADR-0014: Parameters, live changes and modulation

- Status: accepted on 2026-12-23, the day it was proposed, with all three questions as recommended (section 11).
  Built in M4.
- Decides: what a parameter is and how an instrument declares its own; what may change while notes ring, how, and
  what it costs; how a bigger change is prepared in the background and swapped in; the modulation matrix; host
  parameters, presets and MPE; and what keeps the output the same to the last bit through all of it. The piano gets
  it in M4; drums and winds build on the same rules.
- Builds on: DESIGN.md ("Engine architecture", "Control", T10), ADR-0002 (3.7, B24 to B28, decision 9(b)), ADR-0003
  (4.8, 5.2, section 15), ADR-0004 (6.8, 6.10), ADR-0013 (6) and ADR-0016, both accepted on the same day (2.2).
- Evidence: `artifacts/adr0014/` (gitignored), listed in its `INDEX.md`; `adr0013/` where it says so. Files named
  below lie in its `out/`. Every number comes from a script or program there, from the ADR named beside it, or is
  marked as an estimate.
- Machine: M2 Pro at 48 kHz. "The simplified board" is today's 16 bridge segments (32 rows). "The full board" has
  every string on its own point of the bridge (468 rows) and some 9300 modes (ADR-0004); what section 4 tried on it
  ran with that ADR's tables for the thin plate, 3500 modes. ADR-0012 adds a board between the two for live playing,
  "the live board" (140 rows, and all eight fast cores). What is said here of plans holds for it as well; 4.3 says
  how it takes the strings over.

## 1. In one page

**What you can do with it.**

- **Turn anything while you play.** Tension, stiffness, tuning, losses, dampers, strike position, felt, levels: by a
  knob, by the host's automation, by MIDI, by an LFO, an envelope, a loud sidechain, by how hard you hit a key. For
  the whole piano, for a register, for one key or one string. Nothing clicks.
- **Change the instrument while it sounds.** Another board, another wood, other strings, one more drum: the new
  version is built in the background and takes over while the strings that stay ring on. A string that is exchanged
  falls silent, and the new one waits for its next blow. A microphone and the lid fade over to their new state
  (ADR-0007).
- **Get the same sound again.** The same notes and controllers give the same samples to the last bit, whatever buffer
  size the host uses and however many threads run. (The host's own automation curves reach a plug-in once per buffer,
  so for those the buffer size does matter; section 7.)

**The idea.** The dear part of the piano is the matrix that ties all strings to the bridge and the board. On the full
board, making it anew takes more than a second, and even a pedal movement costs 15 milliseconds at every tick of
0.67, 22 times what there is time for. So this ADR sets one rule:

> **The plan owns the matrices. While a plan runs, no matrix changes.** A control tick changes levels,
> the pitch and decay of modes, and numbers that live inside one string. Everything else is a new plan.

Two other decisions make the rule possible. By ADR-0013 a string can change its pitch and its decay while the
bridge's matrix stays. By ADR-0016 hammers and dampers act inside their own string first, and so do not touch that
matrix at all.

**What it costs.**

| | Before | With this ADR |
| --- | --- | --- |
| The bridge's share of a pedal movement, full board | 14.7 ms per tick (ADR-0004 6.10) | nothing |
| New pitch for all 88 keys, full board | a new matrix, 141 ms | a good half of one core while it moves |
| All of it at once: every string, every loss of the board, 64 modulation routes, 256 smoothers, every damper | — | about 60% of one core, shared by the threads; 85% with the full board's 9300 modes |
| Taking over a new plan | — | 12 µs, once; if the board is another one, two boards for a fifth of a second (4.3) |

**What I ask you** (section 11; answered on 2026-12-23, each as recommended):

1. Is the rule right, with what it moves out of live control: the pitch and the shapes of the board's modes, the
   lengths and gauges of strings change by a new plan or a prepared version, a moment later?
2. When something gets heavier while it rings, may it keep its place and its momentum (4.6)?
3. Is the text for DESIGN.md (section 10) right?

## 2. Six kinds of change

A *parameter* is a number that you, the host or a modulation may move. What a change costs, and when it is heard,
depends on what it touches. There are six kinds.

| Kind | Examples | What moves | When it acts |
| --- | --- | --- | --- |
| **Level** | output, mic mix, case noise, a drive's level, where a drive pushes | one factor per sample, or per mode | every sample |
| **Modes** | tuning, bend, tension, stiffness, string losses, the board's losses; pitch and loss of a head's modes | the numbers of the modes, on straight lines (2.1) | from the next tick on |
| **Inside one string** | dampers, pedal, a finger or a mute, a preparation | numbers of that string's own ports | at the next tick; a key's own damper lifts at the note's sample |
| **At the strike** | strike position, felt hardness, una corda, touch | the hammer's port and law on that key | at the key's next strike, read at the note's own sample |
| **A mic's table** | a microphone's kind, pattern, aim and place; the lid, as the mics hear it (ADR-0007) | the filters of that mic; no string and no mode | made in the background, faded in from a tick that the request fixes |
| **Plan** | another board, a material, lengths, gauges, objects added or removed, the sample rate | matrices, tables, the layout | when the new plan or a prepared version lands |

DESIGN.md has three tiers: A is the first kind, B the next three, C the last two. The tiers stay; what is new is that
tier B now has a hard edge. A parameter whose change would move a matrix is not in tier B, however small the change.

**Amended 2026-12-28 by ADR-0021.** On the full soundboard played live the strings' tuning is part of a matrix. So
there the kind *Modes* does not hold for the strings: a new tuning takes seconds, and a bend of ringing notes does not
work (ADR-0021, section 8).

**What this moves.** DESIGN.md promises some things live that touch a matrix or a table:

| Promised live | Here |
| --- | --- |
| material morph | *prepared versions* of the board, each with its matrix and its mic weights ready. Going from one to the next takes a fifth of a second, not a build; a knob that turns slowly runs through them one after the other (4.6) |
| the lid, a mic that moves | their tables are computed in the background and faded in; no matrix knows of them (ADR-0007). Once the air under the lid acts on the board (ADR-0008), its positions are prepared versions of the board as well |
| the kit's air, the vibraphone's discs, a wind's fingerings | the first is a level; the other two are for M7's and M9's ADRs, as prepared versions or as small matrices of their own |

A preparation stays live everywhere, its place and its mass. It sits inside its string. Close to the bridge its force
is solved together with the bridge, as one more unknown, and the matrix stands still there too (ADR-0016, section 6).

On ADR-0012's live board the losses of the board are part of its tables too, because it computes a few samples ahead.
There they come with prepared versions, like the material (4.6).

The board's pitch is in the first line for a second reason. What a mic hears of a mode depends on the mode's pitch:
for a mode of the board moved by 100 cents, with the old weights, the level at the mic is wrong by 0.4 dB below 250
Hz, but by 4 dB from 1 to 4 kHz and by 8 above (`../review1/e9_mics.txt`, medians).

### 2.1 Modes that move while their matrix stands still

Two rules, one for each side of the bridge.

*A string's modes* keep their mass, and the mass at the string's end gives way (ADR-0013 6.2). The strings push the
bridge by their inertia, so this is the side on which nothing may go wrong with it. Every plan gives each string's
end some mass in reserve, enough for an octave more of tension. More stiffness and more losses draw on the same
reserve: an octave up is too much for 64 of the 88 keys if the stiffness has doubled as well, and for 27 if the
losses are ten times as large (`../review2/d2_losses_mass.txt`). So the limit is not a number of cents. It is the
mass that is left, and every tick looks at it, for all knobs together. When a string has used half of its reserve,
the engine asks for a new plan. Should one run out before that plan lands, the movement that asks too much stops, for
all strings that it moves: one key's bend stops that key, a knob for the whole piano stops all keys, in tune with
each other. What gives mass back still goes through. When the plan has landed, the strings set off anew from where
they stand, with the knob's own smoothing (3.2). To jump the rest of the way in one tick would click
(`../review3/m4_goon.txt`).

*The modes of a head, of any body that others push on* keep the number that says how far a force moves them, and
their mass gives way. The matrix is made of these numbers, so it stands still too. It is also the right physics: with
the port weights of ADR-0005 what a force does to a mode does not depend on the mode's pitch, and a blow after the
move sounds as if the mode had been made for its new pitch. Only a mode that rings on while it moves strays a little
in level: for 100 cents by 0.01 dB at 4 kHz, 0.05 at 8 and 0.4 at 16 (`body_modes.txt`). A mode that would pass 0.45
of the sample rate is held there, as a string's are. Where only losses move, as on the board, next to nothing has to
give way.

### 2.2 What the rule rests on

It rests on two ADRs that were accepted together with this one. By ADR-0013 a retune keeps the bridge's matrix;
without that, every retune would be a new plan. By ADR-0016 dampers and hammers act inside their string. Without that
a damper would still act on the matrix a little, by some millionths, which the mass at the string's end could take up
as it takes up a retune's change. But on the lever of section 4.3 every hammer that touches a string would have to be
solved together with the bridge, in rounds of its own.

## 3. The control tick

### 3.1 Time

A tick comes every 32 samples of the engine's own count, 0.67 ms at 48 kHz (ADR-0002 B24). Events act at their own
sample; a tick sees everything up to and including it. At a tick the engine

1. reads the sources of modulation, in a fixed order (section 5);
2. adds up the routes, in the order of their index;
3. gives each parameter its value: base plus modulation, held within its range, smoothed;
4. gives each string, head and board its targets: pitch, decay, damper;
5. computes the numbers of the modes that move, for the tick to come, and what mass they leave at each string's end
   (2.1). The strings' owners do this, each for its own strings; on the audio thread alone if only a few move. The
   lines start when all strings that share a movement have passed.

Between ticks, levels and the modes' numbers run in straight lines to the values of step 3 and 5. So a change begins
to act at the tick after it, at most 0.67 ms later, and is complete one tick on.

### 3.2 Smoothing

A knob moves in steps. A parameter follows it with a one-pole smoother: the distance to the goal shrinks by the
factor $e^{-t/\tau}$. The engine evaluates that formula at ticks from the moment of the last change, rather than
sample by sample, so the result does not depend on where blocks begin. The straight lines between ticks stray from
the exponential by at most $(T_\text{tick}/\tau)^2/8$ of the step: 0.06% at $\tau = 10$ ms. Each parameter names its
$\tau$, 0 for switches and for what is read at the strike.

### 3.3 What a tick costs

One core, all 88 keys (`tick_cost.txt`, `adr0013/out/t6_cost.txt`, `../review3/live_cost.txt`):

| Work | Time | Share of a tick |
| --- | --- | --- |
| New pitch and decay of all 18,300 string modes, the matrices of those that sub-step, what hammers and dampers see | 99 µs | 15% |
| New decay of all 9300 modes of the full board | 18 µs | 3% |
| Every damper: about 20 µs with today's code for the strings' own part; the numbers alone take 0.5 | 20 µs | 3% |
| What mass is left at every string's end (2.1) | 3.3 µs | 0.5% |
| One key's hammer strikes elsewhere (C4) | 1.1 µs | 0.2% |
| 64 routes from 32 sources, each to a number per key | 1.5 µs | 0.2% |
| 256 smoothers | 0.8 µs | 0.1% |
| The straight lines between ticks, all strings | 7.8 µs per sample | 37% |
| the same for the full board's modes | 4.1 µs per sample | 20% |

(The strings' rows are measured with the 48 keys that sub-step today. ADR-0013 6.2 makes them some 60; then the first
row is 16%, the lines 42%, and everything at once 85% with the full board and 62% with the simplified or the live
one, whose board brings next to nothing here: estimates.) Nothing here grows with the number of bridge rows. A bend
on one key costs a hundredth of this. A bend of the whole piano costs all of the strings' part, even under a single
held note: the bridge ties the strings together, so as long as anything sounds they are all awake (ADR-0002 3.5). On
top of the 70% that DESIGN.md allows for the densest playing this needs a second thread. Live, on four threads, a
knob for the whole piano takes about 3 µs of a sample's 20.8 while it moves: 2.2 for the lines, 0.8 for the ticks'
numbers, spread over their 32 samples (estimated from the figures for one core, with 60 keys that sub-step; the
strings share out evenly). When it rests it takes nothing. DESIGN.md's rule that a change dearer than 10% of a block
moves to tier C goes: it would have moved the tension of the strings there.

**Amended 2026-12-23 by ADR-0017 (not built yet).** In blocks strings at rest are much cheaper, and strings that move
go in blocks of four: with a knob for the whole piano some 25 µs a sample on one core under the pedal and 57 with
every damper down (estimate). On four threads such a knob asks for 19 µs a sample at rest, more than is safe
(ADR-0017, 5.3). P8 measures the lines against these figures.

## 4. A new plan

### 4.1 The plan and the state

The *plan* is the compiled instrument: matrices, tables, the order of the strings, who computes what. It never
changes once it runs. The *state* is what sounds: position and velocity of every mode, contacts, smoothers, sources.
Every string, head, board, mic and parameter has a stable name. The state belongs to the names, not to the plan.

The tension of a string is state too. A string lands in the new plan with the tension that it has at that moment, and
goes on to its goal from there. So a plan that differs from the old one in its tuning alone lands unheard. What it
changes in the sound lies 63 to 87 dB below the note (`../review2/p2_tuning_landing.txt`): the new plan weighs the
partials for the new pitch.

### 4.2 How a swap goes

```
   you ask                                                   the new plan lands
      │   the background thread builds the plan                       │
      ├──────────────────────────────────┐                            │
 sound│  the old plan plays on, with every knob live                  │  the new plan plays
      │                                                ├─ what leaves ┼─ what comes ─┤
      │                                                │  slides off, │  slides on,  │
      │                                                │  20 ms       │  20 ms       │
      │                                                               ├─ another board takes ─┤
      │                                                               │  the strings, 0.2 s   │
```

1. *Ask.* A structural change is written down as a request: the scene, the tuning, the rate.
2. *Build,* off the audio thread, in memory of its own. If it fails, the old plan stays and the plug-in says why.
3. *Say goodbye.* In the last 20 ms before the landing, every string that the new plan does not have slides off the
   bridge (4.3). Less and less of its force arrives there, and at the end none. It is not damped, and no matrix
   moves. A key that is struck in these 20 ms strikes the new string, at the landing, so its note comes up to 20 ms
   late. What hangs on no bridge, a drum that is taken away for instance, fades out at the microphones in the same 20
   ms, and so does its share in the kit's air.
4. *Land,* at a tick, on the audio thread, between two jobs: copy the state name by name (12 µs for every mode of the
   piano), give the new plan the current value of every parameter, and go on. Strings that are new start straight and
   still, and slide on to the bridge in the next 20 ms. If the board is another one, it now takes the strings over.
   The new strings of a key that is struck before they have arrived hang on the bridge at once, straight, their ends
   where the bridge is and moving with it. Sliding on would take 7 to 48 dB from the first 10 ms of the blow
   (`swap.txt` C), and one key's quiet strings bring no click.
5. *Clean up.* The audio thread hands the old plan back; the background thread frees it once no worker can still be
   inside it (4.5).

A string keeps its motion if it keeps its length, its gauge and its material. If one of them is another, it is a new
string under an old name: the old one slides off, and the new one slides on. To give the new one the old one's motion
would click, above all in the middle of the keyboard. For a wire 5% thicker, the loudest millisecond above 5 kHz in
dB below the note (`swap.txt`):

| | A0 | C2 | A2 | C4 | C5 |
| --- | --- | --- | --- | --- | --- |
| no change | −99 | −83 | −92 | −86 | −82 |
| the new wire with the old one's motion | −82 | −66 | −83 | −64 | −78 |
| **the old one slides off, the new one on, or hangs there at once** | −99 | −83 | −91 | −85 | −78 |

That the last row is a little higher for C5 is not a click. A string has left, so the note is softer, and its own
highs weigh more in it. In themselves they are nowhere louder than without the change, on fifteen keys from A0 to F7.
And with all 234 strings exchanged at once under a chord, that millisecond lies 85 dB below the note on the
simplified board, where the chord alone has 82, and 82 and 95 dB below on the full one, where two chords alone have
80 and 88 (`../review2/f3_live.txt`, `f2_restring.txt`).

What a string takes along when it leaves is booked, and so is every other difference in stored energy at a landing.

### 4.3 The lever

A string that leaves, a string that comes, another board under strings that go on: each time the end of a string must
pass from one hold to another, and neither its place nor its force may jump. **So it passes on a lever.** For a
moment the end hangs on both holds, on two arms of lengths $a$ and $b$:

$$x = a\,x_\text{old} + b\,x_\text{new}, \qquad F_\text{old} = a\,F, \quad F_\text{new} = b\,F ,$$

with $a$ falling smoothly from 1 to 0 and $b$ rising from 0 to 1. What leaves goes from the bridge to a wall, which
does not move. What comes goes from the wall to the bridge. Each of these takes 20 ms. If the board is another one,
every string goes from the old board to the new one, in a fifth of a second. A lever takes no energy, whatever its
arms are: what the string gives, the two holds get. Only the hand that moves it does work, less than a thousandth of
what passes from board to board and up to 2.5% by way of a wall (`board_swap.txt`), and it is booked.

*From board to board the arms make a quarter turn:* $a$ and $b$ are the cosine and the sine of an angle that grows
from 0 to 90 degrees, at a steady speed that is rounded over the first and the last 20 ms, so that $a^2 + b^2 = 1$.
It would be simpler to let them add up to 1, like a beam between two supports. But then each board has half the force
in the middle and moves half as far, and the string's end feels half of that from either. To the string the bridge is
twice as stiff for a moment, and it gives less away. A chord that passed so from its board to an equal one, eight
times in a row, came out up to 14 dB too loud in one band. With the quarter turn the string feels the same bridge all
the way. Each board is also heard with its arm, and so the microphones hear the same sound: above 300 Hz no band
strays by more than 0.6 dB, in one change as in eight, on some thirty notes and chords from A0 to C8, and in one
change on the whole piano (`board_swap.txt`, `whole_piano.txt`, `artifacts/adr0015/review4/a_equal.txt`). Lower down
the modes need as long to swing up as the change takes: from 120 to 300 Hz it is up to 1.2 dB in one change and 5.3
in eight, below that 3.2 and 7.5. All this is for boards that lose as much as wood does. One with a tenth of the
losses, as of metal or glass, still remembers when the change is over: a single change then strays by up to 9 dB from
120 to 300 Hz and by up to 4 above. Such a board wants a change of about a second, which leaves 6 and 0.6.

*Another board* stands still at first and swings up with its share of the force. Whatever else pushes on the board
meanwhile, a knock of the case or M5's transducer, is shared by the same arms. Each board is heard by its own
microphones' weights (or, with ADR-0007, by filters: both boards' filters get the whole force, and their outputs fade with weights that add up to 1; amended 2026-12-23). When the lever has
arrived, the old board is neither pushed nor heard, and is dropped; what it still holds is booked. Eight notes and
chords, two other boards, the engine's own mic: by how much a band is louder than the same note on either board, at
the most (`board_swap.txt`):

| [dB] after the start | 30-120 Hz | 120-300 | 300-1000 | 1-5 kHz | 5-8 kHz |
| --- | --- | --- | --- | --- | --- |
| 0 to 60 ms | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 |
| 60 to 200 ms | 2.1 | 5.1 | 2.0 | 1.4 | 1.1 |
| 200 to 400 ms | 5.2 | 2.6 | 4.0 | 3.9 | 1.6 |

The few decibels in the later rows are no fault of the change. A string brings to the new board what the old one has
left it: C4's fundamental 4 dB more than if it had been on the new one from the start. Between the two tables that
ADR-0004 has for the full board, it is 0.7 dB at most (`whole_piano.txt`).

What does belong to the change is a dip in its middle. Where the two boards' sounds have nothing in common, half of
each makes 3 dB less than either, and a partial that has opposite phases on the two passes through silence. The whole
sound falls by 5 dB in the median of the changes tried and by 15 at the deepest, by more than 6 for 37 ms at the
longest (`board_swap.txt`). A key struck in just that moment starts up to 3 dB softer
(`artifacts/adr0015/review4/a_strike.txt`). Hearing the boards by other weights in between brings back only about 1
dB.

*The matrix.* While the lever moves, the strings feel a mixture of both holds, another one in every sample. No plan's
matrix is touched for that. The lever moves between two samples and stands still during one, and so the mixture is
symmetric, and positive whatever the shares are. For such a matrix there is a method that always arrives, *conjugate
gradients*: it finds the forces in rounds of two multiplications each. The matrix of the plan that is nearer helps it
along, just as it is, even if it was made for other strings. The unknowns are the ends of the strings, not the rows
of the bridge, because on another board a key may stand on another segment. The whole piano takes 5 to 6 rounds on
the mean and 9 at most until no force changes by more than $10^{-13}$, also when the new board is a hundred times as
light. The books of strings, boards and hand close to $10^{-14}$ of the peak energy in every sample, also while a
second chord is struck. All this is in `whole_piano.txt`. With matrices that were made for other strings, their
impedance off by up to 40%, it takes 18 at most.

*What it costs.* On the simplified board 1 µs per sample, 3 at the most, of the 21 that there are. On the full one
0.3 ms, so a render takes some three seconds longer for another board and about one for other strings
(`../review2/r3_cost.txt`). And as long as the lever moves, the modes of both boards.

*On ADR-0012's live board* there is no time for that: it takes all eight fast cores by itself. There the strings go
by way of the wall. A string of that board hangs on the bridge's 140 shared points and on the local modes of its key.
First all strings leave the shared points, with the same share, in 20 ms. For that case one decomposition of the
matrix, made with the plan, serves every share, with one multiplication more per sample (`board_swap.txt`,
`../review3/live_split.txt`). Then each key changes from its old local modes to its new ones, a small system by
itself, in 5 ms. Then the strings slide on to the new points, in another 20. Only one board holds strings at a time,
and the old one rings out by itself. The same way is taken in a render of that board. Nothing clicks, but one hears
it pass. The note dips by 5 to 9 dB between 300 Hz and 5 kHz for some hundredths of a second, by 14 at most, and
comes back up to 8 dB louder than on either board (`board_swap.txt`, `wall 20`). Other strings for a few keys are a
small correction to the plan's own matrix there, so they come and go as everywhere.

### 4.4 When it lands

A renderer must give the same file every time. So the landing is fixed when the request is made: half a second later
(first value), counted in ticks. That is the same for every board, so that a piece that is bounced on the full board
changes at the moment at which it changed when it was played. Offline the renderer waits for the background thread if
it has to. Live nobody can wait: the farewell begins when a late plan is ready, and it lands after it. The plug-in
counts that. Only then does a live performance differ from its render, and only in the moment of the change.

- *A second request* waits. The one that is under way keeps its landing, and what is asked for meanwhile is gathered
  into the next one. It sets out when the first has landed and the lever has arrived. So there is never more than one
  change at a time, and a knob that keeps moving cannot hold a landing up for ever (`../review3/m3_requests.txt`).
- *Does the plan still fit?* A plan is made for the pitch, the stiffness and the losses that each string has or is
  going to, whichever asks for more. By the time it lands, a wide bend may have taken the strings elsewhere. So
  before the farewell begins, the engine looks once more at the mass at every string's end (2.1). If one has none
  left, the plan is not taken and a new one is made. From then to the landing every knob keeps within the reserves of
  both plans. All this depends on the strings alone, so it comes out the same on every run.
- *If a plan cannot be built,* a wire that is too thin for instance, the old one stays, the plug-in says why, and the
  strings play on where they are.
- *A mic's new table* follows the same rule: its fade begins at a tick that the request fixes.
- *When nothing sounds yet,* before the first block and after a change of the sample rate, there is nothing to carry
  over. The plan is built while the host waits, and starts at once.
- *A reset* may come on the audio thread, where nobody can wait. The running plan stays and falls silent, and a plan
  under way still lands at its tick.
- *A new pool of threads* binds the running plan anew. It is not a swap.

| To build | Simplified board | Full board | From |
| --- | --- | --- | --- |
| the strings' numbers | 1.1 ms | 1.1 ms | `adr0013/out/t6_cost.txt` |
| the bridge's matrix and its factor | 2.3 ms | 1.6 s (estimate) | ADR-0003 15.3, ADR-0004 6.10: 0.69 s with 3400 modes |
| the table of the bridge's pulls, for tuning | 0.1 s | 0.3 s (estimate) | ADR-0013 4.3 |

### 4.5 The workers

A worker of the pool may still be inside a job of the old plan when that job is over for the audio thread: it was
asleep for a moment and finds nothing left to do, but it is reading the old plan's memory (ADR-0003 5.2, item 6).
`Executor::quiesce()` waits for that, but it also keeps workers out of every job that is published before it, which
while the sound runs would leave the audio thread alone. The interface gets one more call:

> `retire(last job)`: off the audio thread; returns when no worker is inside that job or an earlier one, and none can
> enter one again. Later jobs go on undisturbed.

The last job that touches the old plan is not the last one before the landing: as long as the lever moves, the new
plan's jobs work on the old board too. The audio thread hands the old plan back after that, together with the number
of the last such job. The pools already have what the call needs: each worker announces the job it is about to enter,
and reads a floor before it does (`block_pool.hpp`). After `retire()` the plan forgets its pool, so its destructor
waits for nobody. The new plan is bound to the pool before it lands, without waiting either.

### 4.6 Prepared versions

*Amended 2026-12-23 by ADR-0008 (5.3; not built yet):* the states of the lid stay prepared versions of the board, as this
section says, but they take over in a single step and not on the lever. The board is the same under every lid, so the
place of its parts and their momentum carry over exactly.

A plan may hold several versions of its board: a material in steps; later the lid closed, half open and open, once
the air under it acts on the board (ADR-0008). Their matrices are ready, because by section 1's rule nothing that
happens while playing makes them stale, and so are the weights of their mics. The memory for each is the board's:
about 0.1 MB on the simplified board, 37 MB on the full one.

**They take over as in 4.3, on the lever.** Nothing is built, so the change begins at the next tick and takes a fifth
of a second. A knob that turns is followed step by step: when the lever has arrived, it sets off for the version that
is then nearest to the knob. A plan that waits to land goes first. So a slow morph is a chain of up to five such
changes a second, with never more than two boards at work. A board that the lever has left is put to rest, which
nobody hears, and can be used again at once.

In the test, spruce turned into maple, and into aluminium, in eight versions, under one note in the bass, a chord in
the middle and one note in the treble. No band became louder than the loudest of the nine steady notes by more than 3
dB, and above 5 kHz the chain's loudest millisecond lay nowhere above theirs. With a knob that goes to and fro
without a rest, a band came out up to 8 dB louder than on either wood for single twentieths of a second, and 3 dB at
the most on the mean over 0.8 s (`board_swap.txt`).

*On the live board* every version would come by way of the wall, with a dent each time, and a knob would make the
note stutter (`../review3/c3_livechain.txt`). So there the knobs for the wood and for the board's losses act once,
when they have come to rest, and cannot be modulated.

**Place and momentum.** What does a mode keep if it gets heavier while it rings, as a drum head does when you stick
tape on it? Its place, and its *momentum*, the product of mass and speed: what comes to it at rest has to be carried
along. So it goes on a little more slowly, and in a slow change its energy follows its pitch, which is what DESIGN.md
asks of a string whose tension moves. If it kept its speed instead, the sign would turn around: with a fifth more
mass a ringing mode would gain 0.4 dB of energy instead of losing 0.4 (`morph_steps.txt`). The rule is for everything
that changes its mass in place, and it answers the physics roadmap's question 16 (b). ADR-0007, ADR-0008 and ADR-0015
lean on it. On the piano nothing needs it before the preparations of M6: a board passes on the lever, and a retune
leaves the mass of every partial as it is.

## 5. Modulation

### 5.1 Sources, routes, targets

- **Sources,** at most 32 at a time: velocity, release velocity, key number and a random number of each note; MIDI
  controllers, pitch bend, channel and key pressure, the three MPE dimensions of each key; four LFOs, free or in time
  with the song (sine, triangle, saw, square, or steps at random); four envelopes, per note or common; two followers
  on the sidechain; eight macros.
- **A route** takes a source, bends it by a curve if you like, multiplies it by an amount *in the target's own unit*
  (cents, decibels, millimetres, percent) and adds it to the target. At most 64.
- **A target** is any parameter of the first four kinds, and a morph through prepared versions, which follows as fast
  as the lever can (4.6; not on the live board). Nothing else that needs a plan or a mic's new table can be a target:
  nobody wants a new board at every beat of an LFO. A target that is read at the strike takes what its sources say at
  the note's own sample, not at the last tick: the velocity is that note's.
- **A scope** says where: everywhere, in a register, on one key, on one string, drum or head. A source that belongs
  to a note (its velocity, its envelope, its pressure) reaches the key that plays it. On a target that belongs to no
  key, the output level say, the last note played counts.

Amounts in one target add up; everything that multiplies is in cents or decibels, where adding is right. The sum is
then held within the parameter's range.

### 5.2 Order

Macros first, then the other sources, then the routes by index, then the parameters. A route may aim at an LFO's rate
or another route's amount; it then acts one tick later. So there are no loops, and the result does not depend on the
order in which you made the routes, except for the last bit of the sum, which the index fixes.

### 5.3 Audio-rate sources

The sidechain itself, or an LFO in the audible range, may only drive a **level**. There each sample has its own
factor. For everything else a source is read at ticks, 1500 times a second; it can carry a vibrato or a tremolo, not
a tone. What sounds like frequency modulation of a string at audio rate is a force on it, and that is an exciter's
work (M5), not a parameter's.

### 5.4 Time and chance

- An LFO's phase, an envelope and a smoother are formulas of the engine's own sample count since their start, not
  sums that each block carries on.
- In time with the song: the host says where the song is and how fast. The engine takes that as an event only when it
  differs from its own reckoning by more than a sample (a jump, a new tempo) and otherwise counts on by itself. The
  host's position at each block, used directly, would leave the LFOs in another state for another buffer size
  (`split_test.txt`). It listens to the host only while the song runs; when the song stands still, the LFOs count on.
  When it starts, the free LFOs and the count of notes start anew, so that a passage played twice sounds the same
  twice.
- Random numbers come from a formula too: the seed and the number of the note give the value. A project plays the
  same each time; another seed is another performance.

## 6. The parameter registry

Each kind of instrument has one table, in the code, checked by the compiler. An entry has

| Field | Example | |
| --- | --- | --- |
| id | `string_tension_scale` | never renamed, never reused, never moved (B26) |
| name, unit | String Tension, × | |
| range, default, step, centre | 0.25 to 4, 1 | fixed once a build that shows it is released |
| kind of change | modes | section 2: decides cost, moment and whether it can be modulated |
| smoothing | 10 ms | 0: a switch, or read at the strike |
| unit of modulation | cents | in which routes add |
| scopes | instrument, register, key, string | |
| version | 2 | the plug-in version that first showed it; 0: reserved |

The first six columns exist today (`params.hpp`); kind, smoothing, modulation unit and scopes are new. An instrument
declares its table and one function that takes a value to its parts. The engine does the rest: queue, smoothing,
matrix, automation, state. So a drum or a clarinet brings a table, not code for knobs.

**One string, one lug.** The table holds what a player turns: at most 256 entries, 128 of them shown to the host. A
value for a single string or head has an address instead, `key[60].string[2].detune_cents`, and lives in the state
beside the parameters. Scopes and the scene file use the same addresses.

**New for the piano in M4** (the reserved IDs first): `string_tension_scale` (0.25 to 4, T10's octave either way),
`string_stiffness_scale`, `unison_detune_scale`, `strike_offset`; then `string_loss_scale`, `hammer_hardness`,
`board_loss_scale`; `tuning_a4_hz`, `tuning_temperament`, `tuning_tonic`, `tuning_stretch`, `tuning_follow_mts`;
`bend_range_semitones`; `macro_1` to `macro_8`. With the 14 of today that is 35 of the 128. `board_material` waits
for prepared versions (4.6). ADR-0007 brings eight microphones: their level, pan, trim and mute are host parameters
too (32 more), and so is the lid; kind, pattern, aim and place are set in the plug-in and kept in its state;
`segment_resistance_kg_s` stays reserved, for it would change a matrix.

## 7. Host, presets, MPE

- **Automation.** The host's curves reach the plug-in once per buffer, as today, and the smoother does the rest. So
  while a curve runs, another buffer size gives slightly other samples, and nothing inside a plug-in can mend that.
  DESIGN.md does not ask for more. Offline tools pass each change at its own sample. The same holds for a tempo that
  the host changes buffer by buffer.
- **Presets** are the state file of today, `bdsm-piano-state`, as version 2. It adds the tuning (with the text of a
  loaded scale), the routes, the LFOs and envelopes, values with addresses, and the scene. Version 1 loads, and takes
  defaults for what it lacks. A build that does not know a version refuses it and leaves the instrument as it was, as
  today.
- **MPE** is decoded in the core, beside the rest of MIDI, not by JUCE's classes as DESIGN.md has it: then Python
  renders and the plug-in hear the same thing. Each member channel plays one note; its bend, pressure and slide
  belong to that note's key. A bend is an offset in cents on the key's strings, by the tuning pin of ADR-0013. If two
  channels play the same key, its strings follow the one that struck last. Pressure and slide are sources without a
  route on the piano, since a piano has nothing that answers them; the default for drums is DESIGN.md's (slide: where
  the hand hits; pressure: damping or tension).

## 8. The same bits

What the output depends on: the events and the samples at which they act, the state at the start, the plan, the seed.
What it does not depend on: how the host cuts the stream into blocks, the number of threads, who runs which unit, how
fast the machine is. Events are notes, controllers, MPE, tempo jumps and requests; a host's automation curve becomes
a row of events whose moments the host has chosen (section 7). The rules that give this:

1. Time is the engine's own sample count. Nothing is timed by a block's start.
2. Smoothers, LFOs and envelopes are formulas of that count (3.2, 5.4).
3. Sums run in a fixed order: routes by index, strings and rows by plan order (ADR-0003 2.2).
4. A tick's work on a string is one unit, done by one participant from that string's own state.
5. A plan or a mic's table lands at a tick that the request has fixed, and whether a plan still fits is read from the
   strings at that tick (4.4). Live, a late one is the exception, and counted.
6. After a swap the strings may stand in another order, but every sum over them follows an order that the plan names;
   a plan that is swapped for an equal one gives the same bits.

A small instrument on the engine's own facade tries this out: six strings, eight routes, LFOs, an envelope, a
follower, tempo changes, bends and plan swaps, 85 events in two seconds. In 200 renders with random blocks of 1 to
2048 samples not one bit differs, neither in the output nor in the state of the modes. Two controls that break rule 1
differ every time, one in its sound, one in the state of its LFOs (`split_test.txt`).

## 9. What gets built, and how it is tested

**Order, in M4,** after ADR-0016's step and ADR-0013's first two:

1. The registry's new columns; smoothers and levels on them.
2. The live numbers of modes (ADR-0013's third step).
3. The modulation matrix; MPE.
4. The background compiler, the swap, `retire()`; the lever; prepared versions.
5. The state file's version 2; the new host parameters.

**Energy.** Three things do work on the instrument from outside, and each is booked by itself: the pins (ADR-0013),
the difference of stored energy at a swap, with all that a leaving string takes along, and the hand that moves the
lever.

**The parallel engine** (ADR-0003, section 15). Requirement 2's tick updates of the host rows fall away (ADR-0016).
Requirement 6: a tick's mode numbers are claimed units of the tick kind (`JobKind::tick`), due at their own tick; the
multi-tick work on tables leaves the audio thread altogether, since a plan is built outside and lands whole. The
recompute protocol for late units is then needed only for the output path (M10). Requirement 10: a sleeping string
takes new numbers without waking.

| Test | Passes when |
| --- | --- |
| P1 Same bits | the library of T21's scenes with parameter moves, routes and swaps: 1 to 8 threads, blocks of 1 to 2048 samples, serial against parallel |
| P2 T10 | as it stands, by automation, by a route and by MPE bend |
| P3 No click | each parameter of the first four kinds from end to end in 10 ms under a held chord: the loudest millisecond above 5 kHz rises by at most 1 dB over the note's own change. Strings that are exchanged, one key's and all at once, with wound strings and the springs of the bridge: that millisecond lies at least 75 dB below the note, or at most 1 dB above the one of the note without the change. A key that is struck at the landing has its attack within 1 dB, one struck in the middle of a change of boards within 4. Another board or another version: no band from 30 Hz up louder than the same note on either board by more than 1 dB in the first 60 ms, nor by more than 8 in the next 0.3 s, and the whole sound more than 6 dB below the softer of the two for no longer than 50 ms; to and fro, at most 4 dB louder on the mean over 0.8 s. To an equal board, eight times in a row: no band above 300 Hz strays by more than 1 dB. By way of the wall: 10 dB louder, and from 300 Hz to 5 kHz 16 below |
| P4 The matrix stands still | a debug build hashes the matrix at every tick: it never changes while a plan runs. On the lever the rounds agree with a direct solution of the mixture to $10^{-12}$, also for a board a hundred times as light and for strings that the plan was not made for |
| P5 A swap to the same plan | not a bit changes; a swap to a plan that differs in its tuning alone changes the sound by less than −60 dB of the note |
| P6 Workers | swaps under load, 10,000 times, with ThreadSanitizer and a straggler held inside the old plan, before the landing and while the lever moves |
| P7 Energy | the balance with the three booked works closes to $10^{-9}$ relative (T3's bound), with wound strings and the springs of the bridge, while strings slide and boards change. The mass at every string's end is above zero at every tick, with all knobs moving at once |
| P8 Cost | everything at once: at most 25% of one core for the ticks and 70% for the straight lines with the full board, 22% and 48% with the simplified and the live one. The lever: at most 3 µs per sample more on 32 rows, the second board's modes apart |
| P9 State | version 1 loads; version 2 comes back bit for bit; an unknown version changes nothing |
| P10 Landings | the rules of 4.4 as a scene: requests that gather, follow, come late, come before the first block; a knob that never stops moving; a plan that a wide bend has made useless, one that cannot be built; a reset on the audio thread. Each lands at its tick, on every run |

## 10. Text for DESIGN.md

ADR-0015 adds to it what the small systems of wind instruments need. In "Mode model", the point on the state gains:
"A mode whose mass changes while it rings keeps its place q and its momentum m dq/dt."

In "Control", the opening sentence says "tension and wood morph included": it becomes "tension included; a wood morph
runs through prepared versions". In "Piano", the wood type's "morph control that interpolates neighboring tables"
becomes "morph control that runs through versions prepared between neighboring tables". The table of tiers and the
two points under it become:

> | Tier | Update rate | Examples | Mechanism |
> | --- | --- | --- | --- |
> | A: audio | every sample | gains, injection level and place, mic mix | one-pole smoothing evaluated at ticks, straight lines between |
> | B: control | every 32 samples | pitch and decay of modes (tension, stiffness, tuning, losses); preparations; dampers (a key's own lifts at its note's sample); at the next strike: strike position, felt | mode numbers on straight lines from tick to tick (ADR-0013); numbers local to one string. No coupled matrix changes while a plan runs (ADR-0014) |
> | C: plan | background compile, swap at a control tick | objects, mode counts, geometry and board tables, material, sample rate; mics and lid by tables of their own that fade in (ADR-0007) | a new plan lands at a tick fixed by the request; state is kept by stable ID; what leaves and what comes slides off and on within 20 ms; another board takes the strings over within 0.2 s. All of it on a lever that shares a string's force between its old hold and its new one |
>
> - A plan may hold several prepared versions of its board (steps of a material). They take over on the same lever.
> - The state store is keyed by stable component IDs and lives outside the plan.

"Modulation matrix" and "MIDI and MPE":

> - Sources: tempo-synced LFOs (random steps among their shapes), envelopes, sidechain followers, MIDI CCs, MPE dimensions, velocity, note
>   number, random per note, macros. At most 32, with 64 routes; amounts in the target's own unit.
> - Targets: any Tier A or B parameter, and a morph through prepared versions, with a scope: global, register range, key, string, drum or object.
> - Evaluated at control ticks in a fixed order. Audio-rate sources may drive Tier A only.
> - Notes, velocity (with CC88 high resolution), release velocity, CC64/66/67 pedals, CC4 hi-hat pedal, CC2
>   breath, channel and poly aftertouch, MPE, all decoded in the core.

Three lines in "Core contract" and "Bridge and soundboard" say when a matrix is computed anew:

| Today | Then |
| --- | --- |
| `Y0(p, q)` ... "constant until a control-rate or topology change" | "constant while a plan runs wherever bodies are coupled; at a string's own ports, hammer and damper, it follows the string's pitch at control ticks" |
| "Recompute K off the audio thread on topology changes. Recompute it inline at control rate when only a few ports change and the system is small" | "K belongs to the plan: it is computed off the audio thread, and no control tick changes it (ADR-0014)" |
| the host's inverse "is kept current when tensions or dampers change, at control rate ..., so tension automation never needs a recompile" | "Its inverse belongs to the plan. Tensions and dampers leave it alone (ADR-0013, ADR-0016). Tension automation needs no recompile as long as every string's end keeps some mass: as a rule from two octaves below the plan's tensions to an octave above. Beyond that, and once the strings have come to rest 200 cents away, a new plan lands unheard" |

## 11. Questions and answers

Answered on 2026-12-23. You wrote "i approve the remaining questions you had", and this ADR was one of them, with its
recommended answers: 1 (a), 2 (a), 3 yes. The questions stand here as they were asked.

**1. The rule** that matrices change only with a new plan.
- (a) *Recommended:* yes. The tuning, tension, stiffness and all losses stay live, and so do the dampers. The board's
  pitch and shapes and its material come as prepared versions, which take over within a fifth of a second; lengths,
  gauges and other boards come with a plan, half a second after you ask.
- (b) Let small matrices (the simplified board's) change at ticks as well, 39 µs each. More is live there, but the
  two boards then behave differently under your hands.

**2. Place and momentum.** May a mode that gets heavier or lighter while it rings keep these two (4.6)?
- (a) *Recommended:* yes.
- (b) Place and speed. Then its energy jumps the wrong way, up where it should go down.

**3. DESIGN.md:** may section 10's text go in? *Recommended:* yes.

Decided here, and cheap to change later: 32 sources, 64 routes, 20 ms for a string to slide off or on, 0.2 s for a
board to take over, half a second until a plan lands, the list of new parameters (their names become permanent with
the first release that shows them), and that pressure and slide do nothing on the piano until you route them.

## 12. Options not taken

| Option | Why not |
| --- | --- |
| Update the bridge matrix at ticks, split over threads (ADR-0003, requirement 2) | 7.8 ms per tick at 4 threads on the full board, 12 times too long |
| The same update spread over many ticks | it lands late, and by then the pedal has moved again |
| Crossfade the whole old and new plan | the strings are then computed twice, and they are the dearest part; on the lever they are computed once |
| Give the strings that ring to the old plan until they have died away, and only new notes to the new one | two pianos in one, for seconds |
| Let the new board listen first, driven by the strings' forces and unheard, and then let the ends jump to it | no thump, but a click: up to 34 dB above the note's own sound from 1 to 5 kHz (`board_swap.txt`) |
| Bend the new board at the landing into the place and speed of the strings' ends | it swings back at its own lowest modes, a thump: up to 46 dB above the note's own sound below 120 Hz |
| The same with a wedge that takes up the jump and is drawn out slowly | the thump again, 37 dB: the wedge must take over the speed of the ends, and overshoots |
| Damp a string that leaves within its last 20 ms, and then take it away | it still hangs on the bridge with its weight and its pull, and to lose these from one sample to the next is a click, at −71 dB on A0 instead of −99 (`swap.txt`). And so strong a damping takes more mass from the ends of 36 keys than there is (2.1): on the full board the sound runs away (`../review2/f2_restring.txt`) |
| On the lever, arms that add up to 1 | the bridge feels twice as stiff in the middle (4.3); under a knob that never rests C6 held 5 dB more energy after 2.4 s than on either wood (`swing_energy.txt`) |
| On the lever, plain rounds with the nearer plan's inverse | they stop converging when one board is much lighter than the other, 3 mm of spruce beside 9 (`../review2/r2_pcg.txt`) |
| Let every mode of the board go on in the next version, from one tick to the next | right only where both versions have modes of the same shape, on a plate without a bridge. With one, a sixteenth of the way to maple leaves 57% of a mode's motion between 2 and 4 kHz, and adds 19 to 31 dB above 5 kHz (`../review2/m3_shapes.txt`, `m4_step_heard.txt`) |
| Interpolate the inverses of two plans | an interpolated inverse is not the inverse, and passivity is lost; the lever mixes the boards, not the inverses |
| Read the host's position once per block | the state then depends on the buffer size |
