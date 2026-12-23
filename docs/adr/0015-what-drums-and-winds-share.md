# ADR-0015: What drums and winds share with the piano's engine

- Status: proposed (2026-12-23)
- Decides: seven rules for parts that the piano does not need and both other families do: new kinds of contact,
  numbers that change at every sample, sound that takes time to arrive, the levels of broad resonances, hundreds of
  contacts at once, small steps for what is stiff, and how accuracy is judged where the motion is chaotic. The drums'
  own ADR (M7) and the winds' (M9) build on it. No code follows from it before M6.
- Builds on: ADR-0001 (4, 5), ADR-0002 (6), ADR-0003 (2.1, 5.2, 15), ADR-0005, ADR-0013, ADR-0014 and ADR-0016, the
  last three proposed. The stretching of strings, heads and plates at loud notes is ADR-0006's and ADR-0009's.
- Evidence: `artifacts/adr0015/` (gitignored), listed in its `INDEX.md`; files named below lie in its `out/`. The
  surveys of drums and winds (`artifacts/research/`, December 2026) are cited as such. Every number comes from a
  script there, from a survey, or is marked as an estimate.
- Machine: M2 Pro at 48 kHz.

## 1. In one page

The engine was made for strings, hammers and a soundboard. A clarinet needs a reed that opens and shuts a valve. A
bowed cymbal needs friction. A brush wanders over the head while it scrapes. The snare buzzes when the kick is hit,
because sound has crossed the kit, and it buzzes with some hundred places of wire on skin at once. This ADR says how
the engine takes such things in, once for both families.

| Rule | What it is for | What was measured |
| --- | --- | --- |
| 1. **Four new kinds of contact** join the felt: a valve, a narrow opening, friction, a wall that moves. Each is solved within the sample and cannot create energy | reeds, lips, tone holes, bows, brushes, a tongue, a finger, the hi-hat's pedal | a reed solved so plays within 0.2 cent of a computation at 768 kHz; with a lag of one sample it is 1 to 11 cents off |
| 2. **Numbers may change at every sample** in small systems, and a contact may wander | legato, embouchure, slides, brushes | a stick sliding at 1 m/s keeps its energy balance to $2\cdot10^{-15}$; followed as today, its force would be wrong by a fifth |
| 3. **A real delay is allowed,** exactly as long as the sound's way | the kit's air, the jet of a flute | of 6000 pairs of drums none gains energy; if each drum's damping is computed as if it stood alone, 4% do |
| 4. **Broad resonances get their levels together,** not one by one | the top octaves of every wind | from 4 to 5 dB off above 10 kHz to about 1 dB |
| 5. **Many contacts are solved group by group,** round and round, instead of all at once | snare wires, the hi-hat's rims | 600 to 1200 places take 6 to 7 rounds, 13 at the most; all at once takes 4 to 7 times the work on average and up to 100 times at a stroke |
| 6. **What is stiff or sudden takes small steps,** as the piano's hammers do | metal on metal, bows, a reed that beats, rimshots | a bow needs 4 to 8 per sample, a beating reed on a short tube 4 to 8 |
| 7. **Accuracy is judged on the average of many runs,** not on one | rattles, snares, crashed cymbals, and every calm scene too | today's test passes changes that are just as good in 5 to 64 of 100 runs, and on a rattle one that is three bits coarser in 22; this one passes all of the first and none of the second |

**What it costs.** Nothing for the piano: none of its notes changes. The costs per instrument are in the sections;
what does not fit a live kit is rendered offline, as you decided for the board.

**What I ask you** (section 12): whether the rules may go in, and, one by one, the six that change something you have
approved: the contact laws, how many contacts are solved, what a port promises, DESIGN.md's sentence on delays, the
way levels are set, and the test for accuracy. I recommend yes to all.

## 2. New kinds of contact

### 2.1 One form for all

A *junction* is where two parts push on each other. Between a hammer and a string it is felt: the more it is
squeezed, the harder it pushes. The engine does not know the force in advance, since the force changes the motion
that makes it. It solves for it in every sample, together with whatever moves at once with it. A lag of a sample
would be a mistake: 2.2 shows what it does to a clarinet.

The new junctions take the same form. Each is a *law*: from how fast things move, or how far apart they are, on the
mean of the step (half its start and half its end), it says how hard they push. Three things must be known of a law
before it goes into the engine. It must not create energy. It should have one answer, or else a rule for which to
take. And its solution must not fail.

| Law | Where | On the mean of the step | Energy | One answer |
| --- | --- | --- | --- | --- |
| **Valve** | reeds, lips, organ pallets | flow $u = w\,[h]_+\,\mathrm{sgn}D\sqrt{2\lvert D\rvert/\rho}$ through an opening $h$ under the pressure drop $D$ | loses $D\,u \ge 0$ | if the opening closes slowly enough within a step; the plan computes it (2.2) |
| **Narrow opening** | tone holes, a kick drum's port, the channel of a double reed, the mouth of a flute | $D = r u + k\,u\lvert u\rvert$ | loses $D\,u \ge 0$ | always |
| **Friction** | bows, brushes, a finger on a cymbal | slipping: $F = N\mu(\lvert z\rvert)$ against the slip $z$; holding: 2.3 | loses $F\,z \ge 0$ | not always; the rule is in 2.3 |
| **Moving wall** | the tongue on the reed, a finger or hand coming down, the hi-hat's pedal | the felt law, the wall's speed given | the wall's work is booked as coming from outside | always, as for felt |

### 2.2 The valve

