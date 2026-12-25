# ADR-0016: A touch stays in its string until the wave reaches the bridge

- Status: accepted on 2026-12-23, the day it was proposed, with all three questions as recommended (section 9).
  Built in M3 since 2026-12-24 (`docs/PROGRESS.md`): the added partial, the levers, the one run of a key in small
  steps, and every other hammer solved by itself. One part of section 7 follows, the second dashpot for the dampers'
  long felts. The hammers of keys without small steps are still solved one after the other on the thread that solves
  the bridge; giving them to the threads that have their strings is part of the parallel engine's next step.
- Decides: how the push of a hammer or a damper enters the computation of one sample: first its own string, then the
  bridge. The joint solution of all hammers (ADR-0002 Q11), the repeated passes of the keys that sub-step (ADR-0002
  6.5) and every change of the bridge's matrix by a damper fall away.
- Builds on: ADR-0001 (3 and 5.4), ADR-0002 (3.7, 6, Q3 and Q11), ADR-0003 (2.1, 4.4 to 4.8), ADR-0004 (6.10),
  ADR-0005.
- Evidence: `artifacts/adr0016/` (gitignored), listed in its `INDEX.md`. Files named below lie in its `out/`. Every
  number comes from a script or program there, from the ADR named beside it, or is marked as an estimate. An
  independent reader tried three times to break it; `review1/` to `review3/` say what was found and what became of
  it.
- Machine: M2 Pro at 48 kHz. "The simplified board" is today's 16 bridge segments (32 rows), "the full board" every
  string on its own point of the bridge (468 rows) with some 9300 board modes (ADR-0004). ADR-0012's live board lies
  between the two, with 140 rows.

## 1. In one page

**What you hear.** Up to B6 nothing: no octave band of any note moves by more than 0.1 dB. In the top octave the
notes come a little closer to a real string: against a very fine computation the worst band of the median note is off
by 0.65 dB instead of 1.0.

**What you get.**

- **The pedal on the full board.** Every damper that moves changes the matrix that ties all strings to the bridge. On
  the full board that takes 15 milliseconds for each 0.67 milliseconds of a pedal movement (ADR-0004 6.10): it can
  only be rendered, not played. After this change the matrix stands still. What remains is each string's own part,
  about 20 microseconds, on any board.
- **Loud chords for less.** Ten keys at the top of the piano, struck ff together, take one core 3.9 milliseconds for
  the first 2.7 milliseconds of sound: too slow to be played. After this change they take 2.3.
- **Threads that need not wait.** Today one thread solves all hammers of a chord together while the others wait.
  Afterwards each key's hammer is solved by whichever thread has the key.

**The idea.** A push takes time to travel. From the hammer to the bridge the fastest audible wave needs 40 samples on
C4 and 4 on C8. In the engine a small part of the push arrives at once, in the sample in which it happens: 0.1% as a
rule, 7% at the worst. It is an error of the computation, left over because a string is computed with a finite number
of partials, and ADR-0001 carries it along exactly, which is why every hammer and every damper hangs on every other
one through the bridge. This ADR takes it away at its source: **each string gets one more partial, above those it
has, that dies within two milliseconds and whose only task is to cancel the leftover.** No partial that you hear
changes. A hammer or a damper then no longer feels what the bridge does in the same sample, and that is all it takes
to solve each key by itself.

**What it costs.** 468 modes on top of 18,300: 2 to 4% more work for the strings. The output changes once in its last
bits, and in the top octave by what is said above. Touches close to the bridge, a screw or a finger there, keep
today's treatment (section 6).

**What I ask you** (section 9; answered on 2026-12-23, each as recommended):

1. May hammers and dampers work this way?
2. When: as a step of its own right after P2 and the night of P3's measurements, before P4?
3. May the sentences of ADR-0001 to ADR-0004 and DESIGN.md change as section 8 lists?

## 2. The leftover

### 2.1 Where it comes from

The engine adds up a string's shape from two kinds of parts. The *partials* are sine shapes that are zero at both
ends. A *straight line* from the far end to the bridge carries the motion of the bridge, which the sines cannot
(ADR-0001 3.1).

