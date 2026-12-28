# ADR-0013: Tuning

- Status: accepted on 2026-12-23, the day it was proposed, with all four questions as recommended (section 13). Built
  in M4, drums in M7.
- Decides: how any source of tuning becomes the tension of a string or a drumhead; which pitch is tuned; what the
  default is; how pitch moves while notes ring; how far a string may go; whether the plug-in speaks MTS-ESP. Piano:
  M4; drums: M7.
- Builds on: DESIGN.md ("Strings", "Tuning", T10), PROGRESS.md open question 1 (your requirement), ADR-0002, ADR-0003
  section 15, ADR-0004, ADR-0005. ADR-0006 (the strings at M4) is written beside this one; they meet in 2.5 and 6.3.
- Evidence: `artifacts/adr0013/` (gitignored), listed in its `INDEX.md`. Files named below lie in its `out/` unless a
  path is given. Every number comes from a script there, is marked as an estimate, or has its source in section 14.
  Independent readers tried three times to break it; `review1a/` to `review3/` say what was found and what became of
  it.
- Machine: M2 Pro at 48 kHz. The strings are today's table, the board is the full board as ADR-0004 approved it, a
  thick plate under an explicit bridge with 3796 modes. Both are placeholders until M10. On the day of this ADR a
  plate seven times as stiff in bending was chosen, and strings that lose less (ADR-0012, question 6). So the sizes
  will change; the method will not.

## 1. In one page

**What you hear.** Today each string is tuned as if it stood alone between two walls, to its note in equal
temperament. Two things are then wrong. A stiff string's overtones are sharp, so octaves beat: the partials that
should meet miss each other by 4 cents in the median octave and by 21 to 29 at the top. And the bridge moves under
the strings, which shifts each key a little, by 0.7 cent on the median key and 2.6 at most. From M4 on:

- **The default sounds like a piano that a concert tuner has tuned.** A4 = 440 Hz, equal temperament, octaves
  stretched as far as this piano's own strings ask for (A0 13 cents low, C8 45 cents high), and each key right as it
  sounds on the board, within 0.2 cent on the median key and 1.3 at worst.
- **Any other tuning is one setting away.** A reference pitch, a temperament in a chosen key, a Scala scale with its
  keyboard map, another program that speaks MTS-ESP, and your own offsets for a key or for a single string.
- **Pitch can move while notes ring.** Every string glides as if someone turned its tuning pin, without a click. At
  any moment it can go down by two octaves and up by one.
- **A scale with other steps gets a piano strung for it.** With 19 steps to the octave the 88 keys span 4½ octaves.
  Each key then has a string of the right length and gauge for its pitch.
- **A drumhead takes a pitch for a mode you choose** (M7), each head of a drum on its own.

**What it costs.** Next to nothing while the tuning stands still (some keys take more small steps at a strike, 6.2).
While every string of the piano moves: a good half of one core, shared by the threads, the same on the simplified
board and on the full one (6.4). Once per board: a tenth of a second to compute how its bridge pulls (4.3).

**One point touches a protected rule,** the discretization of the modes. During a live retune every mode's pitch and
decay follow the new tension exactly, and the matrix that ties the strings to the bridge stays as the plan had it.
That is what makes the cost independent of the board. What gives way is a mass of some milligrams at each string's
end, which stands for the partials that the engine leaves out. It may shrink, but it must not run out, and that sets
how far one plan reaches up (6.2).

**What I ask you** (section 13; answered on 2026-12-23, each as recommended):

1. Is the tuner's tuning the default, or plain equal temperament?
2. Does a scale with other steps get new strings, or the old ones at other tensions?
3. May the plug-in take in the two source files of the MTS-ESP client?
4. Is the text for DESIGN.md (section 11) right?

