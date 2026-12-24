# ADR-0011: Hammer and action

- Status: accepted (2026-12-24), all five questions as recommended (12). The curve and its loss go into milestone 3's table of hammers now;
  the rest is not built.
- Decides: how hard the hammers' felts are until milestone 10 calibrates them, how much energy they keep, and what the control for their
  voicing does; that the law by which felt pushes back stays as it is until then, and which law is tried against it there; and which parts of
  the shank and the action are worth modelling.
- It needed your approval because the hammers are heard in every note, and because of DESIGN.md's text (10). The curve and its loss (Q1) were
  question 33 of 23 December 2026.
- Builds on ADR-0001 (contacts, and what the force at 1 mm means), ADR-0002 (keys with small steps), ADR-0006 (the correction of the blow; the
  rise of a loud string's pitch) and ADR-0014 (what a control changes at the next strike).
- Evidence: `artifacts/adr0011/`, which is not in the repository; its `INDEX.md` says which script makes which number. Unless something else
  is said, the numbers are for one key with all its strings on the simplified soundboard in a prototype, with the data you approved on
  2026-12-23: the stiffer plate, ADR-0006's losses, strings that each have their own pitch, and the strike points of a grand. The recordings
  are named in 2, the papers in 13.
- Numbers are for 48 kHz and an M2 Pro.

## 1. In one page

Everything you hear from a piano starts in the few milliseconds in which felt is pressed against steel. Our felts are placeholders, put
together from tables of slow tests. I have now held them against recordings of two real grands, a Steinway B and a Yamaha C5, note by note.

**Our felts have two steps that no piano has.** The table gives each key one force, and the engine gives that force to every string of the
key. So at F1, where a key gets its second string, the hammer is suddenly twice as hard as its neighbour. At G2, where a third string comes,
it is half as hard again. And from F#6 up ours are far too soft: on both recorded pianos the top hammers leave the string sooner. That is why
our highest notes all but vanish when they are played softly.

**From now on one smooth curve holds for the whole hammer.** Up to F#6 its force lies midway between the two grands', above that it stays under both.
The strings of a key share its force. And more of a blow stays in the felt: up to C7 8 to 29% of its energy, instead of 1 to 12. Both pianos
ask for that, and so do contact times that were measured on a third.

**Voicing gets its measure.** The plug-in will have a control for it (`hammer_hardness`, ADR-0014). On average the two pianos are nearly a
factor of three apart, on single keys from 1.3 to 15: the Steinway's felts push back with 0.6 of the curve's force, the Yamaha's with 1.6
times it. Technicians call this voicing, and change it with needles and lacquer. In the engine it is one factor, read at each strike.

**The law itself can stay until milestone 10.** Felt in a laboratory *remembers*: pressed quickly it is harder than pressed slowly, because
its fibres need time to give way. I have worked out such a law for the engine, with exact energy (4). But with the losses put right the two
laws do about equally well on both recordings, and on a third piano, measured directly, ours does better. Milestone 10 will fit felts and law
together, with many more recordings.

| Change | What you will hear | What it adds to a sample of 20.8 µs |
| --- | --- | --- |
| The curve, and more loss | The Prelude in C gets a little mellower: 1.3 dB less between 1 and 2 kHz, 2.7 between 2 and 4. The eight lowest notes get brighter, by 8 to 13 dB between 2 and 4 kHz in a middling blow, though that octave stays 30 to 40 dB under the lows. The top octave speaks: struck softly, C7 is 8 dB louder and G7 17 | nothing |
| Voicing as a control | From a mellow grand to a bright one, mostly above 1 kHz: with the Steinway's voicing the Prelude has 2 dB less between 2 and 4 kHz, with the Yamaha's 1.4 dB more | 1.5 µs while ten loud notes are under their hammers, on four threads (8) |
| The key's bottom knocks later in soft notes | A soft thump after the note begins, not with it | nothing |
| The shank's bending (milestone 10) | Little: at most 0.8 dB in any octave of the blow up to 8 kHz, and 1.5 when a hard touch has left the shank bent | nothing one could measure |
| A felt that remembers (milestone 10) | Nothing that the recordings we have could show | up to 0.1 µs for each string under a felt, while it is pressed |
| How the key was pressed, at the same hammer speed | In a soft note at most 0.1 dB in any partial, in a very hard one up to 3 dB in single ones | not built |

**What is certain and what is not.** The felts of the two pianos are read from how a partial grows with the blow. That depends on nothing
behind the strings, neither the board nor the room nor the microphones. The speeds of their hammers are read from how sharp a loud note
starts, and a trial on notes of our own found them within 9%. But two pianos are not all pianos, and from C7 up the recordings say no more
than "at least this hard". And the loudest notes in both sets are no fortissimo: their hammers flew at 2.1 to 2.4 m/s on average. What a felt
does at 5 m/s no recording has shown yet.

**One question was yours to decide,** explained in section 12 with the others:

| | Question | Your answer, 2026-12-24 |
| --- | --- | --- |
| Q1 | Shall the hammers follow the new curve, and lose more? | Yes |

**Smaller ones,** also in section 12, were decided as I recommended: today's law until milestone 10 (Q2), the knock later in soft notes (Q3),
the shank's bending at milestone 10 and no control that lets touch change the tone (Q4), the text for DESIGN.md (Q5).

## 2. What two recorded pianos say

Two sets of single notes of real grands are free to use. One is a Steinway B from the University of Iowa, nearly every key loud and medium.
The other is a Yamaha C5, the "Salamander" set by Alexander Holm, every third key at sixteen steps of loudness. Each is one piano in one room,
with two microphones close above the strings. Nothing of them is in the repository.

### 2.1 How fast the hammers flew

A swinging string is longer than a straight one. So its tension is higher and it sounds sharp, by an amount that goes with the energy in it
(ADR-0006, 2). A recording has no scale in newtons or metres, but this is one. For each key I followed the phases of the partials in a loud
note against those in a soft one. The strings of a unison beat, and beats move phases too, but they move them alike in both notes, and fall
out. What is left is one small rise that all partials share and that dies away with the note. On the Steinway's C4 it is 1.1 cents in the
first tenth of a second and 0.4 after a quarter. It is read from 7 to 30 partials of each key, and on most keys it holds steady within 0.02 to
0.1 cent from moment to moment.

ADR-0006's strings, made as long and as thick as the recorded ones, say which hammer gives that rise. For a trial I let the prototype play
notes in a room with noise and read their speeds from the sound: hammers of 2.0, 2.5 and 3.0 m/s were found at 2.2, 2.4 and 3.0.

| Hammer's speed, m/s | A2 | C3 | F#3 | A3 | C4 | D#4 | D#5 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Steinway B, loud | 1.2 | 2.3 | 2.4 | 3.1 | 3.6 | 3.2 | 4.0 |
| Yamaha C5, its loudest step | 2.2 | 1.8 | 2.5 | 2.8 | 1.3 | 2.1 | 2.2 |
| the same, step 12 of 16 | 1.7 | | 1.2 | 2.2 | | 1.1 | |

Over the 25 keys of the Steinway that can be read, the loud hammers flew at 2.4 m/s, from key to key within a factor of 1.3. Below A2 the
heavy strings hardly rise, and above D#5 too few partials are left. By KTH's measurements a pianist's mezzo forte is 1.5 to 2.5 m/s and forte
about 5. So "loud" in these recordings is not very loud. (A second program, written without knowledge of mine, read 2.2 m/s for the Steinway
and 1.9 for the Yamaha's loudest step from the same files; mine has 2.1 for that.)

### 2.2 How hard the hammers are

The harder the blow, the more the high partials grow. On the Steinway, from F3 to D#5, a loud note has its first partials 8 to 18 dB above the
medium note's, and partials 10 to 20 by 17 to 39. In the bass it is 4 to 12 and 7 to 22. How much more they grow depends on the hammer alone,
because everything behind the strings is the same in both notes and falls out of the difference. A harder felt struck more slowly gives
practically the same growth, so growth alone cannot tell the two apart. With the speeds from 2.1 it can.

The strings in this fit are a Steinway B's own, for both pianos: number, length and wire of all 88 keys, from its service manual (13). Below
C2 I looked at 100 to 500 ms after the strike, above at 50 to 170 and at 100 to 300. For each piano one smooth curve was fitted to all its
keys, 84 of the Steinway and 28 of the Yamaha: the force of the whole hammer, on all strings of the key together, at a squeeze of 1 mm. With
the loss and the exponents chosen in 2.3:

| Whole hammer, N at 1 mm | A0 | C2 | C3 | C4 | C5 | C6 | F#6 | C7 | C8 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| The Steinway's own curve | (12) | 42 | 71 | 114 | 138 | 400 | 1,900 | 8,200 | 105,000 |
| The Yamaha's own curve | (186) | 160 | 124 | 274 | 887 | 2,000 | 4,100 | 10,300 | 70,000 |
| Midway between them | (47) | 81 | 94 | 176 | 350 | 900 | 2,800 | 9,200 | 86,000 |
| **The proposed curve** | **50** | **80** | **100** | **175** | **350** | **900** | **2,500** | **5,000** | **15,000** |
| Today's, all strings of the key together | 40 | 120 | 270 | 390 | 540 | 720 | 810 | 900 | 1,140 |

Between these keys the curve is straight in the logarithm. The lowest key in the fit is C1, so the numbers at A0 are the curves drawn on. The
Yamaha's own A0, asked by itself, wants 100 to 210 N; the Steinway's is there only loud. (Today's numbers belong to a felt that loses little.
One that loses more pushes harder while it is being pressed, so for the same blow it needs a smaller number, at C4 about half.) **Two factors
make two pianos of it,** 0.6 for the Steinway and 1.6 for the Yamaha, each known to within a tenth or two. Not quite, though: from key to key
their own curves lie closer together or further apart than that. In log likelihood (2.3 says what that is) the proposed curve with its factor
stays behind the Steinway's own by 31 to 34 and behind the Yamaha's by 14 to 15. Half of the Steinway's part comes from the top octave. There
both pianos ask for more, and I have kept the curve down on purpose: at C7, with 5,000 N, the hammer already leaves the string a little sooner
than one that was measured directly (3).

**From C6 up** a note has too few partials for this, but its knock helps. The knock, the sound below the fundamental, goes with the hammer's
momentum. The fundamental needs more: a push that is short against its own period. So how many decibels the fundamental falls for each decibel
of the knock, from a loud note to a medium one, tells how short the contact is. Everything behind the string cancels here too.

| dB per dB | C6–F6 | F#6–B6 | C7–F7 | F#7–C8 |
| --- | --- | --- | --- | --- |
| Steinway B / Yamaha C5 | 1.50 / 1.48 | 1.59 / 1.60 | 1.87 / 1.78 | 1.90 / 1.90 |
| Today's hammers at the same speeds | 1.56 | 2.14 | 3.67 | 5.10 |
| The proposed ones | 1.48 | 1.66 | 1.97 | 2.53 |

The two pianos agree in all four groups, and ours is far off in the upper three. (The recorded numbers are medians, of six keys each on the
Steinway and of one to three on the Yamaha, where a group may be off by 0.4. The model's stand for one key in each group. On notes of our own
engine, whose hammers are known, the reading was right within 0.12 on nine keys. A second program, written without knowledge of mine, reads
1.51, 1.58, 1.81 and 1.88 from 24 keys of the Steinway and 1.54, 1.60, 1.78 and 1.78 from nine of the Yamaha. The engine itself, with a
Steinway B's strings, gives 1.5 at C6 and 2.9 at C7 with today's hammers, 1.4 and 1.7 with the proposed ones.) Here too the recordings ask for
still harder felts from C7 up.

**Why the whole hammer?** At F1 a key gets its second string and at G2 its third, but the row of hammers runs on evenly. If every string of a
key got the same force, the hammer would double at F1 and be half as hard again at G2, as ours does today: 49 N at E1 and 101 at F1, 150 at
F#2 and 232 at G2. The recordings speak against these steps. Shared by the strings, our own table's force fits them better than on every
string, by 52 in log likelihood, with one free factor for each piano in both cases. Most of that comes from the Yamaha, 7 to 10 from the
Steinway.

**How the neighbours come out.** The strings make a step of their own. Where a key has one string more, the same hammer meets more steel, and
the note gets a little darker. The recorded Steinway has this step, and so has the model with the proposed hammers on a Steinway B's strings.
Today's hammers turn it round:

| Step to the next key, dB, in the four octaves from 500 Hz to 8 kHz | E1 to F1, its second string | E2 to F2, the B's third |
| --- | --- | --- |
| The recorded Steinway B, loud | −3, −2, −6, −2 | −5, −8, −2, +1 |
| The proposed hammers on its strings, 2 m/s | −1, −3, −3, −5 | −6, −4, −3, 0 |
| Today's hammers on its strings, 2 m/s | 0, +2, +3, +2 | −6, −3, +2, +7 |

Each octave is taken against everything below 500 Hz, over the first 0.3 s. Neighbours differ by up to 9 dB in an octave elsewhere too, on the
recorded piano as in the model, so two such steps are a hint and no proof. On our strings of today F1 comes out darker still, by 5 and 9 dB in
the two octaves above 2 kHz, because each of its two strings is as heavy as E1's single one. A real scale makes them lighter, and a Steinway
B's goes in next (decided on 2026-12-23). From F#2 to G2, where ours get their third string, the largest step shrinks from 12 to 7 dB.

### 2.3 How much the felt keeps, and which law

The same pairs of notes can tell laws apart. Each law got the smooth curve that suits it best on each piano. The numbers are logarithms of the
likelihood against today's loss, and the spread is that of the sum from key to key. Three is worth noticing, ten is a lot.

| Felt | Steinway B | Yamaha C5 | Off KTH's contact times (3), rms: C4 / C2 to C7 |
| --- | --- | --- | --- |
| Today's law, loss 0.1 s/m as now | 0 | 0 | 13 / 9% |
| loss 0.3 | +9 ± 5 | +129 ± 34 | 12 / 8 |
| loss 0.5 | +14 ± 6 | +170 ± 48 | 10 / 5 |
| loss 0.8 | +22 ± 8 | +189 ± 59 | 8 / 5 |
| loss 1.2 | +23 ± 8 | +187 ± 64 | 12 / 8 |
| loss 0.8, exponent 2.5 on every key | +40 ± 12 | +233 ± 71 | 9 / 6 |
| **loss 0.8, no exponent under 2.5** | **+37 ± 11** | **+227 ± 72** | **9 / 7** |
| With a memory (4), a quarter of Stulov's, exponent 3 | +44 ± 22 | +271 ± 75 | 17 / 11 |
| four tenths of it, exponent 3.25 | +29 ± 25 | +252 ± 89 | 17 / 10 |

**The loss.** In today's law, $F=k\,u^p(1+\lambda\dot u)$, the bracket makes a loss that grows with the speed of the squeeze; $\lambda$ is 0.1
s/m. Both pianos want far more, and so does KTH's. Between 0.5 and 1.2 s/m they hardly care; 0.8 suits all three. With it a blow leaves 8 to
29% of its energy in the felt up to C7, instead of 1 to 12.

**The exponent** says how fast the felt stiffens. Ours runs from 2.2 at A0 over 2.6 at C4 to 3.5 at C8. In the bass both pianos want more.
With 2.5 as the least, only the keys below E3 change. An exponent of 2.5 on every key would do as well. I keep the rise towards the treble,
because published hammers have it too.

**The law.** The best felt with a memory is ahead of the best one without, the one with 2.5 on every key, by 42 ± 32. That is not enough to
choose by, and KTH's contact times say the opposite. So the law can stay. All of Stulov's memory is out: on 13 keys from C3 to C6, with one
free factor for each piano, it stayed behind today's law by 12 ± 12 on the Steinway and by 125 ± 26 on the Yamaha. So are his own hammers: on
the Steinway they are far too hard, and with one free factor on their force they are still 50 to 60 behind today's felts.

**As it would be built,** with the proposed curve and one voicing for each piano, the new felts are ahead of today's by 40 on the Steinway and
by 313 on the Yamaha, and by 33 and 261 if today's may have a factor for each piano too. With no factor on either side they are ahead by 23
and 276.

### 2.4 What this does not say

Two pianos are a sample of two. Both were played up to about 2.4 m/s on average; how the felts stiffen beyond that is our exponents' guess.
Below C2 and above D#5 the pitch tells no speed; there I took the average of the other keys. If the hammers of the top octaves were a quarter
faster, felts six tenths as hard would do. Below C1 only the Yamaha's A0 could be asked. So at both ends the curve is good to a factor of two
at best. The hammers' masses are our table's; a hammer a tenth heavier would have flown a twentieth slower. The Yamaha was read with a
Steinway B's strings, because its own are not published. And a wire that slides a little over its pins rises less. By the physics roadmap's
estimate (5.5: 13% less at C2, 50% at C7) the true speeds would be a tenth to a quarter higher, and the felts softer to match.

And 0.6 and 1.6 are factors on a hammer's force, not yet on what the ear calls dark and bright. With the voicing at 1 and a Steinway B's
strings the whole piano already sounds nearer to the Steinway than to the Yamaha. On nine notes from C3 to C6 the octave from 1.5 to 3 kHz
lies 19 dB under what is below it when they are loud and 24 when they are medium; on the recorded Steinway it is 17 and 23, on the Yamaha 14
and 17. Today's board gives less there than either piano's. So how dark or bright a voicing sounds can be told only when the full board and
its microphones are in (ADR-0010, ADR-0007).

## 3. What others have measured

**How long the hammer stays.** Askenfelt and Jansson measured it on a grand at KTH, with a wire along the string and one around the hammer.
Their curves, as read from the printed figures, and ours:

| Contact, ms | C4 at 1 m/s | 2 | 3 | 4 | 5.5 | 8 | C2 at 2.9 m/s | C3 | C4 | C5 | C6 | C7 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| KTH's grand | 2.75 | 2.30 | 2.15 | 2.10 | 2.00 | 1.70 | 3.05 | 2.85 | 2.15 | 1.40 | 1.15 | 0.60 |
| Today's hammers | 2.15 | 1.96 | 1.87 | 1.81 | 1.76 | 1.69 | 3.10 | 2.66 | 1.88 | 1.39 | 1.06 | 0.72 |
| The proposed ones | 2.38 | 2.14 | 2.04 | 1.93 | 1.81 | 1.56 | 3.30 | 2.88 | 2.04 | 1.38 | 1.02 | 0.54 |

Today's are off by 14% at C4 and by 11% over the keyboard, the new ones by 9 and 7 (rms). (The 13 and 9% in 2.3 are today's law with the curve
that suits the recordings.) This is a third piano. It had a say in the loss (2.3), and at C7, where it kept me from going higher, but none in
the rest of the curve.

**What these times leave open.** At C4 the proposed hammer still leaves the string 5 to 13% too soon, most in the softest blow. A felt 0.4
times as hard, a hammer 10 to 20% heavier, or a Steinway B's longer strings would each bring it within 5 or 6%. KTH gives neither the hammer's
mass nor the string, so the times cannot tell which it is. At C6 and C7 ours are 10 to 12% too short, and none of the three mends that.

**Exchanged hammers.** They also struck a C4 with other hammers, mezzo forte. With its own hammer the string's spectrum reached to about 7
kHz, with C7's beyond 10, with C2's it ended near 4. Here is the model with the same exchange at 2 m/s, which is mezzo forte by their numbers.
"Reach" is the highest partial within some distance of the strongest:

| C4's string struck by | KTH: the spectrum reaches to | Today's hammers, 50 dB down | The proposed ones, 50 dB down |
| --- | --- | --- | --- |
| its own hammer | about 7 kHz | 6.3 | 6.3 |
| C7's hammer | beyond 10 | 7.0 | 13.5 |
| C2's hammer | about 4 | 4.4 | 4.4 |

KTH does not say how far down its picture reaches; 50 dB suits all three. Then the new hammers do what the real ones did. Today's C7 hammer is
too soft for it.

**Published hammers.** Stulov measured the hammers of a grand piano in blows and gives formulas over the key's number $n$, 1 at A0 and 88 at
C8: the mass $11.074-0.074\,n+0.0001\,n^2$ g, the exponent $3.7+0.015\,n$, the stiffness $183\,e^{0.045\,n}$ N/mm$^p$, and a memory (4) of
$248+1.83\,n-0.055\,n^2$ µs, which I hold at 40 from F7 up, where the formula falls towards zero. The sources I could read do not say whether
the stiffness is the whole hammer's or that on each string. How far published hammers differ, in the force on one string at a squeeze of 0.5
mm:

| N | D#1 | C2 | F3 | C#5 | G6 |
| --- | --- | --- | --- | --- | --- |
| Today's | 10 | 12 | 19 | 26 | 32 |
| The proposed ones | 11 | 7 | 7 | 18 | 108 |
| Stulov's, shared by the strings | 18 | 12 | 15 | 29 | 55 |
| Stulov's, on each string | 18 | 24 | 44 | 88 | 164 |
| A published grand model (Chabassier and others) | 5 | 64 | 12 | 73 | 29 |

So sets differ by factors of three to six on single keys, and Stulov's do not suit either recorded piano (2.3).

**No two hammers alike.** Real neighbours differ a little, however well they are voiced, and a piano whose hammers follow a formula sounds
like one. So the table gives each key a small deviation of its own, fixed once: 1% rms in mass, 5% in stiffness and 0.3 mm in the place
struck, which moves the bands from 2 to 8 kHz by some tenths of a decibel. The three numbers are my estimate; I found no measurement.

## 4. A felt that remembers

This section is the design that milestone 10 can take, should its recordings ask for it. Nothing of it is built before.

A hammer's felt is wool pressed around a wooden head. Squeeze it by $u$ and it pushes back with a force that grows much faster than $u$: twice
the squeeze gives six to eleven times the force. That is why a loud blow is shorter and brighter than a soft one. ADR-0001 has it as
$F=k\,u^p(1+\lambda\dot u)$; the bracket makes a loss that grows with the speed of the squeeze.

Measured slowly and measured in a blow, the same felt gives two different curves. In a blow the force runs ahead while the felt is being
pressed and falls behind while it recovers. The two branches enclose a loop, and the loop's area is energy lost to heat. Stulov describes that
by one constant, a time:

$$F = Q_0\,\Big[u^p + \alpha\,\frac{d(u^p)}{dt}\Big],\qquad F\ge0 .$$

$\alpha$ is the felt's memory. At C4 it is about 0.23 ms, and a blow lasts some 2 ms. With it a blow leaves 13 to 55% of its energy in the
felt, the larger share the softer the blow. With our law it was 1 to 24% so far and is 8 to 51% with the new loss. Up to C4 that share grows
with the blow, above it is much the same at every speed. So soft blows are where recordings can tell the two laws apart.

**In the engine.** The engine moves on in steps of a time $T$. ADR-0001 (5.3) finds the force during a step from the energy that is stored in
the felt when the step begins and when it ends: what the felt has gained, divided by the way it was pressed. The memory's part is made the
same way, from the step's two ends. Let $u$ be the squeeze at the beginning, $u^+$ at the end, and $w=u^p$, which is zero where the felt is
not touched. Then

$$F = \max\Big(0,\ \frac{V(u^+)-V(u)}{u^+-u} + Q_0\,\alpha\,\frac{w^+-w}{T}\Big),\qquad V=\frac{Q_0\,u^{p+1}}{p+1}.$$

- **Energy.** Over the step the contact takes $F\,(u^+-u) = V^+-V + Q_0\alpha (w^+-w)(u^+-u)/T$. The last term is never negative, because $w$
  grows with $u$. So the felt can only lose energy. Where the force would pull, it is zero, and what the felt had stored is lost too, as in
  ADR-0001.
- **One solution.** The force grows with $u^+$. So the proof that a contact has exactly one solution holds unchanged, for one string
  (ADR-0001) and for the two or three strings under one hammer (ADR-0006, appendix 4).
- **Nothing more to store.** The law needs only the squeeze at the step's two ends, and the engine has those. In spite of its name the memory
  is no number that would have to be carried from step to step, or handed over when a new plan replaces the old one while notes sound.
- **Where a release ends.** When the string throws the hammer back, the force falls to zero while the felt is still squeezed. This happens at
  a fixed share $r$ of the squeeze with which the step began, and $r$ follows from $p$ and $b=\alpha/T$ alone: it solves
  $1-r^{p+1} = b\,(p+1)(1-r)(1-r^p)$. (If $b(p+1)\le1$, if the memory is shorter than the step over $p+1$, then $r = 1-1/(b(p+1))$, zero or
  below: the force lasts until the felt has opened.) So $r$ is one number per hammer and step size, found when the plan is made. Beyond it the
  force is zero, and the solver begins its search there. For the strings of a key together it goes past that point along the law's slope,
  under the same condition as for ADR-0001's loss term (its 5.4): only where the force it leads to is above zero.

With that last point the engine's solver works as before. In blows of 0.5 to 6 m/s on eight keys it needs at most 6 iterations, as today's
limit allows, and 3.4 to 4.6 evaluations of the law a step instead of 3.0 to 4.1. In 6,000 hard cases, blows of up to 100 m/s one after the
other on felts up to ten times as stiff, one step in 180 needed more, and none more than 16. The engine allows 18. One to three strings under
one hammer were tried in a copy of the engine's own core: 8,000 random keys, struck up to four times at up to 100 m/s, at sample rates from 11
to 96 kHz. The energy balanced to $1.1\cdot10^{-11}$, and every step settled but one. (That was a G7 with Stulov's force on every string, made
3.5 times as hard again and struck at 84 m/s at 11 kHz.) One solution takes a tenth to a half more time than today's, up to 0.1 µs for each
string.

The physics roadmap (5.6) had asked for a felt with a free surface and an inner state, because Stulov's older law can make energy when its
force is cut off at zero. The law above cannot, so none of that is needed.

**When.** Not now, for the reasons in 2.3. Milestone 10 has recordings of every key at many loudnesses. It fits both laws, each with
exponents, stiffnesses and losses of its own, and takes the one that leaves less over. Soft notes will decide.

## 5. The top octave

The piano's first renders showed that from C7 up the hammer takes nearly all of its energy back, so that those notes are mostly knock. Part of
that is real. A treble hammer stays longer than one period of the string, and the string hands back what it was given. With the new hammers
that changes. C7's strings get 2, 13 and 27% of a blow at 0.7, 2 and 5 m/s instead of 0, 4 and 16, and C8's 0, 6 and 21 instead of 0, 0 and 4.
At 1 m/s C7 sounds 8 dB louder and G7 17, nearly all of it in their own tone. How loud the knock itself is depends on the board and the case,
which are not this ADR's subject. On the whole piano C7's fundamental then stands 12 dB further above the knock than on the recorded Yamaha at
a loud blow and 13 at a medium one; with today's hammers it was 15 and 6. That the gap is now the same at both points to a way for the knock
that the model does not have yet, through the string's other end into the frame (ADR-0010).

## 6. The shank and the touch

A hammer head sits on a thin maple or hornbeam stick, 13 cm long, that turns about a pin. The stick bends. KTH's lectures report two motions:
a slow one near 50 Hz while the key still pushes, and a quick one near 250 Hz at C4 in which the head rocks along the string, lower in the
bass by 15% and higher in the treble by 80%. (Another page of theirs says about 400 Hz.) A beam with a heavy head on its end gives both at C4
without any fitting, 63 Hz and 273 Hz. Its quick motion lies at 209 Hz at A0 and at 357 at C7, so towards the treble it rises less than KTH's.

**The bending during the blow** matters little. The head's motion towards the string is almost only the turn about the pin. The rocking moves
the crown along the string, which the string hardly feels. With the first three bending modes against a stiff hammer, the force of the blow
changes by at most this much in any octave band up to 8 kHz:

| dB | A0 | C2 | C4 | C6 | C7 |
| --- | --- | --- | --- | --- | --- |
| at 1 m/s | 0.3 | 0.2 | 0.1 | 0.6 | 0.5 |
| at 5 m/s | 0.3 | 0.3 | 0.1 | 0.8 | 0.5 |

**Touch.** Can a pianist colour a note at the same loudness? The same final speed can be reached by a long, even push or by a short one that
begins with a knock. The two leave the shank bent in different ways when the head meets the string. Both end as KTH describes it: the jack
lets go of the hammer 1 to 3 mm before the string. In the model the last push dies away over the first half of that flight, within 1 ms at
most. That is more abrupt than a real jack, which takes some four. The string takes from a blow what its force has at the partials' own
frequencies. So here is what changes there, and in whole octaves of the force, in dB:

| Octaves / single partials up to 8 kHz | C2 | C3 | C4 | C5 | C6 |
| --- | --- | --- | --- | --- | --- |
| The two touches, 1 m/s | 0.1 / 0.1 | 0.1 / 0.1 | 0.1 / 0.1 | 0.0 / 0.0 | 0.0 / 0.0 |
| the same, 3.4 m/s | 0.4 / 1.3 | 0.7 / 1.2 | 0.4 / 0.6 | 0.3 / 0.5 | 0.3 / 0.6 |
| the same, 5 m/s | 1.5 / 2.8 | 1.2 / 1.8 | 0.8 / 1.5 | 0.6 / 1.1 | 1.1 / 3.0 |
| Let-off at 1 or 3 mm, 5 m/s | 2.2 / 4.3 | 1.1 / 2.0 | 0.6 / 2.7 | 1.6 / 2.0 | 1.1 / 3.4 |

Played softly, a touch changes nothing one could hear. In a hard blow it moves single partials by up to 3 dB, which may be heard side by side,
but not as a colour of its own. Against a hammer on a stiff shank, one whose shank a touch has left bent is off by up to 1.5 dB in an octave
at 5 m/s, and by up to 5.4 in a single partial.

So in this model a pianist's touch acts through the hammer's speed, the time the damper lifts and the noise of the key, and hardly through the
string's tone.

**Here I disagree with a published simulation.** Chabassier and Duruflé (2014) computed D#1 at 3.4 m/s. Against a hammer without a shank, the
force near 600 Hz came out 10 dB weaker for staccato and 25 dB weaker for legato. Between a let-off at 0, 1.5 and 3 mm it changed by up to 20
dB. They write that they do not understand the reason. With their data my beam throws the hammer a little more slowly than theirs, at 3.0 m/s
legato and 3.2 staccato. Scaled to 3.4 it gives nothing like their differences: against no shank at most 7 dB between 400 and 800 Hz, between
the two touches at most 5, between the let-offs at most 1.4. A second program, written by an independent checker, agrees: at most 8 dB against
no shank and 5 dB between the touches, and 12 and 8 dB if the shank stands at 17 degrees to the string. No felt I tried, from very soft to
very hard, gives more than 8 dB against no shank, 6 between the touches and 2.3 between the let-offs. Their let-off does not explain the gap
either. It is abrupt, the jack stops pushing from one instant to the next, and these numbers are with that; a real jack lets go over some four
milliseconds. A recording of one note played with two touches at the same loudness would tell. It is on the list for milestone 10.

I recommend the three modes as data of the hammer at milestone 10, because they cost nothing and are there, and no control that lets touch
change the string's tone. DESIGN.md's optional control, which changes only the noise of the finger on the key, stays.

## 7. The action

What remains of the action is timing and noise.

- **Let-off.** The hammer flies free for the last 1 to 3 mm. Ours starts just below the string, with the speed it has there. At a soft blow
  gravity slows it over that distance: for 3 mm and 0.5 m/s by 12% of its speed, for 1 mm by 4%, at 1 m/s by a quarter of that. It is
  contained in what "hammer speed" means at the string, so nothing has to be modelled.
- **Key bottom.** The key hits its stop when the hammer hits the string at mezzo forte, a little before it at forte, and after it at piano, by
  up to about 20 ms (KTH). In the engine the knock always comes with the hammer's throw. A simple rule has these three facts: the
  knock comes later than the throw by 12 ms for every halving of the hammer's speed below 2 m/s, and by 20 ms at most. The slope is my choice;
  KTH's figure shows a smooth change without giving a formula. The few milliseconds before the string in loud notes are left out, because the
  hammer would have to wait for them, and with it every loud note you play. If the key is struck again before a late knock has come, the knock
  comes at the new throw. If the key is let go before, it has not reached the bottom, and there is no knock. The knock itself belongs to the
  case (DESIGN.md, "Case and action noise"). In the engine the wait is a count of samples per key. It runs on across blocks, so that the block
  size changes nothing, and a new plan takes it over.
- **The damper** leaves the string before the hammer arrives. In the engine it leaves at the note's start. Both happen before the string
  sounds, so nothing changes.
- **The strings of a unison** are struck at slightly different times when the hammer's felt is not level. You approved a gap per string on
  2026-12-22 (question 9 of the physics roadmap).

## 8. What it costs

The curve and its loss cost nothing by themselves. A harder felt needs more small steps (ADR-0002 6.7). By ADR-0002's rule (a blow at 6 m/s,
no octave off by more than 1 dB) the new hammers want two or three small steps on 41 keys instead of 26, 83 steps in all instead of 54. Most
of that is the harder top: from D6 up every key takes two, D7 three, where today's take one up to A#6. (ADR-0006 counted 32 keys and 71 steps
for today's hammers; the strike points of a grand and the stiffer plate have brought that down.) The voicing's soft end needs fewer, its hard
end about as many, but not on the same keys. So the table takes for every key the most that any of five voicings from 0.4 to 2.5 asks for: 54
keys, 112 steps. Then the voicing can change from one strike to the next, and the plan stays as it is.