Now a hammer pushes at the point $x$, a fraction of the string's length. Two things happen at once. The straight line
hands the share $x$ of the push to the bridge, as a lever would. The partials start to move, and by their inertia
they pull the bridge back. In a real string these two are equal and opposite until the wave has arrived: the bridge
feels nothing. With $N$ partials they are nearly equal, and the bridge feels

$$G = \sum_{n=1}^{N} w_n\,c_n\,a_n - x$$

of the push. Here $w_n$ is how strongly the hammer drives partial $n$, $c_n$ how strongly that partial drives the
bridge, and $a_n$ how much of a sudden motion the partial keeps over one sample (between 0 and 1).

| Key | Samples a wave needs, hammer to bridge | Today's share: hammer | damper |
| --- | --- | --- | --- |
| A0 | 176 | −0.04% | +0.25% |
| C4 | 40 | +0.34% | +0.17% |
| C6 | 12 | +1.4% | +0.89% |
| C7 | 6.2 | −1.5% | no damper |
| C8 | 3.8 | +7.1% | no damper |

(`t0_share.txt`; for the fastest wave below 16 kHz. Median of all keys 0.1%.)

### 2.2 What it costs today

- **Dampers.** A damper acts on a point of the string, so through $G$ it changes what the bridge feels of that
  string, by a term with $G^2$: a few millionths. To keep the step exact, the engine brings the inverse of the
  bridge's matrix up to date for it, string by string. While the pedal moves that takes 14.7 ms per tick on the full
  board, and 4.4 µs on the simplified one, out of the 23.9 µs that such a tick costs there (ADR-0004 6.10, ADR-0003
  4.8). A tick lasts 667 µs.
- **Hammers.** Every hammer's force changes, through $G$ and the bridge, the string under every other hammer within
  the same sample. So all contacts are solved as one system (ADR-0002 Q11): 9.2 µs per sample for an ff chord of
  eight keys, on one thread, while the others wait (ADR-0003 4.5).
- **Keys that sub-step.** 48 keys from G2 up take 2 to 5 smaller steps per sample while the hammer touches them
  (ADR-0002 6). They must know how the bridge moves in this sample, and the bridge must know their force. So they
  guess, solve, correct and solve again, 2.2 times per sample on average.

## 3. The change

### 3.1 One more partial

Each string gets partial number $N+1$ of its own series, the first one that is left out today. It decays by 60 dB in
2 ms, so it does not sound. (In a test scene that has all losses switched off it has none either.) Its coupling to
the bridge is the physical one. Its weight at the hammer is not sampled from the sine; it is the number that makes
$G = 0$. The damper has a weight of its own, and so has any other point that will ever be touched, if it lies far
enough from the bridge (section 6). A long felt that is modelled as two dashpots is two such points.

The added partial lies at 16 to 20 kHz; for the bass strings, which keep 96 partials, at 3.5 to 16 kHz. It is kept
below 0.42 of the sample rate: near half the rate a partial's mean speed over one sample goes to zero, and it could
cancel nothing. It does not have to be in tune, so little is lost by that: at 44.1 kHz A7 is off by 0.2 dB instead of
2.0, and C8 by 1.3 instead of 0.9 (today 2.3; `t3_more.txt` E).

Its weight comes out between −0.49 and +0.82 at 48 kHz, where a real partial's lies between −1 and 1. (The dampers'
ports carry ADR-0005's factor $1/\cos x$ besides; it is left out of these numbers.) At other sample rates, on strings
tuned up to 300 cents up or down, and with two finer corrections that are approved but not built yet (ADR-0004 Q9,
ADR-0005 Q5) it stays below 1.2. What counts as well is how far the string gives way at that point under a steady
push. Today it gives up to 15% too little, because partials are missing. With the added one it gives between 13% too
little and 6% too much in all these cases (`t0_share.txt`).