**What stays as it is:** the port and junction contract (how far a hammer or a damper moves its string follows the
string's pitch at ticks, as it does today), the contact laws, the plug-in targets.

## 2. The pitch of a piano key

A *cent* is a hundredth of an equal-tempered semitone, 1200 to the octave.

### 2.1 A string's own pitch

A string sounds many *partials* at once. If it were perfectly flexible, their frequencies would be 1, 2, 3 ... times
the first. A piano string is steel and resists bending, so its partials are sharp, the higher the more. Partial $n$
of a string held at both ends has the frequency

$$f_n = \frac{n}{2L}\sqrt{\frac{T + K n^2}{\mu}}, \qquad K = \frac{\pi^3 E d^4}{64 L^2}, \qquad B = K/T$$

with $T$ the tension, $L$ the length, $\mu$ the mass per metre, $d$ the diameter and $E$ the steel's stiffness. $B$
is the string's *inharmonicity*. C4 has $B = 4.3\cdot10^{-4}$: its tenth partial is 36 cents sharp. C7 has
$1.2\cdot10^{-2}$: its second partial is already 31 cents sharp.

Length, gauge and mass are the maker's choice; the tuner has the tension. Solved for it,

$$T = \mu\left(\frac{2 L f}{n}\right)^2 - K n^2 \qquad\text{puts partial } n \text{ of the lone string on } f.$$

### 2.2 The bridge pulls

One end of the string rests on the bridge, and the bridge moves. How readily it moves at a frequency is its
*mobility* $Y$: velocity per force, a complex number. Where the board there acts like a spring, the string end gives
way in step with the string, the string is in effect longer, and the partial is flat. Where the board acts like a
mass, the partial is sharp. For $N$ strings that swing together,

$$\text{pull in cents} = -\frac{1200}{\ln 2}\; N\,\frac{T + Kn^2}{L}\;\frac{\operatorname{Im} Y(\omega_n)}{\omega_n} .$$

Each string feels the bridge move under all $N$, so three strings together are pulled three times as far as one
alone. Tuners know this from the shop: a unison drifts when the mutes come out. On the full board C4's first partial
is pulled by −4.9 cents with its three strings and by −1.7 with one; its partials 2 to 6 move by less than a cent
(`pulls.txt`). The pull is large where the board has a mode nearby, mostly in partial 1 of the bass and tenor, 11
cents on A1, and it follows no pattern.

### 2.3 What counts as the pitch of a key

The partials of one key are thus pulled by different amounts, and no tension can put all of them right. The ear takes
the pitch of a complex tone mainly from a few low partials: the third to the fifth for fundamentals of 100 to 400 Hz
(Ritsma 1967), or, as Dai (2000) found, those near 600 Hz, wherever the fundamental lies. In the bass the first
partial hardly counts; in the treble only the first is left. This ADR weighs partial $n$ by how near it lies to 600
Hz, by its strength, and by how well a hammer at one eighth of the string can drive it:

$$w_n \propto \frac{1}{n}\,\left|\sin\frac{n\pi}{8}\right|\,
\exp\!\left(-\tfrac12\left(\frac{\log_2(f_n/600\,\text{Hz})}{0.8}\right)^2\right).$$

For A2 the weight sits on partials 3 to 5, for C4 on 2 and 3, for C6 on the first. **The pitch of a key is the
weighted mean of its partials' distances, in cents, from where a lone string on target would have them.** If the ear
listened at 400 or at 900 Hz instead, half the keys would come out within 0.13 cent of this, 95% within 0.5, all
within 0.9 (`t2_sounding.txt` 6). A tuning device that looks at one partial only may show a little less or more: A4's
first partial then sounds at 439.8 Hz.

A partial near a board mode is not one clean tone; it can split in two that beat. Its frequency is then the mean of
the instantaneous frequency weighted by intensity, as Anantharaman, Krishnamurthy and Feth (1993) proposed for how
listeners judge it. It is measured on the bridge's velocity.

A unison dies in two stages. At first its strings swing together, and the bridge pulls them. When that motion has
gone into the board, what remains is the strings swinging against each other; the bridge does not feel that, and it
sounds at the lone string's pitch. **What is tuned is the first, louder part.** The after-sound then lies as far from
the target as the correction is large: here 0.5 cent on the median key, 1.4 on one key in twenty and 2.7 at worst.

### 2.4 Octaves

Tune an octave so that the upper string's first partial is twice the lower string's, and the partials that should
meet do not: the lower string's are sharp, so they beat. A tuner widens the octave until the beats that can be heard
are slow. In the middle and the treble that is partial 2 of the lower string against 1 of the upper (a *2:1 octave*)
or 4 against 2; in the bass 4:2, 6:3, 8:4 or even 10:5 (Jaatinen and Pätynen 2022, p. 1148). Over the keyboard this
adds up to the *stretch*: the bass ends low, the treble high.

### 2.5 Loud notes start sharp

A string swinging widely is longer than at rest, so its tension rises, and a loud note starts sharp and sinks as it
decays. The physics roadmap (5.2) puts this at 3 to 10 cents at fortissimo, 0.3 to 1.5 at mezzo-forte and under 0.2
at pianissimo. ADR-0006 builds it.

**Tuning sets the tension at rest.** The target is met by a softly played note; a loud one sinks towards it. The rise
is not corrected for: a real piano has it.

## 3. One form for every source

```
  where a tuning comes from          per key                          per string, per head
  ─────────────────────────────      ───────────────────────────      ────────────────────────────
  reference pitch + temperament ─┐
  Scala .scl and .kbm           ─┼─>  pitch in Hz,  ─> stretch ─┐
  MTS-ESP                       ─┘    or: no key               ├─> the bridge's ─> target:      ─> tension
  your offset per key           ────────────────────────────── ┘   pull out       partial n, f Hz
  your offset per string        ─────────────────────────────────────────────────┘
  a head's mode and pitch       ─────────────────────────────────────────────────> mode, f Hz   ─> tension
```

Every source ends in the same record: **a target frequency for a chosen partial of a chosen string, or for a chosen
mode of a chosen head.** What follows it is the component's own law. For a string that is the closed form of 2.1. If
ADR-0006 adds the terms for shear and rotary inertia, the law is its formula for $f_n(T)$, still smooth and rising,
and Newton's method solves it in a few steps. For a head it is a table (section 8). So a new source needs no change
in the engine, and a new kind of component brings three things: the names of its modes, its law, and its limits.

**The steps, for a piano key.**

1. *The key's pitch* $F$. From the reference and temperament, from the scale and its map, or from the MTS-ESP master.
   A key that the map leaves out has no pitch and does not play; its strings keep their tension and stay muted.
2. *Stretch.* $F$ is raised by $S(F)$ cents (section 5). $S$ is a curve over pitch, so it serves any scale. It is
   zero at the A4 you set, and at 440 Hz where a scale's map or an MTS-ESP master gives the pitches: a scale file
   with equal temperament then gives exactly the default piano. Beyond A0 and C8 it goes on at its last slope. A knob
   scales it from 0 to 200%.
3. *The bridge.* The pull $c$ of 2.2, averaged as in 2.3, is taken out: the lone string's first partial goes to
   $F\cdot2^{(S-c)/1200}$.
4. *Offsets.* Each string of a unison has an offset in cents. Their mean is taken out, so widening a unison does not
   move the key's pitch. The default is a table of uneven offsets, 1.5 cents between the highest and lowest string of
   a triple on average, as a tuner leaves them; decided by ear on 2026-12-23. (Until then every triple had +1, 0 and
   −1 cent. All partials of all notes then fade together, at the same product of frequency and time, and a loud chord
   sounds as through a flanger. The measurements of this ADR were made with those offsets.)
5. *Tension*, by the law.

**Tuning by a chosen partial** has two forms.

- *For the stretch:* you choose which partials meet in an octave, 2:1, 4:2, 6:3 or 8:4, for the whole keyboard or for
  a range of it, and the curve $S$ is computed for that pair alone (section 5 shows two such curves). Where a string
  at the top has no such partial any more, the next lower pair takes its place.
- *For a key:* you say where its partial $n$ shall sound, in cents from $nF$, as a tuning device shows it. The value
  to start from is the one that the default tuning gives. It is not zero: partials are sharp by nature, and with its
  second partial exactly on $2F$ C8 would sound 51 cents flat.

**Changes to the string itself.** The *Stiffness* control changes $K$; the tuner solves again for the same targets,
so the pitch holds. The curve $S$ is that of the strings as they are strung, and does not follow this control. The
*Tension* control and a pitch bend are offsets in cents on top of the target: the pitch follows them.

**The sources, and which one wins.** An MTS-ESP master, when one runs and the plug-in is set to follow it; else a
loaded scale; else the reference and temperament. The stretch belongs to the strings, not to the scale, so it applies
to all three; its knob takes it out. The project stores the text of a loaded scale, not its path, so it opens the
same elsewhere.

| Source | What it gives | Checked against (`t1_scales.txt`) |
| --- | --- | --- |
| Reference | A4 from 380 to 480 Hz | — |
| Temperaments in any key: equal, Pythagorean, quarter-comma meantone, Werckmeister III, Kirnberger II and III, Vallotti, Young II | twelve cents values, A4 kept on the reference | published tables: within 0.0005 cent, 0.05 where the table itself is rounded to 0.1 |
| Scala `.scl` | any number of steps, any period | Scala's own meantone file: 5·10⁻⁶ cent |
| Scala `.kbm` | which key plays which step, the reference key | 26 frequencies expected by another implementation's tests: all met; 10 damaged files: all refused |
| A scale without a map | its first note on middle C, 261.626 Hz | equal temperament comes back exactly |

A damaged file is refused with its reason, and the tuning stays as it was.

## 4. The keys as they sound

### 4.1 Four tunings

Every key was struck on the full board with all 234 strings on it, the dampers down on every other key, in the
frequency domain (`py/sounding.py`; the engine cannot do this until the full board runs in it). The error is the
distance of the key's pitch (2.3) from its target.

| Error in cents: median, 95%, worst (`t2_sounding.txt` 1) | Lone strings on target | **Corrected** | Every key by ear, twice |
| --- | --- | --- | --- |
| Default: 440 Hz, equal, stretched | 0.5, 1.4, 3.0 | **0.2, 0.6, 1.3** | 0.0, 0.0, 0.1 |
| Vallotti on C | 0.6, 1.4, 3.1 | **0.2, 0.7, 1.3** | 0.0, 0.0, 0.1 |
| Quarter-comma meantone on C, 415 Hz | 0.6, 1.5, 3.2 | **0.2, 0.7, 1.2** | 0.0, 0.0, 0.0 |
| 19 equal steps, strings that follow the pitch | 0.5, 1.5, 2.1 | **0.2, 0.6, 0.8** | 0.0, 0.0, 0.0 |

*Corrected* means: the bridge's pull is computed (4.3) and taken out. *By ear*: every key is played in the model and
corrected by what is heard. That is exact and takes minutes for each tuning.

In the octaves as they sound, the partials that should meet miss each other by 4.0 cents today (median; 21 on one
octave in twenty, 29 at worst), and by 1.6, 4.0 and 5.8 with the new default. The strings alone, on a bridge that did
not move, would leave 1.6, 5.1 and 6.1. So nearly all of this gain is the stretch's.

**What stays as nature has it.** From a quarter of a second to a second after the strike the keys lie 0.2, 1.0 and
1.3 cents from the target (`t2_sounding.txt` 1). Two to four seconds after it, when only the after-sound is left, it
is 0.5, 1.4 and 2.7, as much as the correction (`../review2a/r2_after.txt`, each key alone on the board; on ten keys
tried with all strings on it the largest is 2.5, `../review3/s2_top.txt`). The pedal lets all other strings ring
along, and that moves the keys by 0.2, 0.7 and 1.1 cents (`t2_sounding.txt` 7); they are tuned with the pedal up. And
one number per key cannot put each of its partials right: the one that is farthest off misses by 1.0 cent on the
median key, by 8 on E3.

**How sure are these sizes?** As sure as the board. With thin-plate modes and either bound of its glue line the keys
lie 0.6, 1.6 and 2.0 cents off before the correction and 0.2, 0.8 and 1.3 after it. On a plate without a bridge, 2 to
6 times as mobile where the strings land, they lie 1.0, 4.9 and 9.2 off, and the same correction leaves 0.4, 2.7 and
7.3 (`t2_sounding.txt` 8).

### 4.2 The default, key by key

| Key | Stretch | Correction for the bridge | Tension | Change of tension | Error before | after |
| --- | --- | --- | --- | --- | --- | --- |
| A0 | −12.7 | −0.4 | 1773 N | −1.5% | −0.1 | −0.6 |
| A1 | −9.1 | −0.7 | 1348 N | −1.1% | +0.5 | −0.2 |
| A3 | −2.2 | +0.3 | 678 N | −0.2% | −0.4 | −0.1 |
| A4 | 0.0 | +0.2 | 646 N | 0.0% | −0.4 | −0.1 |
| C5 | +0.5 | −0.4 | 623 N | 0.0% | +1.4 | +1.0 |
| C6 | +4.2 | −0.3 | 596 N | +0.5% | −0.1 | −0.4 |
| C7 | +14.5 | +0.2 | 554 N | +1.7% | −0.4 | −0.2 |
| E7 | +21.8 | −0.6 | 612 N | +2.5% | +1.0 | +0.4 |
| C8 | +44.8 | −2.6 | 752 N | +5.1% | +2.9 | +0.4 |

(In cents, `t2_sounding.txt` 4.) The bridge asks for 0.6 cent on the median key, 1.4 on one key in twenty and 2.6 on
C8; 12 keys are moved by more than a cent for it. The large changes of tension at the top are stretch.

### 4.3 Where the pull comes from

From a table of the board's own mobility at each key, with no string on it, at 555 frequencies 1% apart from 24 Hz to
6 kHz. The formula of 2.2 gives each partial's pull from it: within 0.2 cent of the pull that is heard on the median
key, 0.6 on 95% (`t2d_table.txt`). The table is one product of matrices, a tenth of a second for one core (estimate;
0.02 with a tuned library). A table with all strings on the board would need a solution of the whole system at every
frequency and comes out no better: 0.2 and 0.5.

*The table belongs to a board:* the simplified, the live and the full board and later M10's each have their own, and
a key is corrected for the board that it sounds on. *The corrections belong to a tuning* and are read from the table
anew for each. Meantone at 415 Hz meets other board modes; with the default's corrections it would be off by 0.3, 1.6
and 2.0 cents (`t2_sounding.txt` 2).

### 4.4 On the engine itself

Today's one-key model was tuned by the same method for its own board of 16 segments, and all 88 keys were rendered at
velocity 64 and measured (`t3_engine.txt`). With each lone string on target they sound 0.8 cent off (median), 3.4 on
one key in twenty, 4.5 at worst; corrected, 0.07, 0.4 and 0.7. For 404 partials the frequency computed and the one
played agree within 0.06 cent (median) and 0.85 (95%).

## 5. The default: how far octaves are stretched

The curve $S$ is computed, not copied from a famous piano. For each octave it takes the five pairs of partials 2:1 to
10:5 and weighs them as in 2.3: how near the pair is to 600 Hz, how strong, whether the hammer drives it. Then it
finds the smoothest curve for which the pairs that count miss each other least (A.5). The rule was given no octave
types. It finds the tuner's by itself: for A1-A2 it leans on 10:5 (40%), 6:3 (38%) and 4:2 (21%), for A2-A3 on 4:2
(47%) and 6:3 (33%), for A3-A4 on 4:2 (47%) and 2:1 (39%), for A4-A5 on 2:1 (78%), and from C6 up on 2:1 alone.

| Curve | A0 | A1 | A2 | A3 | C5 | C6 | C7 | C8 | pairs miss by: median, worst |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| no stretch | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 4.0, 31.9 |
| **the rule** | −12.7 | −9.1 | −7.2 | −2.2 | +0.5 | +4.2 | +14.5 | +44.8 | 1.6, 6.1 |
| 2:1 everywhere | −2.1 | −1.9 | −1.7 | −1.0 | +0.4 | +3.6 | +13.6 | +43.4 | 2.5, 8.4 |
| 6:3 everywhere | −13.2 | −11.7 | −10.5 | −4.7 | +1.4 | +11.8 | +45.0 | +221 | 3.9, 144 |

(`t2c_stretch.txt`; cents, strings held at both ends. On A1, A2, A3, A4 and C5 the double octaves then lie between
1.9 cents narrow and 5.5 wide, the fifths 0.4 to 2.4 cents narrow.)

How much of this is taste? Moving the rule's own numbers (listening at 400 to 1200 Hz, a narrower or wider range,
more or less smoothing) moves the curve by up to 7 cents below C2, 6 up to B5, 4 in the octave above and 13 at the
very top. That is why there is a knob.

