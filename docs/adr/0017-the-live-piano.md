# ADR-0017: The piano, live

- Status: accepted on 2026-12-23, the day it was proposed: questions 1 and 2 as recommended; question 3 is answered
  by ear when both can be heard (section 11). Steps 1 to 4 and 6 of section 8 are built (2026-12-25), as an option
  of the piano that is off.
- Decides: how the strings are computed, so that the whole piano plays in real time on your Mac; what becomes of the
  threads' schedule of ADR-0003; what gives way first in live playing.
- Changes how a string and the bridge talk to each other (the port contract). Its results agree with today's to
  rounding and not bit for bit. Question 2 makes an exception to a rule in CLAUDE.md. Appendix B lists every text
  that changes.
- Builds on ADR-0001 (modes, contacts), ADR-0002 (bridge, dampers, small steps), ADR-0003 (threads), ADR-0012 (the
  live board), ADR-0013, ADR-0014 and ADR-0016. Milestone 4's strings, microphones and air (ADR-0006 to ADR-0009)
  enter with what their own prototypes measured.
- Evidence: `artifacts/adr0017/`, which is not in the repository. Its `INDEX.md` says which program makes which
  number. The main program takes over the engine's whole piano (`main` f335858 with ADR-0016's patch) at any moment
  and carries on in the new form, so that the two can be compared sample by sample.
- Numbers: 48 kHz, an M2 Pro. Times on one core were measured on a busy Mac, as the fastest of many short pieces.
  Times on several cores are computed from them by one rule (5.1). On the morning of 24 December a quiet quarter of
  an hour measures them; until then they are estimates.

## 1. In one page

You asked whether you can play this piano live. **Yes: the whole piano of milestone 3, with nothing left out, on four
of your Mac's eight fast cores.** It takes one change in how the strings are computed, and you will not hear that
change. The times on one core are measured. Those on four are computed from them and will be measured before anything
is built. With everything that milestone 4 adds the piano needs all eight cores, and loud playing then reaches the
limit of this Mac.

**Where we stand.** At 48 kHz a new sample is due every 20.8 µs. For a buffer that must never come late a sample may
take 17.2 of them, because some buffers take longer than others (ADR-0012). The whole piano takes about 80 µs a
sample on one core today. The savings that are being built now bring that to 40, and four cores, by estimate, to 17.
That leaves no room at all, and a hard chord needs more.

**The change.** Today the program visits each of the piano's 18,768 partials in every sample. But as long as no
hammer touches a string, its next 16 samples follow from its present motion and from one thing more: how the bridge
moves its end. What such a move causes one, two or fifteen samples later is always the same. It can be worked out
beforehand, as a short row of numbers. So the program can do a string's partials 16 samples at a time, as if the
bridge stood still, and add what the bridge does by a short sum.

That is the same calculation in another order. After a second the bridge moves as in today's engine to twelve digits.
Nothing comes late: a key speaks in the very sample in which it is struck, and a buffer may have any length.

| µs per sample; 17.2 is safe | Today, one core | In blocks, one core | In blocks, four cores |
| --- | --- | --- | --- |
| At rest, every damper on its string | 81, soon 40 | 35, or 14 if you say yes to question 2 | 12, or 5 |
| Everything ringing under the pedal | 78, soon 40 | 13 | 5 |
| The pedal moving | | 38 | 12 |
| Ten hard blows at once, for up to 3.5 ms | 109, soon 58 (eight keys, the first 8 ms) | 27 | 10 |
| The same without the pedal | | 46, or 28 | 15, or 10 |
| The same while the pedal moves | | 49 | 16 |

**What that buys.** The live board of ADR-0012 fits beside these strings on the other four cores. (Only ten hard
blows without the pedal come out just above the limit, 17.6, unless you say yes to question 2.) And milestone 4
becomes possible. Its strings behave differently when they are loud: they tighten as they swing (the *stretching
force*, ADR-0006), and they also swing along their own length, which gives loud bass notes a metallic ring (the
*motion along*, ADR-0009). Such strings cannot run ahead in blocks. With the simplified board on eight cores the
piano still plays loud music with the pedal, 12 to 16 µs. Ten keys at full force at once just reach the limit (17);
on top of other loud notes, or while the pedal moves, they pass it (21). The live board needs four of the eight cores
for itself. Beside it soft and middling playing fits, and loud playing without much pedal nearly does (19). A pedal
that moves under loud notes does not (25 to 27). There something must give way.

**What I ask you** (section 11 has the choices and your answers of 2026-12-23: yes to the first two, the third later):

1. *Strings in blocks.* May the strings, and the simplified board, be computed 16 samples at a time? The results then
   agree with today's to rounding, no longer bit for bit. It comes right after ADR-0016's step and takes the place of
   step P4, a better way to share each single sample among the threads, which is then not built. With it go three of
   your answers of 7 December (section 11). **Yes**, I recommend.
2. *Damped strings by their own partials.* A string with a damper on it has partials too, only others, which die
   quickly. May the program keep such a string by those, instead of by the free string's? The piano at rest then
   costs less than half, and the sound stays the same. I ask because CLAUDE.md wants the place and speed of each mode
   stored, and these are the places and speeds of string and damper together. The price is 80 MB, and 3 seconds of
   one core in the background after each change of tuning. Without it, loud chords that are held without the pedal do
   not fit in milestone 4 on four cores, nor beside the live board. **Yes**, as the last step.
3. *What do you give up first, when milestone 4 is there and you play live?* It is a setting that you choose before
   you play; nothing changes by itself, and offline everything is computed. I recommend: **the motion along the
   strings**. The live board, all partials, the stretching force and four microphones stay, with a buffer of 256
   samples. Two loud hands then fit (14 µs). Loud notes under a moving pedal stay above the safe limit even so (20 to
   22). For music that is loud and pedalled throughout there is a second setting, the simplified board with
   everything on. You can answer this one later, by ear.

**What stays as it is:** the model and all its numbers, the contact laws, how a mode is stepped, the plug-in's
targets, and the accurate form as the default of every offline render.

## 2. Where the time goes

Three things make the piano slow today, and the arithmetic itself is none of them.