**2026-12-24, at building: a damper's weight may go up to 3.** With the strings of the day before, six on two keys, G#5
and C6, needed 1.5 to 1.9 at 44.1 kHz; the Steinway B's strings need 1.1 at most in their own tuning, and can need more
in another. The limit of 1.5 is there for a point that something rests on: with a larger weight the string would give way
too far under it. Nothing rests on a damper's port. A damper only takes speed, and what it takes from the partials that
sound does not change. Checked on all 69 damped keys, those six strings' among them, at 48 kHz and in part at 44.1: in the
first 0.3 s after the damper lands the sound falls as before, within 0.03 dB, and no partial rings on longer.

It is more than a trick: the partials that are left out would take their part of the push, and the added one stands
for them. That is why the top octaves come out better than today (section 4.2).

### 3.2 Keys that sub-step

Such a key takes $K$ small steps within one sample, and the leftover is a different one in each, $G_1, \dots, G_K$.
Two things take care of all of them. The added partial's weight makes their *mean* zero. What then remains in each
small step is taken by the lever: instead of $x$ it is $x + G_j$ in step $j$. Over the sample the lever is $x$ on the
mean, so a steady force reaches the bridge exactly as it should.

**The contact then does not feel the bridge's motion in this sample at all.** There is nothing to guess and nothing
to repeat: the key is solved first and the bridge after it.

The other way it is a little less than nothing. A push that stays the same over the sample passes nothing on to the
bridge within it. If it changes from small step to small step, a part of the change gets through: at most 1.9% of the
force in an ff strike at 48 kHz (B7; today 4.5%), 2.6% at 44.1 kHz, and 0.15% below C7 (`t6_limits.txt` A). That does
no harm. The bridge is solved after the key and takes it in exactly.

**While a pitch bend runs** (ADR-0013), the partials' numbers move at every sample, the added partial's too, and
$G_j$ with them. So for a string that a hammer touches, the levers and the contact's own numbers, how far the string
gives way within a small step, are summed up anew at every sample: a few sums over its partials per small step. A
string under its damper gets new numbers at every tick, and its levers with them. The weights stay those of the
strike; the steady share is then off by at most 0.3% of the push per 100 cents that the string moves while it is
touched (`t6_limits.txt` B).

**The next strike takes the weights anew,** for the tension of that moment. ADR-0013 lets one plan serve from two
octaves below its tensions to an octave above. In that whole range the added weight stays below 1.2. The string gives
way as it should, within 17%, up to half an octave above the plan; but from 900 cents up some keys from A6 on give up
to half too far (`t8_range.txt`). So each strike repeats the plan's test of section 6, and where it fails, the strike
is solved as today, with the bridge. (Those keys have no dampers, so the matrix still stands.) In 448 strikes on the
top 16 keys, at seven tensions of that range, the new step is as near to the reference as today's or nearer: the
median error is 0.45 to 1.1 dB instead of 0.7 to 1.2. Single strikes come out farther from it by up to 1.4 dB, D#7 an
octave up by 3.3 (`t9_live.txt`).

### 3.3 One sample, before and after

| | Today | Then |
| --- | --- | --- |
| 1 | strings: free motion | strings: free motion; **each key: its hammer, its dampers, its small steps** |
| 2 | bridge: solve, with all hammers as one system; matrix updated for every damper that moves | bridge: solve, with a matrix that never changes |
| 3 | keys that sub-step: again from 1, up to four times | — |
| 4 | strings: take the bridge's motion | strings: take the bridge's motion |

This is not a delay put into a junction. Strings and bridge are still solved together, within the sample, and a
hammer and its strings too. What a hammer does to the bridge arrives through the string's own motion, as the string's
physics has it.

## 4. Is it right?

### 4.1 Energy

The hammer's force and the speed of the point it touches use the same weights and the same lever, in both directions.
So whatever these numbers are, what the hammer gives is what the string takes. The balance of energy closes to
$3\cdot10^{-14}$ of the hammer's energy per step in every run of the prototype, and to $5\cdot10^{-15}$ in the
engine's own code. The string's stored energy stays a sum of squares: the added partial takes a little of the mass
that the others leave at the string's end, 2% in the bass and up to 22% at the top. Once ADR-0004's Q9 is built it is
up to 35%, and 48% on a string tuned 300 cents away. What is left is positive in every case.