While ten loud notes from C2 to E5 are under their hammers, for 1 to 3 ms, their work costs 30.3 µs a sample on one thread and 9.2 on four
with the new curve alone, and 35.4 and 10.7 with the table for every voicing, against 32.3 and 9.8 with today's hammers. For the ten highest
keys it is 8.1 and 2.9, 9.1 and 3.2, against 7.7 and 2.8. (These are ADR-0006's timed steps, counted, not timed anew, and all of these keys'
work, not only what ADR-0006 adds.) A sample lasts 20.8 µs, so ten such notes at once need the four threads, as they do today. Afterwards it
costs nothing.

Nothing in this ADR is worth a setting for live playing.

## 9. Tests

| Test | Passes when |
| --- | --- |
| T7 and T8 | as they stand, also with the voicing at both ends of its range. C4's contact lasts 2.7 ms at the softest blow and 1.8 at the hardest, falling all the way; with the voicing at 0.4 it is 3.2 and 1.8, at 2.5 2.4 and 1.6. T8 asks for 1.3; here it is 1.6 on A0, 1.9 on C4 and 3.3 on C7, and 1.5 at least with either end of the voicing |
| New: voicing | a change while a key sounds leaves its sound as it was, bit for bit; the next strike is, bit for bit, that of an engine whose table had the changed force; one soft and one loud note on each of seven keys, for blocks of 1 to 1,024 samples |
| New: knock | C4 at 0.5, 1, 2 and 4 m/s: the knock begins 20, 12, 0 and 0 ms after the throw, to the sample and for blocks of 1 to 1,024 samples; let go before, there is none; struck again before, it comes with the new throw; a new plan in between changes nothing |
| At milestone 10, if the memory comes: T3 and T4 | as they stand, with exponents up to 5.1 and memories from 20 to 400 µs, at every sample rate (at 11 kHz the shortest are shorter than a step) |
| and a new one | a hammer thrown against a rigid wall comes back with the share of its energy that Stulov's law gives in closed integration, within 2% of that share, on A0, C4 and C7 at 0.5, 2 and 5 m/s, with 192,000 contact steps a second. (The prototype: 0.13%. A memory that is 10% wrong moves the share by 7 to 25%.) |