A reed closes when the mouth's pressure rises: more pressure, less opening, less flow. That is what makes a clarinet
sound, and it is also what could give a step two answers. In the engine it does not. Within a fiftieth of a
millisecond a reed's mass lets it move so little that the closing takes back only a small share of what the pressure
adds: 0.5% for the test reed (`valve.txt`), about 2% for a clarinet blown hard and 3 to 17% for an oboe (estimates).
Below 100% there is one answer (A.1). The plan computes the share for every reed. Small steps make it smaller, faster
than in proportion to their number. Lips open with the pressure, so for them the question arises only while the flow
runs backwards.

To solve the law, the engine first takes the reed as shut. Then no air flows and the pressure follows at once. If the
reed is not shut at that pressure, the unknown is the signed root of the pressure drop, and *Newton's method* finds
it: from a guess, follow the slope to a better one, and again. The first guess is exact but for the reed's own motion
within the step. Two such corrections are enough on average and three at the most; with a reed that beats on its lay,
five. DESIGN.md allows six.

A test reed on three tubes, against the same at 768 kHz [cents]; mouth pressures of 1600 to 2400 Pa:

| Tube, note | Solved within the sample | One sample late |
| --- | --- | --- |
| 0.60 m, 135 Hz | +0.1 | +0.9 to +1.1 |
| 0.25 m, 300 Hz | +0.1 | +3.1 to +5.3 |
| 0.12 m, 560 Hz | +0.1 | +8.5 to +10.6 |

(The tubes' levels are set as in section 5. The energy closes to $2\cdot10^{-13}$ of the peak per step. The winds'
survey, whose lag sat elsewhere in the loop, found 4.5 to 18.5 cents flat.)

A real reed beats on its lay, a contact a hundred times as stiff as the reed itself. On the two longer tubes the
pitch still lies within 0.8 cent. On the shortest it is up to 5.8 cents sharp, because the blow is over within a
fraction of a sample. At four times the rate it is 1.1 cents, at eight times 0.3; so such a reed gets small steps.

### 2.3 Friction

Rosin holds a string better at rest than in motion: friction *falls* as the slip grows. So for one and the same pull
of the string both may be possible, to hold and to slip, and a step can have two answers.

**Slipping,** the bow pulls by the law, at the mean slip of the step. That is a quadratic equation, and its larger
root is the slip.

**Holding** means that string and bow move together at the *end* of the step. The force that brings this about must
not be larger than the rosin can bear, and in the step in which the bow catches the string it must take energy out.
It is tempting to ask instead that the slip be zero on the mean of the step. But then the slip that is left when the
bow catches the string turns its sign from step to step and never dies. The force swings with it, by an eighth to a
fifth of the bow's own, and however small the steps are, it does not get better (`bow.txt` 1, rule `mean`).

**Where both are possible,** the contact stays in the state it is in. That is what rosin does (McIntyre and Woodhouse
1979), and it is the same on every computer. A string that is held is never let go too early, also when the bow slows
down or turns round (`bow.txt` 2). There is no iteration that could fail, and friction loses energy whichever is
taken.

**How many small steps?** The bow grips and lets go within a small part of a sample. But one cannot simply play the
string with few steps and with many, and compare. A bowed string has several ways of moving: the bow may catch it
once, twice or three times in a period. Which way it takes hangs on the smallest things, the second decimal of the
bow's force for instance, and the ways lie up to 13 cents and many decibels apart. That is the string's own nature,
and it is so at 128 small steps as well (`bow.txt` 4). So the test starts both computations from the same state, 20
milliseconds at a time, as section 7 does. For a violin's D string bowed at 0.15 m/s, the error of the force on the
bridge against 64 small steps, in dB below that force:

| Bow force | $K = 2$ small steps per sample: below 2 kHz, 10-20 kHz | 4 | 8 | 16 |
| --- | --- | --- | --- | --- |
| 0.2 N | −38, −6 | −48, −16 | −61, −28 | −73, −40 |
| 0.4 N | −34, −4 | −42, −11 | −54, −23 | −66, −36 |
| 0.8 N | −29, −3 | −32, −6 | −37, −11 | −52, −26 |
| 0.4 N, friction falling nine times as steeply | −15, −4 | −28, −11 | −39, −17 | −42, −19 |
| 0.8 N, the same | −27, −3 | −38, −13 | −41, −20 | −44, −22 |

**The rule.** How many small steps a bow gets is measured once per instrument, as for the hammers (ADR-0002 6): the
smallest number with which this error lies 20 dB below the force up to 5 kHz and 10 dB up to 20 kHz, but at most 8
live. Here that is 4 up to 0.4 N and 8 above. Other strings and places give the same picture
(`../review2a/bowwin.txt`). A bow that presses with more than a newton stays farther off at 8 small steps, −1 to −8
dB in the top octave; a rendering may take 16 and more.

### 2.4 When a solution fails

DESIGN.md's test T3 asks for no failed iteration. The narrow opening and friction have none. The valve and the moving
wall keep their unknown between two bounds, as the felt does today, and end there in the worst case. A clarinet has
several laws at once: the valve, the lay, the tongue, open holes. All but the valve push harder the more they are
pressed, so together they have one answer and are solved inside, for each value that the valve tries. The valve is
solved outside, between its bounds. What stands inside only makes the share of 2.2 smaller. Friction that shares its
system with such contacts, a bowed string under a finger say, stands outside in the same way, with its rule for
holding and slipping. Several friction contacts in one system, the wires of a brush or a wide bow, cannot all stand
outside. They take turns, round and round as in section 6; whether that comes to rest, M7 and M9 have to show.

## 3. Numbers that change at every sample

A port promises today that a force moves it equally far in every sample until the next *control tick* (every 32
samples). ADR-0014 adds that no coupled matrix changes while a plan runs. Three things need more: a wind's
fingerings, which pass from one to the next in 13 to 34 milliseconds, the lips' or the reed's setting, and contacts
that wander.