C8's 45 cents come from the inharmonicity of the top strings, 0.012 at C7 and 0.020 at C8 in this table. When M10
measures real strings, the curve follows by itself.

## 6. Retuning while notes ring

### 6.1 What asks for it

A pitch bend, the Tension control, an MTS-ESP master that changes its scale, a morph from one temperament to another,
a pedal on a timpani. Each gives new targets now and then: at a MIDI event, once per audio block, at a control tick
(every 32 samples, 0.67 ms). **All strings of the piano follow at once,** ringing or not, because they are one set of
strings and the silent ones answer the sounding ones. The tension moves in a straight line from one target to the
next. A sudden change is spread over 10 ms.

### 6.2 New pitches, the same bridge

In the engine a mode has a mass and two numbers for its pitch and its decay. The strings meet in one matrix, the
bridge's, and what a string adds to it depends on the pitch of all its modes. On the full board a new matrix takes
141 ms (ADR-0004 6.10), the time of 212 ticks.

**So a retune gives every mode its new pitch and decay, keeps its mass, and leaves the bridge's matrix alone.**
Something has to give way for that. It is the mass that the partials which the engine leaves out, those above 16 kHz
and in the bass those above the 96th, stand for at the string's end: 12 milligrams on the median string, 4 on A7,
some 600 on A0. What a string adds to the matrix is this mass plus a part from its modes that grows with their pitch.
As the pitch rises, the mass gives up what the modes' part gains, and the sum stands still.

