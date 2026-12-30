# ADR-0009: One nonlinear core: strings along their length, cymbals, drumheads

- Status: accepted (2026-12-23), approved by the owner, all questions as recommended (14). *(2026-12-30:)* a second form of the step for live
  playing is approved by the owner (4.6, Q10) and built, on the full soundboard played live. The exact step is not built.
- Decides: how a string's tension may differ from place to place along it, how that is computed without losing energy, how its pull along the
  string reaches the soundboard, and that cymbals and drumheads use the same method.
- It adds a third row per segment to the bridge of ADR-0002 (6), a line to the mode discretization (4.3) and a feature to milestone 4 that
  DESIGN.md had at milestone 10 (Q2), departs from the physics roadmap, which wants the exact formula in the engine (3), and changes
  DESIGN.md's text (12).
- Builds on ADR-0006 (the strings, accepted on 2026-12-23), ADR-0005 (what a mode does away from its own frequency) and ADR-0002 (the bridge).
- Evidence: `artifacts/adr0009/`, which is not in the repository; its `INDEX.md` says which script makes which number. It holds a slow,
  trusted model of the wire with its exact geometry ("the rod"), and prototypes in C++ of one string, of a whole key on the soundboard, and of
  a plate.
- Numbers are for 48 kHz and an M2 Pro. (Keys that need small steps under their hammer, G2 and up, were computed at 96 kHz for the table in
  6.2.) Where the soundboard comes in, it is the simplified one, sixteen pieces of bridge on the plate approved on 2026-12-23, with all its
  modes to 20 kHz. The strings of a key each have their own pitch and stiffness (ADR-0006 6), and the hammer strikes at an eighth of their
  length, as the engine has it today.

## 1. In one page

Strike a low key of a grand hard and there is metal in it. Between its overtones lie faint tones that belong to none of them. Piano builders
call them *phantom partials*. They come from waves that run *along* the string, as sound runs through a steel rod. ADR-0006's strings cannot
make them, because their tension is the same everywhere along the string at each instant.

A cymbal is the same problem in two dimensions. A thin plate that bends by more than its own thickness has to stretch. Its tension differs
from place to place, and that passes the energy of a hard stroke from the low modes to the high ones. It is the wash that swells after the
stroke.

One method serves both. The tension is described by a few *shapes*, on a string by cosines along its length. How strong each shape is follows
from products of the partials' positions, two at a time. The shapes pull back on the partials, and on a string they also push it along its own
length. No energy appears or vanishes in the computation, as in ADR-0006.

| Change | What you will hear | What it adds to a sample, which lasts 20.8 µs |
| --- | --- | --- |
| Strings move along themselves, A0 to D6 | Struck hard, the bass gets its metal: a harder edge at the start, and tones between the overtones. On A0 the range from 2 to 8 kHz gets 4 to 13 dB louder, on E1 to C3 up to 2, and above 8 kHz up to 7. From C4 up hardly a change | A loud A0: 7.4 µs. Ten loud notes from C2 to E5: 24 on one thread, 7.3 on four |
| The bridge gives way along the strings, and all strings hold it there | Every note, soft ones too, by a few decibels in single bands, 8 dB at most (6.2) | 2.2 on one thread, 0.6 on four, always |
| Cymbals at milestone 8 | The wash of a crash. In a first trial what lies above 5 kHz goes on growing for a fifth of a second after a hard stroke, by 26 dB, and not at all after a soft one | decided at milestone 8 |

**What is certain and what is not.** Against an exact model of the wire, computed offline, the formula is right within 0.09 cent and 0.2 dB on
eight keys (3), and the way the engine would compute it within 0.14 cent and about 1 dB (4.3). What the soundboard does with a pull along the
string is less certain. It depends on how the bridge rocks, and our simplified board has that from a guess about the bridge's height (6). Two
recorded grands have the same tones between their overtones, and the same early wave (2). From key to key the tones differ by 10 to 20 dB
there, and ours lie within that. The wood may make a part of them, on the lowest notes less than a tenth; no model here has that (13).

**What you decided on 2026-12-23,** all as recommended (14): strings move along themselves, both ways and with exact books (Q1), built right
after ADR-0006's force at the end of milestone 4 (Q2). The bridge gets its third row now (Q3). It takes the numbers of ADR-0010's computed
body as soon as that table exists, and ADR-0002's placeholder height only until then. The motion along makes one step a sample like everything
else (Q8). The short formula, cymbals by this method at milestone 8, settings for live playing and the text for DESIGN.md (Q4, Q5, Q7, Q9)
were settled the same day.

## 2. What happens in a string

When a string swings, some places are steeper than others at that instant, and there the wire is stretched more. The tension evens out by
pulling wire from the slack places to the taut ones. That movement runs along the string at the speed of sound in the wire: 5,000 metres per
second in plain steel, and 1,600 in the heavily wound A0, 12 to 22 times as fast as the wave you see. On short strings the evening-out is done
before anything else happens. On long ones it takes time, and the wire has resonances along its length: on A0 the first lies at 400 Hz and the
others at its multiples, on E1 at 610 Hz, on C2 at 990, on C4 at 4,070.

In partials the picture is simple. Take two partials that ring at 300 and 500 Hz. The stretch goes as the square of the slope, and the square
of two tones holds two new ones: their sum, 800 Hz, and their difference, 200 Hz. Along the string they come in two patterns, both cosines:
one has as many half waves as the two partials' numbers make together, the other as many as they differ by. These patterns push the wire along
its length, and each has a resonance of its own. Where a tone falls near the resonance of one of its patterns, it is heard, though it is no
overtone. Conklin measured such tones on grands and named them. Here is A0 struck at 6 m/s in the prototype, on the whole soundboard, heard at
2.5 m:

| Tone | Level | Which partials | Their pattern, and its resonance along the string | With ADR-0006's strings |
| --- | --- | --- | --- | --- |
| 1,147 Hz | 52 dB SPL | 22 + 19 | number 3, 1,206 Hz | nothing, −24 |
| 720 Hz | 52 | 14 + 12 | 2, 804 Hz | −6 |
| 777 Hz | 51 | 15 + 13 | 2, 804 Hz | −9 |
| 1,588 Hz | 50 | 30 + 26 | 4, 1,609 Hz | −18 |
| 122 Hz | 47 | 34 − 30 | 4, 1,609 Hz | 3 |

The last one lies far below its pattern's resonance. It is heard because several pairs make it at once: all partials whose numbers differ by
four. Everything between the overtones from 1 to 2 kHz together reaches 55 dB SPL, against 62 for the whole band. On E1 the strongest such
tone is 1,082 Hz (partials 14 + 12) at 46 dB, on C2 2,893 Hz (23 + 20) at 43.

There is a second effect. The waves along the string are fast, so they reach the bridge first. On A0 struck at 6 m/s, its ends held, the pull
along the string arrives 1.3 ms after the hammer has touched, the wave across 11 ms after it. In between the pull along reaches 37 N; the pull
up will later reach 84. On C4 the two arrive after 0.2 and 1.3 ms, and the pull along is the larger of the two, 47 N against 26. That is the
hard edge at the start of a bass note.

Do people hear it? Bank and Lehtonen (2010) asked listeners about fortissimo piano tones. The motion along the strings was audible up to C5,
and subtle above A3.