**Resonances that move.** ADR-0013 and ADR-0014 give the rule for large systems, whose matrices are dear: a string's
modes keep their mass, a body's modes keep how far a force moves them, and no matrix changes. A wind voice is small.
Its three to six ports are solved anew in every sample anyway, so there everything may move: new numbers at ticks,
straight lines between them. A mode keeps its place and its momentum through a change (ADR-0014 4.6, ADR-0007 5.1),
and what the change does to the stored energy is booked as work from outside, as for the tuning pin.

**A contact that wanders.** Today the engine adds up from sample to sample how deep a hammer sinks into its string:
the difference of two speeds, times the step. For a brush or a sliding stick something is missing in that sum. The
skin is not flat, and whoever moves over a slope is lifted without any speed of the skin itself. So for a contact
that moves, the depth is the difference of two *places*, taken where the contact is now. The force acts through the
mean of the old place's weights and the new one's. Then what is left over in the balance of energy is exactly the
work of the hand that pushes the stick up and down the slopes, and it is booked as such (A.2).

A stick of 20 g slides over a ringing string while it is pressed on it with 2 N (`moving_port.txt`):

| Speed | Balance per step | Without the new rule: strays from the true depth by | of a largest depth of | error of the force, of 7.2 N |
| --- | --- | --- | --- | --- |
| 0.2 m/s | $9\cdot10^{-16}$ | 0.009 mm | 0.127 | 0.3 N |
| 1 | $2\cdot10^{-15}$ | 0.036 | 0.127 | 1.3 |
| 3 | $2\cdot10^{-15}$ | 0.066 | 0.128 | 1.9 |

**What it costs.** At each new place the contact needs its weight in every mode, and with it the speeds under it and
the push back: about eight multiplications per mode and sample (estimate). A stick on a string does not notice them.
On a drum head with all its 3700 to 7000 modes one finger takes 30 to 56 thousand, a fifth to two fifths of a
sample's time on one core. A brush of twenty wires there is a case for rendering.

Contacts that stay where they are keep today's sum, and their ports keep today's promise.

## 4. Sound that takes its time

DESIGN.md forbids delays inside a coupled system: they shift pitch and can create energy. Two delays are not mistakes
but physics. In a flute the disturbance travels along the jet for 12 to 34 samples before it reaches the edge
(survey). In a drum kit sound needs 30 to 90 samples from the centre of one drum to the centre of its neighbour.

**The rule.** Each drum hears the others late by exactly the time that the sound needs from centre to centre. The
delay need not be a whole number of samples, and it counts the sample that taking a difference costs (A.3).

It matters because two neighbours that move against each other, one pushing while the other pulls, hardly radiate.
The damping of each and the push of the other almost cancel; 4 to 15% may be left. An error larger than that turns
loss into gain, and the pair would sound on for ever, louder and louder.

| Two equal drums moving against each other: damping left, in % of a drum's own (`delays.txt`) | True | By the rule | One sample too long | Right delay, but each drum's damping computed as if it stood alone |
| --- | --- | --- | --- | --- |
| 10 inches, rims 2 cm apart, 150 Hz | 9.2 | 9.5 | 8.2 | 7.6 |
| 14 inches, 2 cm, 80 Hz | 5.0 | 5.3 | 2.9 | 2.2 |
| 14 inches, 10 cm, 80 Hz | 7.3 | 7.6 | 6.0 | 5.3 |
| 22 inches, 5 cm, 45 Hz | 4.1 | 4.5 | 3.6 | **0.1** |
| the least of 6000 pairs, 8 to 22 inches, 1 cm to 1 m, 35 to 350 Hz | | 2.5 | −0.2 | **−2.6** |

In real heads other losses would hide much of this; the rule does not rely on them.

**The neighbours belong to the table.** The last column shows the real trap. A neighbour takes away some of the air's
mass, so the pair sounds a little higher, and there a drum radiates more than its own table says. With tables made
for lone drums 4% of the pairs gain energy, though every delay is right. So the drums' tables are computed for the
kit as it stands: at the highest pitch at which the drums sound together, and with the damping that the modes of one
head put on each other through the air. Then the plan looks at the whole, drums, air and delays: it computes how fast
each motion of the kit dies away. If one does not, it raises the damping of all drums by the same factor until it
does, and says so. With the right tables that was never needed. With lone tables two 22-inch kicks needed 2%.

**What follows for the kit.** DESIGN.md's shared "air resonator" goes: it would tie all drums into one system with no
delay at all. Each drum is a system of its own, hears the others late, and books their pressure as work from outside.
Drums of 10 inches and more that stand side by side have their centres more than 25 cm apart. Sound needs longer for
that than a block of 32 samples lasts, so each drum can be computed for a whole block without waiting for the others.
Smaller drums that stand closer go in step, sample by sample. How much the drums hear of each other is a control from
0 to 1. At 1 it is the air; above that a pair could gain energy.

The numbers here are for the modes that move air as a whole. The others radiate far less. The kit's radiation model
(M7) brings them in under the same rule and the same check.

## 5. The levels of broad resonances

ADR-0005 sets the level of each mode at its own resonance. That is right for strings, boards and skins, whose
resonances stand apart. In the air column of a wind the resonances grow broad towards the top: in a clarinet-like
tube each is a sixth as wide as the distance to the next at 5 kHz, a third at 10, half at 20. What one hears there is
the sum between the peaks, and the engine's step rule bends every mode's flanks.

**The rule.** For such a table all levels are set together, once, when the plan is made. The poles stay as they are,
to the last bit. The levels, a constant and an *inertance* at the port (air that moves as one lump) are fitted to the
table, none of them negative. Then every mode is passive by itself, and so is the sum. One thing is held exactly:
what the tube does far below its first resonance, where it is one lump of air. The pitch of a reed hangs on it. The
table must bring the inertance of the resonances it leaves out above the band; the fit has nowhere else to take it
from.