- **The way to memory.** In every sample the program fetches six numbers for each of 18,768 partials, does a few
  multiplications with them and puts two back. That is close to a megabyte, 48,000 times a second. Blocks need about
  half as many multiplications and take a sixth of the time.
- **Small steps.** The hammers of 48 keys need two to five small steps per sample to come out right (ADR-0002).
  Between blows the strings of these keys take the whole sample at once, but on a longer path through the program.
  That path is two thirds of the piano's time at rest.
- **Meetings.** The threads must meet five times in each sample, because every string waits for the bridge and the
  bridge for every string. One meeting takes 0.1 to 0.5 µs, and all wait for the last to arrive.

Blocks cure the first and the last, and the second falls away with them.

## 3. Strings in blocks

### 3.1 How it works

Take one string and a *block* of 16 samples. Each partial is a little swing. What it pushes on the bridge, one sample
after the other, follows from its place and speed at the start of the block, as long as the string's end stays where
it is. The bridge moves the end, though, by a small jump of its speed in each sample. The partials answer that jump
in the samples after it. The answer of all of them together is one number for each sample since: 15 numbers per
string, computed once and for all.

A block then has three parts: *head*, *spine* and *tail*.

```text
samples        0  1  2  3 ... 15 | 16 17 18 ... 31 |
strings      [head: all 16 at once]   [tail, next head]   [tail, ...     any thread, each string by itself
bridge       [spine: 0, 1, 2 ... 15]                  [spine: 16 ...     one thread, sample by sample
threads meet ^                    ^                   ^                  twice in 16 samples
```

- **Head.** Every partial runs 16 samples ahead by itself. All that is kept is the string's sum for each sample.
- **Spine.** Sample by sample the bridge is solved with the board, as today. A string enters with two things: its sum
  from the head, and what the bridge's own moves since the start of the block have caused in it, at most 15 products.
  On the simplified board the strings of one bridge segment share its motion, so one sum serves them all. On the live
  board every string has its own, 3,500 products a sample in all, about half a microsecond on one core.
- **Tail.** Every partial takes in the 16 moves of its end at once. The tail of one block and the head of the next
  are done together, so a string's numbers are fetched once in 16 samples. The formulas are in A.1.

Nothing is guessed and nothing is late. The bridge still feels every string in the same sample, as DESIGN.md asks
("no unit delays inside a cluster").

ADR-0003 knew this form and set it aside (its 4.10): moving dampers change the short sums all the time, the board
stays serial, the bridge's motion is known only up to rounding, and blocks cost more work than they save in meetings.
The first costs 3 µs a sample on one core while the pedal moves (3.3). The next two have remedies (section 4, A.4).
The last left out the way to memory, and that is where the time is.

### 3.2 Is it the same sound?

In exact arithmetic it is the same step. In a computer the sums are rounded in another order. ADR-0003 calls that
Level 1: "the same equations, rounded differently". I compared the 32 motions of the bridge with today's engine,
always from the same moment of its piano.

| Scene | Largest difference of the bridge's motion, relative to its largest motion |
| --- | --- |
| Ten loud notes ringing under the pedal, one second | $3.0\cdot10^{-13}$ |
| The same keys held, dampers on all others, one second | $5.8\cdot10^{-13}$ |
| At rest, every damper down, one second | $8.5\cdot10^{-14}$ |
| The pedal goes down and up, 0.2 s | $1.7\cdot10^{-13}$ |
| A hard C4 and four hard ten-note chords, 20 ms | $3\cdot10^{-15}$ to $4\cdot10^{-14}$; the ten lowest keys $3\cdot10^{-12}$ at first |