Each key's contact is the same kind of problem as before, with a unique solution (ADR-0001 5.4); it only has fewer
unknowns: at most three strings and a hammer.

### 4.2 Sound

Every key was struck at 3 and 6 m/s in three ways: by today's step, by the new one, and by a reference with 384,000
steps per second and every partial below 100 kHz (`t1_keys.txt`; the strings of a key as one, on a board with its
modes up to 8 kHz). The table gives the worst octave band within 40 dB of the loudest, against the reference.

| Keys | Hammer | Today: median, largest | Then: median, largest | Largest move of any band |
| --- | --- | --- | --- | --- |
| A0 to B5 | 6 m/s | 0.28, 2.0 dB | 0.28, 2.0 | 0.06 |
| | 3 m/s | 0.12, 0.8 | 0.12, 0.8 | 0.01 |
| C6 to B6 | 6 m/s | 0.80, 3.2 | 0.84, 3.2 | 0.09 |
| | 3 m/s | 0.60, 2.6 | 0.57, 2.6 | 0.05 |
| C7 to C8 | 6 m/s | 1.01, 2.2 | **0.65, 1.8** | 0.9 |
| | 3 m/s | 1.21, 2.8 | **0.88, 2.7** | 1.2 |

Of the 26 strikes from C7 up, 21 come closer to the reference and the others move away from it by 0.2 dB at most. The
three largest gains are B7 and F7 at 3 m/s (1.6 to 0.4 dB and 1.8 to 0.9) and C8 at ff (2.2 to 1.4). There the
left-out partials take a visible part of the push, and the added one stands for them. Most of the gain comes from
having that partial at all: today's step with it, at its physical weight, gets as close (0.66 dB at ff and 0.82 at 3
m/s). Its new weight does not sound better; it is what lets each key be solved by itself. On the board as ADR-0004
approved it, with its bridge, the gain is larger: 1.45 to 0.78 dB at ff and 1.00 to 0.61 at 3 m/s, 24 of the 26
strikes closer (`t7_bridge.txt`). A program written independently for a check, with the real unisons on the
simplified board, found the same: 22 of 26 strikes closer to its reference, 1.8 dB off at ff instead of 2.1 (median)
and 0.9 instead of 1.1 at 3 m/s (`../review1/c5.txt`).

A second pass, with the true motion of the bridge put in, changes no contact force by more than $10^{-11}$ of its
peak.

The same in the engine itself. In a copy of its code, changed as section 3 says, all 88 keys play with their real
unisons, both directions of vibration, the board stand-in and the tail network (`t2_engine.txt`):

- No octave band within 40 dB of the loudest moves by more than 0.05 dB up to B6. From C7 up it is 1.5 dB at most.
  Which bands move there, and which way, depends on the unison and the board, and differs from the table's scene.
- Peak forces stay within 1% up to A7 and fall by 1 to 1.7% on the three highest keys.
- The small steps are run 1.1 times per sample in contact instead of 2.2. No Newton iteration failed, before or
  after.
- T21's scenes give the same bits as the serial step in all 351 runs, on 1 to 8 threads. Of the engine's own 153
  other test cases for strings, contacts, dampers and small steps 133 pass as they are. The other 20 ask for what
  this change replaces: the number of partials, today's weights, lever and leftover, second passes that no longer
  happen. Each is listed with its reason (`t5_engine_tests.txt`); they have to be written anew.

### 4.3 Dampers

The damper was let down on all 69 damped keys while they rang. How fast the note then dies is the same within 0.05%,
and no octave band differs by more than 0.08 dB (`t3_more.txt` A). On the engine's own damped keys, nine from A0 to
F6, the fall of the output agrees within 0.2 dB per second (`t2_engine.txt` B).

Chords of ten keys in the prototype differ from today's by 0.33 dB in the worst band of the top ten keys and by 0.01
dB lower down. Today's step needs 3 to 4 passes there until nothing changes any more; the new one needs one
(`t3_more.txt` B).

## 5. What it gives

### 5.1 Time