T26, the hammer's blow on all keys, has limits that were taken with today's felts and numbers of small steps, and T24 and T28 compare with
stored references that have today's hammer in them. All three are taken anew, once.

What the last test in the table looks at is the energy that comes back. The energy lost is nearly all of it, so an error in the memory would
hardly show there.

## 10. The text for DESIGN.md

Approved on 2026-12-24; DESIGN.md has it since this ADR was merged.

**DESIGN.md, "Hammer".** The first item becomes two:

> - Mass per key from a table (11 g at A0 to 4.5 g at C8). Hunt-Crossley felt: exponent 2.5 up to E3, then rising to 3.5 at C8; loss 0.8 s/m;
>   the whole hammer's force at 1 mm A0 50 N, C2 80, C3 100, C4 175, C5 350, C6 900, F#6 2,500, C7 5,000, C8 15,000, straight in the logarithm
>   between them, shared by the key's strings. Up to F#6 the curve lies midway between a recorded Steinway B and a recorded Yamaha C5; above,
>   it is lower than both, held by the contact time measured at C7 of a third piano. Each key deviates from it a little and for good (1% rms
>   in mass, 5% in force, 0.3 mm in the place struck). M10 fits this law and a felt with a memory, F = Q0 (u^p + alpha d(u^p)/dt), to more
>   recordings and keeps the one that leaves less over (ADR-0011).
> - Voicing (`hammer_hardness`, 0.4 to 2.5, 1 by default): one factor on the force of all felts, or of one key's, read at each strike. 0.6 is
>   the recorded Steinway, 1.6 the Yamaha. The numbers of small steps are the most that any of five voicings over this range asks for
>   (ADR-0011).

