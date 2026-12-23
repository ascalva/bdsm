# ADR-0017: The piano, live

- Status: proposed (2026-12-23). Nothing here is built.
- Decides: how the strings are computed, so that the whole piano plays in real time on your Mac; what that does to
  the threads' schedule of ADR-0003; what a preset for live playing may leave out.
- Needs your approval because it changes how a string and the bridge talk to each other (the port contract), because
  its results agree with today's to rounding and not bit for bit, because question 2 departs from a rule in
  CLAUDE.md, and because question 3 is a matter of taste.
- Builds on ADR-0001 (modes, contacts), ADR-0002 (bridge, dampers, small steps), ADR-0003 (threads), ADR-0012 (the
  live board), ADR-0013, ADR-0014 and ADR-0016. Milestone 4's strings, microphones and air (ADR-0006 to ADR-0009)
  enter with what their own prototypes measured.
- Evidence: `artifacts/adr0017/`, which is not in the repository. Its `INDEX.md` says which program makes which
  number. The main program takes over the engine's whole piano (`main` f335858) at any moment and carries on in the
  new form, so that the two can be compared sample by sample.
- Numbers: 48 kHz, an M2 Pro. Times on one core are measured on a busy Mac; what counts is the fastest tenth of many
  short pieces. Times on several cores are computed from them by one rule (5.1). They will be measured in a quiet
  quarter of an hour on the morning of 24 December. No question hangs on them. The strings have `main`'s present
  data, the live board the new plate. The new losses and the uneven unisons change no time.

## 1. In one page

You asked whether you can play this piano live. **Yes. The whole piano of milestone 3 fits into about half of the
time that there is, on four of your Mac's cores, and nothing in its sound is given up for that.** It takes one change
in how the strings are computed. With everything that milestone 4 adds it still plays live. Only the hardest chords
then need a larger buffer, or one more improvement that is in sight.

**Where we stand.** At 48 kHz a new sample is due every 20.8 µs. The whole piano takes about 80 µs a sample on one
core today, and more than 30 on four. The savings that are being built now will bring four cores to about 17. That is
still too much for a buffer that must never come late, and milestone 4 adds to it.

**The change.** Today the program visits each of the piano's 18,768 partials in every sample. But a string that no
hammer touches holds no surprise. What it will do during the next 16 samples follows from what it does now, but for
one thing: the bridge moves its end meanwhile. What such a move causes one, two or fifteen samples later is always
the same, so it can be worked out beforehand as a short row of numbers. The program can then do the partials of a
string 16 samples at a time, as if the bridge stood still, and add what the bridge does by a short sum.

That is the same calculation in another order. The sound agrees with today's to twelve digits after a second. Nothing
comes late: a key speaks in the very sample in which it is struck, and a buffer may have any length.

| µs per sample, of 20.8 | One core today | One core in blocks | Four cores today | Four cores in blocks |
| --- | --- | --- | --- | --- |
| At rest, every damper on its string | 81 | 29 (14 if you say yes to question 2) | 31 to 34 | 9 (5) |
| Ten loud notes ringing under the pedal | 78 | 13 | | 5 |
| ... while the pedal moves | | 31 | | 10 |
| Ten hard blows at the same instant, under the pedal, the first 1 to 3 ms | 109 | 22 | 35 | 8 |
| ... with the dampers down | | 35 (22) | | 11 (8) |