(The ten lowest keys: there the engine's own solver for the hammers stops as soon as it is within that distance.) The
place and speed of every single partial agree to $7\cdot10^{-12}$ of the largest after a second.

Who is right where they differ? I ran the same step with 32 digits instead of 16 and measured both against it, from
40 starts. The blocks are nearer to the exact result than today's engine:

| Error of the blocks, as a share of the engine's own rounding error | Over 1 ms | Over 20 ms |
| --- | --- | --- |
| Under the pedal | 0.16 | 0.04 |
| Ten keys held | 0.15 | 0.02 |
| At rest | 0.35 | 0.19 |

The moving pedal gives 0.04 to 0.21 (three starts). Struck keys give 0.6 to 0.9 in the middle of 16 chords, single
chords up to 2. That holds with the engine's own contact law as it is. A quicker way to compute it was five to ten
times worse than the engine, so the law stays as it is.

*As built (2026-12-25, section 8's steps 2 to 4; the whole piano with its dampers of two points, step 1's gate with 40
starts and more in each scene; the largest value of the three rates 44.1, 48 and 96 kHz):*

| Error of the blocks, as a share of the engine's own | Bridge, 1 ms | Bridge, 20 ms | Felts' forces, 20 ms | Microphones, 20 ms | Every state at the end |
| --- | --- | --- | --- | --- | --- |
| Ringing under the pedal | 0.34 | 0.38 | – | 0.08 | 0.39 |
| Held, the other strings damped | 0.53 | 0.41 | – | 0.10 | 0.42 |
| At rest | 0.44 | 0.34 | – | 0.08 | 0.25 |
| The pedal moves | 0.51 | 0.41 | – | 0.10 | 0.41 |
| Three keys struck at once | 0.43 | 0.34 | 0.08 | 0.10 | 0.19 |
| ... and let go within a millisecond | 0.48 | 0.38 | 0.07 | 0.10 | 0.21 |
| ... at any sample of a tick, every fourth time with the left pedal | 0.23 | 0.05 | 0.01 | 0.03 | 0.04 |
| ... three times in 40 ms | 0.26 | 0.03 | 0.01 | 0.02 | 0.02 |

*Over a minute of notes, releases and pedals (LV2)* the blocks' error does not grow: $1.4\cdot10^{-15}$ of the present
loudness in the first ten seconds and $0.9\cdot10^{-15}$ in the last ten. The engine's own grows from
$3.3\cdot10^{-12}$ to $8.8\cdot10^{-12}$. (It holds a resting hammer a metre away from its strings, and beside a metre
a double tells two distances apart to $10^{-16}$ m only. The blocks keep the metre apart.)

You made it a condition for every Level 1 change that the new form be no further from the exact result than the old.
This test is ADR-0003's *accuracy gate*. Ringing, held and resting strings pass it, judged by the bridge's motion.
For the moving pedal and for chords there are fewer starts than the 40 that the gate asks for, and they look right.
The full number, the outputs, the contact forces, the energy and a run of ten seconds follow before blocks become the
default (LV1). What makes the blocks accurate is in A.3.

**What takes the place of "bit for bit".** So far every change of the parallel step had to leave every bit as in the
serial step. That test ends here, for this one step. In its place stand the gate, against the step as ADR-0016 leaves
it, which stays in the test program for good; the energy balance, which must close as today; and, as today, the same
bits for any number of threads and any buffer size. Every sum has one fixed order. (Checked on one and two threads in
six scenes.)

### 3.3 What can happen inside a block

| Event | What the program does | One core, µs per sample | Tried? |
| --- | --- | --- | --- |
| **A key is struck, at any sample** | Only the key's own one to three strings leave their block. They take their steps to that very sample one by one and go on from there. No other string notices | once per blow 1 to 5 µs (estimate) | chords at a block's start; other places in a small model |
| **Its hammer is on the strings** | The key moves into the spine. ADR-0016 keeps a hammer's push in its string for the length of a sample. So each key is solved by itself, small step by small step, against the short sums of its strings. Struck keys are shared among the threads, which meet twice a sample meanwhile | 0.4 to 1.4 for each key | yes |
| **The hammer flies back** | It may touch once more: 17 of the 88 keys do that at full force, up to 3 ms later. So the key stays in the spine until the hammer is caught, 3 to 50 ms after the last touch | 0.4 for each key | yes |
| **A damper rests on a string** | Its two dashpots (ADR-0016, section 7) are unknowns in each small step. They depend on the string's own past alone, so they are solved within the string, by short sums (A.2) | 22 for all 69 dampers, against 9.5 for all strings (3.4) | yes, with one dashpot; the second by itself |
| **The pedal moves, or half a pedal** | The partials do not change, only the short sums. They are made anew at each control tick, every 32 samples, from the dampers' new strength. The block before the tick is finished with the old strength | 3 more, for all dampers | yes |
| **A damper falls on a string whose hammer is still near** (every short note) | The string is solved in the spine with both (A.2) | as a struck key, and a little more | in a small model |
| **A knob turns** (tuning, losses; ADR-0014) | The partials' own numbers move in every sample. Such strings go in blocks of four. The six short sums that a block of four needs are formed anew each time (with a damper on the string 24 to 66). When the knob rests, new tables are made in the background | the whole piano: 25 instead of 9.5; at rest, with the dampers, about 57 instead of 31 (estimate) | one free string, exact to $3\cdot10^{-15}$ |
| **A string is loud enough to stretch** (ADR-0006, ADR-0009) | Its partials feel each other, so it cannot run ahead. It goes sample by sample, and the threads share such strings. Once it is soft it is in blocks again | section 5 | no |
| **A string swings as far as its resting hammer; something rattles on it** (milestone 6) | At each block's edge a bound tells whether the two can meet in the next 16 samples. If they can, the key goes into the spine, as if struck. (A rattle close to the bridge is solved with the bridge: ADR-0016, section 6) | as a struck key | no |
| **Microphones, the air** | A microphone listens to the board, so its sum runs ahead with the board's modes, and the strings' forces are added when a block is done. The bridge never waits for it. The air in the instrument is a few more modes on the board (ADR-0008) | as those ADRs say | no |
| **A new board fades in** (ADR-0014, 4.3) | For 0.2 s each string's end follows a mixture of two boards, so each string needs a short sum of its own | 2 to 4 (estimate) | no |
| **A push from elsewhere** (case, a transducer, straight on a string) | On the board it enters with a short sum of its own. On a string it is a hammer whose force is known | small | no |
| **A string falls asleep or wakes** | At a block's edge | nothing | no |
| **A buffer ends inside a block** | The spine stops there. The tail waits until the block is full. So the bits do not depend on the buffer | up to one block's work more in that buffer | no |
| **An audit of the energy** | The tail is taken sample by sample beside, for that block | only when asked | no |

A length of 16 fits the control tick of 32. Eight samples cost the same, and 32 cost a tenth to a fifth more, because
the bridge's own sums grow with the length.

*As built (2026-12-25, section 8's steps 3 and 4):* pedals, buffers and sleep as the table says. An audit goes by
samples, as it does today, and not by blocks: beside its block each string takes the samples one by one, and that copy
must balance in every one of them and end where the tail does. The same copy answers whoever asks for a string in the
middle of a block, its energy, its pickup, its distance from a resting hammer, and it is the way out when the motion has
to go back to the old step there. None of this changes a bit of the motion. A struck key does what the first three rows
say. It takes its strings as they stood at the block's start, goes through the samples since then on the few hundred
numbers that a hammer needs of them, and is at the sample of the blow; what the strings had said that they would push is
taken off the bridge's sums. When the hammer is caught they go back with the next block. Nothing that is played brings
the piano out of its blocks any more.

### 3.4 Strings under a damper

In normal playing most strings have a damper on them. In blocks these are the dearest part: 22 of the 35 µs at rest.
A damper pulls on all partials of its string together, and on the keys with small steps it does so twice a sample.

But a string with a felt resting on it is still a simple thing. It has partials of its own, only others than the free
string's: a little off in pitch, and dying within a fraction of a second. If the program keeps the string by *those*
partials, there is no damper left to compute. The string is then as cheap as a free one, whatever its small steps and
however many dashpots its felt has. This is no approximation. The felt still pulls on all partials together, exactly
as before; only the coordinates change.

*Is it as accurate?* Yes: the errors are those of 3.2, or a little smaller. The new partials are found once per
string, from an equation with one unknown (A.2), with 32 digits. The largest number by which any rounding could then
grow, on the way from one set of partials to the other, is 8.

*When the damper moves*, the string goes back to the free partials, by a table made beforehand, and its damper is
computed as in 3.3. When the damper lies on the string again, it returns. Going to and fro adds nothing beyond the
engine's own rounding ($2.6\cdot10^{-13}$). For the whole piano the way back takes 1.5 ms of one core. It can be
spread over 10 ms, 1 µs a sample on four cores: until its turn comes, a string stays with its own partials, and only
the change in its damper's strength is computed as in 3.3. (That is the same string, by algebra; I have not tried
it.) For a pedal that is held half-way there are no such tables. There the dampers are computed as long as it is
held.

*The price.* The tables take some 80 MB. To make them takes 3 seconds of one core for the whole piano, 8 ms a string,
after loading and after every change of tuning, losses or dampers. That runs in the background, and until it is done
the damper is computed as in 3.3. And what is stored for such a string is no longer the place and speed of the free
string's partials, but of those that string and damper have together. CLAUDE.md asks to "store mode state as physical
(q, q_dot), never as direct-form filter memories". These are places and speeds too, so energy and retuning stay well
defined: those of the free partials follow by the table and the bridge's speed. But the rule was written with the
free string's modes in mind, so I ask you.

*What it is good for.* It halves the average load, which matters beside a session full of tracks. In milestone 3
everything fits without it. In milestone 4 it does not: ten loud keys that are held without the pedal ask for 23 µs
on four cores without it, and for 16 with it. It does not help while the pedal moves.

## 4. The boards

A board can go in blocks as well. Its modes run ahead by themselves, and what the strings' forces of the last samples
do at the bridge comes from tables: for each earlier sample one number for each pair of the bridge's motions. Whether
that pays depends on the number of motions, because the tables grow with its square.

| Board, with the new plate | Motions of the bridge, modes | One core, sample by sample | In blocks of 4 | 8 | 16 | 32 |
| --- | --- | --- | --- | --- | --- | --- |
| Simplified | 36, 256 | 2.3 µs | 1.2 | 1.3 | 1.5 | 2.2 |
| Live (ADR-0012) | 132, 1,884 | 66 µs | 32 | 30 | 32 | 41 |
| Full (ADR-0004) | 468, 7,835 | 1,170 µs | 590 | 520 | 520 | 650 |

(The products alone, in a test program, on a busy Mac. The form that goes sample by sample is a plain one.)

- **The simplified board** goes in the strings' blocks of 16. With the bridge it takes 2.9 µs of the piano's time.
- **The live board stays as you approved it**: blocks of four, one block ahead, on a group of four threads of its
  own. Longer blocks bring nothing. What changes is the strings' group beside it:

| Milestone 3 on the live board, eight cores, µs per sample (the later of the two groups) | Dampers computed | With question 2 |
| --- | --- | --- |
| Ten loud notes ringing | 11.3 | 11.3 |
| At rest | 14.2 | 11.3 |
| The pedal moving | 15.2 | 15.2 |
| Ten hard blows without the pedal | 17.6 | 12.3 |

  ADR-0012 ties the second half of its work to a measurement: at most 14.4 µs at rest. By 5.1's rule that is met.
  Whether three threads could do for one of the groups, and leave cores to the host, has to be measured too. ADR-0012
  found that smaller groups do not stay on a core cluster each.
- **The full board, offline.** In blocks of 16 a render takes less than half the time on one core. It still does not
  run live (ADR-0012, 7.3). The fast kernels that ADR-0004 planned for it give way to products of matrices.
  **Amended 2026-12-28 by ADR-0021:** in blocks of 32, with its answers and the strings' solved beforehand, it does
  run live. It falls asleep two minutes after its last sound (section 6, line 8), and not while the host's transport
  runs.

## 5. What everything costs

### 5.1 The rule

Work on one core is measured. For $P$ threads I take

$$\text{time} = \text{bridge} + \frac{\text{everything else}}{\tfrac{3.5}{4}P} + \text{meetings}\times\text{0.15 µs}.$$

Four threads do the work of three and a half, as ADR-0006 and ADR-0009 take it. A meeting costs 0.45 µs for more than
four threads, because these sit on two core clusters. The threads meet twice per block; twice more per sample while
hammers or loud strings are in play; and three times per sample on the live board. The bridge alone takes 2.0 µs of
the 2.9 below. With the live board that is 0.4 µs, and the microphones go to the board's group, which has time for
them. Every further round of the motion along (one a sample) is one more meeting and 0.2 µs on one thread.
`py/budget.py` holds every part with its source and prints the tables here and on the first page. A buffer that must
never be late may take 17.2 µs a sample in the median, because the slowest buffers take about 15% more (ADR-0012,
test 9).

### 5.2 The parts

µs per sample on one core. In brackets: with question 2. "Their ADR" means what that ADR's prototype measured, so
here it is an estimate. With the live board leave out the row "Bridge and simplified board" and add 14.5 µs to the
strings' group; the board's own group takes 11.3 µs a sample.

| Part | At rest | Ten loud notes ringing | ... while the pedal moves | Ten hard blows, pedal down | From |
| --- | --- | --- | --- | --- | --- |
| Strings | 9.5 | 9.5 | 9.5 | 9.5 | measured |
| Their dampers | 21.7 (0.1) | – | 25.0 | – (without the pedal 18.6, or 0.1) | measured |
| Bridge and simplified board | 2.9 | 2.9 | 2.9 | 2.9 | measured |
| Ten hammers and their strings (the dearest of four chords) | – | – | – | 14.0 | measured |
| Two simple microphones, delay network, case (milestone 3 only) | 1.0 | 1.0 | 1.0 | 1.0 | ADR-0003 |
| *Milestone 4:* partials above the 96th | 7.0 (2.2) | 2.1 | 7.7 | 2.1 | by their number |
| The stretching force (ADR-0006) | – | 6.3 | 6.3 | 36 | their ADR |
| Motion along the strings (ADR-0009) | 2.2 | 17.8 | 17.8 | 24 | their draft |
| Four microphones (ADR-0007) | 9.4 | 9.4 | 9.4 | 9.4 | their draft |
| The air (ADR-0008) | 1.0 | 1.0 | 1.0 | 1.0 | their draft |

*As built (2026-12-26; the engine itself, one core, 48 kHz, medians on the quiet Mac):* the strings 8.4, their dampers
13.9 at rest, bridge and simplified board 1.0, the microphones and the network 0.15. The dampers have two points each
by now. They cost less because their pulls are formed by plain sums from an answer that is made once for each
strength, not found one after the other (`block_damper.hpp`). The simplified board has had 81 modes since its plate
became stiffer, instead of 227, and goes in blocks of 4 inside the strings' 16. So the whole piano takes 23.5 at rest,
9.5 with ten notes ringing under the pedal, 18.1 while the pedal moves and 21.4 with ten keys held. On four threads
step 8 measured 7.8, 3.3, 6.9 and 6.6, where the rule above gives 7.4, 3.4, 5.9 and 6.8. Ten hard blows take 17.5 a
sample over the first 128 under the pedal and 29.3 with the dampers down; on four threads, with ten hammers thrown
anew in every 256 samples, 5.5 and 9.8.

A knob for the whole piano makes 25 µs of the strings' 9.5 under the pedal, and some 57 of the 31 for strings and
dampers at rest. In milestone 4 it moves the partials above the 96th as well, a fifth more.

### 5.3 Milestone 3

The first page has the sums. All of them stay below 17.2 µs on four cores. Only a knob for the whole piano without
the pedal asks for more: 19 µs at rest, 22 during a chord of ten hard blows.

### 5.4 Milestone 4

With question 2 and with everything on, but for the last column. The simplified board on four cores takes the same as
the live board on eight.

| µs per sample; 17.2 is safe, 20.8 is all there is | Simplified board, eight cores | Live board, eight cores | ... without the motion along |
| --- | --- | --- | --- |
| At rest | 6 | 14 | 14 |
| Ten loud notes ringing | 10 | 16 | 14 |
| Two loud hands: three of eight notes are just being struck | 12 | 19 | 14 |
| ... while the pedal moves | 16 | 27 | 22 |
| Ten loud notes, the pedal moving | 15 | 25 | 20 |
| Ten hard blows at once | 17 | 30 | 23 |
| ... while the pedal moves | 21 | 38 | 31 |
| ... on top of ten other loud notes | 21 | 37 | 25 |
| A knob for the whole piano under ten loud notes | 13 | 21 | 16 |

The hammers stay on their strings for up to 3.5 ms. A buffer is computed as a whole, so what counts is the mean over
it. Over 256 samples ten hard blows ask for 15, 25 and 20 µs in the three columns, over 512 for 13, 21 and 17.

*Why loud strings are dear.* A string that stretches cannot run ahead, so it goes sample by sample, and in each
sample it is asked two or three times until its force fits. Each loud note between C2 and E5 that rings costs 2.2 µs
on one core, 0.6 on four; a loud A0 three times as much. A hard blow under the pedal stays loud for two to six
seconds. So on four cores some eleven loud notes may ring at once before a buffer is no longer safe, and on eight
cores with the simplified board thirty.

*What to do about it.* The first savings to try in milestone 4 are the three ideas at the end of section 6. They
bring the hard chord on the live board from 30 to about 24 µs. The rest is question 3, or a faster Mac.

## 6. What saves time and changes nothing in the sound

In the order of what they bring:

| | Saving | Brings, µs per sample | State |
| --- | --- | --- | --- |
| 1 | Strings in blocks | 78 → 13 under the pedal, 81 → 35 at rest, on one core | question 1 |
| 2 | A touch stays in its string (ADR-0016) | makes 1 possible for struck keys | approved, the next step |
| 3 | Damped strings by their own partials | 35 → 14 at rest, on one core | question 2 |
| 4 | Eight cores for milestone 4's strings with the simplified board | 30 → 17 in a hard chord | milestone 4; it asks to lift ADR-0003's limit of one core cluster, as the live board does |
| 5 | A step of the motion along is taken when it is off by $10^{-9}$ instead of $10^{-10}$ (ADR-0009, 4.6) | 2.6 on four cores with ten loud notes | with ADR-0009 |
| 6 | Microphones in whichever group of threads has time | up to 2.7 off the strings' group | with ADR-0007 |
| 7 | The quiet keys (P2 and the step after it) | 81 → 40 at rest, on one core | being built; 1 takes its place |
| 8 | The whole piano sleeps when nothing sounds (A4) | all of it, in silence | being built |
| – | Step P4: the threads' second schedule (ADR-0003's S2 and S3) | 2 or 3 of 17 on four cores | 1 replaces it |