| Error against the table at 48 kHz: rms, largest [dB] (`broad_modes.txt`, a clarinet-like tube of 0.60 m) | 50 Hz-1 kHz | 1-5 | 5-10 | 10-20 kHz |
| --- | --- | --- | --- | --- |
| each mode at its own peak (ADR-0005) | 0.23, 1.0 | 0.78, 1.8 | 1.3, 2.6 | 4.0, 11 |
| the same, the lump of air set right | 0.00, 0.0 | 0.02, 0.1 | 0.13, 0.4 | 1.2, 4.8 |
| **all together** | 0.09, 0.6 | 0.17, 0.4 | 0.32, 0.7 | 0.87, 1.4 |

A tube of 0.15 m and a wide one give the same picture. The survey found it for seven instruments, from the clarinet
to the trumpet: 3 to 12 dB at 10 to 20 kHz peak by peak, 0.06 to 1.2 together. It is heard as brightness. The pitch
of a reed is the same with the last two rows, within 0.2 cent of 768 kHz; with a fit that does not hold the lump of
air it would be up to 3.4 cents sharp (`review1b/`). The fit is done once, when the plan is made, and nothing in the
audio path changes.

## 6. Hundreds of contacts

### 6.1 Group by group

A snare drum's wires touch the lower head in many places. To follow the buzz up to 5 or 10 kHz each wire needs 30 to
90 of them, 600 to 1800 in all (survey). Today the engine solves all contacts that are closed as one system. That is
right for the two dozen of a chord on the piano. Its work grows with the third power of their number, and for a snare
it would take most of the time.

But a push needs time to travel here too. Within one sample a wave crosses 3 to 4 millimetres of the head and 2 of a
wire. So two contacts a centimetre apart hardly know of each other within the sample:

| How strongly two contacts are tied within a sample, at a distance of (`many_contacts.txt` A) | 3-5 mm | 5-8 | 8-12 | 12-20 | above |
| --- | --- | --- | --- | --- | --- |
| slack snare-side head (2000 N/m), all 7009 modes | 0.18 | 0.01 | 0.004 | 0.001 | 0.001 |
| tight (4000 N/m), all 3705 modes, places 5 mm apart on a wire | 0.21 | 0.12 | 0.010 | 0.004 | 0.002 |
| the same head with its lowest 250 modes | 0.09 | 0.07 | 0.06 | 0.05 | 0.02 |

(1 would be a rigid tie. The wires are 3.8 mm apart.)

**The rule.** Above some thirty contacts, the engine takes them in groups whose members lie far apart. Each member is
solved by itself, with the forces of all others as they stood when its group began; so threads can share a group, and
the result does not depend on how many there are. Then comes the next group, with the new forces. After a round
through all groups every contact is asked whether its force fits its law, now that all forces are known, to $10^{-9}$
of the force. That is the measure of ADR-0001 5.4. If one does not, there is another round. Every round goes towards
the one joint solution (A.5); the plan checks for each group that this holds.

Twenty wires on a head that a blow throws them off (`many_contacts.txt` B; mean and largest over 25 ms):

| Places, head | Closed at once | Rounds | Millions of multiplications per sample, in groups | All at once, only to eliminate |
| --- | --- | --- | --- | --- |
| 600, slack | 57, 492 | 6.5, 12 | 2.3, 4.3 | 8, 198 |
| 600, tight | 59, 520 | 6.0, 9 | 2.2, 3.2 | 10, 234 |
| 1200, tight | 102, 1032 | 7.1, 13 | 10, 19 | 67, 1832 |

The forces of the two ways differ by less than $4\cdot10^{-10}$ of the largest, and a step leaves less than
$10^{-11}$ of the peak energy unbooked. A head with only the 250 modes that DESIGN.md plans ties its contacts over a
wider distance, an effect of the missing modes and not of the drum; it takes 6.9 rounds, 15 at the most.

**The plan knows beforehand how many rounds it will take.** It supposes that every contact is closed under twice the
largest force it expects, and computes how much of an error one round leaves. For these wires that gives 8 to 13. The
engine stops at three times that number. A sample that needs more goes to the safety net of ADR-0001 5.4, which
checks that the forces it takes create no energy, and it counts as a failure, of which T3 allows none.

### 6.2 The hi-hat's rims

Along the rims two contacts are tied over a longer distance, because bending waves run fast in bronze. Two 14-inch
plates, 130 places along the rim, pressed together and hit once (`many_contacts.txt` D; rounds, mean and most):

| Pressed with | One step per sample | 2 | 5 | 8 |
| --- | --- | --- | --- | --- |
| 50 N | 15, 30 | 8, 15 | 5, 9 | 5, 7 |
| 200 N | 24, 43 | 13, 25 | 7, 11 | 5, 9 |
| 650 N | 33, 62 | 17, 30 | 8, 14 | 6, 11 |

But metal on metal needs 5 to 10 small steps per sample anyway (survey), and in a small step a push does not get as
far. So the plan gives such a system enough small steps to bring its own forecast below thirty rounds. Here that is
$K = 5$, with a forecast of 23.

### 6.3 How many points

| Places per wire | Level of the head's sound against 120 places [dB]: 0-1 kHz | 1-2 | 2-4 | 4-8 | 8-16 kHz |
| --- | --- | --- | --- | --- | --- |
| 5 | +2.5 | +3.0 | +4.3 | +0.3 | −2.0 |
| 10 | +1.6 | +2.2 | +1.6 | +0.9 | −0.2 |
| 20 | +0.6 | +0.9 | +1.3 | −1.1 | −0.6 |
| 30 | +0.5 | +0.1 | +1.4 | −0.1 | −0.8 |
| 60 | +0.1 | +0.3 | +1.4 | −0.1 | +0.1 |
| 90 | 0.0 | −0.1 | +0.4 | 0.0 | +0.4 |