**On a recorded piano** they are there too. I can hold ours against one so far: single notes of a Steinway B from the University of Iowa, one
piano in one room, two microphones 20 cm above its strings, 16 bits. The strongest tones between the overtones of its loud C2 lie within 0.4
Hz of the sum of two overtones: 1,249 Hz is 9 + 10, 1,449 is 11 + 11, 1,718 is 13 + 13. By chance the nearest sum would be 20 Hz away. All of
them together, in dB against the strongest overtone of their range, in its loud / medium notes, and in the prototype with strings like the
recorded ones and hammers as fast as the recorded ones on average, 2.5 / 0.9 m/s (how sharp a loud note starts tells its hammer's speed;
ADR-0011):

| | The recording | Simplified board | ADR-0010's first computed body | ADR-0006's strings alone, 6 m/s |
| --- | --- | --- | --- | --- |
| C2, 1–2 kHz | −9 / −9 | −15 / −19 | −6 / −12 | −57 |
| C2, 2–3 kHz | −22 / −21 | −6 / −9 | −4 / −5 | −58 |
| C3, 1.5–3 kHz | −26 / −30 | −26 / −35 | −17 / −28 | −57 |

So their number and size are about right. One range seems too strong, but a single note proves little: on this piano and on a recorded Yamaha
C5 the same tones differ by 10 to 20 dB from one key to the next (13).

**The early wave is there too.** Every low note of these recordings begins with a weak sound, some 20 dB under the note itself. It lasts as
long as the wave along the string is ahead of the one across: 11 ms on the Steinway's lowest keys, 6.5 around C2 and 3 around C3 (medians of
six or seven keys). The prototype does the same without having been told: 11.5 ms on C1, 5.4 on C2 and 2.2 on C3, 20 to 25 dB under the note,
with a Steinway B's strings, a hammer at 2.4 m/s and the computed body of a published concert grand (`n31_forerunner.py`). Without the motion
along the strings nothing comes before the note but its own rise, 4.6, 1.5 and 0.6 ms long.

## 3. The formula, and how good it is

The wire's length at a place with slope $y'$ (across) and stretch $w'$ (along) is $\sqrt{(1+w')^2+y'^2}$. Expanded to the first terms that
matter, the energy of stretching beyond ADR-0001's linear string is

