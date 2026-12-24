# ADR-0015: What drums and winds share with the piano's engine

- Status: accepted on 2026-12-23, the day it was proposed, with all five questions as recommended (section 12). Built
  with M7 and M9.
- Decides: seven rules for parts that the piano does not need and both other families do: new kinds of contact,
  numbers that change at every sample, sound that takes time to arrive, the levels of broad resonances, hundreds of
  contacts at once, small steps for what is stiff, and how accuracy is judged where the motion is chaotic. The drums'
  own ADR (M7) and the winds' (M9) build on it. No code follows from it before M6.
- Builds on: ADR-0001 (4, 5), ADR-0002 (6), ADR-0003 (2.1, 5.2, 15), ADR-0005, ADR-0013, ADR-0014 and ADR-0016, the
  last three accepted on the same day. The stretching of strings, heads and plates at loud notes is ADR-0006's and
  ADR-0009's.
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
| 3. **A real delay is allowed,** exactly as long as the sound's way, and what a drum loses to the air and what its neighbour hears come from the same bit of air | the kit's air, the jet of a flute | two toms hit hard against each other die away as they should; if each one's loss came from a table, they would go from 63 millijoules to 120 joules in a second |
| 4. **Broad resonances get their levels together,** not one by one | the top octaves of every wind | from 4 to 5 dB off above 10 kHz to about 1 dB |
| 5. **Many contacts are solved group by group,** round and round, instead of all at once | snare wires, the hi-hat's rims | 600 to 1200 places take 6 to 7 rounds, 13 at the most; all at once takes 4 to 7 times the work on average and up to 100 times at a stroke |
| 6. **What is stiff or sudden takes small steps,** as the piano's hammers do | metal on metal, bows, a reed that beats, rimshots | a bow needs 4 to 8 per sample, a beating reed on a short tube 4 to 8 |
| 7. **Accuracy is judged on the average of many runs,** not on one | rattles, snares, crashed cymbals, and every calm scene too | today's test passes changes that are just as good in 5 to 64 of 100 runs, and on a rattle one that is three bits coarser in 22; this one passes all of the first and none of the second |

**What it costs.** Nothing for the piano: none of its notes changes. The costs per instrument are in the sections;
what does not fit a live kit is rendered offline, as you decided for the board.

**What I ask you** (section 12; answered on 2026-12-23, each as recommended). Three questions are yours, because they
touch what the parts of the engine promise each other, the way modes are set, and your own condition on accuracy:

1. May drums and winds bring new kinds of contact, ports whose numbers change at every sample, and sound that arrives
   after its real travel time? The piano keeps its contacts and ports as they are.
2. May the levels of broad resonances be set together, once, when the plan is made?
3. May accuracy be judged on the average of at least forty runs instead of on one?

I recommend yes to all three. Two minor questions follow in section 12.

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
within the step. Two such corrections are enough on average and three at the most. A reed that beats on its lay takes
five, a beating double reed now and then eight. DESIGN.md allows six; then the search between two bounds takes over
(2.4).

A test reed on three tubes, against the same at 768 kHz [cents]; mouth pressures of 1600 to 2400 Pa:

| Tube, note | Solved within the sample | One sample late |
| --- | --- | --- |
| 0.60 m, 135 Hz | +0.1 | +0.9 to +1.1 |
| 0.25 m, 300 Hz | +0.1 | +3.1 to +5.3 |
| 0.12 m, 560 Hz | +0.1 | +8.5 to +10.6 |