(`many_contacts.txt` C, 60 ms after one blow.) The four to eight places that DESIGN.md plans are too few. From 20 on
every band is right within 2 dB, from 90 on within half a dB. The waveforms do not agree: above 2 kHz they differ by
as much as they are large. The wires rattle, and that brings up section 7.

### 6.4 Live and offline

To bring the speeds of the head's modes to 600 places takes one core 15 sample periods on the tight head and 31 on
the slack one (`many_contacts.txt` E). The way back for the closed contacts, the rounds, and 90 places instead of 30
come on top. That is a job for rendering. What a live snare may leave out is M7's question, and this test is its
yardstick.

## 7. Judging accuracy

You let a change of the arithmetic in "as long as we are not sacrificing accuracy". ADR-0003 2.1 turns that into a
test: against a computation with twice the digits, over a whole run, no difference may be larger than that of the
computation it replaces.

One run cannot tell. Two computations that are equally good never miss the truth by the same amount: now the one is a
little nearer, now the other. So the test turns most good changes away. And a bolt that rattles on a plate is
*chaotic*: the smallest difference grows until two computations have nothing in common but the sound. After that both
are as far from the reference as can be, and which is farther is chance. A computation that is three bits coarser
then passes as often as a good one.

**The rule.** The test plays a scene at least forty times, each time a little different: another strength, another
place. Each time today's computation and the changed one are compared with the reference, and what counts is the
*ratio* of their two differences. Over forty runs the luck evens out. What is left is whether one of them is really
worse. The change passes if no ratio lies above 1.1 on average, within the uncertainty of the average. An average
does not see an error that comes only now and then. So there is a second look: over all the runs, none of the
change's differences may be above five times the largest of today's. Where the uncertainty is above a tenth, more
runs are played, up to 200; what is still uncertain then comes back to you.

The ratio is taken for every quantity (speeds, forces, compressions), for the mean difference (rms) and for the
largest, and in three ways:

- in windows of 1 millisecond, each begun anew from the reference's state, so that chaos has no time to grow;
- in windows of 20 milliseconds, which see errors that build up slowly;
- over the whole run. That catches an error that always goes the same way and is too small to be seen in any window.
  One of the scenes must ring calmly for ten seconds, for such an error needs time to add up. (Where the motion is
  chaotic this look tells nothing. But it does no harm there: both end as far off as can be, and the ratio is 1.)

Four scenes on a plate, 200 runs each (`gate.txt`). What passes, in % of the runs for today's test, in % of sets of
40 to 200 runs for the rule:

| | Sums in another order, sums added up exactly, fused multiply-adds | One product rounded once more, always alike | Coefficients 3 bits coarser |
| --- | --- | --- | --- |
| **A bolt rattles** (1/2 s). Today's test | 22, 25, 24 | 22 | 22 |
| the rule | **100, 100, 100** | 100 | **0** |
| **Pressed down, it never leaves the plate** (1/2 s). Today's test | 6, 10, 10 | 8 | 0 |
| the rule | **100, 100, 100** | 100 | **0** |
| **One blow of a hammer** (0.3 s). Today's test | 42, 35, 5 | 14 | 10 |
| the rule | **100, 100, 100** | 100 | **0** |
| **The plate rings alone** (10 s). Today's test | 64, 62, 44 | 0 | 0 |
| the rule | **100, 100, 100** | **0** | **0** |

The first three changes are as good as today's arithmetic and should pass; the last is worse and should not. The
rounding that is always alike is as good wherever the sound is short: there its errors are no larger than the
others'. Only where a plate rings for seconds do they add up, to eight times today's.

What passes is on average at most 1.1 to 1.3 times as far from the truth as today's computation, and never more than
five times as far as today's at its worst. (A change that is ten times as far off in one run of ten passes in 1 or 2
of 100 sets; by the average alone it would in 50 to 76.) So that many small losses do not add up, every change is
also compared with the computation that stood when this test began. ADR-0003 says that the test is not loosened to
let a change through, and it is not: it becomes sharper. What goes is the chance. The price is forty runs of the slow
reference instead of one, offline, once for each change.

Beside that, the features of the whole run (energy, spectrum, how often it touches) must agree as T20 asks, and the
change must have no more failed iterations than the computation it replaces, as today.

## 8. What else the two families need, and where it is decided

| Need | Rule here | Decided in |
| --- | --- | --- |
| How many modes | every one to 0.45 of the sample rate, for heads and cymbals as for the board; bores as many as their fit needs (72 to 160 for woodwinds, 24 to 48 for brass). What does not fit live is rendered offline | this ADR, question 1 |
| Heads, strings and cymbals that stretch at loud notes | one energy-exact force for all; tuning moves the tension, the stretch comes on top | ADR-0006, ADR-0009 |
| Small steps | by ADR-0002 6's pattern, for any system: the modes are made for the small step from the start, take their $K$ steps at once while nothing touches them, and never change their rate while they sound. Metal on metal needs 5 to 10 (survey), a bow and a beating reed 4 to 8 (2.2, 2.3) | M7, M8, M9 |
| The brass's steepening waves, the flute's jet | the jet is an exciter with a real delay (section 4); the steepening is M9's spike | M9 |
| Contacts of a head that a stick meets | the cavity's air feels the dent at once: head, stick and air stay one system (ADR-0016 6) | M7 |
| Openings between head and cavity, which touch few modes each | modes stand in groups by their number of nodal lines, and each opening adds up its own groups only; leaving out exact zeros changes no bit | M7 |
| Skins and cymbals that fall silent mode by mode | the high modes of a head sleep first; the decision comes from the state, so it is the same for any number of threads | M7 |
| A kit's microphones | near fields, a real delay per path, sums in a fixed order | M7, ADR-0007 |