(On four cores: today's figures are ADR-0012's estimates, those in blocks are computed by 5.1's rule.)

**What that buys.** The live board of ADR-0012 then runs beside the strings on six of the eight fast cores, instead
of seven or eight. Milestone 4's strings and four microphones fit as well: about 14 µs while ten loud notes ring, on
four cores with the simplified board and on eight with the live one. The exception is the instant of a very hard
chord: while ten hammers are on their strings, milestone 4's stretching strings ask for some 23 µs a sample, for 1 to
3 ms. A buffer of 256 samples evens that out to 19.

**What I ask you** (section 12 has the choices):

1. *Strings in blocks.* May the strings, and the simplified board, be computed 16 samples at a time, as the next step
   after ADR-0016's, in place of the threads' second schedule that ADR-0003 planned (its S2, step P4)? **Yes**, I
   recommend.
2. *Damped strings by their own partials.* A string with a damper on it has partials too, only others, which die
   quickly. May the program keep such a string by those, instead of by the free string's? It halves the cost of the
   piano at rest and changes nothing in the sound. **Yes**, as the last step.
3. *The live preset.* If something must give way in live playing, what goes first? I recommend: **the live board, a
   buffer of 256 samples, all partials, the stretching force and four microphones; of the motion along the strings
   only what lies above 8 kHz is left out.** Offline everything is computed.

**What stays as it is:** the model and all its numbers, the contact laws, how a mode is stepped, the plug-in's
targets, and the accurate form as the default of every offline render.

## 2. Where the time goes

Three things make the piano slow today, and the arithmetic itself is none of them.

- **The way to memory.** In every sample the program fetches six numbers for each of 18,768 partials, does a few
  multiplications with them and puts two back. That is close to a megabyte, 48,000 times a second. In blocks there
  are about as many multiplications, and they take a sixth of the time.
- **Small steps.** The hammers of 48 keys need two to five small steps per sample to come out right (ADR-0002). The
  strings of these keys go at that pace all the time, even at rest.
- **Meetings.** The threads must meet three times in each sample, because every string waits for the bridge and the
  bridge for every string. One meeting takes 0.1 to 0.5 µs, and all wait for the last to arrive.

So the way out is to fetch a string's numbers less often, and to let the threads meet less often. Blocks do both.

## 3. Strings in blocks

### 3.1 How it works

Take one string and a *block* of 16 samples. Each partial is a little swing. What it pushes on the bridge, one sample
after the other, follows from its place and speed at the start of the block, as long as the string's end stays where
it is. The bridge moves the end, though, by a small jump of its speed in each sample. The partials answer that jump
in the samples after it, and the answer of all of them together is one number for each sample since: 15 numbers per
string, computed once and for all.

A block then has three parts. I call them *head*, *spine* and *tail*.

```text
samples        0  1  2  3 ... 15 | 16 17 18 ... 31 |
strings      [head: all 16 at once]   [tail, next head]   [tail, ...     any thread, each string by itself
bridge       [spine: 0, 1, 2 ... 15]                  [spine: 16 ...     one thread, sample by sample
threads meet ^                    ^                   ^                  twice in 16 samples
```

- **Head.** Every partial runs 16 samples ahead by itself. All that is kept is the string's sum for each sample.
- **Spine.** Sample by sample the bridge is solved with the board, as today. A string enters with two things: its sum
  from the head, and what the bridge's own moves since the start of the block have caused in it, at most 15 products.
  On the simplified board the strings of one bridge segment share its motion, so one sum serves them all.
- **Tail.** Every partial takes in the 16 moves of its end at once. The tail of one block and the head of the next
  are done together, so a string's numbers are fetched once in 16 samples. The formulas are in A.1.

Nothing is guessed and nothing is late. The bridge still feels every string in the same sample, as DESIGN.md asks
("no unit delays inside a cluster").

ADR-0003 knew this form and set it aside (its 4.10), for three reasons. Dampers that move change the short sums all
the time. The board stays serial. And the bridge's motion would be known only up to rounding. The first costs 2 µs a
sample on one core while the pedal moves (3.3). The second and third have remedies (4, A.4). What ADR-0003 did not
count was the way to memory, and that is where the time is.

### 3.2 Is it the same sound?

In exact arithmetic it is the same step. In a computer the sums are rounded in another order. ADR-0003 calls that
Level 1: "the same equations, rounded differently". I compared the 32 motions of the bridge, the place and speed of
every partial, and the hammers, always from the same instant of the engine's piano.

| Scene | Largest difference from the engine, relative to the largest motion |
| --- | --- |
| Ten loud notes ringing under the pedal, 0.2 s | $1.4\cdot10^{-13}$ |
| The same keys held, dampers on all others, 0.2 s | $2.6\cdot10^{-13}$ |
| At rest, every damper down, 0.2 s | $3.4\cdot10^{-14}$ |
| The pedal goes down and up, 0.2 s | $1.7\cdot10^{-13}$ |
| A hard C4 and four hard ten-note chords, 20 ms | $1.4\cdot10^{-14}$ to $1.1\cdot10^{-13}$; the ten lowest keys $3\cdot10^{-12}$ at first |
| The live board's prototype (ADR-0012), 0.1 s | $2.2\cdot10^{-14}$ |

(The ten lowest keys: there the engine's own solver for the hammers stops as soon as it is within that distance.) A
second session built the program by itself and found $4\cdot10^{-13}$ after a whole second.

Who is right where they differ? I ran the same step with 32 digits instead of 16 and measured both against it. **The
blocks are nearer to the exact result than today's engine**, in every scene and at every length:

| Error of the blocks, as a share of the engine's own rounding error | Over 1 ms | Over 20 ms |
| --- | --- | --- |
| Under the pedal | 0.16 | 0.04 |
| Ten keys held | 0.15 | 0.02 |
| At rest | 0.35 | 0.19 |

So the form passes the *accuracy gate* that you made a condition for every Level 1 change: a new form may be no
further from the exact result than the one it replaces. The first version of the kernels did not pass. What it took
is in A.3.

**What takes the place of "bit for bit".** So far the test for every change of the parallel step has been that no bit
differs from today's serial step. That test ends here, once. In its place: the gate, against the step as it is now,
which stays in the test program as a frozen reference; the energy balance, which must close as today; and, as today,
the same bits for any number of threads and any buffer size. Every sum has one fixed order. (Checked on one and two
threads in six scenes; the larger numbers of threads follow with the measurements.)

### 3.3 What can happen inside a block

| Event | What the program does | What it costs | Tried? |
| --- | --- | --- | --- |
| **A key is struck, at any sample** | Only its own two to six strings leave their block. They take their steps to that very sample one by one and go on from there. No other string notices | once per blow, 1 to 5 µs (estimate) | the chords of 3.2 begin at a block's start; the short tail is not in the prototype |
| **Its hammer is on the strings** | The key moves into the spine. ADR-0016 keeps a hammer's push in its string for the length of a sample, so each key is solved by itself, small step by small step, against the short sums of its strings. The struck keys are shared among the threads, which meet twice a sample meanwhile | 0.9 µs a key on one core | yes |
| **The hammer leaves** | At the next block's edge the key's strings go back to blocks | nothing | yes |
| **A damper rests on a string** | Its pull is one more unknown per small step. It depends on the string's own past alone, so it is solved within the string, by short sums (A.2) | the string's partials cost 1.3 to 5 times a free one's (3.4) | yes |
| **The pedal moves, or half a pedal** | The partials do not change, only the short sums. They are made anew at each control tick, every 32 samples, from the damper's new strength. A block that a tick has ended is finished with the old strength | 2 µs a sample on one core for all dampers | yes |
| **A knob turns** (tuning, losses, ADR-0014) | The partials' own numbers move at every sample. Such strings take blocks of four samples, with six short sums that are formed as they go. Still exact ($3\cdot10^{-15}$ after 0.2 s). When the knob rests, new tables are made in the background, four strings a tick | the whole piano: 25 µs on one core, 9 on four with the rest | one string |
| **A string is loud enough to stretch** (ADR-0006, 0009) | Its partials feel each other, so it is no longer predictable. It goes sample by sample in the spine, shared among the threads. A soft string drops the force and is in blocks | as those ADRs say | no |
| **Something rattles on a string** (milestone 6) | The same as a hammer | about 1 µs a key | no |
| **Microphones, the air** | The microphones take the strings' forces when a block is done; the bridge never waits for them. The air in the instrument is a few more modes on the board (ADR-0008) | as those ADRs say; no meeting | the two simple microphones |
| **A push from elsewhere** (case, a transducer) | It enters the board with a short sum of its own | 32 numbers for each earlier sample | no |
| **A buffer ends inside a block** | The spine stops there. The tail waits until the block is full. So the bits do not depend on the buffer | up to one block's work more in a buffer | buffers of 32 and 128 |
| **An audit of the energy** | The tail is taken sample by sample beside, for that block | only when asked | no |

A length of 16 fits the control tick of 32. Eight samples cost the same and 32 cost a tenth to a fifth more, because
the bridge's own sums grow with the length.

### 3.4 Strings under a damper

In normal playing most strings have a damper on them. These are now the dearest part: 15 of the 29 µs at rest. A
damper pulls on all partials of its string together, and on the keys with small steps it does so two to five times a
sample.

But a string with a felt resting on it is still a simple thing. It has partials of its own, only others than the free
string's: a little off in pitch, and dying within a fraction of a second. If the program keeps the string by *those*
partials, there is no damper left to compute. The string is then as cheap as a free one, at any number of small
steps:

| µs per sample, one core | Dampers computed | By own partials |
| --- | --- | --- |
| Ten keys held, dampers on the others | 24.6 | 12.5 |
| At rest | 27.8 | 12.5 |

*Is it as accurate?* Yes: the differences from the engine and from the 32-digit step are the same as in 3.2 (0.15 and
0.02 of the engine's error with ten keys held, 0.33 and 0.18 at rest). The new partials are found once per string,
when the piano is loaded, from an equation with one unknown (A.2). It matters that this is done with 32 digits and
with place and speed measured alike. Then the largest number by which any rounding could grow on the way from one set
of partials to the other is 8. (A first attempt without that care was a thousand times worse.)

*When the damper moves*, the string goes back to the free partials, by a table made beforehand, and its damper is
computed as in 3.3. When the damper has come to rest it returns. There and back leaves no trace ($2.6\cdot10^{-13}$,
the engine's own rounding). For the whole piano the way back takes about 1.5 ms of one core, once, when the pedal
starts to move.

*The price.* The tables take some 80 MB and a few seconds of one core at loading. And what is stored for such a
string is no longer "the place and speed of each partial of the free string", as CLAUDE.md asks, but that of the
string with its damper. The rule's purpose is that energy and retuning stay well defined. Here they do: place and
speed of every free partial follow from what is stored, by the same table.

It does not help while the pedal moves, so it does not lower the highest load under the pedal. It does lower the load
of a hard chord played without pedal, from 11 to 8 µs on four cores, and the average load by half. That is worth
having beside a session full of tracks. It is the last step, because everything works without it.

## 4. The boards

A board can go in blocks as well. Its modes run ahead by themselves, and what the strings' forces of the last samples
do at the bridge comes from tables: for each earlier sample one number for each pair of the bridge's motions. Whether
that pays depends on the number of motions, because the tables grow with its square.

| Board | Motions of the bridge, modes | One core, sample by sample | In blocks of 4 | 8 | 16 | 32 |
| --- | --- | --- | --- | --- | --- | --- |
| Simplified | 32, about 480 | 5.4 µs | 2.1 | 2.3 | 2.4 | 3.1 |
| Live (ADR-0012, the new plate) | 140, 1,884 | 78 µs | 37 | 35 | 38 | 50 |
| Full (ADR-0004) | 468, 9,300 | 1,570 µs | 800 | 670 | 630 | 750 |

(A test of the products alone, on a busy Mac; the sample-by-sample form is a plain one.)

- **The simplified board** goes in the strings' blocks of 16. It takes 2.9 µs of the piano's time in all.
- **The live board stays as you approved it**: blocks of four, one block ahead, on a group of threads of its own.
  Longer blocks bring nothing. What changes is the strings' group beside it. It becomes so light that three threads
  do instead of four:

| Milestone 3 on the live board, µs per sample (the later of the two groups) | 4 + 4 threads | 4 + 3 | 3 + 3 |
| --- | --- | --- | --- |
| Ten loud notes ringing | 11.3 | 14.3 | 14.3 |
| The pedal moving | 11.9 | 14.3 | 15.6 |
| Ten hard blows, dampers down | 13.3 (11.3 with question 2) | 14.3 | 17.4 (14.3) |

- **The full board, offline.** In blocks of 16 a render takes less than half the time on one core. On eight cores the
  gain is larger, because the table of 35 MB no longer has to come from memory for every sample. It still doesn't run
  live (ADR-0012, 7.3). The fast kernels that ADR-0004 planned for it (its L0) give way to products of matrices.

## 5. What everything costs

### 5.1 The rule

Work on one core is measured. For $P$ threads I take

$$\text{time} = \text{bridge} + \frac{\text{everything else}}{0.95\,P} + \text{meetings}\times\text{0.15 µs},$$

and 0.45 µs a meeting for more than four threads, because these sit on two core clusters. The threads meet twice per
block; twice more per sample while hammers or loud strings are in play, and three times per sample on the live board.
`py/budget.py` holds every part with its source and prints the tables here and below. A buffer that must never be
late may take at most 17.2 µs a sample in the median (ADR-0012, test 9), because the slowest buffers take about 15%
more.

### 5.2 The parts

µs per sample on one core. "Measured" is this ADR's prototype or the engine; "their ADR" is what that ADR's prototype
measured, on top of strings that go sample by sample, so these are estimates here. In brackets: with question 2. The
live board takes the place of the simplified one with 14 µs of work for the strings' group and 11.3 µs a sample on
each of its own four threads (14.3 on three; ADR-0012).

| Part | At rest | Ten loud notes ringing | Pedal moving | Ten hard blows | Whole piano's knob | From |
| --- | --- | --- | --- | --- | --- | --- |
| Strings | 9.5 | 9.5 | 9.5 | 9.5 | 25 | measured |
| Their dampers | 15.4 (0.1) | – | 17.4 | – (13.2 without pedal) | – | measured |
| Bridge and simplified board | 2.9 | 2.9 | 2.9 | 2.9 | 2.9 | measured |
| Ten hammers and their strings | – | – | – | 8.5 | – | measured |
| Two simple microphones, tail, case | 1.0 | 1.0 | 1.0 | 1.0 | 1.0 | ADR-0003 |
| *Milestone 4:* partials above the 96th | 5.6 | 2.1 | 5.6 | 2.1 | – | measured per partial |
| The stretching force (ADR-0006) | – | 4.7 | 4.7 | 29.5 | – | their ADR |
| Motion along the strings (ADR-0009) | 2.2 | 17.6 | 17.6 | 18.7 | 2.2 | their draft |
| Four microphones (ADR-0007) | 9.4 | 9.4 | 9.4 | 9.4 | 9.4 | their draft |
| The air (ADR-0008) | 1.0 | 1.0 | 1.0 | 1.0 | 1.0 | their draft |


### 5.3 The sums

Milestone 3 is the table of section 1. Milestone 4 with everything on:

| µs per sample, of 20.8 | Simplified board, four cores | ... eight cores | Live board, eight cores |
| --- | --- | --- | --- |
| At rest | 13.6 (8.7 with question 2) | 7.8 | 13.8 |
| Ten loud notes ringing | 14.2 | 8.9 | 14.0 |
| ... while the pedal moves | 19.7 | 11.7 | 19.5 |
| Ten hard blows under the pedal, 1 to 3 ms | 23.3 | 13.4 | 23.1 |
| ... with the dampers down | 27.5 (23.3) | 15.6 | 27.3 (23.1) |
| A knob for the whole piano | 12.7 | 7.4 | 13.8 |

The blow is short, and a buffer is computed as a whole. With ten hammers on their strings for 3 ms, and the notes
ringing for the rest of the buffer, the mean is 23 µs a sample at 128 samples, 19 at 256 and 17 at 512, on either
board.

Two things about these sums. Ten hammers within the same millisecond is what a sequencer plays; two hands spread such
a chord over 10 to 30 ms, and then three or four hammers touch at a time. And ADR-0006 runs each small step of a loud
blow two to three times, because the bridge's answer is known only afterwards. With ADR-0016 and blocks one run looks
possible. Nobody has designed it yet. It would bring the hard chord from 23 to 17 µs, more than any setting of
section 7 that keeps the stretching force. It is the first thing to try when milestone 4's strings are built.

## 6. What saves time and changes nothing in the sound

In the order of what they bring, on one core unless it says otherwise:

| | Saving | Brings, µs per sample | State |
| --- | --- | --- | --- |
| 1 | Strings in blocks | 78 → 13 under the pedal, 81 → 29 at rest | question 1 |
| 2 | A touch stays in its string (ADR-0016) | makes 1 possible for struck keys; ten hard blows 109 → 22 together with it | approved, next step |
| 3 | One run of the small steps under a loud hammer | about 22 in a hard chord; 23 → 17 on four cores | an idea, milestone 4 |
| 4 | Damped strings by their own partials | 15 at rest | question 2 |
| 5 | Eight cores in the buffers in which hammers touch, with the simplified board | 23 → 13 in milestone 4's hard chord | with 1; ADR-0012 has the second group's rules |
| 6 | Microphones on whichever thread has time | up to 9.4 off the audio thread | with ADR-0007 |
| 7 | The quiet keys (P2 and the step after it) | 81 → 40 at rest | being built; 1 takes its place |
| 8 | The whole piano sleeps when nothing sounds (A4) | all of it, in silence | being built |
| 9 | Fewer small steps with ADR-0006's corrected blow | a tenth of them: some 4 in milestone 4's hard chord | with ADR-0006 |
| – | The threads' second schedule (ADR-0003's S2 and S3, step P4) | a few of 17 on four cores, by ADR-0003's estimate | 1 replaces it |

## 7. What a live preset may leave out

A live take must play the same notes as its render. So a setting is chosen before you play. It never changes by
itself because the Mac is busy, and it changes nothing about when a note begins or ends. The plug-in keeps two sets
in a project, *live* and *offline*, and takes the second whenever the host renders. The savings are for milestone 4
on four threads.

| Setting | Saves in a hard chord / while ten notes ring | What you would hear |
| --- | --- | --- |
| Buffer of 256 samples instead of 128 | 4 µs in a hard chord | Every note 2.7 ms later, as if you sat one meter further away |
| Motion along the strings up to 8 kHz only, from partials up to 4 kHz | 1.3 / 1.1 µs | 7 to 9 dB less from 8 to 16 kHz in the first half second of a very loud note between C2 and C3; that band is 40 to 60 dB below the note there. Below 8 kHz at most 2 dB, and that only in the pull along the string |
| ... up to 4 kHz only, from partials up to 2 kHz | 2.2 / 2.2 | Also part of the ring from 4 to 8 kHz: 3 to 5 dB less on loud notes from E1 to C3, 16 dB on A0 |
| No motion along | 4.9 / 4.6 | None of that ring, and the bass different in every band, on A0 by up to 7 dB below 4 kHz |
| Two microphones instead of four | 0.7 / 0.7 | Fewer places to mix |
| Microphones computed at half the points | 0.7 / 0.7 | At 2 m an error 10 dB below the sound at 16 kHz, 33 at 8 kHz |
| 96 partials at most | 0.6 / 0.6 | A little less sheen in the lowest octave, 50 dB below the note |
| No stretching force | 12.7 / 6.2 | Loud notes start in tune instead of up to 15 cents sharp; the tail's balance shifts by up to 2 dB. No motion along either |
| The simplified board instead of the live one | four of the eight cores | How long partials ring, typically 15 to 130% off; the halo under the pedal 16 to 23 dB too weak above 2 kHz (ADR-0012) |

Microphones and high partials save so little that nothing should be taken from them. The force and the board are what
one hears. That leaves the buffer and the top of the motion along the strings.

**The preset I recommend, "Live":** the live board on eight cores, a buffer of 256 samples, everything on, with the
motion along the strings up to 8 kHz. Ringing notes then ask for 14 µs a sample and the hardest chord for 18. That is
inside the 20.8, but above the 17.2 that leaves room for a slow buffer, so beside other programs such a chord may
still click until the small steps get by with one run (5.3). Whoever hears that takes 512 samples, or the next line
of the table. For a session with many other tracks there is "Live, small": the simplified board on four cores, the
rest the same.

In milestone 3 none of this is needed. There the preset is the accurate piano on the simplified board, or on the live
one once it is built, with any buffer from 64 samples up.

## 8. What changes in approved texts

| Text | Today | Then |
| --- | --- | --- |
| DESIGN.md, port contract | a port answers `flow_free` and `Y0` for the end of the present sample | the same, and besides: a linear body may answer for a whole block, with its free flows for the next $B$ samples and its *lag tables*, what a unit push at one port does at another $r$ samples later. Both forms give the same step |
| DESIGN.md, per-sample schedule | every awake resonator computes `flow_free` in each sample | the coupled system is still solved in every sample. A string that nothing touches, and the simplified board, compute their free flows for 16 samples at once and take in the block's pushes at its end |
| DESIGN.md, threading | "the threads synchronize within each sample" | twice per block; within each sample only while hammers or loud strings are in play. The coupling stays per sample, with no delay |
| DESIGN.md and CLAUDE.md, state (question 2) | place and speed of each mode, never a filter's memories | one exception: a string under a resting damper is kept by the partials that string and damper have together. Place and speed of each free partial follow by a table |
| ADR-0003 2.1 | the parallel step is Level 0 | blocks are one Level 1 step, through the gate. After it the golden digests are made anew, once, and everything that follows is Level 0 again against the new step |
| ADR-0003 4.3, schedules S1, S2, S3 | S1 built, S2 the target, S3 an option | S1 stays, for bodies that cannot go in blocks and as the reference. S2 and S3 are not built. In their place: one phase for heads, tails and the board's parts, and the spine on the audio thread |
| ADR-0003 4.4 to 4.6 | live set, contacts on the solver, passes for small steps | stay for S1. In blocks a struck key is solved by itself (ADR-0016) |
| ADR-0003 4.8 | ticks between sub-blocks of up to 32 samples | the same; the short sums of moved dampers belong to the thread that owns the string |
| ADR-0003 4.9 | outputs on a trailing thread | the same, once per block |
| ADR-0003 4.10 | multi-sample forms "not now" | the block form is adopted, with this ADR's answers to the three objections |
| ADR-0003 9.1 | P1.2 the frozen reference, P1.3 S2's order in series, P1.4 the interleaving executor, P4 schedule S2 | P1.2 stays and gains importance: it is the gate's reference. P1.3 falls away. P1.4 stays, with units of one phase per block. P4 becomes this ADR's steps |
| ADR-0003 5.2 to 5.5 | the job protocol, waiting, late workers | stay. A job has two phases per block instead of three per sample |
| ADR-0004, L0 | kernels for the full board, sample by sample | products of matrices, blocks of 16, offline |
| ADR-0012 6.2, 7.2, 11 | the strings' group plays sample by sample, on four threads; the second half waits for faster strings | it plays in blocks, on three threads or four. With blocks built the condition is met |

## 9. Order of work

After the measurement night and ADR-0016's step. The steps keep `main` playable: until the gate has passed, blocks
are an option of the plan that is off.

1. **Tables and kernels**, one thread: free strings, resting dampers, the simplified board, the spine. The gate
   against the frozen step; benchmarks before and after.
2. **What moves:** the pedal's short sums, the tick grid, buffers that end inside a block, sleep, audits.
3. **Struck keys in the spine**, a strike at any sample.
4. **The gate on the whole piano, then blocks on by default,** and the digests anew, once.
5. **The jobs:** one phase per block, struck keys shared, 1 to 8 threads with the same bits; the thread benchmark.
6. **The live board's second half** (ADR-0012, steps 3 to 5), its strings' group in blocks.
7. **Damped strings by their own partials** (question 2).

In milestone 4: moving numbers in blocks of four with ADR-0013's and 0014's step; loud strings sample by sample with
ADR-0006's; the presets of section 7. The full board takes its products of matrices whenever its session is ready.

## 10. Tests

| Test | Passes when |
| --- | --- |
| LV1 The gate | the bridge's motions, contact forces, outputs and final states over T21's scenes and ten-key chords, against the 32-digit step: the blocks' rms and largest error at most the frozen step's, over 1 ms, 20 ms and the whole run |
| LV2 No drift | ten seconds under the pedal: the bridge's motion within $10^{-11}$ of the frozen step's, and the error against 32 digits no larger at the end than after one second |
| LV3 Energy | T3's balance per block below $10^{-9}$, audited sample by sample in one block of 100 |
| LV4 Same bits | 1, 2, 3, 4, 6 and 8 threads; buffers of 1 to 1,024 samples, also changing ones; late and absent workers |
| LV5 Any sample | a strike, a release and a pedal move at each of the 32 places of a tick, against the frozen step |
| LV6 Pedal | half pedal, slow and fast moves, a release under a loud chord: as LV1 |
| LV7 Own partials | every damped string: as LV1; there and back 100 times without a trace above LV1's bound; the largest projector below 100, else that string keeps its damper's kernels |
| LV8 Time | a quiet Mac, buffers of 128: the table of section 1 within 20%, and the median of every scene of milestone 3 at most 17.2 µs on four threads |
| LV9 Presets | a render of a live take with the offline set has every note at the same sample; no setting changes while playing |

## 11. Risks

- **The measured times are from a busy Mac, and several threads are computed.** If four threads turn out half as good
  as 5.1's rule, milestone 3 still fits. The quiet measurement comes before anything is built.
- **More forms of the same thing.** Free, damped, struck, moving, loud: five kinds of string, each with kernels and
  tests. The frozen step checks them all against one.
- **Milestone 4's figures** come from prototypes whose strings go sample by sample. They are estimates until its
  strings are built on this form.
- **Strings that never rest.** A piece that keeps every knob moving, or every string loud, falls back to blocks of
  four or to single samples. It then costs what 5.2 says, never more than today.

## 12. Questions

**Q1. Strings in blocks?** (a) *Yes*, right after ADR-0016's step, in place of S2 and P4: *recommended*. It is the
largest saving there is, and everything later stands on it. (b) Yes, but after P4 as planned; P4 would be built and
thrown away. (c) No. With P4 the piano of milestone 3 then just about fits on four cores, and milestone 4 does not.

**Q2. Damped strings by their own partials?** (a) *Yes*, as step 7: *recommended*. Half the load in normal playing,
the same accuracy, for one exception to the rule about stored state. (b) No: at rest the piano takes 29 µs of one
core instead of 14.

**Q3. The live preset?** (a) *As in section 7: recommended.* (b) Nothing at all left out: then the hardest chords
need a buffer of 512 samples until the small steps get by with one run. (c) Lighter: motion along the strings up to 4
kHz, for a buffer of 128 in all but the hardest chords. You can hear the difference on your own playing before
milestone 4 is finished, and change your mind then.

*Decided unless you object (minor):* the length of 16; blocks on the control tick's grid; new short sums at ticks;
new tables in the background, four strings a tick; the energy audit by single samples beside the block; eight threads
with the simplified board only in buffers in which hammers touch.

## Appendix A: derivations

### A.1 One string

Let $x=(q,v)$ be a partial's place and speed, measured from the string's end. The engine's step for it is
$x^+ = Ax + b\,\delta$, where $\delta$ is the change of the end's speed in the sample, and what it pushes on the
bridge is $c^{\mathsf T}x$. After $r$ samples

$$c^{\mathsf T}x(r) = c^{\mathsf T}A^r x(0) + \sum_{j<r} c^{\mathsf T}A^{r-1-j}b\;\delta(j).$$

*Head.* The first term, $z(r)$, obeys $z(r{+}1) = t\,z(r) - p\,z(r{-}1)$ with $t$ the trace and $p$ the determinant
of $A$ (Cayley and Hamilton). That is two multiplications per sample. Only its sum over the string's partials is
kept. *Spine.* Summed over the partials, the factors of the second term are one number for each lag,
$h(r)=\sum c^{\mathsf T}A^{r-1}b$. Strings on the same row of the bridge share $\delta$, so their $h$ are added too.
*Tail.* With $s(m) = \delta(m) + t\,s(m{-}1) - p\,s(m{-}2)$ the state at the block's end is

$$x(B) = A^Bx(0) + b\,s(B{-}1) + (A-t)\,b\,s(B{-}2),$$

because $A^k = u_{k+1} + u_k(A-t)$ with $u_k = t\,u_{k-1} - p\,u_{k-2}$, $u_0=0$, $u_1=1$. This covers any number of
small steps: for a free string they are one map per sample.

### A.2 A damper

A resting damper pulls at one place with $e = -g\,a^{\mathsf T}x$ in each small step, where $a$ reads the string's
speed there. In a block the unknowns $e(i)$ follow one after the other from the free string's speed at the place and
the string's answers $\ell(r)=\sum a^{\mathsf T}A^r b_d$ to its earlier pulls. Solved once for the block's start
state, and once ahead of time for a unit move of the bridge, that gives the damped string's own $h(r)$. The bridge
sees no difference.

*Own partials.* With its damper the string's small step is $M = A - g\,b_da^{\mathsf T}$, all partials together. Its
eigenvalues solve

$$1 + g\sum_n a_n^{\mathsf T}(z-A_n)^{-1}b_n = 0 .$$

A pair with sum $s$ and product $p$ moves in the plane of $u_0=(A^2-sA+p)^{-1}b_d$ and $u_1=Mu_0$, both real. From
the left the same with $a$. In that plane $M$ is a 2 by 2 matrix, and the string is a sum of such pairs, as a free
one is. Starting values come from LAPACK; Newton's method on the equation above, in 32 digits, makes them exact. The
planes' bases are made orthonormal with place counted times the partial's angular frequency, so that place and speed
weigh alike. The largest norm of a projection onto one of the planes is then 7.9 over all 354 damped strings (each
direction of swing counted), and none of them is damped so strongly that a partial stops swinging. In metres and
metres per second the same matrices have a condition number of $3\cdot10^5$, which says something about units and
nothing about the string.

### A.3 Rounding

- A slow partial has $t$ close to 2, and the head would subtract nearly equal numbers. Partials below 1.9 kHz (a
  quarter of all, an angle under 0.25 per step) go by differences instead: $u^+ = pu - (1+p-t)z$, $z^+ = z+u^+$, with
  $1+p-t$ computed exactly and rounded once. The tail likewise.
- $A^{16}$ is applied to every block, so its own rounding would add up. It is stored as a sum of two doubles.
- All tables are made with 32 digits and rounded once.

With tables in plain double and no differences the errors over the first millisecond were 1.8 times the engine's;
with all three 0.45, and 0.33 with the board in blocks as well (`out/rounding_40.txt`).

### A.4 The bridge

Each row's speed is carried through the block from the forces, with the rounding of the sum kept beside it, and taken
anew from the board's modes at each block's start, by a sum in 32 digits. So the string's idea of the bridge's motion
never drifts from the board's: the condition of ADR-0001 3.4. The board's 32 heavily damped high-band elements touch
one row each and die within a few samples. They stay sample by sample; in tables they would be differences of large
numbers.

### A.5 Moving numbers

If $A$ changes with every sample, the answer to a move depends on both samples, $h(m,j)$, not only on their distance.
A block of $B$ needs $B(B{-}1)/2$ sums per string: six for four samples, 120 for sixteen. Hence blocks of four.