**The mass must not run out.** On the approved boards each string's end hangs on a small spring, which stands for the
board's modes that are left out (ADR-0004 Q5, ADR-0005 Q2). A spring with less than no mass at its end runs away
within milliseconds, and the balance of energy does not show it: the growth begins exactly where the mass reaches
zero (`t5i_runaway.txt`). Down there is no limit, for the mass grows. Up, the first string would run out of it 345
cents above the plan at 48 kHz and 253 at 44.1 (A7, with ADR-0016's added partial; the median string at 751 and 639:
`t5g_range.txt`).

**So every plan makes room for an octave.** Each string's end gets from the outset as much more mass as a move by
1200 cents up will take: 11 milligrams on the median string and 16 at most at 48 kHz, 14 and 19 at 44.1, next to
nothing at the higher rates. That is 0.4% of a string's own mass as a rule and 8% on C8. The error is small: at rest
a partial below 8 kHz loses 0.1% more or less to the board than it should as a rule, 1.4% at most, and its pitch is
off by 0.04 cent at most; over the whole range these are 5.5% and 0.20 cent (`t5h_end_mass.txt`). **One plan then
serves, at any moment, from two octaves below its tensions to an octave above.** A move beyond stops there, and goes
on when a new plan has landed (ADR-0014).

Three things stay the old plan's while the pitch moves.

- *The number of partials.* An octave down, those that come below 16 kHz are missing. Those that a move upwards
  pushes past 0.45 of the sample rate are held there, where nobody hears them.
- *The weight with which a partial drives the bridge*, which belongs to its pitch (ADR-0004 Q9). A hundred cents
  above the plan a partial loses less to the bridge than it should, by 0.3% at 4 kHz, 1.1% at 8 and 4.8% at 16.
- *The number of small steps* that a key takes per sample while the hammer touches it (ADR-0002 6.7). The engine's
  table keeps their error below 1 dB at the strings' own tensions. At 100 to 300 cents from them 4 to 14 keys lie
  above that; D#6 is off by 2 to 3 dB (`t5j_small_steps.txt`). So the plan gives each key the largest number that it
  needs within 300 cents of the plan's own tension: some 60 keys then take small steps instead of 48. For that the
  engine's table is measured anew, from 1500 cents below each string's own tension to 1500 above, in steps of 50; a
  string that a far scale reads between two keys takes the larger number of its neighbours. A strike in the middle of
  a wider bend may miss its highest bands by more than 1 dB, until the new plan has landed.

Once the strings have come to rest more than 200 cents from the plan, the compiler makes a new one, which puts all
three right.

### 6.3 Straight lines between ticks

At a tick each moving string gets its modes' numbers for the tension one tick ahead (closed forms in $f^2$, no
tables). Between ticks they run there in straight lines, a new value at every sample, and the string's static spring
at the bridge, $T/L$, runs along. A key that takes one step per sample has two numbers per mode, $c_q$ and $\delta$.
The keys that take 2 to 6 smaller steps while the hammer touches them (ADR-0002 6) take these steps at once when it
does not, by a matrix that carries position and speed over the sample: four numbers per mode, four straight lines.

*No point on such a line can gain energy* (A.4). When a number changes, the energy of the mode jumps by a tiny
amount; the sum of these jumps is the work of the tuning pin, and the audit books it as the work of a host update is
booked today. Raising a string by an octave doubles its energy, as turning a real pin would.

New numbers only once per tick would make the pitch a staircase, a faint buzz at 1.5 kHz and above. Here is the error
for a bend by 100 cents in 50 ms, in dB below what the note has in the same band, against exact modes at every sample
(`t5e_live.txt` A; the time is for all 88 keys on one core, `t6_cost.txt`):

| New numbers | A1, 2-4 kHz | A1, 4-8 kHz | C4, 2-4 kHz | C4, 4-8 kHz | E5, 4-8 kHz | C7, 4-8 kHz | Added time per sample |
| --- | --- | --- | --- | --- | --- | --- | --- |
| **every sample** | −87 | −88 | −84 | −81 | −80 | −86 | 7.8 µs (37% of a sample) |
| every 8 samples | −63 | −27 | −58 | −29 | −31 | −83 | about 2 µs (9%), estimated |
| every tick | −33 | −23 | −31 | −25 | −27 | −57 | none |

I recommend every sample: it costs only while strings move, and only for those that do. The second row is a cheaper
form. (Both sides of this comparison have the plan's weights. Against a new plan at every sample, weights included,
the difference is 59 to 63 dB below the note from 4 to 8 kHz: `../review1b/h_option.txt`.)

- *A strike during the bend* takes the numbers of its sample in every small step. It comes out as close to a
  computation at 384 kHz as a strike on a string at rest (`t5f_strike.txt`).
- *Under its damper* a string takes new numbers only at ticks. The damper ties its modes together.
- *ADR-0006's stretch force* for loud notes sits on top. It starts from the tension of that moment, and its weights,
  which belong to the partials' pitch, get new values at ticks.