(The tubes' levels are set as in section 5. The energy closes to $2\cdot10^{-13}$ of the peak per step.)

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
bow catches the string turns its sign from step to step and never dies. The force swings with it, by 6 to 19% of the
bow's own, and however small the steps are, it does not get better (`bow.txt` 1, rule `mean`).

**Where both are possible,** the contact stays in the state it is in. That is the rule of McIntyre, Schumacher and
Woodhouse, still in use ([arXiv 2609.14990](https://arxiv.org/abs/2609.14990)), and it is the same on every computer.
A string that is held is never let go too early, also when the bow slows down or turns round (`bow.txt` 2). There is
no iteration that could fail, and friction loses energy whichever is taken.

**Another law.** Rosin gives way because it gets warm: there are models in which the friction follows the temperature
of the layer instead of the slip (the same paper reviews them). Such a law fits in the same place. The temperature is
one more state of the contact, and within a step there is then only one answer.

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
(`../review2a/bowwin.txt`), except close to the bridge: at a twenty-fifth of the string even 0.3 N take 8. A bow that
presses with more than a newton stays farther off at 8 small steps, −1 to −8 dB in the top octave; a rendering may
take 16 and more.

### 2.4 When a solution fails

DESIGN.md's test T3 asks for no failed iteration. The narrow opening and friction have none. The valve and the moving
wall keep their unknown between two bounds, as the felt does today, and end there in the worst case. A clarinet has
several laws at once: the valve, the lay, the tongue, open holes. All but the valve push harder the more they are
pressed, so together they have one answer and are solved inside, for each value that the valve tries. The valve is
solved outside, between its bounds. What stands inside only makes the share of 2.2 smaller. Friction that shares its
system with such contacts, a bowed string under a finger say, stands outside in the same way, with its rule for
holding and slipping. Several friction contacts in one system, the wires of a brush or a wide bow, cannot all stand
outside. They take turns, round and round as in section 6; whether that comes to rest, M7 and M9 have to show.

**Amended 2026-12-23 by ADR-0019 (not built yet).** For the winds the pads' slits are solved inside, for each drop of
pressure that the valve tries (ADR-0019, A.1).

## 3. Numbers that change at every sample

A port promises today that a force moves it equally far in every sample until the next *control tick* (every 32
samples). ADR-0014 adds that no coupled matrix changes while a plan runs. Three things need more: a wind's
fingerings, which pass from one to the next in 13 to 34 milliseconds, the lips' or the reed's setting, and contacts
that wander.

**Resonances that move.** ADR-0013 and ADR-0014 give the rule for large systems, whose matrices are dear: a string's
modes keep their mass, a body's modes keep how far a force moves them, and no matrix changes. A wind voice is small.
Its three to six ports are solved anew in every sample anyway, so there everything may move: new numbers at ticks,
straight lines between them. A mode keeps its place and its momentum through a change (ADR-0014 4.6, ADR-0008 5.3),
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

**Amended 2026-12-23 by ADR-0019 (not built yet).** A wind voice has up to some 30 ports. The modes of its tube are
those with every opening shut, and only the openings' numbers move.

## 4. Sound that takes its time

DESIGN.md forbids delays inside a coupled system: they shift pitch and can create energy. Two delays are not mistakes
but physics. In a flute the disturbance travels along the jet for 12 to 34 samples before it reaches the edge
(survey). In a drum kit sound needs 30 to 90 samples from the centre of one drum to the centre of its neighbour.

**The danger.** A drum that sounds pushes the others, and they push back. Two neighbours that move against each
other, one pushing while the other pulls, hardly radiate: what one gives to the air, the other takes from it. Of a
drum's own loss as little as 4% may be left. Whoever computes the loss in one place and the push in another must get
that small difference right. If not, loss turns into gain, and the pair sounds on for ever, louder and louder.

**The rule.** Loss and push come from one and the same bit of air. Picture a ball in front of the middle of the head
that breathes with all the air the head moves, whatever mode moves it. It stands 0.62 of the head's radius away from
the skin; seen from afar, that is where the air of a moving head breathes. Its own radius is 0.275 of the head's;
then it weighs as much as the outer air does on the head's first mode (`ball_place.txt`). The air close around the
ball goes to and fro with it like a weight. The rest leaves as sound. For the engine that is a lump of air with a
dashpot beside it, two numbers per head. It acts back on the head within the sample, as the air inside the drum does.
Today the head's table holds the weight of the outer air on every mode. It gives up as much of it as the ball brings
at that mode's own pitch, so the head keeps its pitches, within a fifth of a cent as a rule and within 1.6 for a very
thin skin (`ball_pitch.txt`).

What the ball breathes out is what the neighbours hear: weaker by the distance, later by exactly the time that sound
needs from ball to ball, and a little duller, because a ball does not follow waves shorter than itself (A.3). The
delay need not be a whole number of samples.

So no head needs to know its neighbours. The plan does three things.

- *It finds room for the balls.* Where something stands in front of a head, as a kick's shell stands under a tom, the
  ball stands half-way to it, if that is nearer than 0.62 radii. Balls with less than one sample of way between them
  become one ball in the middle. That is so for two heads that stand face to face less than about 1.8 radii apart,
  and their drums then are one system.
- *It sees that no table gives up more than it has.* What air weighs between two heads face to face depends on the
  gap. If both push into it, each finds 13 times a lone head's air at a gap of a twentieth of the radius, and a
  quarter more than a lone head's at 1.8 (`ball_gap.txt`). The common table of such a pair keeps this true weight
  less the ball's. From a gap of 0.6 radii on the common ball is made larger, up to 0.44 of the radius, so that it
  never brings more than there is.
- *It checks the air alone,* a small matrix with one row per ball, at every frequency. If this air never gives
  energy, nothing that hangs on it can draw any, whatever the heads are, however they are tuned and however hard they
  are hit. In 1000 random kits of two to six drums with two heads each it held, but for a fifth of a millionth in 19
  of them. With nine drums up to two ten-thousandths are missing, with twelve or sixteen up to four thousandths, and
  in a small room crammed with drums turned any way up to two thousandths (`air.txt` D and F, `../review3/big2.txt`,
  `../review4/b_rule.txt`). The plan takes that much off the coupling. With every way one sample too long the check
  fails in all of 200 kits.

| Two equal heads that move against each other: damping left, in % of what a head alone has (`air.txt` A) | Points in free air | By the rule; heads at rest, 100 and 200 cents higher | Each head's loss from a table made for the pair at rest: the same | From a table of the lone head |
| --- | --- | --- | --- | --- |
| 10 inches, rims 2 cm apart, 150 Hz | 9.2 | 9.6, 10.7, 11.9 | 9.5, **−0.4, −8.9** | 7.5, **−2.2, −10.5** |
| 14 inches, 2 cm, 80 Hz | 5.0 | 5.3, 5.9, 6.6 | 5.3, **−5.2, −14** | 2.1, **−8.1, −17** |
| 14 inches, 10 cm, 80 Hz | 7.3 | 7.6, 8.5, 9.5 | 7.6, **−2.6, −11** | 5.2, **−4.7, −13** |
| 22 inches, 5 cm, 45 Hz | 4.1 | 4.5, 5.1, 5.7 | 4.5, **−6.2, −16** | 0.1, **−10, −19** |

**Why a table will not do.** A head that is hit hard is stretched and sounds higher, a 12-inch tom by 200 cents and
more (survey). What it radiates grows with its pitch, and so does the push that its neighbour feels. A loss that was
read from a table stays behind. Two 14-inch toms, one 4 mm up, the other 4 mm down, start with 63 millijoules. Three
seconds later the rule has left them 7; the table has brought them to 120 joules (`air.txt` C). Two blows like that
are rare, but one pair of them would end the take. The same ball also makes unlike neighbours right, within 0.4% of
the true damping, or 3% where next to none is left (`../review2b/s4j.out`); tables take up to a quarter too much from
the lower one. For the loss the size of the ball matters little, 0.15 to 0.4 of the radius do as well; for the pitch
it does, by its weight.

**The two heads of one drum** hear each other through the outer air as well. When both move the same way, a 14-inch
snare keeps 24% of a lone head's loss. That is so by the rule and by a computation of the air around the closed drum;
for five drums from a piccolo snare to a kick the two agree within 5% (`ball_place.txt`).

**What follows for the kit.** DESIGN.md's shared "air resonator" goes: it would tie all drums into one system with no
delay at all. Each drum is a system of its own, hears the others late, and books their pressure as work from outside.
Where the way from ball to ball takes longer than a block of 32 samples, each drum is computed for a whole block
without waiting for the others. At 48 kHz that is so from 12 inches beside 12 inches on (`air.txt` E). Smaller ones
that stand close take shorter blocks, 28 samples for two 10-inch toms. How much the drums hear of each other is a
control from 0 to 1. At 1 it is the air; above that a pair could gain energy.

All this is for the modes that move air as a whole. The others radiate far less. The kit's radiation model (M7)
brings them in under the same rule and the same check, and with them the floor and the hole in a kick drum's head,
which need balls of their own. *Amended 2026-12-23 by ADR-0008 (6.3; not built yet):* the hole shares the ball of the head
that it sits in, because the two sound as one source. With a ball of its own its low tone would lose three times too much.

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
from. And the fit goes up to the table's last resonance and no farther. A tube with only 30 modes that is fitted up
to 20 kHz all the same is off by half a decibel below 1 kHz and plays a cent sharp; fitted up to its last mode, at
8.5 kHz, it is right within 0.12 dB on the mean (`../review2b/hybrid.out`).

| Error against the table at 48 kHz: rms, largest [dB] (`broad_modes.txt`, a clarinet-like tube of 0.60 m) | 50 Hz-1 kHz | 1-5 | 5-10 | 10-20 kHz |
| --- | --- | --- | --- | --- |
| each mode at its own peak (ADR-0005) | 0.23, 1.0 | 0.78, 1.8 | 1.3, 2.6 | 4.0, 11 |
| the same, the lump of air set right | 0.00, 0.0 | 0.02, 0.1 | 0.13, 0.4 | 1.2, 4.8 |
| **all together** | 0.09, 0.6 | 0.17, 0.4 | 0.32, 0.7 | 0.87, 1.4 |

A tube of 0.15 m and a wide one give the same picture. The survey found it for seven instruments, from the clarinet
to the trumpet: 3 to 12 dB at 10 to 20 kHz peak by peak, 0.06 to 1.2 together. It is heard as brightness. The pitch
of a reed on such a tube is the same with the last two rows, within 0.2 cent of 768 kHz; with a fit that does not
hold the lump of air it would be up to 3.4 cents sharp (`review1b/`). On an oboe's cone it comes out half a cent
flat, on a saxophone's 0.2 (`../review2b/reedbores.out`). The fit is done once, when the plan is made, and nothing in
the audio path changes.

**One pitch, one fit.** DESIGN.md tunes the voices of a register by stretching one table. The levels fitted for one
pitch go along with that for a quarter tone up, but hardly down. Between 10 and 20 kHz they are about 1 dB off at the
pitch of the fit, 0.5 to 0.7 from there to 50 cents above it, 1.5 at 25 cents below and 2 at 50. Stretched by 100
cents it is 1.3 dB upward and 3.3 downward, by 400 cents 5 and 10 (`broad_retune.txt`). So one fit serves its own
pitch and the 50 cents above it. Every other voice gets a fit of its own when the plan is made. A bend takes the
levels along: they stay passive, and the top octave is off by that much while it lasts.

**Amended 2026-12-23 by ADR-0019 (not built yet).** A bore has one body of modes for every fingering, and its openings
are ports. The resistance and the inertance beside the levels are then small tables between the ports.

## 6. Hundreds of contacts

### 6.1 Group by group

A snare drum's wires touch the lower head in many places. To follow the buzz up to 5 or 10 kHz each wire needs 30 to
90 of them, 600 to 1800 in all (survey). Today the engine solves all contacts that are closed as one system. For the
chords of the piano that is right, and it stays so there. But the work grows with the third power of the number of
contacts, and for a snare it would take most of the time.

But a push needs time to travel here too. Within one sample a wave crosses 3 to 4 millimetres of the head and 2 of a
wire. So two contacts a centimetre apart hardly know of each other within the sample:

| How strongly two contacts are tied within a sample, at a distance of (`many_contacts.txt` A) | 3-5 mm | 5-8 | 8-12 | 12-20 | above |
| --- | --- | --- | --- | --- | --- |
| slack snare-side head (2000 N/m), all 7009 modes | 0.18 | 0.01 | 0.004 | 0.001 | 0.001 |
| tight (4000 N/m), all 3705 modes, places 5 mm apart on a wire | 0.21 | 0.12 | 0.010 | 0.004 | 0.002 |
| the same head with its lowest 250 modes | 0.09 | 0.07 | 0.06 | 0.05 | 0.02 |

(1 would be a rigid tie. The wires are 3.8 mm apart.)

**The rule.** Where more than some thirty contacts lie spread over one body, the engine takes them in groups whose
members lie far apart. Each member is solved by itself, with the forces of all others as they stood when its group
began; so threads can share a group, and the result does not depend on how many there are. Then comes the next group,
with the new forces. After a round through all groups every contact is asked whether its force fits its law, now that
all forces are known, to $10^{-9}$ of the force. That is the measure of ADR-0001 5.4. If one does not, there is
another round. Every round goes towards the one joint solution (A.5). The plan checks for each group that this holds,
and splits a group for which it does not; a contact alone always passes.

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
largest force, and computes how much of an error one round leaves. The largest force is that of the loudest stroke in
the instrument's own data, computed once when these are made. For these wires the forecast is 8 to 13 rounds; the
most that a sample ever took was 1.6 times the forecast (`../review2b/s6b.out`, `s6c.out`). The engine counts a
failure at three times that number, of which T3 allows none.

*What if it happens all the same?* When a joint solution fails, ADR-0001 5.4 looks for forces that create no energy
by opening and closing one contact after the other. With hundreds of contacts that can take minutes. Here the rounds
are the net. The engine goes on with them until every single contact's work passes the check of 5.4, and takes those
forces. Should ten times the forecast not be enough, it ends as 5.4 does: with the round whose worst contact is the
least bad. With some loss in the contacts that is so after six tenths of the rounds at most (`../review2b/s6c.out`).

### 6.2 The hi-hat's rims

Along the rims two contacts are tied over a longer distance, because bending waves run fast in bronze. Two 14-inch
plates, 130 places along the rim, pressed together and hit once (`many_contacts.txt` D; rounds, mean and most):

| Pressed with | One step per sample | 2 | 5 | 8 |
| --- | --- | --- | --- | --- |
| 50 N | 15, 30 | 8, 15 | 5, 9 | 5, 7 |
| 200 N | 24, 43 | 13, 25 | 7, 11 | 5, 9 |
| 650 N | 33, 62 | 17, 30 | 8, 14 | 6, 11 |

But metal on metal needs 5 to 10 small steps per sample anyway (survey), and in a small step a push does not get as
far. So the plan gives such a system enough small steps to bring its own forecast below thirty rounds. For the
largest force here, 240 N, that is $K = 6$, with a forecast of 26 (`../review2b/s6a.out`).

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
| How many modes | every one to 0.45 of the sample rate, for heads and cymbals as for the board; bores as many as their fit needs (72 to 160 for woodwinds, 24 to 48 for brass). What does not fit live is rendered offline | this ADR, question 4 |
| Heads, strings and cymbals that stretch at loud notes | one energy-exact force for all; tuning moves the tension, the stretch comes on top | ADR-0006, ADR-0009 |
| Small steps | by ADR-0002 6's pattern, for any system: the modes are made for the small step from the start, take their $K$ steps at once while nothing touches them, and never change their rate while they sound. Metal on metal needs 5 to 10 (survey), a bow and a beating reed 4 to 8 (2.2, 2.3) | M7, M8, M9 |
| The brass's steepening waves, the flute's jet | the jet is an exciter with a real delay (section 4); the steepening is M9's spike | M9 |
| Contacts of a head that a stick meets | the cavity's air feels the dent at once: head, stick and air stay one system (ADR-0016 6) | M7 |
| Openings between head and cavity, which touch few modes each | modes stand in groups by their number of nodal lines, and each opening adds up its own groups only; leaving out exact zeros changes no bit | M7 |
| Skins and cymbals that fall silent mode by mode | the high modes of a head sleep first; the decision comes from the state, so it is the same for any number of threads | M7 |
| A kit's microphones | near fields, a real delay per path, sums in a fixed order | M7, ADR-0007 |

**Amended 2026-12-23 by ADR-0019 (not built yet).** For the winds: about 100 modes for a clarinet, 250 for two metres
of trombone tube and 470 for a French horn in F, each with eight relaxations for the walls. Two small steps a sample
are enough for a beating reed, four when rendering (ADR-0019, 2.4), where this ADR expected 4 to 8. The steepening of
loud brass is no spike any more: ADR-0019, section 5, computes it in the tube's own modes.

## 9. For the parallel engine

- **Several systems in one job** exist since your decision of 2026-12-14 (ADR-0003, amendment). A kit is 7 to 12 of
  them, a wind section one per voice.
- **A drum's incoming sound** is read from what the other drums have written for earlier samples, so no unit of work
  waits for another drum within a sample, and the bits do not depend on the threads. Where sound needs longer than 32
  samples from ball to ball, a drum runs a whole block without waiting.
- **A wind voice** is one unit for a whole block, 8 to 14 µs of work (survey). If the worker that has it is held up,
  the audio thread should not wait: it computes the voice itself from the state at the block's start, and the first
  result counts. ADR-0003 15's requirement 6 has the protocol. M9 decides.
- **The groups of section 6:** a group is a list of units with one waiting point after it. Its members read forces
  that no one writes meanwhile, and each writes only its own. Forces are never added up by thread.
- **Energy.** New entries in the audit's fixed order: the loss of each law, the hand's work of a wandering contact,
  the work of a neighbour's sound, a mode's booked change at every sample.

**Amended 2026-12-23 by ADR-0019 (not built yet).** A block of 32 samples takes a clarinet 40 to 90 µs, and the audio
thread can step in for it. A loud brass voice takes 210 to 480, and nobody steps in; if its thread comes late, the
block is late.

## 10. Tests

| Test | Passes when |
| --- | --- |
| S1 Valve | pitch and level of a reed on three tubes, without a lay and with one, within 1 cent and 0.1 dB of 768 kHz with the plan's $K$; the balance within $10^{-9}$; at most 6 iterations, or the retry of ADR-0001 5.4, and no failure in a million samples of random states |
| S2 Friction | a bowed string at three forces with the plan's $K$, in windows of 20 ms from the state of a computation with 64 small steps: the error of the bridge's force 20 dB below it up to 5 kHz and 10 dB up to 20 kHz. Strokes that slow down and turn round: no held string is let go while the force would do, and no more than $10^{-12}$ of the peak energy is gained. The same bits on every run |
| S3 Moving wall, wandering contact | the balance within $10^{-9}$ with the work of wall or hand booked; the depth equal to the distance of the two bodies to rounding |
| S4 Delay | the air of 1000 random kits, with the coupling that the plan sets, has no negative resistance at any frequency; two equal heads with the stretch of ADR-0009, struck to 4 mm against each other, never hold more energy than at the start; the pitch of every mode of a head stays what its table says without the ball, within 2 cents; heads face to face, from 1 to 60 cm apart, and toms close above a kick gain nothing, and what each table keeps is positive; three drums, and two modes per head: every motion dies away; the coupling refuses values above 1 |
| S5 Broad levels | the levels within 1.5 dB rms of their table up to its last resonance, for the ten bores of `review2b/`, the static part to $10^{-6}$, each mode passive, the sum's resistance positive up to half the sample rate; the poles unchanged bit for bit |
| S6 Many contacts | the groups and the joint solution agree within $10^{-8}$ of the largest force on 600 contacts of wires and 130 along a rim; no sample needs more rounds than the plan allows; with the rounds cut off on purpose, no contact creates energy; the balance within $10^{-9}$; the same bits at 1 to 8 threads |
| S7 Accuracy | on section 7's four scenes: the three changes that are as good pass in at least 95 of 100 sets of runs, coefficients three bits coarser in none; the product that is always rounded alike fails on the ring; a change that is ten times as far off in one run of ten passes in at most 5 of 100 sets |

## 11. Texts that change

DESIGN.md:

> - Settled decisions, "Interaction model": ... with no unit delay inside a cluster. A travel time that the physics has, of sound between bodies or along a jet, is not such a delay; it is as long as the way it stands for (ADR-0015).
> - Settled decisions, "Nonlinear contacts": Hunt-Crossley law in discrete-gradient form, solved by Newton, above some thirty contacts on one body group by group to the same tolerance (ADR-0015); energy quadratisation (SAV) only as a later optimization
> - "Port contract", the sentence that says how long `Y0(p, q)` stays constant, gains: ..., except in small clusters that are solved anew in every sample, and at a contact that moves, which takes its compression from displacements (ADR-0015).
> - "Vocabulary", Junction, gains: gap contacts, valves, quadratic resistances, friction and moving walls are nonlinear ones (ADR-0015).
> - "Control", tier B, and the sentence on $K$ in "Core contract", as ADR-0014 words them, gain: ..., except in small systems that are solved anew in every sample (ADR-0015).
> - "Per-sample schedule", step 3, gains: ..., above some thirty contacts on one body group by group (ADR-0015). The sentence "No unit delays inside a cluster. A lagged cross-cluster term is allowed only for weak couplings (kit air), and only while the energy audit passes" becomes: No unit delays inside a cluster. Clusters that only air connects hear each other after the sound's travel time, by a fractional delay. What one loses to the air and what the other hears come from one element of air at its port, and the plan checks that this air is passive at every frequency (ADR-0015).
> - "Mode discretization" and the list of anchors gain: together, for tables whose modes overlap (a wind's bore): all levels, a resistance and an inertance fitted once to the table, none negative, the static part held, the poles bit for bit (ADR-0015). T22 checks them by S5.
> - "Nonlinear contacts" gains: Further laws: valve, quadratic resistance, friction, a prescribed moving wall (ADR-0015). A law that can have two solutions names the condition for one and the rule for its branch.
> - "Membranes": every mode to 0.45 fs; offline where that does not fit. "Air loading ... per-mode corrections from the Python tools" gains: less the part that the element of outer air at the head brings (ADR-0015).
> - Cymbals, "Linear part": every mode to 0.45 fs; live as many as fit, which M8 decides.
> - "Snare wires" and "Hi-hat": the wires touch the head at 20 points each and more, the rims at about 130; how many a live kit takes is M7's choice.
> - "Kit coupling and mics", first point: Kit air: every drum's surface drives the others through the air after the sound's travel time, from one radiation model of the kit, so the snare buzzes when the kick hits. The coupling amount is a user control from 0 to 1. In "Resonator mode", "Inject into a drum head, a cymbal or the kit air" becomes: Inject into a drum head, a cymbal, or the air at a place in the kit, as a source that the heads hear.
> - Winds: "10-30 pole pairs" becomes: as many as the fit needs, 72 to 160 for woodwinds and 24 to 48 for brass. "Retune by scaling a dimensionless mode table" gains: the fitted levels go along for a quarter tone upward and are fitted anew otherwise (ADR-0015).
> - Risks, "Distributed contacts": active-set skipping; groups of contacts that lie apart (ADR-0015).

ADR-0001 5.4: "Several active contacts" names snare wires and the hi-hat's rims among those that the joint Newton
solves. They go to section 6's groups; the joint residual, its tolerance and the check of each contact's work stay as
they are, and the rounds take the place of the search for a fallback. The piano is not touched: ADR-0002's question
11 and ADR-0003's 4.5 stand. In ADR-0003's question 2 (e), "the rule for cross-cluster terms stays as it is" ends
with this ADR. ADR-0005 gains the role "together" for tables of broad modes (section 5). ADR-0014's "no coupled
matrix changes while a plan runs" gets the two exceptions of section 3. In ADR-0003 2.1's table "The accuracy gate"
the rows "Measure" and "Pass" take section 7's rule, and the scenes gain one that rings calmly for ten seconds; the
reference, the other scenes, the quantities and the count of failed iterations stay.

## 12. Questions and answers

Answered on 2026-12-23. You wrote "i approve the remaining questions you had", and this ADR was one of them, with its
recommended answers: 1 (a) with all three of its parts, 2 (a), 3 (a), 4 yes, 5 (a). The questions stand here as they
were asked.

### Three for you

**1. Contacts and ports.** May drums and winds bring three things that the contract of the piano's parts does not
know? Each can be refused by itself.

| | Without it |
| --- | --- |
| *New contacts* beside the felt: a valve, a narrow opening, friction, a moving wall; friction stays in its state where two are possible (section 2) | each instrument brings its own form when it comes |
| *Ports that change at every sample,* in small systems and where a contact wanders (section 3) | legato moves in steps of 32 samples; brushes and sliding fingers do not exist |
| *Real delays,* exactly as long as sound needs between bodies or a disturbance along a jet; the kit's shared air resonator goes (section 4) | the resonator makes all drums one system, and each hears the others at once and all alike; the flute has no jet |

- (a) *Recommended:* yes to all three.
- (b) Yes, but without some of them.

**2. Levels.** May tables of broad modes have their levels fitted together (section 5)?
- (a) *Recommended:* yes, once, when the plan is made. The poles stay as they are.
- (b) Peak by peak with the lump of air set right: simpler, and for most bores as good up to 10 kHz. Above that a
  plain tube is 0.3 to 1.8 dB off on the mean, a saxophone 10 and a trumpet 7, the trumpet 2 from 5 kHz on
  (`../review2b/hybrid.out`). For some bores with a chamber at the reed it is not passive, a small mouthpiece or an
  oboe's staple for instance; these would need the fit all the same.

**3. Accuracy.** May the test of ADR-0003 2.1 judge the average over at least forty runs, in windows and over the
whole run, instead of one run (section 7)? It is your condition of 2026-12-07 that it carries out.
- (a) *Recommended:* yes, for every scene.
- (b) Only where the motion is chaotic. Elsewhere today's test stays, and most changes that are just as good are
  turned away.
- (c) No: chaotic parts never change their arithmetic.

### Two minor ones

**4. Common ground.** May the seven rules be what M7 and M9 build on, with every mode to the top of the band for
heads and cymbals, and offline what does not fit? *Recommended:* yes; it is what you decided for the board.

**5. Many contacts.** May more than some thirty contacts be solved group by group, in place of ADR-0001's joint
Newton (section 6)?
- (a) *Recommended:* yes, to the same tolerance, with the same check of every force if a sample does not arrive.
- (b) No, the joint Newton for all. The same sound; a rendered snare takes 4 to 7 times as long on average in this
  part, and far more at a loud stroke.

Decided here, cheap to change later: at most 8 small steps live; thirty contacts as the number from which they are
solved in groups; forty runs, a ratio of 1.1, five times the largest, windows of 1 and 20 milliseconds; the size and
the place of the ball of air, 0.275 and 0.62 of the head's radius; a quarter tone, upward, as the farthest a voice
may lie from the pitch of its fit.

The memo of December 13 asked eleven questions. Its 1 was answered before P3. Its 2 is question 3 here; 4, 5, 6 and 7
are in question 1; 8 is question 2, 9 is in question 4, 10 is M9's, 11 is question 5. Its 3 belongs to ADR-0006.

## 13. Options not taken

| Option | Why not |
| --- | --- |
| A reed or a bow one sample late, in closed form | 1 to 11 cents off (2.2) |
| Friction that holds on the mean of the step | the force swings from step to step for ever (2.3) |
| Friction smoothed near zero slip, so that it has no jump | the string never sticks, it creeps; and the slope there must be steep, which needs still smaller steps |
| Each drum's loss to the air from a table | made for the lone drum, 4% of 6000 pairs gain energy at rest; made for the kit, none at rest, but 40% when both heads sound up to 300 cents higher, as loud ones do (`delays.txt`, `air.txt` B) |
| Two heads too close for two balls: leave them deaf to each other | with other drums around, the air then gives energy, and all coupling would have to come down by half (`air.txt` F) |
| One ball of the same size for any two heads face to face, whatever the gap | 14-inch heads 1.8 radii apart would sound up to 223 cents sharp or 153 flat (`../review4/b_face.txt`) |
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

**A.3 The ball of air.** A small ball of radius $e$ that breathes with the flow $U$ has at its surface the pressure
$p = U\frac{\rho s}{4\pi e\,(1 + se/c)}$, the inertance $\rho/4\pi e$ beside the resistance $\rho c/4\pi e^2$, and at
the distance $r$ the pressure $p\,\frac er\,e^{-s(r-e)/c}$. A second ball of radius $e'$ there feels this times
$\frac{e^{se'/c}}{1 + se'/c}$, because the way back must be the same. So the air between all balls is the symmetric
matrix

$$Z_{ii} = \frac{\rho s}{4\pi e_i(1 + se_i/c)}, \qquad Z_{ij} = \frac{\rho s\;e^{-s(r_{ij} - e_i - e_j)/c}}{4\pi r_{ij}(1 + se_i/c)(1 + se_j/c)} ,$$

and it gives no energy where $Z + Z^{\mathsf H}$ has no negative eigenvalue. For two equal balls that is
$1 \mp \frac{\sin(kr - 2\varphi)}{kr} \ge 0$ with $\varphi = ke - \arctan ke$ and $k = \omega/c$; with points instead
of balls it is the well-known $1 - \frac{\sin kr}{kr}$. In the engine $s$ becomes $\frac2{T_s}\frac{z-1}{z+1}$, and
the way becomes a delay between two samples (linear). What is passed on is the mean pressure of a step, so the delay
is the way itself, and the plan computes the matrix in just this form. What reaches a ball from others it does not
pass on. All modes of a head add up their volume velocities to one $U$, so the ball puts the load
$\rho\,\mathbf S\mathbf S^\mathsf T/4\pi e$ on them, $S_n$ the volume that mode $n$ moves. For $e = 0.275a$ that is
the outer air's whole load on the first mode of a closed drum, $0.53\,\rho a^3$ with its shape 1 in the middle, and
half of the outer air's load on the second mode. At the wave number $k$ the ball weighs only $1/(1 + (ke)^2)$ of
this, because its resistance takes over. So the head's table is made with the skin's mass and the whole load less
$\rho S_iS_j/4\pi e$ over $\sqrt{1 + (k_ie)^2}\sqrt{1 + (k_je)^2}$, each mode at its own pitch. What it keeps stays
positive: of the skin's mass at least 0.85 for a common 14-inch head, 0.5 for one of a third of its thickness, 0.08
for a skin of 26 inches as thin as that (`ball_pitch.txt` B, forty modes). The check is a proof only if no way is
negative: sound that arrives before it has left can gain energy though the matrix looks right
(`../review3/facing.txt`). The ball is one more part at the port that the drum's cavity uses too, so it adds no
unknown.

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