| Struck ff together: computing for the first 2.67 ms, one core (`t2_chords.txt`) | Today | Then |
| --- | --- | --- |
| C8 alone | 0.50 ms | 0.38 |
| the 5 highest keys | 2.06 | 1.25 |
| the 10 highest keys | 3.86 | 2.28 |
| 10 keys down from C6 | 4.19 | 2.51 |
| 10 keys down from E4 | 6.48 | 4.56 |

These are the engine's own keys with their unisons on the simplified board, for milestone 3. From milestone 4 on
ADR-0006's stretch force comes on top (section 6). While strings only ring, the added partial costs 2 to 4%.

| A tick while the pedal moves | Today | Then |
| --- | --- | --- |
| the bridge's matrix, simplified board (32 rows; ADR-0004 6.10) | 4.4 µs | 0 |
| the same, full board (468 rows) | 14.7 ms | 0 |
| each string's own part, on any board | about 20 µs, the rest of the 23.9 µs of ADR-0003 4.8 | the same at first; the numbers themselves take 0.5 µs if they lie in flat tables (`../adr0014/out/tick_cost.txt`) |

### 5.2 For the parallel engine

- **P4 gets smaller.** Its passes for the keys that sub-step are gone, and so is the question whether a joint
  solution should be split over threads (ADR-0003 4.5, Q10). A key's strings, contacts and small steps are one piece
  of work, done before the threads meet to solve the bridge. What P4 keeps is the loop itself, as a general means
  (ADR-0003 15.3, requirement 5): a force that acts along a whole string and its end, as ADR-0006's stretch does, may
  want the bridge solved twice in a sample.
- **A key that is being played is one unit:** its strings, its hammer, its small steps. Any thread that is free takes
  it, as P3 already runs the keys that sub-step; what the bridge gets from it is added up in the order of the keys.
  Keys that do not sub-step join in the same form, with $K = 1$ (ADR-0002 6.2).
- **The bridge's matrix belongs to the plan.** It can be factored once, with care, and kept ready for several
  positions of a lid (ADR-0014). Of requirement 2 of ADR-0003 15 the updates at ticks fall away. The rest stays, and
  the full board needs it: the number of rows comes from the plan, the solution is split by rows, and the matrix is
  built in the background.
- P2's live set stays as it is: a hammer at rest is still left out.
- The same bits at every number of threads and every block size, as before: each key's work is a pure function of its
  own state.

### 5.3 For the models to come

What touches a string far enough from the bridge costs its own key only: a hammer with a flexible shank and a key
behind it (ADR-0011), a finger, a soft preparation. The solution of such a part may take as many steps as it needs,
without holding up the bridge. A preparation that lies on the strings of two keys ties these two together, and they
are solved as one.

## 6. Where it does not apply

- **Close to the bridge.** Within 10 to 15 mm of the bridge a wave arrives within the sample: a touch there is really
  felt at once. And already farther away one added partial cannot do its work. The few partials that a string keeps
  do not show a point near its end, and the added one would have to stand for all the missing ones, with a weight of
  5 to 30: at 20 mm from the bridge A0 would give twice as far as it should. So the plan tests every point: the added
  partial's weight may be 1.5 at most, and the string may give a tenth too far at most. From the outermost point
  where either fails, everything nearer to the bridge is solved as today, exactly, together with the bridge. A linear
  touch, an eraser or a felt patch, is then solved there too, with its force as one more unknown, so that the
  bridge's matrix stays as it is. For a touch 15 mm wide that is the last 34 cm of A0, 9 cm of C4 and 1.4 cm of C8
  (`t6_limits.txt` C). All hammers and dampers lie far outside. A preparation may lie inside (M6); then its key pays
  today's price, and no other.
- **Hard objects near the bridge.** The test is made for felt. A bolt of 5 g with a hard contact, at points that just
  pass it, came out farther from the reference than today, by 0.3 dB in the median and 4.6 at most; well away from
  the bridge it did not (`../review3/f8.txt`, `f10.txt`). So hard preparations are solved as today until M6 has
  measured them.
- **Drums.** A stick changes the volume under the head in the instant it dents it, so head and air stay one system.
  What this ADR uses is a distance, and there is none.