$$V = (EA-T_0)\int_0^L \Big( w'\,p + \tfrac12 p^2 \Big)\,dx,\qquad p=\tfrac12 |y'|^2 ,$$

with $EA$ the wire's stiffness and $T_0$ its tension at rest. I call $p$ the *stretch density*. If the wire could not move along itself
unevenly, $p$ would count only through its mean, and this would be ADR-0006's force.

The physics roadmap (its question 7c) asks for the exact root instead of this short form. To settle it I built the reference the roadmap
describes (its 5.8): the wire as a rod that bends, stretches, shears and twists, with no approximation of its geometry, computed with steps of
74 to 260 billionths of a second. A mesh a third finer moves no pitch by more than 0.0001 cent and no octave band by more than 0.001 dB. One
string, held at both ends, struck at 6 m/s, on eight keys from A0 to C7:

| Largest difference from the rod | Exact root | Short form | ADR-0006's force |
| --- | --- | --- | --- |
| Pitch of partial 1, cents | 0.07 | 0.06 | 0.07 |
| Pitch of partials 1 to 6 | 0.09 | 0.09 | 0.75 |
| Pull up on the bridge, any octave band to 4 kHz, dB | 0.09 | 0.07 | 0.19 |
| the same, 4 to 8 kHz | 0.15 | 0.11 | 0.64 |
| Pull along the string, any octave band to 8 kHz | 0.17 | 0.13 | has no waves |

The energy that the stretch carries over from up-and-down to sideways is right too. I compared the ratio of the two in the first ten partials
for a second, on a bridge that gives way differently in the two directions. On A0, C2, C3 and C4 it stays within 0.02 dB of the rod's, whether
with the exact root, with the short form, or as the engine would run it, at 48 kHz with the cut-offs of 4.3. On C5 all three stay within 0.4
dB. With ADR-0006's force it is off by up to 0.3 dB to C4 and by 0.8 on C5.

The two forms differ from each other by at most 0.02 cent, and up to 8 kHz by at most 0.12 dB. So the short form is as good as the exact one
here, and it is what makes the method of the next section possible. The engine takes it. The exact one stays offline, where it can check the
engine whenever something changes.

## 4. The method

### 4.1 Shapes

Along the string every partial's slope is a cosine, and the product of two cosines is again a sum of two. So the stretch density is a sum of
cosines too:

$$p(x) = p_0 + \sum_{k\ge1} p_k\cos\frac{k\pi x}{L},\qquad p_k = \tfrac12\sum_{\text{directions}}\Big[\sum_n a_n a_{n+k} + \tfrac12\sum_{m=0}^{k} a_m a_{k-m}\Big],$$

$a_n = n\pi q_n/L$ being partial $n$'s slope, and $a_0$ that of the string's moving end. Each $p_k$ is a list of products of two partials:
those whose numbers differ by $k$, and those whose numbers add up to $k$. $p_0$ is the mean, which is ADR-0006's stretch over the length. The
wire's motion along itself is a sum of partials too, with stretches $b_k$. The energy becomes a sum over the shapes,

$$V = (EA-T_0)\,L\,\Big[\tfrac12p_0^2+b_0p_0 + \tfrac12\sum_{k=1}^{K}\big(\tfrac12p_k^2+b_kp_k\big)\Big],$$

and each shape carries a stress $\sigma_k = (EA-T_0)(p_k+b_k)$: that much of the tension goes as the $k$-th cosine. The stresses pull on the
partials across, the densities push the partials along.

Three properties carry over from ADR-0006. They are derived in the [appendix](0009-derivations.md).

- **The books balance.** With $\sigma_k$ taken from the mean of the step's two ends, the work over a step is the change of $V$, to the last
  digit.
- **It cannot run away.** Together with the wire's own stiffness, $V$ is a sum of squares, whatever the loudness.
- **One solution.** Two different answers to the same step cannot both be right as long as the wire stays taut in both and on the way from one
  to the other: about half of its tension at rest is enough. At 6 m/s the tension falls nowhere by more than 3%, at a freak blow of 20 m/s by
  23% (A0). (As in ADR-0006, there is no proof for the small steps under a hammer.)

Two things of ADR-0006 change, on all 88 keys. Its cap on the tension is left out, because it would break the sum of squares, and this form
needs none to stay finite. And its stiffness $c$ is the wire's own, $(EA-T_0)/L$, which must not be lowered for the bridge's give: the
bridge's third row (6) does that by itself.

### 4.2 The step

ADR-0006 finds the even part $\sigma_0$ of the tension in one pass over the partials and a few scalars. The shapes come on top, in *rounds*:

1. Extrapolate the stresses from the last three samples.
2. Let them pull on the partials, and find the partials' new places, the bridge's motion and the hammer's force, as in ADR-0006.
3. Compute the stretch densities of the new places, the motion along the string that they cause (each of its partials has a closed formula),
   and from both the stresses that should have been used.
4. Compare. What the stretch has gained and the work the partials have done against the pull they were given must be equal. Their difference
   is what the step is off by, and both are known exactly. If it is above $10^{-10}$ of the note's energy, go back to 2 with the new stresses.

That takes 2.0 to 2.8 rounds per sample in the first tenth of a second after the hammer has left, about two later, and never more than three
on twelve keys from A0 to E5 at 6 m/s. Over half a second the energy is then off by at most $4\cdot10^{-8}$ of the note's, and the sound
differs from the fully converged one by less than a millionth of its size. In 600 random scenes with blows of up to 100 m/s no step needed
more than 10 rounds. If one ever needs more than 40, the engine takes the step as it is, books what it is off by, and counts it, as it counts
a contact that will not settle. Test T4 asks for none.

### 4.3 How many shapes

A shape matters as long as the wire's resonance that belongs to it lies in the band we hear. Above that the wire follows its drive at once,
which is ADR-0006's force. And only partials up to some frequency are strong enough to matter in the products. I compared cut-offs at 48 kHz
with the exact root at 384 kHz (6 m/s, ends held, the step's own error included):

| | A0 | C2 | C3 | C4 | C5 |
| --- | --- | --- | --- | --- | --- |
| Along to 12 kHz, across to 8: pitch, cents | 0.007 | 0.013 | 0.022 | 0.028 | 0.14 |
| worst octave band of the pull along, to 8 kHz, dB | 0.3 | 0.6 | 0.6 | 0.2 | 1.1 |
| Along to 8 kHz, across to 4: pitch | 0.006 | 0.007 | 0.036 | 0.067 | 0.14 |
| pull along | 0.4 | 0.5 | 0.2 | 1.9 | 3.0 |
| Along to 4 kHz, across to 2: pitch | 0.004 | 0.007 | 0.11 | none along | none along |
| pull along, to 4 kHz (above, it is missing) | 0.2 | 2.0 | 0.7 | | |
| ADR-0006's force: pitch | 0.48 | 0.60 | 0.39 | 0.24 | 0.14 |

So: partials along the string up to 12 kHz, and in the shapes the partials across up to 8 kHz. Tone by tone the result is just as close. Over
a whole second the ten strongest tones of the pull along below 4 kHz, on A0 and on C2, come out within 0.07 Hz and 0.2 dB of the rod's. The
cut-offs give 30 partials along and 170 across on A0, 12 and 88 on C2, 4 and 47 on C3, 1 and 13 on C5. They are counted at the key's nominal
string, so that all strings of a key have the same number.

**In the treble** the first resonance along the string rises past 12 kHz at G#5. The first partial along is kept there too, up to 18 kHz,
which is up to D6. (Or up to 3/8 of the sample rate, if that is less: at 44.1 kHz to C#6. Beyond that the scheme's energy could become
negative, and nothing would keep the sound finite; appendix, section 5. A control that stiffens the wire raises these resonances. The limit
then holds for the highest value it can reach.) On G#5, C6 and D6 the pull along then comes within 0.3 dB of the exact root's in every band to
4 kHz and within 1.3 from 4 to 8, at 48 kHz. The pull up is within 0.3 dB and the pitch within 0.09 cent, but those ADR-0006's force gets
right there too. Over the whole piano that makes 840 partials along, against 22,998 across. From D#6 up the tension is the same all along the
string, as in ADR-0006. Its rise still pulls the bridge along the string, by up to 144 N on C7, against 47 up, at 6 m/s.

ADR-0005 (its Q3) left it to you whether the treble's motion along the string should make smaller time steps than one a sample. It does not
(Q8). With twice the steps the pull along between 4 and 8 kHz would be off by 0.8 dB on those keys instead of 1.3, and nothing below 4 kHz
would change by more than 0.3 dB.

ADR-0005 left one more thing open: the bridge moves the string's end, and its static anchor, a corrected mass, can then make the end's own
share of the energy negative. That does not happen if the mass stays as it is and each of the two places where a partial along the string is
touched gets its own factor: the static anchor's where the stretch drives it, ADR-0004's where it meets the bridge (appendix, section 5). It
also makes the partials' pull on the bridge far below their resonance more exact than ADR-0005 expected: on C4 it is 1.2% too small instead of
4.7, on C6 24% instead of 59.

### 4.4 Keys with small steps

From G2 up many keys compute their hammer's blow in several small steps per sample, because the felt is stiff (ADR-0002 6.7, ADR-0006 2.7).
There the even part of the tension keeps its small steps, and the bridge gets its mean over them. The uneven part changes too little within a
sample to need them: it is *held*. One set of stresses, from the densities at the sample's two ends, acts in all the small steps. A force that
is held does the work force times displacement, so the books still balance to the last digit. The motion along the string makes one step per
sample as always.

On G2, C3, C4 and C5 with two small steps, against the same string at 384 kHz: the pitch is within 0.05 cent, the pull up within 0.2 dB and
the pull along within 0.7 dB in every octave band to 8 kHz (0.9 on C5), and the first wave along the string within 0.03 dB.

### 4.5 Quiet strings

ADR-0006 drops the force on a string whose energy is below $10^{-4}\,T_0^2/c$, where its pitch would change by less than a tenth of a cent,
and takes it up again at twice that energy or when its hammer is thrown. Below this gate the pull along the string ends too. The string is
then linear. It still holds the bridge along itself, as every string does (6.2). What that leaves out is not heard. On A0, E1, C2 and C3
struck at 0.5 m/s, just below the gate or at it, no octave band above 0 dB SPL changes by more than 0.1 dB. At 1 m/s, two to five times above
it, none changes by more than 0.3, but for one at the edge of hearing (C3 from 4 to 8 kHz, at 1 dB SPL, by 1.6).

When a string turns loud again, its densities and stresses are formed anew from where its partials are, and the same after a retune or with a
new plan. A loud step that starts from old densities does not settle (tried on five keys). The energy of the stretch is booked out and in at
each crossing, like ADR-0006's. Here it can have either sign, because a wire that is stretched along itself can hold part of what the
densities do.

### 4.6 Why not something cheaper

| Form | What it gets wrong | What it saves |
| --- | --- | --- |
| Leave it out | no phantom partials, no edge at the start | all of it |
| One way for every string (Bank and Sujbert, 2005) | C3 at 6 m/s comes out 12 dB too loud from 4 to 8 kHz, A0 by 2 from 2 to 4; the string's energy is off by up to 4% | nine tenths |
| Lower cut-offs: along to 4 kHz, across to 2 | the pull along above 4 kHz; on C2 2 dB between 1 and 2 kHz (4.3) | half |
| A scalar auxiliary variable (one round per sample, a stored copy of the energy) | in the roadmap's trial the pull along the string below 1 kHz was off by 11 dB, against 1.2 | half |

The second row has no energy balance, so nothing would tell us when it goes wrong.

**For live playing** there is a second form of this step, approved by the owner on 30 December 2026 (Q10) and built the same week:
`junctions/loud_string.hpp`, `loud_key.hpp` and `loop_strings.hpp` in the core. A plan asks for it with `metal`, and with `along`, which
lets every string move along itself; both are off by default. It is for playing and for a bounce "as played"; every other render is to take
the exact step, which is not built yet. The settings of 2026-12-23, a looser tolerance, lower cut-offs and fewer keys that move along
themselves (section 9 has what each saves), do not reach far enough: with them ten loud notes still take 3.8 to 5.7 µs of the 20.8 that a
sample lasts, on four threads, and the step has to ask the bridge in every sample, while the full soundboard answers once in 32 (ADR-0021).

*What it does.* Every string moves along itself, softly struck ones too. A string that swings far goes through each block of 32 samples
twice, once as if it did not stretch and once sample by sample with its stretch. In the second pass the stretch gives it a push at every
sample's edge, and between two edges it moves freely, which is known exactly. What comes on top is what it pulls more on the bridge. How the
bridge moves meanwhile it knows beforehand, all but one thing: what the other strings pull differently in these two thirds of a millisecond
than in the last ones.

*What it leaves out.* Partials across above some 4.5 kHz and partials along above 8 kHz neither make a stretch nor feel one. From C3 up only
the even part of the stretch counts, the one that lets a hard note begin sharp: at 6 m/s by 5 cents at C3, by 9 at C5 and by 14 at C7, and
the pitch sinks to its place as the swing dies down. While the hammer pushes such a string, its stretch pulls on the bridge alone and does
not act on the string itself. Worked out in 64 steps a sample, that costs no partial up to C6 more than 0.2 dB, up to C7 0.8, and single
weak ones above it 3. Sideways motion counts for the even part alone. A string whose stretch pulls 15 dB less than the loudest string's goes
through the block only once. It keeps the mean of its stretch, and with it its pitch; what it loses is its growl, which the louder ones
cover. If there are more loud strings than a block has room for, the quieter ones of them do the same. In dense music that is 0.8 dB from a
piano in which every string goes through twice, about as much as one step of velocity makes (0.6).

*The energy.* The exact step keeps its books to $10^{-10}$ by itself. This one does not, so each loud string has a ledger: after a block it
may hold what it held before and the work that the bridge did on it, not more. If it holds more, its partials are slowed until it does not.
The mean that a quieter string keeps turns its partials a little ahead at the end of a block, which takes no energy, and where the mean
grows its partials pay for it. So a stretch may take energy but never bring any. In ten seconds with 348 wild blows and in a minute with 373
hard ones on A0 to C2, and in six seconds with 132 quick ones at full force from C7 to C8, the piano never held more after a block than
before it, blows apart (114,000 blocks). The ledgers took 0.06, 0.25 and 0.7% of what the blows brought.

*How close it comes.* Differences from the exact step in third octaves, for notes at 6 m/s, the hardest there are. "One step harder" is the
exact step again, struck with one more step of MIDI velocity.

| dB | A0 | E1 | C2 | C3 |
| --- | --- | --- | --- | --- |
| one blow, 125 Hz to 4 kHz, the largest difference | 0.8 | 0.2 | 0.7 | 0.5 |
| the same, played without any metal | 9 | 7 | 6 | 2 |
| four blows half a second apart, 125 Hz to 8 kHz, in the mean: blow 1, 2, 3, 4 | 0.9 0.7 0.9 1.3 | 0.4 0.5 0.6 0.9 | 0.6 0.6 0.7 1.2 | 0.4 0.7 1.0 1.0 |
| the exact step against itself, struck one step harder | 0.4 0.6 0.8 0.7 | 0.3 0.5 0.6 1.7 | 0.3 0.9 0.8 2.0 | 0.2 0.9 1.1 1.2 |
| the exact step against itself, blows 2 to 4 struck 0.7 ms later | 3.5 3.4 2.9 | 3.3 2.6 2.5 | 3.6 2.0 4.1 | 4.1 3.3 4.1 |

A0's 0.8 lies at 4 kHz and C2's 0.7 at 3.2, and both are there without the metal, too, against the exact step without it: they are the full
live soundboard's. In the third octave at 8 kHz A0 is 3.8 dB too loud, 57 dB below its loudest one. Above 8 kHz the metal is missing; it
would lie 55 dB and more below. If the same key is struck again and again, the difference grows a little: after the fourth blow it is about
1 dB in the mean. In the exact step itself one more step of velocity makes as much, and blows that fall 0.7 ms later make three times as
much; nobody plays that evenly. Single third octaves are up to 6 dB off then, 19 of 20 less than 3.

With several keys at once a string does not know in time what the others' stretches do anew in the same block. That costs little: the forces
on the bridges are 2.5% off in dense music and 0.2 to 0.3% with ten or twenty keys struck at once at full force. Only a treble key that is
struck hard again and again in the pedal comes out otherwise from the second blow on, about as much as if its blows fell 2 ms later; in the
mean over eleven blows that is 0.1 dB at the most.

*What it costs.* A loud string takes 0.7 µs a sample on one thread for A0, 0.4 for each of C2's two, 0.1 to 0.2 for each of three from C4
up; one that keeps only its mean takes a fiftieth of that. All second passes of a block together get 0.2 of its 0.67 ms, on one thread;
strings under a hammer come first, then the loudest. The whole piano, the grand of 211 cm, was timed with `bdsm_threads` on the afternoon of
30 December, on an M2 Pro on which compilers and tests of other work ran at low priority: six real-time threads, four microphones, the three
ways by turns, four runs each. The numbers are the longest of 12,000 buffers, in percent of the time that a buffer lasts.

| | neither rods nor metal | rods | rods and metal |
| --- | --- | --- | --- |
| dense music, buffers of 128 samples | 38 | 50 | 49 |
| twenty keys at full force, the pedal halfway, 128 | 49 | 59 | 63 |
| dense music, 256 | 49 | 60 | 63 |
| twenty keys, 256 | 68 | 76 | 79 |

No buffer came late. In the middle a buffer of 128 took 36% in the dense music, against 25 without both. The night before, with strings that
went through twice down to 30 dB below the loudest one and with nothing that bounded all passes together, the last column was 52, 64, 74 and
81.

A larger buffer makes hardly more room. A call never waits for its last two blocks of 32, because the sound needs longer than that to the
nearest microphone; they are half of a buffer of 128 and a quarter of one of 256. In the dense music with the metal the longest buffer of
128 left 1.4 of its 2.7 ms, and the longest of 256 left 2.0 of its 5.3.

These numbers say when a buffer's sound is ready. The threads go on after that, with what is heard later. So the plug-in was measured the
same afternoon, too: four microphones, six threads, both grands, each without rods and metal and with both, by turns. (With the changes of
ascalva/bdsm#165.) In percent of the time that the music lasts, or a buffer:

| | 211 cm, neither | 211 cm, rods and metal | 274 cm, neither | 274 cm, rods and metal |
| --- | --- | --- | --- | --- |
| all work of the dense music | 44 | 63 | 56 | 77 |
| the same with the limit at 30 dB | | 71 | | 90 |
| all work of the twenty keys | 57 | 73 | 66 | 92 |
| as a host calls it, the longest buffer: dense music, 128 | 37 | 46 | 46 | 51 |
| dense music, 256 | 43 | 58 | 52 | 70 |
| twenty keys, 128 | 43 | 61 | 58 | 109 |
| twenty keys, 256 | 64 | 73 | 68 | 87 |

In the first second of a run up to three buffers came late, with the metal and without. After that the grand of 211 cm had none late, and
that of 274 cm none in the dense music; a whole minute of it at 128 took at the longest 43 and 51%. Twenty keys at full force with the pedal
halfway fill the time of the longer grand to 92%, and there a buffer of 128 comes late now and then, 5 of 14,250.

All 88 keys at once do not fit on either grand. A string under a hammer always goes through twice, so every string does then. At full force
about two buffers of 128 came late on the grand of 211 cm after each such blow, the longest by two fifths of its time. Without the metal
none does, though the rods leave only 5%.

Beside a music program at work there is less room. In short trials on the evening of 29 December (half a second to a second each, the limit
still at 30 dB) twenty keys at full force came late with the metal in 70 of 800 buffers of 128 and in 35 of 800 of 256, twenty hard keys one
after the other in 4 of 200, and a passage with the pedal halfway in 5 of 200. The dense music never came late, and without rods and metal
nothing did. That is what the switch in Q10 is for.

## 5. What the parallel engine needs

Each $p_k$ sums over both directions of the string, so a loud string is one piece of work for one thread, and on keys with small steps the
whole key is (ADR-0006 2.9). The largest string, A0, takes 7.4 µs a sample on top of ADR-0006's work. If that is ever in the way, its thirty
shapes can be shared out between two threads.

A round needs the bridge's motion, and only the solver knows it (ADR-0006 2.9). So every round after the first is one more meeting of the
threads, at 0.13 µs each on four (ADR-0003 3.7), and one more solution of the bridge, and in a chord all loud strings go round as often as the
one that needs most. How many rounds a sample takes follows from the numbers alone, and every sum over strings keeps its fixed order. So the
result does not depend on the number of threads (T21).

The state grows by 840 partials along the string, two numbers each, and three past sets of stresses per loud string. ADR-0006's audit gets the
shapes' part of $V$.

## 6. The bridge along the strings

### 6.1 A third row

The string pulls on the top of the bridge, some centimetres above the board's middle. A pull along the string therefore tips the bridge, and
the board bends with it. ADR-0002 (4.2) has this for the sideways direction. The same holds along the string: the top moves by its height over
the board's middle times the slope of the board in that direction. So every mode of the board gets a third weight per segment, and the
bridge's equations grow from 32 to 48 rows. What the simplified board has above its modes, from 1.5 kHz up, is an element per segment and a
network (ADR-0002 5). The third direction gets such an element by the same rules, with an endless plate's ratio between the two directions
(appendix, section 6).

The roadmap had counted only the small angle at which a string presses on the bridge (one degree), which passes on a sixtieth of the pull. On
our board the tipping passes on far more. A pull along the string at A0's place is heard 4 to 16 dB more softly than the same pull up and
down, but from 1 to 2 kHz just as loud. At C4's place it is 7 to 25 dB. (All that below 8 kHz. Above, it is 4 dB louder than the pull up at
A0's place, and about as loud at C4's.)

### 6.2 The strings hold the bridge

The third row brings in something that has nothing to do with loud notes. Along itself a string is a stiff rod. Every string of the piano,
struck or not, damped or not, holds the top of the bridge in its own direction. Together they are as stiff as 149 million newtons per metre.
With all of them in place the top gives way along the strings by 2.8 dB more to 4.1 dB less than the board alone would let it at A0's and C2's
places, depending on the octave, and by up to 6 dB less at C6's. The board's answer up and down changes with it, by up to 1.8 dB below 1 kHz.

So the row changes every note of the piano, soft ones too. This is real: a grand's strings do hold its bridge. For the engine it means two
things. Every string gets an end that is stiff along itself, also those that have no waves of their own. And the partials along the strings up
to D6 keep answering the bridge, whether the strings are played or not.

It also answers a question of the roadmap. A bridge that gives way lets some of the tension's rise go, and the roadmap feared 16 to 58%. On
our board, held by all the strings, a slow rise loses 2 to 5% on eight keys from A0 to C6.

Eight keys struck at 6 m/s, the first half second, by band. "Row": ADR-0006's force and the bridge's third row. "All": the motion along as
well.

| 6 m/s, row / all, dB | 20–250 Hz | 250–500 | 500–1,000 | 1–2 kHz | 2–4 | 4–8 | 8–16 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| A0 | −6.0 | +0.6 / +1.0 | +0.3 / +0.6 | +3.5 / +5.2 | +1.2 / +5.6 | +0.6 / +13.4 | +2.6 / +3.0 |
| E1 | +1.5 | +0.8 / +1.0 | +0.5 / −0.2 | −0.4 / −0.1 | +0.3 / +0.9 | +0.1 / +2.5 | +0.5 / +2.5 |
| C2 | +4.5 | −1.9 | +3.3 / +3.5 | −0.5 / −0.3 | +0.1 / +0.8 | +0.2 / +2.1 | +0.3 / +7.6 |
| G2 | +3.4 | +6.0 | +0.9 / +0.7 | +1.0 / +0.5 | 0.0 / +2.2 | +0.5 / +2.7 | +0.7 / +5.8 |
| C3 | +6.2 | −2.8 | −2.7 | −1.1 / −1.3 | −1.5 / −0.8 | +0.6 / +2.8 | +0.8 / +4.0 |
| C4 | +0.1 | −2.0 | +2.7 | +0.1 | +2.2 | +0.3 | −0.6 |
| C5 | +0.6 | −0.5 | −0.8 | 0.0 | +2.6 | +0.9 / +1.2 | +1.9 |
| C6 | +1.9 | −2.0 | +0.2 | +0.6 | +2.2 | +0.7 | +1.8 / +2.3 |

The row alone moves single bands by up to 6 dB in the first half second, up or down, mostly below 1 kHz, and by up to 8 later in the tone. The
motion along then adds to the bass above 1 kHz: on A0 2 dB between 1 and 2 kHz, 4 between 2 and 4 and 13 between 4 and 8, on E1 to C3 up to
2.4 below 8 kHz and 2 to 7 above. From C4 up it adds at most 0.3 dB below 8 kHz. In a softer note it fades: at 2 m/s it adds 2.1 dB on A0
between 2 and 4 kHz, 1.3 on C3 between 4 and 8, and at most 0.5 elsewhere below 8 kHz.

The bridge's height is a placeholder in ADR-0002 (its top is 30 mm above the board's middle in the treble and 55 in the bass, from secondary
sources), and the board there has no bridge that stiffens it. And a real string does not end at the bridge. It runs on to the hitch pin, and
that short silent end is stiffer still. The engine's strings do not have it (roadmap 5.4). With a guess at its length for every string (5 to
25 cm), single low bands move by up to 9 dB once more (C3, below 250 Hz). And a first look at a computed body (ADR-0010's draft) shows how far
off the placeholder can be. Held by all the strings, that body's top gives way along them by 1 to 5 dB more than ours at A0's place, by 1 to
10 less at E1's and C2's, and by up to 17 more at C3's to C6's, depending on the octave. So these numbers say how large the effect is, not
where it falls. The third direction takes its numbers from ADR-0010's computed body as soon as that table exists, and from the placeholder
height only until then; the strings' silent ends come at milestone 10. Nothing new has to be guessed meanwhile. (Since 26 December 2026
the computed body has these silent ends itself: their pull across the strings and their steel along them, ADR-0010 6.)