The item on the una corda pedal ends "(lower k); the strings it still strikes keep their share of the force (ADR-0011)."

**ADR-0001,** section 9, item 9 (a key's felt is given by its force at 1 mm), gets a note: "Since ADR-0011 the force at 1 mm is the whole
hammer's and follows its curve; each string of a key gets its share."

**"Case and action noise",** in the item on key bottoming: "The key lands later than the hammer is thrown by 12 ms log2(2 m/s / v), at least 0
and at most 20 ms (ADR-0011)."

**"Dynamics",** the table's first row: "exponent 2.2-3.5" becomes "exponent 2.5-3.5", and "about 4 ms pp to 2 ms ff near C4" becomes "about
2.7 ms pp to 1.8 ms ff near C4". The item on the optional touch control ends "..., and what bending its shank still has changes the tone
little: nothing in a soft note, single partials by up to 3 dB in a very hard one (ADR-0011)."

**Table of milestones:** M3's row adds "the hammers' curve (ADR-0011)"; M4's row adds "the hammers' voicing, the knock's timing (ADR-0011)"
and is done when this ADR's tests pass too; M10's row adds "the shank's three bending modes; felt, mass, loss and memory fitted to recordings;
one note with two touches (ADR-0011)". **Tests:** section 9's two new rows with the next free numbers.

The curve and its loss are data. They go into milestone 3's table at once, each string's share worked out when the table is made, and no
code changes. The engine's solver takes them as it is: in 8,000 keys drawn at random, with the voicing from 0.4 to 2.5 and in half of them the
loss from 0.1 to 3 s/m and the force up to ten times larger or smaller, struck up to four times at up to 100 m/s and at sample rates from 11
to 96 kHz, every step settled, and the energy balanced to $7\cdot10^{-12}$. Every reference render changes with them once, the table of small
steps is measured again, and so are the limits and references of section 9. The voicing needs ADR-0014's changes at the strike and comes with
milestone 4.

## 11. Recordings

In `artifacts/adr0011/`, all dry:

- **`listen/decided/prelude_1_ours.wav` and `prelude_8_new.wav`:** the first eleven bars of the Prelude in C on all 88 keys, played by the
  engine itself with the data decided on 2026-12-23. First today's hammers, then the proposed ones. `prelude_9_new_st.wav` and
  `prelude_10_new_ya.wav`: the same, voiced like the Steinway (0.6) and like the Yamaha (1.6). All at equal loudness.
- **`audio/grand/A0_new.wav`,** and the same for C2, C3, C4, C5, C6, C7 and G7: a soft, a middling and a loud blow (1, 2.5 and 5 m/s) with
  today's hammer, a pause, the same three with the proposed one. One key alone with all its strings, on the whole soundboard, two microphones,
  one gain for the whole file. The largest changes are at both ends: A0, C7 and G7.
- **`audio/grand/neighbours.wav`:** E1 and F1, F#2 and G2 at 2 m/s with today's hammers, where the force jumps between them, then with the
  proposed ones. These are our strings of today, so F1 is now darker than E1 (2.2).

## 12. The questions

You answered Q1 with (a) on 2026-12-24. Q2 to Q5 were answered with (a) on 2026-12-23, approved under the owner's permission of that day for
minor changes.

**Q1. Shall the hammers follow the new curve, and lose more?** Asked as question 33 of 23 December 2026, with the whole piano on a Steinway
B's strings beside both recorded grands. (a) Yes, *recommended*. The curve follows two recorded
grands and fits the contact times of a third, it takes the two steps out of the row of hammers, and it lets the top octave speak. The voicing
starts at 1, where the force, not yet the sound, lies midway between the two pianos (2.4). (b) No, the hammers stay as they are.

**Q2. Shall today's law stay until milestone 10 fits it, and the felt with a memory, to recordings?** (a) Yes, *recommended*: with the losses
put right the two do equally well on the recordings we have, and the design is ready. (b) Build the memory at milestone 4. It would change
little that voicing does not. (c) Drop the memory for good.

**Q3. Shall the key's bottom knock later in soft notes, as KTH measured?** (a) Yes, by the rule in 7, *recommended*. (b) Always with the
hammer's throw, as now.

**Q4. The shank: three bending modes as hammer data at milestone 10, and no control that lets touch change the tone?** (a) Yes, *recommended*:
they change little and cost nothing. (b) Leave them out for good. (c) Build a model of the whole action first, which would settle the
disagreement in 6 at the price of a project of its own.

**Q5. Shall section 10's text go into DESIGN.md and the plan?** (a) Yes, *recommended*. (b) With changes you name.

## 13. Sources

A. Stulov, "Experimental and theoretical studies of piano hammer", Stockholm Music Acoustics Conference (2003), and "Dynamic behavior and
mechanical features of wool felt", Acta Mechanica 169 (2004). I have not read these two; the formulas and the law are as J. O. Smith gives
them in *Physical Audio Signal Processing*: [the hammer's spring](https://ccrma.stanford.edu/~jos/pasp/Nonlinear_Spring_Model.html),
[its hysteresis](https://ccrma.stanford.edu/~jos/pasp/Including_Hysteresis.html),
[its mass](https://ccrma.stanford.edu/~jos/pasp/Piano_Hammer_Mass.html). A. Askenfelt and E. Jansson, "From touch to string vibration", in
*Five lectures on the acoustics of the piano* (KTH, 1990):
[the key's bottom](https://www.speech.kth.se/music/5_lectures/askenflt/keybott.html),
[contact times](https://www.speech.kth.se/music/5_lectures/askenflt/stricont.html),
[speeds and touch](https://www.speech.kth.se/music/5_lectures/askenflt/motions.html),
[the hammer's resonances](https://www.speech.kth.se/music/5_lectures/askenflt/hammres.html),
[the let-off](https://www.speech.kth.se/music/5_lectures/askenflt/timing.html),
[exchanged hammers](https://www.speech.kth.se/music/5_lectures/askenflt/basmidtr.html). J. Chabassier and M. Duruflé, "Energy based simulation
of a Timoshenko beam in non-forced rotation. Influence of the piano hammer shank flexibility on the sound", J. Sound and Vibration 333 (2014),
[open copy](https://hal.science/hal-00918635). J. Chabassier, A. Chaigne and P. Joly, "Modeling and simulation of a grand piano", INRIA report
8181 (2012), Table 3. A. Askenfelt and E. Jansson, "From touch to string vibrations. II", JASA 90 (1991), for the let-off's timing (its figure
7, reprinted in Chabassier and Duruflé).

The recordings: Steinway B, University of Iowa, [Musical Instrument Samples](https://theremin.music.uiowa.edu/MISpiano.html); Yamaha C5,
"Salamander Grand Piano" V3, Alexander Holm, CC BY 3.0. The strings of a Steinway B: M. Matthias, *Steinway Service Manual* (1990), as plotted
in A. Bogucki, A. Włodarczyk and P. Nurowski, "Acoustic Decaphonic Piano", Archives of Acoustics 50 (2025),
[doi 10.24425/aoa.2025.154818](https://doi.org/10.24425/aoa.2025.154818), CC BY 4.0.