- **The stretch of a string at loud notes** (ADR-0006, from milestone 4 on) acts along the whole string, its end
  included. A push raises the tension at once, and the tension pulls at the bridge: at 6 m/s by 0.003% of the push on
  C4 and by 0.6% on C8, less than today's leftover. The bridge's matrix stands still there too. But the partials must
  know the bridge's motion before the tension is known. So a struck key that sub-steps then runs its small steps 2.0
  to 2.6 times in each sample of the blow, with this ADR as without it. The 1.1 runs of 4.2 and the times of 5.1 hold
  until that force comes.

## 7. Building and testing it

One step, on its own branch, after P2 and the measurement night (question 2): the added partial and its weights in
the strings' set-up; the lever per small step in `substep.hpp`; the contacts solved per key; the dampers' part of the
bridge's matrix and the tables that served it taken out; the second dashpot for the dampers' long felts. Today's
joint solution and its passes stay in the code for what section 6 lists, with their tests; on the piano of M3 to M5
they have only the strikes of a far bend to do (3.2). The prototype changes about 150 lines of a copy of the core
(`cpp/engine_patch.py`).

| Test | Passes when |
| --- | --- |
| L1 No share | $|G|$ of every hammer and damper port below $10^{-14}$ on the mean; the added partial's weight there at most 1.5, and the string's give at most a tenth too much; at 44.1, 48, 88.2 and 96 kHz and for strings tuned up to 300 cents up and down; the plan reports what is left within the sample |
| L2 One pass | the forces of a second pass with the true motion of the bridge differ by less than $10^{-9}$ of the peak, also while a bend runs |
| L3 Sound | the bands of all 88 keys within the numbers of 4.2 against today's step; against the reference the median of C7 to C8 not above today's, and no strike farther from it than today by more than 0.3 dB. The strikes of `t9_live.txt`, on strings away from their plan: the medians not above today's |
| L4 Dampers | how fast the output falls once the damper is down, on all damped keys: within 1% of today's, or within 0.2 dB per second where that is more (C6 falls by only 3.1 dB per second there, and by 3.3 with the new step: 5%, and nothing to hear); T9 as it is |
| L5 The matrix stands still | a debug build hashes it at every tick; it changes with a new plan only |
| L6 Energy | T3's bound, $10^{-9}$ relative, on every scene; no Newton failure |
| L7 Threads | T21's library at 1 to 8 threads, serial against parallel, bit for bit |
| L8 Time | `BM_TopChordFF`, the ff chord of ADR-0003 3.4 and a pedal ramp, before and after |

The numbers of small steps per key come from a table that is measured again with the new step (ADR-0002 6.7). The
golden digests are taken anew, once, with the numbers before and after in the commit.

## 8. Texts that change

| Where | Today | Then |
| --- | --- | --- |
| ADR-0001 1 (sub-stepped components), 5.4, 6 | one lever per port; all contacts of a cluster are solved as one system, after the linear junctions; components with small steps by passes | the lever may differ from small step to small step; a contact that meets section 6's test is solved once, before the bridge, with its own component and the junctions that sit on it. The rules of the Newton solve stay |
| ADR-0002 Q11, B6 | one joint Newton over all active contacts | each key's contacts are solved together; between keys there is nothing left to couple (ADR-0016), except where a touch close to the bridge or a preparation over two keys couples them |
| ADR-0002 6.2, 6.5, 6.8, 6.10 | one lever; up to four passes of contact and host solve per sample; keys couple through the host solve | a lever per small step; one pass for hammers and dampers; 6.5's scheme stays for touches close to the bridge |
| ADR-0002 Q3, B5, 3.7, 6.6, 6.8 | a damper changes the string's impedance and the host rows, also at a note-on; it couples the idle map's numbers at the bridge | a damper acts on its string's modes only |
| ADR-0003 4.3, 4.5, 4.6, 4.8, Q10, P4's row, requirement 2 | joint solution on the solver's thread; runs and passes as units; rank-one updates at ticks | contacts and small steps with the strings, before the threads meet; no updates of the host's matrix within a plan. The plan's number of rows, their split and requirement 5, the general loop, stay |
| ADR-0004 6.10 | a pedal ramp costs 14.7 ms per tick with 468 rows | it costs nothing at the bridge |
| DESIGN.md, "Strings", "Parameter tiers", "Performance budget" | partials below min(16 kHz, 0.45 fs), at most 96 per polarization; about 18.3k | and one more per polarization that dies within 2 ms and keeps a touch in its string (ADR-0016); about 18.8k |
| DESIGN.md, "Bridge and soundboard" | the host's inverse is kept current when tensions or dampers change, and at a note-on | it belongs to the plan: a damper changes its string alone. (For tensions ADR-0013 says the same) |