**On the full board** (ADR-0004) the bridge has two rows per string, 468. Offline each string gets a third one, 702 in all, as the roadmap has
it. The live version of that board (ADR-0012) has to find room for them; until it does, it plays with ADR-0006's strings. *(2026-12-30:)*
The full soundboard played live (ADR-0021) has the third direction now, on 24 points more, and loud strings are stretched there (4.6). The
small live board has neither.

## 7. Drumheads

A drumhead held at its rim cannot share its stretch evenly: it settles into a tension that is highest in the middle. ADR-0006 (8) left this
open, with a factor to be chosen for the lowest modes. The method here is the full answer: the same energy, a sum of squares of quadratic
forms, with shapes in the film's plane instead of cosines. The film's own motion in its plane is fast (on a 14-inch head its first resonance
lies near 3 kHz, far above a drum's low modes), so it can be taken as settled. Milestone 7 may start with ADR-0006's one number and go to a
few shapes if the glide of hard hits asks for it. Nothing in the step has to change.

## 8. Cymbals

A plate's shapes and products come from its bending modes and a table computed offline:

$$V = \sum_k \tfrac12 c_k P_k^2,\qquad P_k = \tfrac12\sum_{ij}H_{k,ij}\,q_iq_j .$$

That is von Kármán's theory of plates, which the literature on gongs uses, written in modes. $H_k$ says how much two bending modes together
stretch the plate in the pattern of shape $k$. The step is the one of 4.2, word for word: stresses from the mean of the step's ends, rounds,
an error in energy that is known exactly.

I tried it on a flat round bronze plate with a free edge, 40 cm across. Its frequencies and the constants of its shapes agree with published
ones within 0.2%, and the stretching energy of one mode with a direct solution within $10^{-6}$. One millimetre thick, with 131 modes to 4 kHz
and 69 shapes:

| Blow | Moves by | Rounds per sample | Energy off after 0.25 s |
| --- | --- | --- | --- |
| 3 g·m/s | under 0.1 of its thickness | 2.0 | $5\cdot10^{-12}$ |
| 30 g·m/s | 0.3 of its thickness | 2.0 | $5\cdot10^{-8}$ |
| 150 g·m/s | 1.0 of its thickness | 3.0 | $2\cdot10^{-8}$ |

Then a cymbal's own test, on the same disc, struck near its edge for a millisecond. DESIGN.md's test T16 asks for a delayed swell of what lies
above 5 kHz in a hard stroke, and for none in a soft one:

| Modes to | Shapes | Hard stroke (500 g·m/s, a 50 g stick at 10 m/s): above 5 kHz it is loudest after | and by then has grown by | Soft stroke (3 g·m/s) |
| --- | --- | --- | --- | --- |
| 6 kHz | 69 | 278 ms | 24 dB | no swell |
| 6 kHz | 188 | 202 ms | 23 dB |  |
| 12 kHz | 69 | 302 ms | 25 dB | no swell |
| 12 kHz | 188 | 186 ms | 26 dB |  |

With the linear plate there is no swell at either. The method makes the wash by itself, without noise added. (These runs took a step when it
was off by $10^{-9}$ of the blow's energy.) The rounds went up to 3.3 to 3.9 per sample, and the energy was off by at most $2\cdot10^{-6}$ of
the blow's. The disc is slower than T16 asks: it peaks after 186 ms or more, not after 10 to 100. A real cymbal is bowed, its bell is stiff,
and its losses are others; milestone 8 will tell.

Two things are different from a string. A plate has more than one rest position once it buckles, so there is no theorem of one solution; the
rounds settle all the same (the table). And the table of products grows fast: the disc's 193 modes to 6 kHz need 86,000 of them with 69
shapes, its 374 modes to 12 kHz 636,000 with 188. One second of the first takes some 40 seconds of one core, of the second several minutes.
DESIGN.md plans 32 to 48 bending modes and 16 to 24 shapes, with noise-like modes above them. The spike of milestone 8 should start from this
method, measure how far up it can go live, and compare by ear, as planned. Offline it can go to the top of the band.

A cymbal's curved shape adds a term to each $P_k$ that is linear in the modes. The step does not change. The motion in the plate's plane,
whose first resonances lie between 3 and 5 kHz on cymbals of 20 to 14 inches, can be kept as on a string, or left settled, as the literature
does. That is for milestone 8 to measure.

## 9. What it costs

These are estimates from measured pieces: the time of one round of the shapes for seven sizes of string, measured under the machine's lock,
while other work went on; the rounds of 4.2, in a chord as many for all strings as the slowest needs; ADR-0006's time for one pass over the
partials; and for every round after the first the bridge's solution and the threads' meeting. What this ADR adds to ADR-0006, in µs a sample
of 20.8:

| | One thread | Four |
| --- | --- | --- |
| One A0, loud | 7.4 | 7.6 |
| One C4, loud | 1.4 | 1.5 |
| Ten loud notes from C2 to E5, ringing | 24 | 7.3 |
| the same while their hammers touch | 22 | 6.7 |
| The ten lowest keys, all loud | 56 | 16 |
| Always: the bridge's third row, and the partials along of all strings, which answer it | 2.2 | 0.6 |

One key does not get faster with more threads, because it is one piece of work (5). Offline none of this matters: a second of ten loud notes
takes 1.1 seconds more on one core. Whether such a chord fits live depends on savings that are not built yet.

What section 4.6's settings save, for the ten loud notes on four threads, 7.3 µs as planned: with a tolerance of $10^{-9}$ they take 4.7. With
the cut-offs at 8 and 4 kHz they take 5.7, with 4 and 2 kHz 3.8. With motion along only up to B3 they take 5.6, only up to G2 4.4.

*(Measured 2026-12-30:)* the form for live playing that took these settings' place (4.6) takes 0.7 µs a sample on one thread for a loud A0
and 0.8 for a C2, and the second passes of all strings together at most some 6, more only while many keys are struck at once. The rods that
every string is along itself added 1.7 to 2.5 of the 20.8 µs to the longest buffer of the whole piano on six threads, and the stretch up to
0.8 more.

## 10. Tests

| Test | Passes when |
| --- | --- |
| T2, with motion along | with the step's tolerance at $10^{-11}$, a lossless struck key's energy drifts by less than $10^{-7}$ in 10 s on A0, E1, C2, C3, C4, C5 (the prototype: at most $3\cdot10^{-8}$; at the playing tolerance of $10^{-10}$ up to $6\cdot10^{-7}$) |
| T3, with motion along | every step balances to $10^{-9}$ of the note's energy, what is booked at the gate included: a loud key, a chord, a key under its hammer again, a damper falling, a string turning quiet and loud again, a loud string retuned |
| T4, more scenes | 300 random keys struck twice at up to 100 m/s: finite, every step settled |
| T21, more scenes | a loud bass chord is bit-identical at 1 to 8 threads |
| T22, its clause on the strings' motion along | with the ratio this ADR's two factors give, $x_k^2\cos x_k/\sin^2 x_k$, in place of $(x_k/\tan x_k)^2$, against the same design at four times the rate; due with this ADR's code instead of at milestone 8 |
| New: against the rod | one string, ends held, 6 m/s, against tables stored from the rod: partials 1 to 6 within 0.15 cent on A0 to C5; the pull up within 0.5 dB and the pull along within 1 dB in every octave band to 8 kHz (C5: 1.5) |
| New: tones along the string | A0 and C2 at 6 m/s, one second against a stored run of the rod: the ten strongest tones of the pull along below 4 kHz within 0.2 Hz and 0.5 dB (the prototype: 0.07 and 0.2) |
| New: first arrival | the pull along reaches the bridge before the wave across by the rod's lead, within 0.1 ms, on A0, C2 and C4 |
| T16 at milestone 8 | as it stands; the core's own books as in T3 |

*(2026-12-30:)* The form for live playing (4.6) has tests of its own: one pass against the same string with every sum written out; strings
and board together against a solution of both in every sample; a string whose end gives way never holds more than at the beginning; no block
after which a key holds more than it had and the bridge and the blows brought (`test_loud_string.cpp`, `test_loud_key.cpp`,
`test_loop_strings.cpp`, `test_loop_board.cpp`, `test_full_piano.cpp`).

ADR-0006's test of the stretch gets new references with this ADR: with the bridge's third row the tension rises by up to 4% less between 10
and 20 ms after the throw.

## 11. In what order to build it

After ADR-0006's branches, at the end of milestone 4:

1. The third row of the bridge, every string's stiff end, and the partials along, all linear. This alone changes every note (6.2), so T8, T9
   and the decay times are measured again.
2. The densities and the pull, with a unit test against the integral over the string; what happens at the gate, at a retune and with a new
   plan.
3. The rounds, on keys without small steps. T2, T3, T4, the three new tests, and ADR-0006's references anew.
4. Keys with small steps: the uneven tension held over the sample.
5. The threads, T21, benchmarks.

At milestone 7 the drumheads take one tension first (ADR-0006), and shapes if the glide of hard hits asks for them. At milestone 8 the spike
runs on branch 2's kernel, with tables of products instead of the cosines.

## 12. The text for DESIGN.md

Approved on 2026-12-23; DESIGN.md has it since this ADR was merged. **DESIGN.md, "Global nonlinearities (per resonator)",** after ADR-0006's
item on the stretch:

> - Uneven stretch of strings (every sample, ADR-0009). V = (EA - T0) L (p\_0^2 / 2 + b\_0 p\_0 + 1/2 sum (p\_k^2 / 2 + b\_k p\_k)), without
>   the cap, on every string. p\_0 is half the mean squared slope of all partials (S / L), b\_0 the stretch of the string's end along itself,
>   p\_k the cosine components of half the squared slope (quadratic forms in the partials below 8 kHz), b\_k those of the motion along. The
>   sum runs over the string's partials along itself: those below 12 kHz, and the first one in any case if it lies below 18 kHz (3/8 fs if
>   that is less, for the highest value a control can give it), both counted at the key's nominal string; from D#6 up there are none. Discrete
>   gradient, solved in rounds until the energy the step is off by, which is known exactly, is under 1e-10 of the note's. Under small contact
>   steps the uneven part is held over the sample. A string under ADR-0006's gate drops all of it; when it is loud again, after a retune and
>   with a new plan the densities are formed anew from the partials' places, and the change of V is booked.

and instead of "Plate geometric nonlinearity (cymbals, gongs): see Percussion, spike M8.":

> - Plate geometric nonlinearity (cymbals, gongs): the same core, with tables of products of two bending modes instead of cosines (ADR-0009
>   section 8); spike M8.

**"Discretization (fixed)",** at the end of the static anchor's item (and in "Settled decisions" and at "A static-anchored mode runs with
m'\_n" half a sentence that points here):

> For the strings' partials along themselves, whose end moves with the bridge, the anchor is not a corrected mass but a factor Omega\_n /
> omega\_n on the weight through which the stretch drives them. Their mass stays, and their coupling to the end takes x\_dn / sin x\_dn like
> every string's (ADR-0009).

**"Strings":** instead of "Later (M10): longitudinal modes for phantom partials in the bass.":

> - Partials along the string below 12 kHz, the first one up to 18 kHz (3/8 fs if that is less), 840 on A0 to D6, with losses of their own
>   (ADR-0009). They make phantom partials and the wave that reaches the bridge first.

**"Bridge and soundboard":** in the item on the bridge end, "with two axes: vertical, and horizontal along the string's $\hat h$" becomes
"with three axes: vertical, horizontal across the string (h), and along the string", with the sentence "The motion along is the bridge's
height times the board's slope in the string's direction until the computed body's table (ADR-0010) gives it (ADR-0009). Every string holds it
there with its stiffness EA / L, struck or not." In the item on the host system, "two rows per string (468 for 234 strings …)" becomes "three
rows per string (702 for 234 strings …)", followed by "that of the simplified board three for each of its 16 segments, 48", and a sentence is
added: "The live board has no row for the motion along the strings yet and plays with ADR-0006's strings until it has (ADR-0009)."

**"Cymbals":** the item on the nonlinear core begins "The core of ADR-0009 with von Karman's coupling among the lowest …". **Table of
milestones:** M4's row adds "strings that move along themselves (ADR-0009)", its definition of done "ADR-0009's tests pass"; M10's row loses
"phantom partials". **Tests:** T2, T3, T4 and T21 as section 10 words them, the three new rows as T28 to T30, and in T22's clause on the
strings' motion along the ratio of section 10 and "(M4, ADR-0009)" for "(M8)".

**Notes in older ADRs,** each one sentence that points here: ADR-0002 4.1 (the third direction) · ADR-0005 4.5 and Q3 (a factor for each
place; no small steps for the motion along) · ADR-0006 2.4 (no cap), 6 ($c$ is the wire's own), 2.8 (what is booked, and densities anew) and 8
(drumheads).

## 13. What remains uncertain, and what is left out

- **The wood's phantom partials.** Rokni and others (2017) damped all strings of a grand, shook its soundboard at 82 and 110 Hz, and still
  measured the sum of the two tones, in proportion to the product of their powers. They think the wood's share may be as large as the
  strings', or larger. They went no higher than 150 Hz, so this says nothing about the region above 400 Hz, where the strings' own are
  strongest. A later abstract of the same group puts the strings' share well below the rest. No law for the wood is known, so none is
  proposed. A recorded Yamaha C5 speaks against a large share. Its A0 and C1 swing up and down and sideways with two slightly different sets
  of overtones. Inside a string the two sets hardly mix, in the wood they would. Between 0.9 and 3.2 kHz the sums of one overtone from each
  set are 16 to 21 dB weaker than those within a set would make them, so there the wood has less than a tenth of the power.
- **Too much metal in the bass?** On the one C2 of section 2 ours has 16 dB more than the recording from 2 to 3 kHz. That may be chance: where
  a resonance along the string falls between the overtones moves the tones of one note by 8 to 11 dB, and only medians over many keys can
  judge a model. So I played 24 keys from B flat 0 to C5 with a Steinway B's strings, its felts and losses, on the computed body of a
  published concert grand, and held them against the medians of all loud notes up to C5 of the two recorded grands (`n32_yardstick.py`;
  nothing is fitted). Above 1 kHz 11 of 18 medians, six regions by three bands, lie between the two pianos or within 3 dB of one. The other
  seven are 5 to 9 dB off, six of them too strong. From 0.5 to 1 kHz the bass, A0 to E2, is 7 to 13 dB too strong. With three to five keys in
  each median 5 dB mean little, but this is so in all three regions. I have not found the reason. The bridge's own weight, which the
  simplified board leaves out, moves these tones by 2 dB at most. A bridge that passes on an eighth of the pull above 2 kHz takes 3 to 10 dB
  off, but not there (`n27_bridge.py`, `n28_losses.py`, `n29_highs.py`). So what the table in 6.2 adds to the bass may be too much, and
  milestone 10 has to fit it.
- **The bridge's answer along the strings** (6): a placeholder until ADR-0010's table exists. The prototype adds to that: it takes the losses
  of the board and the strings that hold it one by one. Between 1 and 8 kHz that makes the top's give along the strings up to 0.6 dB too
  small, and what is heard of a pull along up to 1.8 dB too loud. So the gains in the table of 6.2 are that much too large at worst. The
  engine will not have that error, because it solves the third row with the others.
- **Strings that slip.** The first wave along C4 pulls with 47 N, 7% of its tension. Whether the string then slips over its bridge pins nobody
  has measured. If it does, the first edge is softer than here.
- **Losses along the string.** I have found no measurement. I took over what ADR-0006 has for the motion across: the steel's own loss (a loss
  factor of $3.5\cdot10^{-4}$) and the ends that give and lose, which here take the most, $4\cdot10^{-3}$ in the bass, $6\cdot10^{-3}$ at C4
  and $1.5\cdot10^{-2}$ at C6. For a winding I guessed $10^{-3}$. These numbers set how sharp the resonances along the string are, and so how
  far single tones of the table in 2 stand out. In the bass they decide little below 4 kHz, because there the bridge takes 1.4 to 5 times as
  much from these waves as the string. Without the ends' part the tones of A0 would move by at most 1.7 dB, those of E1 and C2 by 3.0, and the
  octave bands of the first half second by 1.6 dB below 4 kHz and by 3.2 from 4 to 8, on five keys from A0 to C4. Higher up the string's own
  losses count more: on C4 the tone at 3,975 Hz would stand 6 dB higher.
- **What couples twist and stretch** is left out. In the rod it is there and is too small to see.
- **Bare ends and the string beyond the bridge** (roadmap 5.4, 5.5): offline tables, as in ADR-0006.

## Recordings

In `artifacts/adr0009/audio/`, each file the same note twice, first with ADR-0006's strings and a bridge that is held along them, then with
everything in this ADR. One key on the whole soundboard, two microphones at 2.5 m, no room or case noise, the same gain for both.

- `A0_ff_along.wav`, and the same for E1, C2, G2, C3, C4 and C5: 6 m/s. The metal is in the bass. On C4 and C5 the motion along is hardly
  heard; what differs there comes from the bridge's third row, up to 3 dB in single bands at the start and on C4 up to 7 later.
- `A0_mf_along.wav`, `E1_mf_along.wav`, `C2_mf_along.wav`: 2 m/s.
- The disc of section 8, struck softly to hard, with and without the nonlinearity: `plate_3_core.wav`, `plate_3_linear.wav`, and the same for
  30, 150 and 500 g·m/s.

## 14. The questions and your answers

You answered Q1, Q2, Q3 and Q8 with (a) on 2026-12-23. Q4, Q5, Q7 and Q9 change nothing one could hear and were settled the same day, each
with (a). Q10 came with the form for live playing and was answered on 2026-12-30.

**Q1. Shall strings move along themselves, with the full coupling and exact books?** (a) Yes, *recommended*: A0 to D6 get 840 partials along
their length; the uneven tension acts back on the partials; every step's energy closes to $10^{-10}$. It adds a line to the mode
discretization (4.3). (b) One way only: a tenth of the cost, but C3 comes out up to 12 dB too loud above 4 kHz, and no energy balance. (c) Not
at all: ADR-0006's strings, without phantom partials.

**Q2. When?** (a) At the end of milestone 4, *recommended*: it extends ADR-0006's step while that code is fresh, needs nothing from later
milestones, and the piano is what you play. (b) At milestone 8, together with the cymbals (the roadmap's plan). (c) At milestone 10
(DESIGN.md's plan), when the computed body tells how the bridge gives way.

**Q3. Shall the bridge get a third row now?** (a) Yes, *recommended*, one per segment on the simplified board and one per string on the full
one, with the bridge heights ADR-0002 already uses. All strings then hold the bridge as they do in a real piano, and every note's low bands
move by a few decibels. The computed body's numbers (ADR-0010) replace those heights as soon as its table exists. (b) Let the strings pull
along only through the small angle at which they press on the bridge, until milestone 10 has a computed bridge. That is certain but a sixtieth
of the pull, and nearly all of the effect is lost.

**Q4. Which formula?** (a) The short one in the engine, the exact root offline as the judge, *recommended*: they differ by at most 0.02 cent
and, up to 8 kHz, 0.12 dB on eight keys, and only the short one allows shapes. (b) The exact root in the engine (the roadmap's wish): it would
have to be summed over points along the string, at several times the cost.

**Q5. Shall milestone 8 try cymbals with this method?** (a) Yes, *recommended*. The plan for the spike stays: it is compared by ear with the
simple cymbal, and T16 decides. (b) Leave milestone 8 to choose its method.

**Q6** asked whether to measure first how much of these tones the wood makes. It fell away on 2026-12-23. A recorded grand now says how much
of them sounds in all (2), though not who makes it, and nothing here depends on the answer.

**Q7. Shall the plan carry section 4.6's settings for live playing?** (a) Yes, off by default, *recommended*. (b) No: live and offline
always compute the same. *(2026-12-30:)* The settings give way to the form of Q10; the plan has none of them.

**Q8. Shall the motion along the strings make one step a sample, like everything else?** ADR-0005 left this to you. (a) Yes, *recommended*: in
the treble the pull along between 4 and 8 kHz is off by up to 1.3 dB, everything below by 0.3 at most. (b) Two steps a sample from C4 up: up
to 0.8 dB there, for twice the work on those strings.

**Q9. Shall section 12's text go into DESIGN.md, and the notes into the older ADRs?** (a) Yes, *recommended*. (b) With changes you name.

**Q10. Shall the full soundboard have this form for live playing?** (a) Yes, *recommended*: off by default in the plan, and the plug-in
turns it on with the full soundboard of the grand of 211 cm, with a switch in its window for projects that need the time; on the concert
grand as soon as it fits there. (b) No: live, low strings stay without metal and hard notes do not begin sharp. Other renders are to have
both either way, by the exact step; until that is built nothing has them. **Answer:** (a), approved by the owner on 30 December 2026. By the
times in 4.6 it fits on the concert grand, too. *(Built the same day:)* the switch is in BDSM Piano's window, on by
default with both grands; a project from before it opens with the metal off.

## Papers

H. A. Conklin, "Generation of partials due to nonlinear mixing in a stringed instrument", JASA 105 (1999). B. Bank and L. Sujbert, "Generation
of longitudinal vibrations in piano strings", JASA 117 (2005). B. Bank and H.-M. Lehtonen, "Perception of longitudinal components in piano
string vibrations", JASA 128 (2010), EL117; I could read only its abstract. J. Chabassier, A. Chaigne and P. Joly, "Modeling and simulation of
a grand piano", JASA 134 (2013). E. Rokni, L. M. Neldner, C. Adkison and T. R. Moore, "The production of phantom partials due to
nonlinearities in the structural components of the piano", JASA 142 (2017), EL344, [open copy](https://par.nsf.gov/servlets/purl/10055672). T.
R. Moore, L. M. Neldner and E. Rokni, "Structural contributions to phantom partial generation in the piano", JASA 144 (2018); I could read
only its abstract. M. Ducceschi and C. Touzé, "Modal approach for nonlinear vibrations of damped impacted plates", J. Sound and Vibration 344
(2015). L. Cremer, M. Heckl and B. Petersson, *Structure-Borne Sound* (2005), for the mobilities of an endless plate.