And three ideas for milestone 4 that nobody has designed yet:

- *One run of the small steps under a loud hammer.* ADR-0006 runs them two to three times, because the bridge's
  answer is known only afterwards. That answer changes the string's stretch by so little that a correction to first
  order should do. It would save 5.5 µs of the hard chord on four cores.
- *Tighter sums for moving dampers*, several strings side by side and in blocks of eight while the pedal moves: up to
  1 µs on four cores.
- *Fewer small steps* with ADR-0006's corrected blow: a tenth of them.

## 7. What may give way when you play live

A live take must play the same notes as its render. So a setting is chosen before you play. It never changes by
itself because the Mac is busy, and it changes nothing about when a note begins or ends. The plug-in keeps two sets
in a project, *live* and *offline*, and takes the second whenever the host renders.

In milestone 3 nothing has to give way: the preset is the accurate piano, on the simplified board, or on the live one
once it is built, with any buffer from 128 samples up. For milestone 4 the choices are these. The savings are on four
threads.

| Setting | Saves in a hard chord / while ten loud notes ring, µs | What you would hear |
| --- | --- | --- |
| Buffer of 256 samples instead of 128 | 4.8 / 0 | Every note 2.7 ms later, as if you sat one metre further away |
| Motion along the strings up to 8 kHz only, from partials up to 4 kHz | 1.8 / 1.1 | 3 to 7 dB less from 8 to 16 kHz in the first half second of a very loud note between C2 and C3; that band lies 40 to 70 dB below the note there |
| ... up to 4 kHz only, from partials up to 2 kHz | 2.8 / 2.3 | Also part of the metallic ring from 4 to 8 kHz: 2 dB less on very loud notes from E1 to C3, 13 dB on A0 |
| No motion along | 6.9 / 5.4 | None of that ring. On very loud notes 4 dB less from 2 to 4 kHz on A0 and 2 on G2, besides the row above. From C4 up nothing to speak of, and in softer playing 2 dB at most |
| Two microphones instead of four | 0.7 / 0.7 | Fewer places to mix |
| Microphones computed at half the points | 0.8 / 0.8 | At 2 m an error 10 dB below the sound at 16 kHz, 33 at 8 kHz |
| 96 partials at most | 0.6 / 0.6 | A little less sheen in the lowest octave, 50 dB below the note |
| No stretching force, and so no motion along | 17.3 / 7.6 | Loud notes start in tune instead of up to 15 cents sharp; the balance of the dying note shifts by up to 2 dB |
| The simplified board instead of the live one | four of the eight cores | How long partials ring, typically 15 to 130% off; the halo under the pedal 16 to 23 dB too weak above 2 kHz (ADR-0012) |