DESIGN.md, "Per-sample schedule", point 3 becomes:

> 3. Each cluster solves all its port efforts within the sample. A felt or another soft contact that lies far from the
>    boundary its component hangs on has port weights that keep its push inside the component for that sample: it does
>    not feel the boundary's motion of the same sample, and on the sample's mean passes nothing on to it (ADR-0016). It
>    is solved first, by Newton, with its own component and the junctions on it; the coupled system after it. Linear
>    junctions go through precomputed matrices. Which contacts lie far enough, the plan tests, by the size of those
>    weights and by how much they soften the component there; the others are solved together with the boundary.

and in "Dampers and pedals":

> - A damper is a physical felt dashpot on the string (ADR-0002, question 3) ... Engaging it changes its string alone;
>   the bridge's matrix stays (ADR-0016).

Three sentences of DESIGN.md say "at once" where this ADR solves in two steps within the sample:

| Where | Today | Then |
| --- | --- | --- |
| the picture of the engine | "Junction solver (all port efforts at once; Newton on active contacts)" | "Junction solver (all port efforts within the sample; Newton on active contacts)" |
| the sentence under it | "the junction solver sets every port effort at once" | "the junction solver sets every port effort within the same sample" |
| the core contract's first sentence | "free response, simultaneous junction solve, apply" | "free response, junction solve within the sample, apply" |

## 9. Questions and answers

Answered on 2026-12-23. You wrote "i approve the remaining questions you had", and this ADR was one of them, with its
recommended answers: 1 (a), 2 (a), 3 yes. The questions stand here as they were asked.

**1. May hammers and dampers keep their force inside the string for the sample in which it acts?**
- (a) *Recommended:* yes, both. No audible partial changes, the top octaves come out a little closer to a real
  string, the pedal becomes playable on the full board, and loud chords cost 30 to 40% less.
- (b) Only the dampers. That needs no partial, only other numbers for how a damper's pull reaches the bridge, one per
  small step, 1% different from today's as a rule and 11% at most: the notes die as before, within 0.06% in their
  decay and 0.02 dB in any band (`t4_dampers_only.txt`). The pedal becomes playable, but hammers stay one system and
  the passes stay.
- (c) No. The full board's pedal then stays a matter for rendering, unless updates of its matrix are split over
  threads (7.8 ms per tick at four threads, still 12 times too long).

**2. When?**
- (a) *Recommended:* as a step of its own, after P2 and after the night that measures P3, before P4. P4 is then
  designed for the simpler step.
- (b) In M4, with the live changes. P4 would build passes and measure joint solutions that go out again.

**3. May the texts of section 8 go in?** *Recommended:* yes.

Decided here, cheap to change later: the 2 ms after which the added partial has died, that it is the next one of the
string's series but at most at 0.42 of the sample rate, and the plan's two limits: a weight of 1.5, and a string too
soft by a tenth.

## 10. Options not taken

| Option | Why not |
| --- | --- |
| Move the weights of the partials that sound, a little each, instead of adding one | exact too, but at the top a string has only three or four: their weights change by up to 9%, B7's fundamental loses 1.2 dB and its highest band 12 (`t1_keys.txt`, `moved`) |
| Move the lever $x$ instead of the weights | off by up to 27% in the steady force that the top keys pass on; 1.2 dB at C8 (`../adr0014/out/same_sample.txt`, `local_contact.txt`) |
| Solve the bridge first and the contacts after it, with the lever turned the other way round | as exact, and then not even a part of a change gets through within the sample. But every damper would feel the bridge's motion of the sample, and each damped string would need a second set of numbers for it |
| Today's step with one more partial at its physical weight | nearly the same gain at the top (4.2), but the leftover stays, and with it everything it ties together |
| Leave $G$ out of the bridge's equation and add its effect one sample later | a delay in a junction can feed energy in |
| Leave $G$ out altogether, in one direction or in both | the work of the hammer and what the string takes no longer agree |
| Keep all partials up to the small steps' own limit | also closer to the real string, but 4 to 6 times the modes at the top, and $G$ is small, not zero |