### 6.4 How it does

| Test | Result |
| --- | --- |
| Pitch of partials 1 to 20 after a move of 20 to 200 cents, ten keys from A1 to C8 (`t5e_live.txt` A) | within 0.0001 cent of exact modes at every sample |
| An octave up or down in 2 s (T10) on one plan, four keys, the bridge held still (`t5e_live.txt` F) | within 0.0005 cent of exact modes at every sample; the mean over the sweep within 0.03 cent of the string's law; energy over frequency kept within 0.2%, for a single partial within 2% |
| A jump of 100 cents half a second into a note (`t5e_live.txt` E) | in one sample: the band above 5 kHz jumps by 11 to 20 dB, a click. Spread over 2 ms or more: by 0.7 dB at most |
| C4-E4-G4 held while the tuning glides from equal to meantone (`t8_live.txt`, `listen/09`) | the third's beat slows from 10.1 to 0.2 per second, as it should |
| Energy balance, the pin's work booked, every run | closes to $3\cdot10^{-14}$ of the peak |

| Work while all 88 keys move, one core (`t6_cost.txt`) | Time | Share |
| --- | --- | --- |
| Tensions from targets, 468 string directions | 1.2 µs per tick | 0.2% |
| $c_q$ and $\delta$ of 18,300 modes at a tick, from a series in $f^2$ that agrees with the engine's formulas to $2\cdot10^{-12}$ | 55 | 8% |
| The matrices of 7,782 modes that sub-step, and what a damper adds to them | 30 | 5% |
| What a hammer and a damper see of each string | 13 | 2% |
| The straight lines | 7.8 µs per sample | 37% |

(Measured with the 48 keys that sub-step today. With 60 the third row takes about 36 µs and the last 8.7, 42%:
`../review3/s3_counts.txt`, scaled by the number of modes.) This is what a bend of the whole piano costs while
anything sounds, for then every string is awake: the bridge ties them all together. When nothing sounds it costs
nothing. A bend on one key of three strings costs a hundredth.

**Amended 2026-12-23 by ADR-0017 (not built yet).** Strings whose numbers rest go in blocks of 16 samples and become
much cheaper; strings that move go in blocks of four. Under the pedal all strings on straight lines then take some 25
µs a sample on one core, 2.6 times as much as at rest but less than today's strings take without moving. At rest,
with every damper down, it is some 57 µs (estimate). TU8 measures the lines against these figures.

## 7. How far a string can go

**Up,** the wire breaks. The table's strings carry 20% (G2) to 65% (C8) of the least strength that the standard for
music wire allows (ASTM A228; `t4_limits.txt`). C8 would break 371 cents above its pitch, C4 823 cents.

**Down,** nothing breaks, but the string changes. An octave down at a quarter of the tension, C4's inharmonicity is
four times as large and its tenth partial 136 cents sharp; it drives the board 6 dB less, and loud notes slide
further. A semitone changes the tension by 12% and the level by half a decibel.

A reference from 392 to 466 Hz asks for −200 to +99 cents. Any tuning with twelve notes to the octave stays near
that, and the strings simply take it. A scale with 19 steps does not: with A4 at 440 Hz the 88 keys run from 76 to
1825 Hz, so A0 would have to rise by 1768 cents, and the strings of 22 keys would pass their strength. No tuner could
do that; a maker would string another piano. Pianos in such scales exist (Julián Carrillo's fifteen, Sauter's in
sixteenths of a tone), and each is strung for its pitches.

**The rule.** While every key's pitch, with your offsets per key and per string, lies within 300 cents of its own
string's, the strings stay and only the tension moves. (The stretch does not count, for the strings themselves ask
for it; nor do bends and the *Tension* control.) If any key lies further away, every key gets the string that belongs
to its pitch: the table of lengths, gauges, hammers and dampers is read at the pitch instead of at the key, and the
string's end sits where a string of that length reaches the bridge. That is a new plan, compiled in the background.
On the 19-step piano so built the keys sound as true as on the ordinary one (4.1). The table ends at A0 and C8. A key
whose pitch lies more than 300 cents beyond either has no string and stays silent, and the plug-in says which keys
these are; with the Bohlen-Pierce scale around A4 they are the lowest 14 and the highest 11.

Two settings overrule it: *keep the strings*, whatever the tension, and *always follow the pitch*. Nothing is
forbidden, as DESIGN.md's "fantasy" materials ask: a string past 80% of its wire's strength gets a warning that names
the key.

## 8. Drumheads

A head in air has no closed law. The air moves with it, and how much air depends on the frequency, so its pitch rises
more slowly than the root of the tension. For the drum survey's timpani the exponent falls from 0.48 to 0.41 between
1800 and 9300 N/m, where a string has 0.5 (`t7_head.txt`). M7 computes such modes offline (drums roadmap 3.1). For
tuning it computes them at a row of tensions, and the solve reads the table backwards.

- **The target** is a pitch for a mode you name: the (1,1) on a timpani, which carries its pitch, the (0,1) on a tom.
- **How dense the table must be.** Tensions 20% apart and a cubic between them give the (1,1) within 0.07 cent; 73%
  apart, within about a cent. Tuned to G2, A2 and D3 this way, the model then sounds within 0.02 cent of them.
- **Two heads share their lowest modes** through the air between them, and two targets for those modes do not always
  have an answer, or have two: there are tensions around which both modes move together, whichever head one turns
  (`../review1a/head_fold.py`). So a drum with two heads is tuned as drummers do it. *Each head by itself, with the
  other one held still:* one pitch, one tension. *The drum as it sounds:* one pitch for the lower of the two shared
  modes, met by turning both heads alike, so that the ratio of their tensions stays. Both ways the pitch rises
  steadily with the tension, and a table of five tensions over a range of 3.3 to 1 gives it within 0.2 cent
  (`t7b_two_heads.txt`, a 12 × 8 inch tom).

Uneven lugs, which split a head's modes, are M7's; so is the table's cost.

## 9. MTS-ESP

MTS-ESP lets one plug-in, the *master*, give its tuning to all others in a session. A client asks a small library for
each note's frequency.

- **What we would take in:** the client, two source files, about 1000 lines (`libMTSClient.h`, `libMTSClient.cpp`),
  under the 0BSD license, which allows any use, asks for nothing and fits AGPLv3. They go into the plug-in only, at a
  fixed commit; the core and the Python tools never see them. They look for the master's library when the plug-in
  loads. That library is ODDSound's and comes with a master; we would not ship it. Whether the client may be called
  on the audio thread, our RealtimeSanitizer job has to show first.