## 9. For the parallel engine

- **Several systems in one job** exist since your decision of 2026-12-14 (ADR-0003, amendment). A kit is 7 to 12 of
  them, a wind section one per voice.
- **A drum's incoming sound** is read from what the other drums have written for earlier samples, so no unit of work
  waits for another drum within a sample, and the bits do not depend on the threads. Where the centres are more than
  25 cm apart, a drum runs a whole block of 32 samples without waiting.
- **A wind voice** is one unit for a whole block, 8 to 14 µs of work (survey). If the worker that has it is held up,
  the audio thread should not wait: it computes the voice itself from the state at the block's start, and the first
  result counts. ADR-0003 15's requirement 6 has the protocol. M9 decides.
- **The groups of section 6:** a group is a list of units with one waiting point after it. Its members read forces
  that no one writes meanwhile, and each writes only its own. Forces are never added up by thread.
- **Energy.** New entries in the audit's fixed order: the loss of each law, the hand's work of a wandering contact,
  the work of a neighbour's sound, a mode's booked change at every sample.

## 10. Tests

| Test | Passes when |
| --- | --- |
| S1 Valve | pitch and level of a reed on three tubes, without a lay and with one, within 1 cent and 0.1 dB of 768 kHz with the plan's $K$; the balance within $10^{-9}$; at most 6 iterations, or the retry of ADR-0001 5.4, and no failure in a million samples of random states |
| S2 Friction | a bowed string at three forces with the plan's $K$, in windows of 20 ms from the state of a computation with 64 small steps: the error of the bridge's force 20 dB below it up to 5 kHz and 10 dB up to 20 kHz. Strokes that slow down and turn round: no held string is let go while the force would do, and no more than $10^{-12}$ of the peak energy is gained. The same bits on every run |
| S3 Moving wall, wandering contact | the balance within $10^{-9}$ with the work of wall or hand booked; the depth equal to the distance of the two bodies to rounding |
| S4 Delay | the pairs of section 4, three drums, and two modes per head: every motion dies away; a kit's plan reports its least damping; the coupling refuses values above 1 |
| S5 Broad levels | a tube within 1.2 dB rms of its table up to 20 kHz, its lump of air to $10^{-6}$, each mode passive, the sum's resistance positive up to half the sample rate; the poles unchanged bit for bit |
| S6 Many contacts | the groups and the joint solution agree within $10^{-8}$ of the largest force on 600 contacts of wires and 130 along a rim; no sample needs more rounds than the plan allows; the balance within $10^{-9}$; the same bits at 1 to 8 threads |
| S7 Accuracy | on section 7's four scenes: the three changes that are as good pass in at least 95 of 100 sets of runs, coefficients three bits coarser in none; the product that is always rounded alike fails on the ring; a change that is ten times as far off in one run of ten passes in at most 5 of 100 sets |

## 11. Texts that change

DESIGN.md:

> - Settled decisions, "Interaction model": ... with no unit delay inside a cluster. A travel time that the physics has, of sound between bodies or along a jet, is not such a delay; it is as long as the way it stands for (ADR-0015).
> - Settled decisions, "Nonlinear contacts": Hunt-Crossley law in discrete-gradient form, solved by Newton, above some thirty contacts at once group by group to the same tolerance (ADR-0015); energy quadratisation (SAV) only as a later optimization
> - "Port contract", the sentence that says how long `Y0(p, q)` stays constant, gains: ..., except in small clusters that are solved anew in every sample, and at a contact that moves, which takes its compression from displacements (ADR-0015).
> - "Control", tier B, and the sentence on $K$ in "Core contract", as ADR-0014 words them, gain: ..., except in small systems that are solved anew in every sample (ADR-0015).
> - After "Per-sample schedule": No unit delays inside a cluster. Clusters that only air connects hear each other after its travel time from centre to centre, by a fractional delay; the plan checks that every motion of the whole dies away (ADR-0015).
> - "Nonlinear contacts" gains: Further laws: valve, quadratic resistance, friction, a prescribed moving wall (ADR-0015). A law that can have two solutions names the condition for one and the rule for its branch.
> - "Membranes": every mode to 0.45 fs; offline where that does not fit.
> - "Snare wires" and "Hi-hat": the wires touch the head at 20 points each and more, the rims at about 130; how many a live kit takes is M7's choice.
> - "Kit coupling and mics", first point: Kit air: every drum's surface drives the others through the air after the sound's travel time, from one radiation model of the kit, so the snare buzzes when the kick hits. The coupling amount is a user control from 0 to 1.

ADR-0001 5.4: "Several active contacts" names snare wires and the hi-hat's rims among those that the joint Newton
solves. They go to section 6's groups; the joint residual, its tolerance and the checked fallback of 5.4 stay as they
are. ADR-0005 gains the role "together" for tables of broad modes (section 5). ADR-0014's "no coupled matrix changes
while a plan runs" gets the two exceptions of section 3. In ADR-0003 2.1's table "The accuracy gate" the rows
"Measure" and "Pass" take section 7's rule, and the scenes gain one that rings calmly for ten seconds; the reference,
the other scenes, the quantities and the count of failed iterations stay.

## 12. Questions

**1. May the seven rules go in as the common ground of M7 and M9,** with every mode to the top of the band for heads
and cymbals, and offline what does not fit? *Recommended:* yes. The six that touch something you have approved
follow; each can be refused by itself.