## Appendix. Why the contact can be solved first

The notation is ADR-0002 6.2's. Within one sample $T$ a string sees the bridge move at its mean speed $\hat v$. It
takes $K$ small steps ($K = 1$ is the ordinary step of ADR-0001). If $\hat v$ differs from the last sample's by
$\Delta$, every partial gets the kick $-c_n\Delta$ at the start. Let $a_{nj}$ be the mean speed of partial $n$ in
small step $j$ after a kick of one. A point with weights $w_n$ and lever $\psi_j$ then moves in step $j$ by

$$\Big(\psi_j - S_j\Big)\Delta \quad\text{more than without the kick,}\qquad S_j = \sum_n w_n c_n a_{nj}.$$

**The contact does not see this sample's bridge.** With $\psi_j = S_j$ the bracket is zero in every small step. So
the force of a hammer or a damper is a function of its own string's state and of the hammer, not of $\Delta$, and so
not of anything that the bridge or another key does in this sample. A damper's force $-c\bar f$ does not depend on
$\Delta$ either: the string's impedance at the bridge is the undamped one.

**What the bridge gets.** Let $b_{nj}$ be the speed that partial $n$ has at the end of the sample after a push that
is spread evenly over small step $j$ and by itself would have given it the speed one. Of a force $F_j$ in that step
the bridge feels the share $R_j - \psi_j$, with $R_j = \sum_n w_nc_nb_{nj}$. And $b_{nj} = a_{n,K+1-j}$: the same
numbers in reverse, with the string's losses too. So with $\psi_j = S_j$ the shares do not vanish one by one, but
their sum does, and what is left of $\frac1K\sum_j(R_j - S_j)F_j$ feels only how $F$ changes within the sample. For
$K = 1$ nothing is left.

**The balance of energy.** ADR-0002 6.3 derives it for each small step from two facts: the speed of the point is
$\sum_n w_n\bar v_n + \psi_j\hat v$, and the bridge gets the share $\psi_j$ of the same force. Its last line uses
$\kappa_j = \psi_j - \sum_n c_n w_n$ and no value of $\psi_j$. A lever that differs from step to step is a gear that
is shifted between steps, not while it turns: it moves no energy.

**A steady force.** It gives the bridge the mean of the levers, which must be $x$. That is one linear equation, and
the added partial's weight solves it:

$$\frac1K\sum_j S_j = x \quad\Longrightarrow\quad
w_{N+1} = \frac{x - \sum_{n\le N} w_n c_n\bar a_n}{c_{N+1}\,\bar a_{N+1}},\qquad \bar a_n = \frac1K\sum_j a_{nj}.$$

For $K = 1$ this is $G = 0$ in ADR-0001 3.3.

**Why zero is the right value.** In a flexible string with all its partials, $S(t) = \sum_n w_nc_n\cos\omega_nt$ is
the Fourier series of the straight line $x$, carried half to the left and half to the right with the speed of the
wave. The two halves add up to $x$ until the first wave from the bridge arrives. So $S(t) - x = 0$ for that long, at
every moment and not only on the mean. Stiffness lets the highest frequencies run ahead. The fastest wave below 16
kHz still needs 3.8 samples on C8.

**The order.** The unknowns of one sample are the contact forces $e$ and the changes $\delta$ of the strings' ends.
Today's equations are $e = \Phi(e, \delta)$, $(1 + Y Z)\,\delta = r(e)$ with $\Phi$ depending on $\delta$ through
$G$. With $G_j = 0$ the first no longer contains $\delta$: it is solved first, key by key, and the second is linear
with a matrix that never changes.