Microphones and high partials save so little that nothing should be taken from them. The board is heard in every
note, the stretching force in every loud note, the motion along the strings in very loud bass notes.

**The preset I recommend for milestone 4, "Live":** the live board on eight cores, a buffer of 256 samples, all
partials, the stretching force and four microphones, without the motion along the strings. That is the last column of
5.4. Two loud hands fit. A pedal that moves under loud notes asks for 20 to 22 µs, more than is safe; the ideas of
section 6 take 1 to 3 off. For music that is loud and pedalled throughout there is therefore a second preset,
**"Live, loud"**: the simplified board on eight cores with everything on, the motion along included. It stays between
10 and 16 µs, and at 17 to 21 in the hardest chords.

## 8. Order of work

After the measurement night and ADR-0016's step. Until the gate has passed, blocks are an option of the plan that is
off, so `main` stays playable at every step.

1. **The gate itself:** the step with 32 digits (ADR-0003's P1.6; built 2026-12-25), and ADR-0016's step frozen beside
   it (P1.2).
2. **Tables and kernels**, one thread: free strings, resting dampers with two dashpots, the simplified board, the
   spine. Blocks of 8 and of 16 are timed, and one of them stays. (Built 2026-12-25: blocks of 16; an option of the
   piano, `PianoSpec::blocks`, which is off.)
3. **What moves:** the pedal's short sums, the tick grid, buffers that end inside a block, sleep, audits. (Built
   2026-12-25.)