- **How it is read.** Once per audio block, before the block's first sample, all 128 frequencies. If they changed,
  they enter the engine as an event, as any other tuning does, and 6.1's straight line hides the step. For the same
  events the results stay the same for every block size and thread count; when an event arrives is up to the host.
- **One pitch per key.** A master may give MIDI channels different scales. A piano key has one set of strings, so it
  follows the channel of its last note.

- **The stretch stays on** under a master, as for any other source. The piano's treble then lies above that of other
  plug-ins that follow the same master, by up to 45 cents at C8, as a real piano's would. At 0% they agree.
- **Without the dependency** there would still be `.scl` and `.kbm` files. Missing would be live retuning from
  another plug-in.

## 10. What gets built, and how it is tested

**Order, in M4** (code sessions follow after your answers; the drums' part waits for M7):

*Built on 26 December 2026:* step 1; of step 3 the wider table of small steps; of step 4 the scene's block, which tunes
each string by itself and leaves the bridge's pull in (step 2). As long as no string moves, a key takes the number of
small steps that its own pitch needs; the largest within 300 cents (6.2) comes with the live retune. The default piano is
still tuned without a stretch.

*Built on 27 December 2026:* step 2, in one way that differs from 4.3: there is no table. The board's own modes are summed
at the partials of each key, which takes a tenth of a second and needs no file beside the board's
(`core/include/bdsm/assemblies/bridge_pull.hpp`). The piano on a computed board, in the plug-in and in `bdsmrender`, is
now tuned as it sounds; on the simplified board each string is still tuned by itself. Heard on the board of the
Steinway B, all 88 keys struck alone at 440 Hz: 0.16 cent beside the pitch in the median, 0.62 for 95% of them and 0.90
for the worst, where tuning by the strings alone leaves 0.44, 2.64 and 3.54. Of step 4 the plug-in's settings
and project state. It makes another piano in the background and puts it in the place of the one that plays, whose notes
fade out in 30 ms (`engine/grand_piano.hpp`): the live retune of step 3, under which they would go on, comes later.

1. `core/include/bdsm/control/tuning.hpp` and its source: key pitches from every source, the two file readers, the
   stretch curve, the law and its limits. No allocation, fuzz-tested readers.
2. The table of pulls (4.3), in the plan compiler and in `bdsmtools`.
3. The live retune (6.2, 6.3) in the string kernels, with the plan's room for an octave and the wider table of small
   steps (6.2). A string that does not move runs today's code. (The added mass and the new numbers of small steps
   change today's output a little, at rest too, once.)
4. `bdsmrender`: a `tuning` block in the scene file. The plug-in: settings, project state, MTS-ESP.

**Energy.** The pin's work is the one new term. It goes where a host update's parametric work goes already (ADR-0003,
requirement 9), per string, in plan order. Between two changes every step is that of a passive string: no mode gains
energy (A.4), and every string's end keeps a positive mass (6.2). The plan proves the second for its range, and a
tick never leaves that range.

**The parallel engine** (ADR-0003, section 15). At a tick each string's numbers are computed by the participant that
owns the string, from the string's own state. Nothing is shared and no host update falls due (requirement 2), so the
bits do not depend on the number of threads. The table of pulls is background work of the plan compiler. A sleeping
string takes its new numbers when it wakes.

| Test | Passes when |
| --- | --- |
| TU1 Scales | every table and map of `t1_scales.txt` within 0.001 cent (0.05 where the reference is rounded); damaged files refused, the tuning unchanged |
| TU2 Law | partial $n$ = 1 to 8 of the lone string on target to $10^{-9}$, all keys, all tunings; where a target would need a negative tension (partial 8 from G7 up), it is refused |
| TU3 Sounding pitch | rendered notes, soft, all strings on the full board, four tunings: median error ≤ 0.3 cent, 95% ≤ 1 cent; without the correction as a control: above both |
| TU4 Octave sweep | T10 as it stands, on one plan |
| TU5 No click | 100 cents in 10 ms under a held chord: the band above 5 kHz rises by at most 1 dB in any millisecond |
| TU6 Energy | the balance with the pin's work closes to $10^{-12}$ of the peak energy per step; every end's mass is positive over the plan's whole range; a minute of random glides over it, all strings on the board with its springs, without growth |
| TU7 Same bits | 1 to 8 threads, blocks of 1 to 2048 samples, a retune under way |
| TU8 Cost | every string moving: at most 20% of one core for the ticks and 45% for the lines, at 48 kHz, on 32 and on 468 rows |
| TU9 MTS-ESP | with a stand-in for the library: a new scale mid-note, a key left out, a master that disappears |
| TU10 Heads (M7) | the chosen mode of each head, and of a drum with two, within 0.5 cent of the modal solver |
| TU11 Small steps | the engine's own measure (ADR-0002 6.7) at most 1 dB within 300 cents of the plan, all keys; reported beyond |

## 11. Text for DESIGN.md

The section "Tuning" becomes:

> - One form for every source: a reference pitch, a temperament in a chosen key, Scala .scl/.kbm files,
>   an MTS-ESP client, offsets per key and per string. Each ends in a target frequency for a chosen
>   partial of a string, or a chosen mode of a drumhead; the component's own law gives the tension
>   (ADR-0013).
> - What is tuned is the key as it sounds: all its strings together on the loaded board, softly played,
>   judged by the partials that carry the pitch. The bridge's pull is computed from the board and taken
>   out. The rise of loud notes comes on top.
> - Default: A4 = 440 Hz, equal temperament, octaves stretched by the strings' own inharmonicity (0 to
>   200%). Option: tune by a chosen partial.
> - Retuning while notes ring: every mode's pitch and decay move in straight lines from tick to tick. Its
>   mass stays, and so does the bridge's matrix: the residual mass at the string's end gives way, and never
>   below zero. Every plan adds enough of it for an octave up; at rest that moves a partial by a few
>   hundredths of a cent. The change of stored energy is booked as the tuning pin's work.
> - A scale more than 300 cents from the strings' own pitches gets strings that follow the pitch (Tier C).
>   A warning past 80% of the wire's strength; nothing is forbidden.

Lines elsewhere that speak of retuning, and what becomes of them:

| Where | Today | Then |
| --- | --- | --- |
| DESIGN.md, global nonlinearities | coefficients interpolated per sample; "a `constant_amplitude` retune flag rescales instead, for pitch-bend-style changes" | the first part stays, as straight lines. The flag goes: a bend is a turning pin too. What rings gains energy with the pitch, 3 dB per octave, and pushes the bridge harder, by 9 dB per octave or 0.75 per semitone (`../review1b/f_level.txt`) |
| DESIGN.md, core contract; ADR-0001 3.3, 3.4 | `Y0` is "constant until a control-rate or topology change"; a string's impedance at the bridge and its `Y0` "move with tension" | the impedance at the bridge stands still. `Y0` at a string's own ports, hammer and damper, follows the pitch: by half a per cent to two for 100 cents. It takes new values at ticks, and a strike during a bend those of its sample |
| DESIGN.md, bridge and soundboard; ADR-0002 3.7, 6.6 | the host's inverse "is kept current when tensions or dampers change", "so tension automation never needs a recompile" | tensions leave it alone; dampers too, by ADR-0016. A new plan comes only when the strings have come to rest 200 cents away, and for a move beyond its range |
| DESIGN.md, control | "tension and wood morph included, are control rate, so they automate smoothly without recompiles" | true for tension within a plan's range, two octaves down to one up. For the wood see ADR-0014 |
| ADR-0005 7.5 | a retune recomputes each mode's anchor; "Q9's beta weights move with tension" | the anchor at the hammer is taken anew at each strike (A.3). The weights at the bridge stay the plan's (6.2) |
| DESIGN.md, parameter tiers | tension recomputes "mode coefficients, port weights and small junction inverses inline"; "a change that still costs more than 10% of a block's budget moves to Tier C" | the modes' numbers only; the retune of all strings costs more than 10% and stays live. ADR-0014 has the new text |
| ADR-0001 3.3 | the mass at a string's end must stay above a millionth of the string's | the same bound, now at every tick: it ends a plan's range |
| ADR-0002 6.7 | a key's number of small steps keeps the error below 1 dB at the string's own tension | within 300 cents of the plan's tension, from a table over two and a half octaves. It stays fixed per plan |
| ADR-0002 3.6 | a sleeping string's spring at the bridge follows its tension | it keeps what it had when it fell asleep, and takes the new one when it wakes |
| ADR-0003 4.8 | the work of a tick stays on one thread | each string's numbers are computed by the participant that owns it |

## 12. Options not taken

| Option | Why not |
| --- | --- |
| Tune the lone string, as today | half a cent off on the median key, 1.4 on one in twenty, 3 on C8 (4.1); more on a more mobile board. The correction costs nothing |
| Correct the first partial only | C4 would go up by 5 cents and A1 down by 11 to repair a partial that hardly carries their pitch, and take the others with it |
| Tune every key by ear, striking it | exact, but minutes of computing for each change; the table does the same within 0.2 cent on the median key |
| New modes at every sample | 55 µs of work per sample for the whole piano, and a sample lasts 21 µs |
| New modes at ticks, and the bridge's matrix with them | 39 µs per tick on the simplified board, 141 ms on the full one; and a staircase between the ticks |
| Keep how far a force moves a mode, and let its mass give way | no matrix changes either, but what rings gets the wrong level and loss: on C4 and C6 the error is 47 and 51 dB below the note at 4 to 8 kHz, not 59 and 63 (`../review1b/h_option.txt`). For the board's own modes it is the right rule (ADR-0014) |
| Let the weights at the bridge follow the pitch as well | the most exact, 87 and 95 dB below the note, but one more number per mode moves at every sample, and the ends need more mass for the same room (`t5g_range.txt`) |
| The change of tension as a force on the old modes | as exact, but it needs a loop of 3 to 6 passes and a weight per mode; worth a look if ADR-0006's force, which has both, runs on every string anyway (`t5_live.txt` B, `t5b_hold.txt`) |
| No added mass, and a new plan on the way when a move goes far | a few hundredths of a cent better at rest, for a landing in the middle of a sweep |

## 13. Questions and answers

Answered on 2026-12-23. You wrote "i approve the remaining questions you had", and this ADR was one of them, with its
recommended answers: 1 (a), 2 (a), 3 (a), 4 yes. The two files of question 3 are fetched when M4 needs them, not
before. The questions stand here as they were asked.

**1. The default tuning.**
- (a) *Recommended:* the tuner's. A4 = 440, equal temperament, stretch as computed, each key right as it sounds.
- (b) Equal temperament to the cent, each key right as it sounds, no stretch. It agrees with synthesizers; its
  octaves beat, the more the higher.
- (c) As today: each lone string on equal temperament.

**2. Scales that lie far from the strings** (19 steps to the octave, Bohlen-Pierce).
- (a) *Recommended:* the piano is strung for the scale, as a maker would do it. It sounds like a piano on every key
  that has a string. Changing to such a scale takes a moment, in the background.
- (b) The same strings at other tensions. Live, as far as one plan reaches. But with 19 steps the 22 lowest strings
  would have to be pulled past their strength while the highest hang slack, and with Bohlen-Pierce it is the other
  way round. It stays available as a setting under (a).
- (c) Such scales are refused.

**3. MTS-ESP.**
- (a) *Recommended:* take in the client's two files, in the plug-in only. I would then ask to download them from
  ODDSound's repository on GitHub, 49 KB.
- (b) No dependency: `.scl` and `.kbm` files only.

**4. DESIGN.md.** May section 11's text replace the section "Tuning"? *Recommended:* yes. It includes the point of
6.2, that a live retune keeps the bridge's matrix and lets the mass at the string's end give way, which touches the
protected discretization, and the changes elsewhere that section 11 lists.

Decided here, and cheap to change later: the numbers of the listening rule (2.3), 10 ms for a sudden change, 200 and
300 cents as the two limits, a warning at 80%, the order of the sources, that the stretch applies to all of them, and
that all strings follow at once.

## 14. Sources

- Anantharaman, Krishnamurthy, Feth 1993, *J. Acoust. Soc. Am.* 94, 723-729,
  [doi:10.1121/1.406889](https://doi.org/10.1121/1.406889) (read: the meeting abstract; the paper is not openly
  available): a wavering tone is judged by the intensity-weighted mean of its instantaneous frequency.