**2. New contacts.** May valve, narrow opening, friction and moving wall stand beside the felt law, with friction
staying in its state where two are possible?
- (a) *Recommended:* yes.
- (b) Only when M7 and M9 come. Then each brings its own form.

**3. Many contacts.** May more than some thirty contacts be solved group by group, in place of the joint Newton that
you accepted with ADR-0001?
- (a) *Recommended:* yes, to the same tolerance and with the same safety net.
- (b) No, the joint Newton for all. The same sound; a rendered snare takes 4 to 7 times as long on average in this
  part, and far more at a loud stroke.

**4. Ports.** May a port's promise be loosened in small systems and for contacts that wander?
- (a) *Recommended:* yes. The piano's ports keep theirs.
- (b) No. Then legato moves in steps of 32 samples, and brushes and sliding fingers do not exist.

**5. Delays.** May DESIGN.md allow a delay that the physics has, and may the kit's shared air resonator go?
- (a) *Recommended:* yes.
- (b) Keep the resonator, as a cheaper kit: all drums become one system, and each hears the others at once and all
  alike.

**6. Levels.** May tables of broad modes have their levels fitted together?
- (a) *Recommended:* yes, once, when the plan is made.
- (b) Peak by peak with the lump of air set right: simpler; as good up to 10 kHz, above that up to 5 dB off between
  the peaks.

**7. Accuracy.** May the test of ADR-0003 2.1 judge the average over at least forty runs, in windows and over the
whole run, instead of one run? It is your condition of 2026-12-07 that it carries out.
- (a) *Recommended:* yes, for every scene.
- (b) Only where the motion is chaotic. Elsewhere today's test stays, and most changes that are just as good are
  turned away.
- (c) No: chaotic parts never change their arithmetic.

Decided here, cheap to change later: at most 8 small steps live; thirty contacts as the number from which they are
solved in groups; forty runs, a ratio of 1.1, five times the largest, windows of 1 and 20 milliseconds; 25 cm between
centres for a block without waiting.

The memo of December 13 asked eleven questions. Its 1 was answered before P3. Its 2 is question 7 here, 4 and 5 are
question 5, 6 is question 2, 7 is question 4, 8 is question 6, 9 is in question 1, 10 is M9's, 11 is question 3. Its
3 belongs to ADR-0006.

## 13. Options not taken

| Option | Why not |
| --- | --- |
| A reed or a bow one sample late, in closed form | 1 to 11 cents off (2.2) |
| Friction that holds on the mean of the step | the force swings from step to step for ever (2.3) |
| Friction smoothed near zero slip, so that it has no jump | the string never sticks, it creeps; and the slope there must be steep, which needs still smaller steps |
| Tables for each drum as if it stood alone | 4% of the pairs of drums gain energy (section 4) |
| Double the sample rate instead of fitting levels | the trumpet's top octave would still be 4 dB off (survey) |
| All contacts as one system, sparse | as exact; more code, an order of elimination that depends on which contacts are closed |
| Energy quadratized, so that contacts need no iteration | a fixed cost, but another energy than the one that is audited, and less accurate for stiff contacts (survey) |
| Accuracy in windows only | an error that always goes the same way passes: it was 8 times as far off after 10 seconds (section 7) |
| One run, against the range of forty equally good computations in other units | in a short scene that range is wide: after a single blow what is six times as far off could still pass |
| Judge chaotic scenes by their features only | a wrong last bit and a wrong model look the same there |

## Appendix. Derivations

**A.1 The valve has one answer.** Let $R/2$ be the tube's mean pressure per unit of flow within the step (an
inertance $I$ adds $2I/T_s$), $v_f + aD$ the reed's mean speed and $S_r$ its area. The residual
$r(D) = D - p_m + p_f + \frac R2\,[\,u(D) + S_r(v_f + aD)\,]$ has the slope

$$1 + \tfrac R2\Big[\frac{w\,h}{2}\sqrt{\frac{2}{\rho\lvert D\rvert}} + S_ra - \tfrac{T_s}2\,a\,w\sqrt{2\lvert D\rvert/\rho}\;\mathrm{sgn}D\Big].$$

Only the last term can be negative: for a reed while it is blown, for lips ($a < 0$ in the opening) while the flow
runs backwards. With a reed of $\mu$ kg/m², $a \approx T_s/2\mu$, it is
$\frac R2\,w\sqrt{2\lvert D\rvert/\rho}\;T_s^2/4\mu$: the share of 2.2. While it stays below 1 the residual rises and
has one root. In $D = y\lvert y\rvert$ its slope is finite everywhere. While the reed is shut $r$ is linear in $D$,
so that case is tried first; else the start is the root of the quadratic that holds $h$ still. Laws inside (lay,
tongue, holes) lower $R$ and $a$, never raise them.

**Friction.** Let $z = z_f + YF$ be the mean slip, $Y$ the mean speed per unit of force, $z_s$ and $z_e = 2z_f - z_s$
the slip at the start of the step and, without friction, at its end, each against the bow's speed at that moment. The
end's slip is $z_e + 2YF$. Holding: $F = -z_e/2Y$, if $\lvert F\rvert \le N\mu_s$ and, in the step that catches the
string, $Fz_s \le 0$. The mean slip of that step is $z_s/2$, so the energy $-T_sFz_s/2$ is lost; from the next step
on both slips are zero but for rounding, and the second condition is no longer asked. Slipping:
$z = z_f - YN\mu(\lvert z\rvert)\,\mathrm{sgn}z$; for $\mu = \mu_d + (\mu_s - \mu_d)/(1 + \lvert z\rvert/v_0)$ the
slip is the larger root of a quadratic, the smaller one is unstable. If neither will do, the mean slip is zero for
one step; that step does not count as holding.