4. **Struck keys in the spine:** a strike at any sample, hammers that come back, dampers that fall on struck strings.
   (Built 2026-12-25: with the option on, the piano plays everything in blocks.)
5. **The gate on the whole piano, then blocks by default.** The golden digests are made anew, once. (Built 2026-12-26:
   every piano on the simplified or the live board goes in blocks from 44.1 kHz up. No digest had to be made anew: they
   hold the step sample by sample, which stays, and the gate holds the blocks against the exact step.)
6. **The jobs:** one parallel part per block, struck keys shared, 1 to 4 threads with the same bits. (Built 2026-12-25:
   the same bits on 1 to 8 threads.)
7. **Damped strings by their own partials** (question 2). They change the last bits again, so this step passes the
   gate and renews the digests once more. (Built 2026-12-26: a string goes over once its damper has come to rest,
   wherever the strings go in blocks. The gate found at most 0.53 of the engine's own rounding error, with 1.1 as the
   limit. No digest changed, for the reason given at point 5. At rest the piano takes 10.3 µs of one core instead of
   25.3. On the live board, since 27 December, a string also waits until no pedal has been down for a second: the
   change of all strings falls into the very buffer in which a pedal goes down, and music with a pedal would pay for
   it again and again.)

The live board's first half (ADR-0012, steps 1 and 2) does not depend on this and goes on beside it. Its second half
follows step 6. Steps 1 to 6 take P4's place in milestone 3, which ends after them. The piano's budgets (A8) are
measured after step 6, because before it they would be out of date at once. The plug-in with the whole piano (A9)
does not wait: with today's step it plays with a large buffer, and becomes playable at 128 samples when step 6 lands.

In milestone 4: moving numbers in blocks of four, with ADR-0013's and ADR-0014's step; loud strings sample by sample,
with ADR-0006's; the presets of section 7. The full board takes its products of matrices on its own time.

## 9. Tests

| Test | Passes when |
| --- | --- |
| LV1 The gate | ADR-0003's gate as ADR-0015 section 7 amends it: at least 40 starts, the ratio of errors at most 1.1 in the mean over 1 ms, 20 ms and the whole run; the bridge, the contact forces, the outputs and the final state; ringing, held and resting strings, chords in the bass, the middle and the treble, the moving pedal; one calm run of ten seconds; at 44.1, 48 and 96 kHz |
| LV2 No drift | a minute of repeated notes, releases and pedal moves, with question 2's form too: the strings' sum of the bridge's moves within $10^{-13}$ of the bridge's own speed (the prototype: $1.3\cdot10^{-14}$ under the pedal and $4\cdot10^{-14}$ at rest after ten seconds), and the error over the present loudness no larger in the last ten seconds than in the first |
| LV3 Energy | T3's balance, summed over each block, below $10^{-9}$; and per sample, as today, in one block of 100, whose last state must be the tail's |
| LV4 Same bits | 1, 2, 3 and 4 threads, and 6 and 8 where the plan has them; buffers of 1 to 1,024 samples, also changing ones; late and absent workers |
| LV5 Any sample | a strike, a release and a pedal move at each of the 32 places of a tick; two of them in one block; the same key struck three times within 40 ms; a damper that falls while the hammer is near: as LV1 |
| LV6 Every hammer | 88 keys at five strengths: a hammer that comes back meets its string in the same sample as in the frozen step |
| LV7 Own partials | every damped string, at dampers' strengths from 0 to 4: as LV1; to and fro 100 times: within LV1's bound; the largest number of A.2 below 100, else that string keeps its damper's kernels |
| LV8 Time | a quiet Mac, buffers of 128: every scene of the first page at most 17.2 µs in the median on four threads |
| LV9 Presets | a render of a live take with the offline set has every note at the same sample; no setting changes while playing |

## 10. Risks

- **Times on several threads are computed.** If four threads do only the work of two, milestone 3 still fits on the
  simplified board with question 2, except while the pedal moves. The measurement comes before anything is built.
- **More forms of the same thing.** Free, damped, struck, moving, loud: five kinds of string, each with kernels and
  tests. The frozen step checks them all against one.