- Dai 2000, *J. Acoust. Soc. Am.* 107, 953-959 (not openly available; read: the
  [abstract](https://experts.arizona.edu/en/publications/on-the-relative-influence-of-individual-harmonics-on-pitch-judgme/)):
  the harmonics that decide a pitch lie near 600 Hz.
- Ritsma 1967, *J. Acoust. Soc. Am.* 42, 191-198 (read: a
  [summary](https://terhardt.userweb.mwn.de/ter/ref/Ritsma1967a.html)): harmonics 3 to 5 dominate the pitch for
  fundamentals of 100 to 400 Hz. Mehta, Oxenham 2020, *J. Acoust. Soc. Am.* 147, 2314-2322,
  [PMC7166120](https://pmc.ncbi.nlm.nih.gov/articles/PMC7166120/): in most studies harmonics up to the sixth.
- Jaatinen, Pätynen 2022, *J. Acoust. Soc. Am.* 152, 1146-1157,
  [doi:10.1121/10.0013572](https://doi.org/10.1121/10.0013572) (read in full): the octave types tuners use.
- Weinreich, [lecture on coupled piano strings](https://www.speech.kth.se/music/5_lectures/weinreic/about.html), KTH,
  and Cerisano, *Piano Technicians Journal*, March 2016 (read: excerpts): a unison drifts when its strings sound
  together.
- Pianos in other scales: Sauter's [Mikroton](https://www.sauter-pianos.de/en/node/48) (97 keys, one octave) and
  Carrillo's, from the maker's page.
- Scala's formats: [.scl](https://www.huygens-fokker.org/scala/scl_format.html),
  [keyboard maps](https://www.huygens-fokker.org/scala/help.htm). The 26 expected frequencies come from the tests of
  Surge's [tuning-library](https://github.com/surge-synthesizer/tuning-library). MTS-ESP:
  [github.com/ODDSound/MTS-ESP](https://github.com/ODDSound/MTS-ESP) (license, client files, README).
- ASTM A228 (from published tables, not from the standard itself): least strength of music wire, 2000 to 2300 MPa for
  1.6 to 0.7 mm.

## Appendix A. Derivations

**A.1 The pull.** Let the string end move by $u_b$ and let $F$ be the force the string puts on the bridge,
$u_b = YF/(i\omega)$. A mode shape $A\sin kx$ with $kL = n\pi - \varepsilon$ has $u_b = \pm A\varepsilon$ at the end
and $F = \pm(T + Kn^2)\,kA$, the slope's pull and the bending's together, so $\varepsilon = (T + Kn^2)\,kY/(i\omega)$
and $\Delta\omega/\omega = -\varepsilon/(n\pi) = -\frac{T + Kn^2}{L}\,Y/(i\omega)$. The real part of $\Delta\omega$
gives $-\frac{T + Kn^2}{L}\operatorname{Im}Y/\omega$ as a share of $\omega$, the imaginary part the decay
$\frac{T + Kn^2}{L}\operatorname{Re}Y$. With $N$ strings in step the bridge carries $NF$, and both grow $N$ times.

**A.2 The measure of 2.3.** For the band signal $a(t)$ around a partial, the intensity-weighted mean of the
instantaneous frequency is $\int\operatorname{Im}(\bar a\,\dot a)\,dt / (2\pi\int|a|^2dt)$: over the whole note, the
centre of gravity of $|A(f)|^2$. The band is 4% of the frequency wide on either side, at least 12 Hz, at most 0.45 of
the partials' spacing. The window starts when the band's response to the strike has died away.

**A.3 What gives way.** Over one sample $T_s$ a string's end feels, for a change of its velocity, the impedance
$Z = S/T_s + K_{bb}T_s/4 + x_r/2T_s$ (ADR-0002 6.2, with the end's equation of ADR-0001).
$S = M_{bb} - \sum_n m c_n^2$ is the mass at the end that no kept mode carries, $c_n$ the coupling of mode $n$ to the
end over its mass $m$, and $x_r = \sum_n m c_n^2(1 - P_{vv,n})$ with $P_n$ the matrix of the mode's step. For a mode
without loss $1 - P_{vv,n} = 2\sin^2x_n$, $x_n = \pi f_nT_s$, whatever the number of small steps. So with new pitches
and $Z$ held,

$$S = T_sZ - \tfrac14K_{bb}T_s^2 - \sum_n m c_n^2\sin^2x_n .$$

It falls as the pitch rises. In the plan it is $(2\mu L/\pi^2)\sum_{n>N}n^{-2}$, the partials that are left out
moving with the end as a rigid body would, less what ADR-0016's added partial and the larger weights of ADR-0004 Q9
take of it. The added partial moves with the others, up to 0.42 of the sample rate. The room for an octave is
$\max(0, -S(1200))$ and a tenth of a milligram to spare, added to $S$.

*Why $S$ must stay positive.* Behind the string's end lies first the spring of ADR-0004 Q5, of compliance $C$, then
the board's modes. Between string and spring the only mass is $S$. If it is negative, $S\ddot u = -u/C$ has a
solution that grows as $e^{t/\sqrt{C|S|}}$, whatever the board does behind the spring. With the engine's step the
largest eigenvalue of one sample's map passes 1 exactly where $S$ passes 0 (`t5i_runaway.txt`: on A7 at 345 cents, on
C4 at 794).

*The weights.* A partial's loss to the bridge goes as $(q\sin x/x)^2$ with $q$ ADR-0004 Q9's weight. In the plan
$q = x/\sin x$; with the pitch at $x'$ and the old weight there remains $(\sin x'/x')^2/(\sin x/x)^2$ (`t5e_live.txt`
B and G, from the roots of the step). A blow through ADR-0005's weight $w/\cos x$ gives a mode at $x'$ the energy of
one through $w\cos x'/\cos x$; hence new weights at each strike.

**A.4 A line between two matrices.** Let $P = \begin{pmatrix} a & b\\ -c & d\end{pmatrix}$, with $b, c > 0$, carry a
mode's position and velocity over one sample, and count its energy as $\tfrac m2(v^2 + \tfrac cb q^2)$: the mass is
the plan's, the stiffness follows the matrix. With $\Delta = ad + bc$, between −1 and 1, a step loses energy, or
none, for every state exactly if $1 - \Delta \ge |a - d|$. On the line $P_s = (1-s)P_0 + sP_1$

$$1 - \Delta_s = (1-s)(1-\Delta_0) + s(1-\Delta_1) + s(1-s)\det(P_1 - P_0),$$

and $|a_s - d_s|$ is at most the mean of its ends. So the line is safe if $\det(P_1 - P_0) \ge 0$. Without loss $P$
turns the mode by $\varphi = K\theta$, and the determinant is
$2 - 2\cos\varphi_0\cos\varphi_1 - (\rho + 1/\rho)\sin\varphi_0\sin\varphi_1$,
$\rho = \tan\frac{\theta_1}2/\tan\frac{\theta_0}2$: zero for $K = 1$, positive for more small steps. With loss the
inequality was checked on every kept partial, for steps of 1 to 200 cents per tick over the whole range
(`t5e_live.txt` D: nowhere negative beyond rounding, $4\cdot10^{-16}$).

**A.5 The stretch.** With $P_n = 600\log_2\frac{1 + Bn^2}{1 + B}$ the sharpness of partial $n$, the curve minimizes,
over the 88 keys with $S(\text{A4}) = 0$,

$$\sum_{k}\sum_{m=1}^{5} w_{km}\,[\,S_{k+12} + P_m(k{+}12) - S_k - P_{2m}(k)\,]^2
 + 30\sum_k (S_{k+1} - 2S_k + S_{k-1})^2,$$

$w_{km} \propto \frac1m\,|\sin\frac{2m\pi}{8}\sin\frac{m\pi}{8}|\,\exp(-\frac12(\log_2(2mf_k/600)/0.8)^2)$, summing
to one per octave: one linear system of 88 unknowns.