**A.2 A contact that wanders.** With weights $\mathbf w_0$ at the old place and $\mathbf w_1$ at the new one, the
skin's height there changes by
$\mathbf w_1\mathbf q_1 - \mathbf w_0\mathbf q_0 = \bar{\mathbf w}(\mathbf q_1 - \mathbf q_0) + (\mathbf w_1 - \mathbf w_0)\bar{\mathbf q}$.
The force $F$ acts on the modes through $\bar{\mathbf w}$ and gives them
$F\bar{\mathbf w}(\mathbf q_1 - \mathbf q_0)$; it takes $F(y_1 - y_0)$ from the stick; the felt stores $F(c_1 - c_0)$
with $c = y - \mathbf w\mathbf q$. The sum is $-F(\mathbf w_1 - \mathbf w_0)\bar{\mathbf q}$: the force times how
much higher the skin is at the new place, the work of the hand. How far the force moves the contact within the step
is $\mathbf w_1\mathbf Y\bar{\mathbf w}$. With other contacts it is not quite mutual
($\mathbf w_1\mathbf Y\mathbf w_j$ one way, $\mathbf w_j\mathbf Y\bar{\mathbf w}$ the other); one stick or finger
does not notice, and for many wandering at once the joint residual decides, not A.5's proof.

**A.3 Two drums.** Mode $x$ on each, of mass $m$ and effective area $S$, moving against each other at the distance
$r$ of the centres: $m(\ddot x + 2\sigma\dot x + \omega_0^2x) = \frac{\rho S^2}{4\pi r}\,\ddot x(t - r/c)$. At the
frequency $\omega$ of the pair the damping left is
$\sigma - \frac{\rho S^2\omega}{8\pi rm}\sin(\omega r/c) = \sigma\,(1 - \frac{\sin kr}{kr})$, $k = \omega/c$, if
$\sigma = \rho\omega^2S^2/8\pi cm$ is taken at that $\omega$, which lies above $\omega_0$ because the air's
$\frac{\rho S^2}{4\pi r}\cos kr$ is missing from the mass. Integrating over both heads instead gives the same
(`review1b/`: 4.1% at 60 Hz for two 14-inch heads 10 cm apart). In the engine the change of $v$ over the step $j + 1$
samples back is centred exactly $j + 1$ samples before the step it acts in; the fractional delay is made from two
such. The growth or decay of every motion of the kit is an eigenvalue of its discrete step; for a pair it is the root
of one equation, and the two agree to $6\cdot10^{-9}$.

**A.4 Levels together.** A pole $p$ appears at $\tilde p = \frac2{T_s}\tanh\frac{pT_s}2$ in the variable
$s = \frac{2i}{T_s}\tan\frac{\omega T_s}2$ of the step rule. The levels $A_n$, a resistance and an inertance $I$, all
$\ge 0$, solve one least-squares problem over the band, errors relative to the table, every octave counting the same,
under the condition $\sum_nA_n/\lvert\tilde p_n\rvert^2 + I = I_\text{table}$, the lump of air. Each term
$A_ns/(s - \tilde p_n)(s - \tilde p_n^*)$ is a passive mode. Peak by peak, the modes' lumps come out too large, by
$3.4\cdot10^{-6}$ s in units of the tube's wave impedance. The correction is negative, and it is passive only because
the table's own inertance, $6.3$ to $6.5\cdot10^{-6}$ s from the modes above 21.6 kHz, is larger.

**A.5 The rounds come to rest.** The contacts ask for $F_i = \Phi_i(x_i - \sum_jA_{ij}F_j)$ with $\Phi_i$ rising and
$\mathbf A$ symmetric and positive semidefinite. That is the lowest point of
$J = \sum_i\Psi_i(F_i) + \frac12\mathbf F^\mathsf T\mathbf A\mathbf F - \mathbf x^\mathsf T\mathbf F$,
$\Psi_i' = \Phi_i^{-1}$, $F_i \ge 0$: a function with one lowest point. Solving contact $i$ alone by $d_i$ lowers $J$
by at least $\frac12A_{ii}d_i^2$. If the members of a group $g$ do so together, each with the others' old forces, $J$
falls by at least $\frac12\mathbf d^\mathsf T(2\,\mathrm{diag}\mathbf A_g - \mathbf A_g)\,\mathbf d$. So where that
matrix is positive definite, $J$ falls with every group and the rounds end at the joint solution. The plan checks it
for each group (here 0.79 and more, 1 being contacts that know nothing of each other).

**A.6 The average ratio.** For run $i$, one quantity, one measure (rms or largest) and one of the three ways,
$r_i = \ln(e_i^\text{new}/e_i^\text{today})$ with $e$ the difference from the reference; the logarithm, so that twice
as far and half as far cancel. With the mean $\bar r$ over $n$ runs and its standard error $s/\sqrt n$ the change
passes if $\bar r \le \ln 1.1 + 2s/\sqrt n$ and $\max_ie_i^\text{new} \le 5\max_ie_i^\text{today}$ for all of them.
$n$ is at least 40 and grows until $s/\sqrt n \le 0.1$ everywhere, to 200 at most. The changes above needed 40 to 77
runs, and the largest difference of a computation that is as good was never more than 4.7 times today's largest. An
error that comes in one run of fifty is missed when none of forty runs has it, in four sets of ten; only more runs
would show it. As a further trial the program ran in 13 other units of length and force, each with three or four
orders in which the modes are added up. All forty pass in three scenes. In the second scene two of the units are
turned away, and rightly: their forces are a seventh and a fifth farther off, since a number just above a power of
two is held with twice the relative error of one just below it.