- **Milestone 4's figures** are estimates until its strings are built on this form.
- **Strings that never rest.** A piece that keeps every knob moving, or every string loud, falls back to blocks of
  four or to single samples. Every string loud adds more than 200 µs a sample on one core. That is for rendering.

## 11. Questions and answers

Answered on 2026-12-23. You wrote "i approve the remaining decisions"; questions 1 and 2 of this ADR were among them,
each with its recommended answer: **Q1 (a), Q2 (a)**. **Q3** stays open until milestone 4, when both can be heard.
The small points at the end were decided the same day, as they stand. The questions stand here as they were
asked.


**Q1. Strings in blocks?** (a) *Yes*, right after ADR-0016's step, in place of step P4: *recommended*. It is the
largest saving there is, and everything later stands on it. It takes back three answers of 7 December, because blocks
do the same better: the schedules S2 and S3 (ADR-0003 Q7), the resting hammer whose gap is followed in every sample
(Q11; the gap is then read from the string's place when it is needed), and the full board's kernels one at a time
(ADR-0004 Q3). (b) Yes, but after P4 as planned; P4 would be built and thrown away. (c) No. With P4 the piano of
milestone 3 then takes, by estimate, 14 to 16 µs at rest on four cores, hard chords more; milestone 4 does not fit.

**Q2. Damped strings by their own partials?** (a) *Yes*, as the last step: *recommended*. (b) No. At rest the piano
then takes 35 µs of one core instead of 14, and in milestone 4 loud chords that are held without the pedal do not fit
on four cores, or beside the live board.

**Q3. What gives way first in milestone 4's live playing?** (a) *The motion along the strings: recommended.* You keep
the right board in every note and lose the metallic ring of very loud bass notes. (b) *The live board.* You keep the
ring, on the simplified board, and loud playing with the pedal is safe. (c) Decide when both can be heard. Nothing
before milestone 4 depends on it.

*Decided unless you object (minor):* the length of a block, 16 or 8, by step 2's measurement; blocks on the control
tick's grid; new short sums at ticks; new tables in the background; a struck key in the spine until its hammer is
caught; the energy's audit by single samples beside the block.

## Appendix A: derivations

### A.1 One string

Let $x=(q,v)$ be a partial's place and speed, measured from the string's end. The engine's step for it is
$x^+ = Ax + b\,\delta$, where $\delta$ is the change of the end's speed in the sample, and what it pushes on the
bridge is $c^{\mathsf T}x$. After $r$ samples

$$c^{\mathsf T}x(r) = c^{\mathsf T}A^r x(0) + \sum_{j<r} c^{\mathsf T}A^{r-1-j}b\;\delta(j).$$

*Head.* The first term, $z(r)$, obeys $z(r{+}1) = t\,z(r) - p\,z(r{-}1)$ with $t$ the trace and $p$ the determinant
of $A$ (Cayley and Hamilton). That is two multiplications per sample. Only its sum over the string's partials is
kept. Inside a block the head thus runs on two successive values. What is stored from block to block is place and
speed. *Spine.* Summed over the partials, the factors of the second term are one number for each lag,
$h(r)=\sum c^{\mathsf T}A^{r-1}b$. Strings on the same row of the bridge share $\delta$, so their $h$ are added too.
*Tail.* With $s(m) = \delta(m) + t\,s(m{-}1) - p\,s(m{-}2)$ the state at the block's end is

$$x(B) = A^Bx(0) + b\,s(B{-}1) + (A-t)\,b\,s(B{-}2),$$

because $A^k = u_{k+1} + u_k(A-t)$ with $u_k = t\,u_{k-1} - p\,u_{k-2}$, $u_0=0$, $u_1=1$. This covers any number of
small steps: for a free string they are one map per sample. ADR-0004's factor for the coupling of high partials
($x/\sin x$ at the bridge's rate) changes $b$ and $c$, which are data here.

### A.2 A damper

A resting damper pulls at one place, in each small step, with

$$e = -g\,\bigl(a^{\mathsf T}x + 2\psi\,v_b\bigr),$$

where $a$ reads the partials' speed there, $v_b$ is the speed of the string's end and $\psi$ the share of it that
reaches the place (ADR-0016's lever, one per small step). In a block the pulls $e(i)$ follow one after the other from
the free string's speed at the place and the string's answers $\ell(r)=\sum a^{\mathsf T}A^r b_d$ to its earlier
pulls. Solved once for the block's start, and once ahead of time for a unit move of the bridge, that gives the damped
string's own $h(r)$. The bridge sees no difference. With two dashpots $e$ is a pair, $g$ and each $\ell(r)$ are 2 by
2 matrices. With a hammer on the same string the damper's pull is taken out first: the hammer's place then gives way
by $Y_{hh}-gY_{hd}^2$ and hears $p_h-gY_{hd}\,p_d$, where $p$ is what a place hears from the short sums and $Y$ what
a push in the small step does at once.

*Own partials.* With its damper the string's small step is $M = A - g\,b_da^{\mathsf T}$, all partials together. Its
eigenvalues solve

$$1 + g\sum_n a_n^{\mathsf T}(z-A_n)^{-1}b_n = 0 .$$

A pair with sum $s$ and product $p$ moves in the plane of $u_0=(A^2-sA+p)^{-1}b_d$ and $u_1=Mu_0$, both real. From
the left the same with $a$. In that plane $M$ is a 2 by 2 matrix, and the string is a sum of such pairs, as a free
one is. Two real roots, a partial that is damped too strongly to swing, make a pair like any other. At a steady speed
of the end the felt goes on pulling, so the small step has a share $d\,v_b$ besides. The state is therefore counted
from the one that the string settles into, $\xi v_b$ with $\xi=(1-M^K)^{-1}d$ for $K$ small steps. The bridge's move
enters by $b-\xi$, and the steady pull is one more number per string. Starting values come from LAPACK; Newton's
method on the equation above, in 32 digits, makes them exact. The planes' bases are made orthonormal with place
counted times the partial's angular frequency, so that place and speed weigh alike. The largest norm of a projection
onto one of the planes is then 7.9 over all 354 damped strings (each direction of swing counted), and at most 16 over
strengths from a hundredth to a thousand times the damper's.

*Two dashpots.* The equation becomes $\det\bigl(1+G\sum_n a_n^{\mathsf T}(z-A_n)^{-1}b_n\bigr)=0$ with 2 by 2
matrices. In place of $b_d$ stands the combination of the two columns that the matrix sends to zero. It is complex,
and the plane is that of the eigenvector's real and imaginary part. (Tried on single strings, `review/1a/t2_own.txt`;
the whole piano was run with one dashpot.)

### A.3 Rounding

- A slow partial has $t$ close to 2, and the head would subtract nearly equal numbers. Partials below 1.9 kHz (a
  quarter of all, an angle under 0.25 per step) go by differences instead: $u^+ = pu - (1+p-t)z$, $z^+ = z+u^+$, with
  $1+p-t$ computed exactly and rounded once. The tail likewise.
- $A^{16}$ is applied in every block, so its own rounding would add up. It is stored as a sum of two doubles.
- All tables are made with 32 digits and rounded once.

With tables in plain double and no differences the errors over the first millisecond were 1.8 times the engine's;
with all three, and with the board in blocks as well, 0.33.

### A.4 The bridge

Each row's speed is carried through the block from the forces, with the rounding of the sum kept beside it, and taken
anew from the board's modes at each block's start, by a sum in 32 digits. The strings get the difference of these
speeds. So their idea of the bridge's motion never drifts from the board's: the condition of ADR-0001 3.4. (The
prototype still gives them the solver's own move; after ten seconds the two differ by $4\cdot10^{-14}$.) The board's
32 heavily damped high-band elements touch one row each and die within a few samples. They stay sample by sample; in
tables they would be differences of large numbers.

### A.5 Moving numbers

If $A$ changes with every sample, the answer to a move depends on both samples, $h(m,j)$, not only on their distance.
A block of $B$ needs $B(B{-}1)/2$ sums per string: six for four samples, 120 for sixteen. Hence blocks of four. A
damper's pulls are solved within the string in the same four samples.

## Appendix B: what changes in approved texts

| Text | Today | Then |
| --- | --- | --- |
| DESIGN.md, port contract; ADR-0001 1 and 3.4 | a port answers `flow_free` and `Y0` for the end of the present sample | the same, and besides: a linear body may answer for a whole block, with its free flows for the next $B$ samples and its *lag tables*, what a unit push at one port does at another $r$ samples later. Both forms give the same step |
| DESIGN.md, per-sample schedule, engine architecture, core contract; ADR-0001 6 | every awake resonator computes its free flows and takes its efforts in each sample | the coupled system is still solved in every sample. A string that nothing touches, and the simplified board, compute their free flows for 16 samples at once and take in the block's pushes at its end |
| DESIGN.md, threading | "the threads synchronize within each sample" | twice per block; within each sample only while hammers or loud strings are in play, and with the live board. The coupling stays per sample, with no delay |
| DESIGN.md, energy audits, T3; ADR-0001 7 | the balance per sample | summed over each block in every run, and per sample in audited blocks |
| DESIGN.md, T21, T19 and the budget rows | bit-identical to the serial reference; the piano's shares of a core | bit-identical to the serial step in blocks; the frozen step is judged by the gate. The piano's shares follow A8, as ADR-0002 Q2 has it |
| DESIGN.md and CLAUDE.md, state (question 2) | place and speed of each mode, never a filter's memories | the same; a string under a resting damper is kept by the partials that string and damper have together. Place and speed of each free partial follow by a table and the speed of the bridge |
| ADR-0001 5.4, ADR-0003 2.4 item 6, 4.4, Q11 | an idle contact's gap is integrated in every sample | it is read from the string's place when a key goes into the spine |
| ADR-0002 3.4, 6.6 | sleep and the bridge's gate per tick and step; the resting keys' map per sample | at a block's edges; blocks replace the map |
| ADR-0003 2.1 | the parallel step is Level 0; multi-sample forms are "worse" | blocks are a Level 1 step, through the gate, and question 2 a second one. What follows is Level 0 again against the new step |
| ADR-0003 4.3, Q7: schedules S1, S2, S3 | S1 built, S2 the target, S3 approved if it gains | S1 stays, for bodies that cannot go in blocks and as the frozen step. S2 and S3 are not built. In their place: one parallel part per block (tails, heads, the board's parts), and the spine on the audio thread |
| ADR-0003 4.4 to 4.6, the rest | the live set; keys solved by themselves (ADR-0016) | stay. In blocks a struck key is solved against its short sums |
| ADR-0003 4.8, 4.9 | ticks between sub-blocks of up to 32 samples; outputs on a trailing thread | the same; the short sums of moved dampers belong to the thread that owns the string; outputs once per block |
| ADR-0003 4.10 | multi-sample forms "not now" | adopted, with 3.1's answers to its four objections |
| ADR-0003 5.2 to 5.5 | the job protocol, waiting, late workers, at most one core cluster | stay. A job has one parallel part per block instead of three per sample. The limit, and the one fast core left to the host, are given up only by presets that take eight threads: the live board, as ADR-0012 has it, and "Live, loud" in milestone 4 |
| ADR-0003 6.3, 6.4, Q8 (a) | the strings' kernels; strings across lanes | replaced by the block kernels |
| ADR-0003 7.3, 9.1 | P1.2 the frozen step, P1.3 S2's order in series, P1.4 the interleaving executor, P1.6 the reference with 32 digits, P4 schedule S2 | P1.2 and P1.6 come first. P1.3 falls away. P1.4 stays, with units of one part per block. P4 becomes section 8's steps |
| ADR-0004 5.3, Q3 | kernels for the full board, sample by sample, then faster ones one at a time | products of matrices in blocks of 16, offline |
| ADR-0012 6.1, 6.2, 7.2, 11, A.4, test 9, answer 5 | the strings' group goes sample by sample with S2's meetings; the second half waits for P4 | it goes in blocks; the second half waits for section 8's step 6 |
| ADR-0013 6.4 and TU8, ADR-0014 3.3 and P8 | the straight lines of every string cost at most 45 and 48% of a core more than strings whose numbers rest | under the pedal 75% more, because resting numbers have become so cheap; 25 µs in all, less than before. Without the pedal 57 in all (estimate) |
