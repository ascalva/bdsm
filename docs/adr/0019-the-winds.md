# ADR-0019: The winds

- Status: accepted on 2026-12-23, the day it was proposed: questions 1 and 2 as recommended, question 3 with a French
  horn as the third instrument (section 13). For milestone 9. Nothing here is built.
- Decides: how the air in a wind instrument is computed, with its holes, its bell and its blare; what turns breath
  into sound; what the player is made of; which instrument comes first, and how it is tested.
- Replaces DESIGN.md's table for every fingering (question 1) and its two ideas for loud brass (question 2), and sets
  the order of the instruments (question 3). Section 14 lists every text that changes.
- Builds on ADR-0015, the rules that drums and winds share. Places that hang on one of them are marked (R1) to (R7),
  after its rules. Also on ADR-0008, where a body of air is a bank of modes that a flow pushes and that answers with
  a pressure; on ADR-0013 and ADR-0014 (tuning, knobs) and on ADR-0007 (microphones).
- Evidence: `artifacts/adr0019/`, not in the repository, with an `INDEX.md`; files named here lie in its `out/`. "The
  survey" is the wind research of 13 December (`artifacts/research/winds/`), which has the literature.
- Numbers: 48 kHz, M2 Pro. They come from a clarinet, a trombone tube and a horn made up for the purpose, with
  plausible sizes, not from measured instruments. Trust the comparisons, not the pitches.

## 1. In one page

A wind instrument is a tube of air with holes in it. At one end something turns breath into sound: a reed, a pair of
lips, a jet of air at an edge. And there is a player who works both. A piano string is struck and left alone. Here
the player drives the sound all the time, and what happens at the mouth within a fraction of a millisecond decides
pitch and tone.

| Part | How it is computed | What it gives |
| --- | --- | --- |
| **The tube** | one set of *modes*, the tones in which a body of air swings, up to 21.6 kHz, made once with every opening shut; a clarinet has about a hundred | the same air for every fingering: its resonances up to 4 kHz within 2 cents of a separate computation, but for one that is 5 cents off |
| **Holes and bell** | openings that hang on the tube; each hole has a pad that moves at every sample | slurs that pass through the fingerings on the way, as fingers do; half-holes and trills; the soft pop of a key; and the sound itself, for it leaves through the openings |
| **Reed, lips, jet** | reed and lips: a valve, solved together with the tube in every step; the jet: a real delay from the lips to the edge | the breath at which a note begins, a tone that grows brighter with it, a reed that shuts when one blows too hard |
| **The blare of brass** | loud air is not straight: where it is squeezed it is stiffer, but heavier too, and it carries itself along; that is worked out once a sample at a few hundred places in the tube | the metal edge of a loud trombone, 20 dB and more above what a plain tube gives, and of a loud horn |
| **The player** | breath, tongue, lip, throat, and fingers with their own speed | attacks, vibrato, bends, and notes that speak late or not at all |

**Does it play live?** Yes. A clarinet takes 1.2 to 2.8 µs of a sample's 20.8, if one counts its multiplications; the
prototype, which nobody has optimized yet, takes 2.7 to 8.7. Eight players need two cores. A loud trombone takes 6.7
µs, a third of a core, with its slide in and half a core with it far out. A loud French horn takes half a core on its
B flat side and three quarters of one on its longer F side; with all three valves down that side is still too dear.
(For the brass the loud air is timed, the voice around it only counted.)

**What I asked you** (section 13 has the choices; you answered on 2026-12-23: yes to the first two, and to the third
with a French horn after the saxophone):

1. *One tube with holes that move.* DESIGN.md makes a table for every fingering and slides from one to the next. May
   the tube be one body instead, with its holes as openings? **Yes**, I recommend. Slurs, trills and half-holes, and
   what each hole sends into the room, then follow from one and the same body.
2. *The blare as physics.* DESIGN.md wants to choose between a short nonlinear stretch behind the mouthpiece and an
   effect that makes loud notes brighter after they have left the bell. A third way does it along the whole tube,
   forward and back, and keeps the energy exactly. May it take the place of both? **Yes**, I recommend.
3. *Which instruments, and in which order?* I would build a clarinet to the end first, because it is the best
   measured. Then saxophone, trombone and trumpet, flute and recorder. Oboe, bassoon, organ and the eight-voice pool
   would come after milestone 9. Which of them do you want to play most? (You put a **French horn** third, after the
   saxophone. So the first brass is the one with the longest tube, the widest flare, valves, and a hand in its bell:
   5.4.)

## 2. The tube

### 2.1 One set of modes for every fingering

The air in a closed tube has resonances, its *modes*, like a string. DESIGN.md computes them anew for every
fingering, since each fingering is another tube. But the wood does not change when a finger lifts, only an opening
does. So the engine takes the modes of the tube with *every* opening shut, the bell too. That is one set, computed
once. An opening is then a place where air may leave, a *port*: a small lump of air that must be moved, and behind it
the open, which takes the sound away.

Is that good enough? I tried twelve fingerings of a clarinet-like tube with twenty holes: all shut, up to all open,
two forks, one with the register hole. Each was compared with the usual computation, slice by slice through the tube
at one frequency after the other (`bore.txt`):

| The shut tube's modes | Resonances up to 4 kHz, largest error | Level between them, rms: 1-5 kHz | 5-10 | 10-20 kHz |
| --- | --- | --- | --- | --- |
| **101 modes to 21.6 kHz, walls that remember (2.2), the lump of air of 2.3** | **2 cents and 1.2 dB, but for one of 3 cents and one of 1.9 dB** | 0.1-0.2 dB | 0.3-0.6 | 1.7-2.3 |
| the same without the lump | 9 to 190 cents | 1-6 | 2-3 | 4-6 |
| walls that do not remember | 5 to 13 cents, 4 to 9 dB | 0.1-0.6 | 0.3-0.5 | 1.5-2.0 |
| 55 modes, to 12 kHz | 4 cents and 1.9 dB, but for one of 50 cents | 0.1-0.4 | 1.2-3.7 | 12-15 |

The table is the formula. The voice program that steps twice a sample does as well: resonances within 2.1 cents and
1.1 dB, but for one that is 4.7 cents flat (1.76 kHz, nineteen holes open) and one that is 1.8 dB off (`ping.txt`).
With four small steps, the form for rendering, that last one is 2.5 dB too strong. What the left-out modes lose at
the walls is still missing in the program; with it 1.9 dB remain (A.1).

The top octave should get better with ADR-0015's fit of all levels together (R4). That fit was made for a body with
one port. Here each mode belongs to 22 ports at once, and how the fit looks then is a task of step 1; a first plain
attempt made the octave worse (`review/1/out/fit22_mass_only.txt`).

### 2.2 The walls remember

Air loses sound at the walls, by friction and because the walls take its heat. Both have a memory: what the wall does
now hangs on what the air did in the last few milliseconds. So the loss goes with the root of the pitch at which a
mode is driven, whatever its own pitch is, and one damping per mode is not enough. The lowest notes of a clarinet
show it. They lie between the first mode and the squeezing of all the air at once, which counts as a mode of pitch
zero and would lose nothing at all. With one damping per mode the lowest resonance comes out 5 dB too strong and 6
cents sharp, so the note starts too easily.

The remedy is small. Each mode gets eight numbers more that remember, four for friction and four for heat, each
fading at its own speed, from 60 Hz to 12 kHz. They only ever take energy, so the tube stays *passive*: it can lose
sound, never make it. What the walls add to the weight of the air at 300 Hz is put into the modes' shapes beforehand
(A.2).

### 2.3 What the left-out modes leave behind

Modes above 21.6 kHz are not computed. But they still give way a little when air is pushed in at a hole, as a lump of
air would. If that is forgotten, every open hole seems shorter than it is, and resonances are up to two semitones off
(the table's second row). So the lump is kept, as a small table between the ports, and with it what the walls add to
its weight. ADR-0005 has the same idea for the piano's board.

### 2.4 Small steps

A mode that is stepped once a sample keeps its own pitch exactly, but between its pitch and the next one's it answers
a little wrongly, the more so the higher they lie. And a reed that beats against the mouthpiece wants finer steps
(R6). Blown softly and hard, with none, eight and all twenty holes open (137 to 628 Hz; a real clarinet goes far
higher), against sixteen small steps a sample (`converge.txt`; up to 8 kHz the partials that lie within 60 dB of the
first are counted):

| Small steps a sample | Pitch, largest error | Partials up to 8 kHz: rms, largest | 8-16 kHz, rms |
| --- | --- | --- | --- |
| 1; with many holes open it runs away (A.1) | 4.3 cents | up to 1.6 dB, 3.2 | up to 6.0 dB |
| **2, live** | **0.8** | **up to 0.7, 1.5** | up to 4.3 |
| 4, when you render | 0.5 | up to 1.2, 1.9 | up to 2.0 |

Up to 8 kHz four steps look worse than two. That is a single note, all holes open and blown hard, whose partials
around −50 dB move by up to 3.5 dB with every choice of steps. Four steps pay above 8 kHz.

## 3. The openings

### 3.1 A hole

A pad hovers over the hole, or a finger. The air that leaves passes a slit under its rim. In a narrow slit the air is
heavier to move, it rubs more, and at loud notes it tears into eddies. All three follow from the height of the pad by
simple formulas (A.3, R1). Behind the slit lies the open air: the same ball of air that stands in front of a drumhead
in ADR-0015, section 4, only smaller, 0.41 of the hole's radius. The bell is one more opening, without a pad. (The
hole in a drumhead shares the ball of its head, because the head moves all round it: ADR-0008, 6.3. Round a tone hole
nothing moves, so each hole has a ball of its own.)

When the pad comes down, the slit closes, the weight and the friction in it grow without end, and the flow stops by
itself. (The program takes a hole out of the sum when its slit is narrower than two thousandths of a millimetre. What
it drops then is a millionth of a millionth of the energy.) A pad that is half down is a half-hole. A pad also pushes
air as it moves, which is the soft pop of a key: one more flow that is known beforehand (not yet in the prototype).

### 3.2 From note to note

Fingers are not switches. A key takes 10 ms to shut and 16 to open, and fingers that should move together miss each
other by up to 20 ms (measured on flutes; survey). In between the tube has fingerings that nobody asked for.
DESIGN.md's plan knows nothing of that: it slides all numbers from one table to the next, in a time that somebody has
to choose.

I had a prototype play both ways: the same tube, the same reed and breath (`legato.txt`, `legato.png`). The tables
slid once for as long as the fingers take, 16 and 36 ms, and once within 5 ms. Time from a tenth of the interval to
nine tenths:

| From one note to the next | Pads that move | Tables, as long as the fingers | Tables, within 5 ms |
| --- | --- | --- | --- |
| one finger, a semitone | 9 ms | 15 ms | 6 ms |
| four fingers, a fourth | 6 ms; the tone dips by 5.6 dB | 30 ms, no dip | 5 ms, no dip |
| five fingers, to a fork | 5 ms | 30 ms | 5 ms |

Pads need nobody to choose. Nearly all of the change happens while the slit is narrow, in the first milliseconds when
a pad lifts and in the last when it shuts. So the note jumps although the finger is slow. Measurements on flutes show
the same (survey). Tables can jump as well, if they are told to. What they do not have is the way: the dip, the notes
that can flash up between two fingers, the slow finger, the half-hole, the fork that is not in the chart. Each would
need a table of its own. For the ear there are four recordings: `run_pads_at_the_reed.wav`,
`run_tables_36_ms_at_the_reed.wav`, `run_tables_5_ms_at_the_reed.wav` and `run_pads_from_a_metre.wav`.

The energy is counted through all of this. In each step what the breath gives, less what walls, reed, holes and open
air take, less the work of the pads, is what the tube has more or less than before, to $10^{-11}$ of the most that it
ever held.

### 3.3 The holes hear each other

What one hole breathes out reaches the next one through the outer air. That lowers the first resonance by up to 7
cents, the more holes are open. The resonances above it change more: with sixteen holes open the third one vanishes,
with twenty the second, and with nineteen the second lies 31 cents higher (`outside.txt`). So it is computed.
ADR-0015's rule for the drums does it here as well: each opening is a ball of air, and the others hear it after the
sound's way (R3). The plan checks that this never gives energy. For twenty holes in a row it finds some three parts
in ten thousand too much, and takes them off the coupling.

## 4. Reed, lips, jet

- **A single reed** is a tongue of cane that the pressure bends towards the mouthpiece's curved face, the *lay*. The
  first version has one mass on one spring, with the lay as a contact and the lip as a damper (R1). Three things that
  one knows of a clarinet it already does. The note begins at a certain breath: in the prototype a breath that rises
  from 1 to 7 kPa brings silence up to 2.2, then a soft, round tone. The odd partials are strong; the second lies
  some 40 to 55 dB below the first. And too much breath stops it: from 2.6 kPa the reed beats, up to 3.4 the tone
  grows brighter, beyond that duller again, and at 6.3 the reed shuts for good (`breath.txt`, `breath.wav`). The reed
  must also push air when it moves, which DESIGN.md leaves out. That shifts low notes by 34 cents and high ones by 84
  (survey). The second version is a bending beam with its own modes that rolls onto the lay and lies in the lip. The
  way a reed closes comes from it. Whether squeaks do, the tests must show.
- **A double reed** is a valve with a narrow channel behind it (R1), which moves the breath of its strongest flow
  from a third of the closing pressure to a quarter.
- **Lips** open where a reed closes. They need two masses to follow real players, who can pull a trombone's note 220
  cents down and 135 up, and they knock together in every period (survey).
- **The jet** of a flute or a recorder takes 12 to 34 samples from the lips to the edge. That is a real delay (R3).
  At the edge it swings between inside and outside. Whether this model also gives the short whistling at the start of
  an organ pipe is not known. The measured attacks decide (survey), and a finer model of the jet's eddies is the way
  out.

## 5. The blare of brass, and the horn

### 5.1 Loud air

Blow a trombone hard, and its tone tears open. The reason lies in the tube, not at the lips. The pressure in a loud
note swings by a tenth of the air's own and more. Then the crest of a wave runs ahead of its trough. After a few
metres of narrow tube a round wave has a steep front, and a steep front is full of high partials.

**The idea.** The modes are the motion of air that is *straight*: twice the squeeze is twice the push. In loud air
three things are not straight. Where air is denser, the same speed carries more of it along. Air that moves gives up
some of its pressure for its speed. And squeezed air is stiffer than that, but there is also more of it to be moved,
which weighs a little more. The first does most of it, the second half as much, and the third takes a little away.
All three hang only on how dense and how fast the air is at one place at one moment. So once a sample the program
adds the modes up into density and speed at a few hundred places along the tube, works the three out at each place,
and shares them out among the modes again (A.4). The modes stay what they are.

The energy of such air is known exactly. What the lips give, less what walls, bell and open air take, is what the
tube has more or less than before, to $10^{-13}$ of the most that it held.

The tube stands still in this picture, and the air moves through it. So lips, bell, valves and joints are where they
are. And the tube may grow wider as it likes, for its width is in the shapes of its modes.

### 5.2 Is it right?

For a pure tone in a long tube without losses there is a formula, by Fubini, of 1935. Up to nine tenths of the way to
a shock partials 1 to 6 agree with it within 0.4 dB (`blare_fubini.txt`). For a weak tone there is theory in a tube
that grows wider, too: the second partial that loud air gives to a pure tone leaves the horn-shaped tube within 0.1
dB of it, for tones up to 1.2 kHz (`blare_theory.txt`). Then I had pulses of flow go into two tubes with a simple
bell at the end: 2 m of trombone tube, and 3.7 m that widen like a horn. Compared is what leaves through the bell
with a second program, which knows no modes and cuts the air into more than three thousand cells
(`blare_trombone.txt`, `blare_horn.txt`; mean and largest difference of the partials within 60 dB of the strongest,
in dB):

| Pressure at the lips | Computation | to 1 kHz | 1-3 | 3-6 | 6-12 kHz |
| --- | --- | --- | --- | --- | --- |
| trombone, −5.4 to +6.0 kPa | a plain tube, all straight | −4, 10 | −6, 11 | +1, 7 | |
| | **loud air: 252 modes, 320 places, one look a sample** | **0.0, 0.0** | **−0.1, 0.2** | **−0.1, 0.2** | |
| trombone, −13 to +19 kPa, as loud as it goes | a plain tube | −5, 15 | −24, 30 | −37, 41 | −48, 53 |
| | **loud air** | **−0.1, 0.1** | **−0.1, 0.1** | **0.0, 0.1** | **+0.5, 1.2** |
| horn, −3.5 to +6.5 kPa | a plain tube | −2, 5 | +2, 13 | +1, 14 | −1, 1 |
| | **loud air: 467 modes, 640 places, one look a sample** | **0.0, 0.0** | **−0.1, 0.5** | **−0.1, 0.9** | **−0.2, 0.2** |
| horn, −11 to +20 kPa | a plain tube | −6, 12 | −18, 20 | −18, 20 | −13, 19 |
| | **loud air** | **−0.1, 0.1** | **−0.2, 0.4** | **−0.5, 1.1** | **−1.1, 5.5** |

At the loudest note the trombone's front is a shock, as measured in trombones. A plain tube is 24 to 48 dB too dull
there from 1 kHz up. The new one is right within 1.2 dB up to 12 kHz. Above that neither tube is right yet, because
the end of the band is no end for a shock (5.5): from 12 to 16 kHz the trombone is 3.5 dB too strong and the horn 7
dB too weak, and from there to 20 kHz both are 9 to 10 dB too weak. In the horn the last column says as much about
the cells as about the modes: with half as many cells single partials there move by more than that. Between the two
strengths shown, single partials of the horn from 3 to 6 kHz are up to 1.9 dB off.

*When does one hear it?* What counts is less the pressure than how steeply it rises at the lips. Up to 10 MPa a
second loud air adds 5 to 8 dB between 1 and 3 kHz, in both tubes, and nothing above. At 24 (trombone) and 34 (horn)
it adds 14 to 21 dB in every band from 1 kHz up, and at the trombone's loudest note 20 to 45 (`blare_strengths.txt`).
It is easiest to hear in a swell on one note, from soft to as loud as it goes in four seconds:
`swell_trombone_plain.wav` and `swell_trombone_bent.wav`, `swell_horn_plain.wav` and `swell_horn_bent.wav`. In the
plain trombone tube the middle of the spectrum, every partial counted by its amplitude, stays at 0.5 kHz all the
time; in loud air it leaves there at some 8 kPa at the lips and is at 2.9 kHz at 19. The horn's stays at 0.7 kHz
until some 12 kPa and has come to 1.0 at 19.

### 5.3 What it costs

One look a sample at the places, and four fast transforms: two that add the modes up, two that bring the corrections
back. Only the modes below 16 kHz are bent, and they need three places for every two of them. In a plain tube a mode
is one cosine. In a tube that grows wider it is a few: five neighbours, and thirty-three for the lowest sixteen
modes, give the horn-shaped tube the same sound within 0.1 dB to 6 kHz and 0.2 to 12 (`blare_few.txt`). A trombone's
tube takes 3.9 µs that way with its slide in and 6.1 with it far out, a horn's 6.1 in B flat and 10.1 in F, timed in
one piece on a busy Mac (`blare_cost.txt`). Section 8 adds the voice under it.

A transform is only a fast way to add up; nothing waits for later samples. DESIGN.md allows no FFT in the audio path
but in the microphones' one-way stage (ADR-0007). This is the second exception.

### 5.4 The French horn, the first brass

A double horn is two horns in one: 3.7 m of tube in F and 2.7 m in B flat, with a valve that changes between them.
Some 1.7 and 0.8 m of that are plain tube, 12 mm wide. The rest grows wider, from 8 mm behind the mouthpiece to 31 cm
at the rim. (Lengths and widths are from the Vienna institute for the sound of music, IWK; the 0.8 m from Yamaha's
patent US 5,367,938. The 1.7 m, by the share that a Viennese horn has, and the rim are my assumptions.) My stand-in
has these sizes. Beside a Yamaha horn that Dell and others measured in 2010, F side, hand in the bell, its resonances
from the 4th to the 17th lie within 43 cents and 2.5 dB (`horn_air.txt`). So it is a horn, though nobody's.

- **The hand.** The player's right hand stands in the bell. To the model it is one more opening that moves, like a
  hole under its pad: the tube is cut where the hand is, and the narrow way past it joins the two pieces. If an open
  hand leaves 30 cm² free, the resonances sink by up to 21 cents, as they do on Dell's horn. That the high ones grow
  stronger then comes out by itself, by 1 to 2 dB from the 11th to the 15th, here as there. When the hand closes to
  half a square centimetre or less, each resonance from the 5th up sinks until it lies a semitone above what was the
  next lower one: 88 to 109 cents if one counts from a bell without a hand, 80 to 125 from the open hand. That is the
  stopped horn. A player who holds the pitch slips onto the next resonance above and sounds a semitone higher.
  Nothing in the model says "semitone". (Backus measured this on a real horn in 1976, and Ebihara and Yoshikawa
  computed it in 2011. Where the nasal sound of stopped notes comes from is disputed: from the bell's wall, they
  wrote then; from nonlinear effects, says the title of their paper of 2013, which I could not read.)
- **The valves.** A valve cuts the tube, too. Its loop is a body of modes of its own, between two openings that widen
  while the straight way narrows. Four such cuts, all valves up, move no resonance below 1.2 kHz by more than a
  hundredth of a cent. They throw back less than a hundredth of the sound up to 6 kHz and a twentieth up to 12. With
  one valve down the resonances are those of a tube that is as much longer. Half-way they are neither the one nor the
  other. On real horns that lasts some 20 to 30 ms, and listeners notice it (IWK).
- **The player** lives high up, on the 4th to the 16th resonance and beyond. On the F side they lie 44 Hz apart: two
  semitones at the 8th, one at the 15th. There the lips decide which one speaks, and notes crack. So the heights of
  these resonances must be right, not only their pitch, and that hangs on the wide end: how the waves leave the bell,
  and the hand.
- **Loud.** What makes a horn blare has been measured (Norman and others 2010). A player blew the D below middle C
  twice at the same loudness, once round and once brassy, on 4.4 m of horn. The pressure in the mouthpiece swung
  between some −7 and +2.5 kPa both times. But the front of the wave rose by more than 15 MPa a second instead of 10.
  In the mouthpiece nothing was added above 3 kHz, outside 16 dB from 6 to 7 kHz. That is a test for the model (W10).
  By the metre a horn does less to a wave than a trombone, because so much of it is wide: a measure for it, some 0.9
  for a plain tube, is 0.51 on a double horn's B flat side and 0.67 to 0.81 on trombones (Myers and others 2012). But
  a horn has more metres. The two tubes of 5.2 come out alike: with equal fronts at the lips loud air adds about as
  much in both.

### 5.5 What is still open

It is settled on the horn, before the trombone's slide is built:

- how the energy of a shock leaves at the top of the band; here a loss above 8 kHz takes it, which opens with the
  cube of the pressure;
- the wide end of the bell. All of this counts the air in flat slices. In a bell that opens to 31 cm the waves bulge,
  and from some hundred hertz on that shifts the high resonances. There are computations with bulging waves that
  measured brass bells bear out (Hélie and others 2013); a measured horn is the judge;
- the mouthpiece. Its throat is 5 mm wide, and loud air tears into eddies there (R1);
- valves in loud air. The cuts were tried with straight air, and a valve that is half open has eddies, too;
- the comparison with measured horns, from soft to loud;
- then the trombone's slide, a tube whose length changes.

## 6. The player

- **Breath** is the pressure in the mouth, from CC2, from aftertouch or MPE pressure, with 14 bits where the
  controller has them. Ten milliseconds of smoothing, which suit a knob (ADR-0014), would be too slow for it, since
  an attack lasts 29 to 48. Breath gets 1 to 2 ms, and every message stands at its own sample.
- **Noise.** Breath hisses, by an amount that grows with the flow. That is not only colour. On a rising breath the
  hiss decides when a note starts. A model without it starts 17 to 46% too late in pressure (survey).
- **The tongue** is a wall that moves (R1): it lies on the reed, the breath builds up behind it, and it lets go.
  Velocity sets the breath behind the tongue and the speed of its release. Note-off is a tongue or a breath that
  stops.
- **The lip** sets how far the reed is open and how much it is damped, or how tight a trombonist's lips are. Vibrato
  goes to breath, lip or both, as players of each instrument do it.
- **The throat** is a small room with five to ten modes on the other side of the reed. With it a clarinettist bends a
  note down by semitones, and a saxophonist reaches the highest register.
- **Fingers.** A note chooses a fingering from a chart, and the chart says which finger works which pad. Each finger
  has its speed and its lateness; both are knobs, down to a robot's zero.
- **Tuning.** A wind has no tuning pins. The plan computes at which pitch each fingering plays at a medium breath.
  What is missing to the pitch that ADR-0013 asks for, it takes from the speed of sound in that note, up to a quarter
  tone. (The levels' fit holds upward only (R4), so it is made at the lowest pitch.) Loud and soft still pull the
  pitch, as they do.

## 7. What one hears

The sound leaves through the open holes and the bell, each with its own share, place and phase. Outside it is quite
another sound than at the reed: a clarinet's low note has its eleventh partial 38 dB stronger outside than inside,
against the first (survey). So the flow out of every opening goes to every microphone, weaker with the distance and
later by the way (ADR-0007). High notes beam out of a wide bell; a formula exists for a plain pipe's end. What the
instrument's body and the player's head cast as a shadow comes with milestone 10.

## 8. Live, and on how many cores

| Voice, two small steps a sample | µs counted | Prototype | Share of a core |
| --- | --- | --- | --- |
| Clarinet, all holes shut | 1.2 | 2.7 | 6% |
| 8 of 20 holes open | 1.8 | 4.4 | 8% |
| All holes open | 2.8 | 8.7 | 13% |
| Eight players, half their holes open | 15 | | 73% |
| Loud trombone, slide in | 6.7 | the loud air timed, the rest counted | 32% |
| Loud trombone, slide far out | 10.1 | the same | 49% |
| Loud horn, B flat side | 9.7 | the same | 47% |
| Loud horn, F side | 15.0 | the same | 72% |
| Loud horn, F side, three valves down | 19.1 | the same | 92% |

(`cost.txt`, `blare_cost.txt`.) *Counted* means: the multiplications of a step, at eight in a nanosecond, as the
engine's kernels do them (ADR-0017). Left out of the count are the openings' table, which is solved anew in each step
while a pad moves (0.1 to 0.4 µs), the paths from hole to hole (0.1 to 0.3), the beam as a reed (0.2 to 0.4), throat,
mouthpiece, noise and microphones. A voice is one piece of work for one thread. Eight clarinets take two threads. Two
loud trombones share one while their slides are in; a loud horn has one for itself. Of a sample's 20.8 µs 17.2 are
safe (ADR-0012). So the horn in F with all its valves down does not fit yet when it is loud. Its transforms are
Apple's, which nobody has fitted to the task. Two things may still make the brass dearer. The table takes the horn as
one tube, while the design cuts it at each valve and at the hand. And the counted part, 2.7 to 4.9 µs, supposes the
engine's best kernels; the clarinet's prototype takes two to three times its count.

ADR-0015 (section 9) left one question to this milestone: what if the thread that has a voice is held up? For a
woodwind the audio thread then computes the voice itself. That takes it 40 to 90 of the 667 µs that a block of 32
samples lasts. A loud brass voice takes 210 to 480, and nobody can step in for it in time. If its thread comes late,
the block is late.

An organ is another matter: two hundred pipes that speak at once and share one wind chest are as large as the piano,
and take their design from it.

## 9. Order of work

1. **Tools:** the tube with its openings from a drawing of the instrument; the check against the usual computation
   for every fingering; walls, lump, and the fit of the levels for many ports.
2. **The tube in the core,** with openings that move.
3. **Reed and breath:** one mass, lay, valve, the air that the reed pushes, noise. The first sound.
4. **Outside:** openings to microphones; tongue and attack; the MIDI side. *First listening:* a scale, a crescendo, a
   slur.
5. **The rest of the clarinet:** the beam as a reed, the throat, the fingers' own times. *Second listening.*
6. **Saxophone:** a cone, bigger pads. Mostly data.
7. **French horn:** lips and mouthpiece; the bell with a hand in it; valves, each a loop of tube between two openings
   that move, and the one that changes from F to B flat; the blare in a tube that grows wider, with its open points
   (5.5). Judged beside measured horns. *Third listening.*
8. **Trombone and trumpet:** the slide; the rest is the horn's, with other tubes and other lips.
9. **Flute and recorder:** the jet.

After milestone 9: oboe and bassoon; the organ; the pool of eight simple voices. In the pool each note is a tube of
its own, not one table stretched, for a stretched table is 3 dB off after an octave (survey).

## 10. Tests

DESIGN.md's T17 stays, with two changes. It must say where it listens, at the reed, because outside the even partials
are 10 to 25 dB stronger. And its bound of 15 cents of drift with the breath goes: real clarinets drift more. Pitch
against breath is held against measurements instead.

| Test | Passes when |
| --- | --- |
| W1 Tube | every fingering of the chart, the program itself against the usual computation, with the same outer air between the holes in both or in neither: resonances up to 4 kHz within 3 cents and 1.5 dB, single ones within 6 cents and 2 dB; the level between them within 1 dB rms to 10 kHz and 2.5 above, 1.5 with the levels' fit; the tube passive at every frequency |
| W2 Start | the breath at which a note begins, and its pitch there, within 0.5% and 0.2 cent of a computation of the same equations at their edge of stability |
| W3 Convergence | the live form, soft and hard, against sixteen small steps: pitch within 1 cent; partials to 8 kHz that lie within 60 dB of the first within 1.5 dB rms |
| W4 Energy | the balance within $10^{-9}$ through a run of slurs, breath, pads, tongue and noise booked |
| W5 Slur | the tube in every fingering on the way as in W1; no click; a pad may stop anywhere |
| W6 Attack | tongue on the reed for 37 ± 14 ms, growth of the first partial by tens to hundreds of dB a second, start on a rising breath as measured (survey) |
| W7 Breath | pitch, level and brightness against breath and lip force, against a playing machine's published maps |
| W8 Outside | from reed to microphone, partial by partial, within 0.5 dB of the tools' prediction |
| W9 Throat | a throat resonance at 705 Hz of the measured strength pulls a note down by 190 ± 30 cents |
| W10 Blare | at the loudest note against the same air in cells: a trombone's tube within 0.5 dB to 6 kHz and 2 dB to 12, a horn's within 1.5 dB to 6 kHz; a weak tone's second partial against theory within 0.3 dB; the slope of the spectrum from soft to loud as measured (survey): a trombone's from −15 to −10 dB an octave above 1 kHz, a horn's from −21 to −9 above 800 Hz; the horn's D of 5.4: at one loudness a front half as steep again adds 16 dB outside from 6 to 7 kHz and nothing in the mouthpiece |
| W11 Same bits | 1 to 8 threads, buffers of 1 to 1,024 samples, any voice on any thread |
| W12 Live | eight clarinets in buffers of 128 on two cores; one horn at full blow, F side, no valve down, on one; a trombone with its slide far out on one |
| W13 Horn | the resonances of a horn of known bore against its measured impedance, with the hand and without: 3rd to 16th within 15 cents and 2 dB; stopped, from the 5th on, within 20 cents of what Backus measured in 1976 |
| W14 Valves | the tube with each valve down as in W1; a valve that turns in 25 ms makes no click and may stop half-way |

## 11. What will be needed, and asked for then

A drawing of a real clarinet: the bore, every hole with its place, width and depth, every pad. Some are published.
Impedances measured on real instruments, to set the walls: the University of New South Wales has them for clarinets,
saxophones and flutes, without a licence, so one would have to ask. Recordings of single notes. A second program to
check the tools, such as OpenWInD (GPL), used beside the engine and not in it. For the horn there is more to ask for.
Its bore from the mouthpiece to the rim: Norman's thesis (Edinburgh 2013) measured many horns, for research and not
to be passed on, so one would ask the author. Its impedance with the hand and without: Dell and others (New South
Wales, 2010) and the Vienna institute show curves, not numbers. The stopped horn's was measured by Backus (J. Acoust.
Soc. Am. 60, 470, 1976), a paper to ask for. What I found nowhere: the pressure in the mouthpiece beyond a forte, how
a valve's rotor moves in its 20 to 30 ms, how often notes crack. Each of these comes to you by name before anything
is downloaded. If you own a wind instrument, or know somebody who plays the horn, an afternoon with a ruler, a gauge,
one microphone in the room and a small one in the mouthpiece is worth more than any of them.

## 12. Risks

- **The numbers are from made-up tubes.** What a real clarinet needs, 100 modes or 160, comes out in step 1.
- **Pads.** The slit's formulas are for a flat pad above a flat rim. Real pads are soft and meet a raised edge.
  Measurements were not found.
- **Squeaks and multiphonics are chaotic.** Two computers will not play the same squeak. Tests compare features (R7).
- **The jet** may need more than a delay (section 4).
- **The horn's bell** (5.5). Its high resonances hang on how the waves leave a wide flare with a hand in it. If the
  bulging waves turn out hard, measured impedances set these resonances.
- **Close resonances.** On the horn's upper notes the model's lips may catch the wrong one, more often than a
  player's. Real players miss, too; how often, nobody seems to have counted.
- **The horn in F with its valves down** is too dear live when it is loud (section 8).

## 13. Questions and answers

Approved by the owner on 2026-12-23.

- **Q1 (a).** You asked whether a "hole that moves" means the holes opening and closing as a player plays different
  notes. It does. Then "yes, as long as it's physics first and accurate".
- **Q2 (a)**, as recommended. When you answered, the form that I had took three quarters of a core for a loud
  trombone and more than one with its slide far out, and it did not know a tube that grows wider. The form of section
  5 was found afterwards, for the horn. It is at least as true to the air and takes a third of a core, or half of one
  with the slide far out.
- **Q3 (a) with your change:** "id like a french horn as the third wind instrument". So the order is clarinet,
  saxophone, French horn, trombone and trumpet, flute and recorder; oboe, bassoon, organ and the pool come after
  milestone 9.

The small points at the end stand as they are. The questions stand here as they were asked, but that Q2 names today's
form.

**Q1. One tube with holes that move?** (a) *Yes: recommended.* One set of modes for each instrument, walls that
remember, openings with pads. Each mode then carries eight numbers more, which touches the way modes are set, and a
clarinet's voice has up to 22 ports that are solved in every step, a saxophone's about 30. The usual computation for
each fingering remains as a check in the tools. (b) Tables, as planned: a fifth to a third of the time, which is
small already. A slur can jump with them too, but there is nothing on the way, every trill, fork and half-hole needs
a table of its own, and what each hole sends into the room has to be made up. (c) Both, and the player chooses.

**Q2. The blare as physics?** (a) *Yes: recommended.* The loud air of section 5 along the whole tube, both ways, in
place of DESIGN.md's two candidates. It needs an exception to the rule that the audio path has no FFT. What is open
there is settled in milestone 9, on the first brass. (b) The study as planned, with this as a third candidate, chosen
by listening and cost. (c) No blare in milestone 9.

**Q3. Which instruments, in which order?** (a) *Clarinet, saxophone, trombone and trumpet, flute and recorder in
milestone 9; oboe, bassoon, organ and the pool after it: recommended.* (b) The same with your favourites first; the
clarinet still opens, since everything else is built on what it teaches. (c) Milestone 9 ends with clarinet and
saxophone, and each further family is a milestone of its own.

*Decided unless you object (minor):* two small steps live and four when rendering, where ADR-0015 expected four to
eight for a beating reed (2.4); four numbers for friction and four for heat; the holes hear each other; breath
smoothed over 1 to 2 ms; the two changes to T17; the speed of sound as the tuning knob.

## 14. What changes in approved texts

| Text | Today | Then |
| --- | --- | --- |
| DESIGN.md, "Bores as modal impedances" | the tool gives the input impedance for each fingering; "Vector fitting ... turns Z_in into as many pole pairs as the fit needs"; "Every fingering is a table with the same mode count, so legato interpolates pole and residue pairs" | one body of modes with every opening shut, the mass that the left-out modes leave between its ports, walls with memory; each hole an opening with a pad that moves, the bell one without; the computation of each fingering (transfer matrices) is the check. `tools/impedance` makes this body and the check; vector fitting goes |
| DESIGN.md, exciters | "one-DOF reed ..."; "outward-striking mass-spring valve" | add: the air that reed and lips push; the beam reed; two masses for the lips and their contact; the tongue as a wall that moves; the hiss of the breath in every wind; the throat as a small room |
| DESIGN.md, "Brass at ff" | two candidates, pick by listening and cost | loud air along the whole tube (question 2) |
| DESIGN.md, "Breath and control" | "Vibrato is pressure modulation"; "The MIDI note selects the fingering table" | vibrato goes to breath, lip or both; the note chooses a fingering, the fingers move the pads; breath is smoothed over 1 to 2 ms (its own time, as ADR-0014 gives each parameter one) |
| DESIGN.md, "No lookahead anywhere in the audio path, and no FFT except in the one-way microphone stage" (as ADR-0007 has it) | | add: "and in the transforms within a sample by which a loud brass tube works out its air (ADR-0019)" |
| DESIGN.md, "Synthesis method" | "a bank of damped second-order modes. No waveguides or finite-difference grids" | stays: the places of a brass tube are points at which the modes' own sum is read, not a grid that moves by itself. Added: a mode may carry relaxations |
| DESIGN.md, boundary ports | names the "bore input" as a node of the fixed modes | the bore's modes are those with every opening shut, so its openings are antinodes and no boundary mode is needed |
| DESIGN.md, levels fitted "together"; ADR-0005, ADR-0015 5, S5, T22 | one resistance and one inertance beside the levels | for many ports they are small tables between the ports; the fit is part of step 1 |
| ADR-0015, rule 6, sections 3, 8, 9 | a wind voice has "three to six ports"; "4 to 8" small steps for a beating reed; 72 to 160 modes for woodwinds, 24 to 48 for brass; "8 to 14 µs" a block; the steepening of brass "is M9's spike" | up to some 30 ports; two small steps live; the shut tube's modes, about 100 for a clarinet, 250 to 470 for brass; 40 to 90 µs for 32 samples, a loud brass voice 210 to 480, for which the audio thread cannot step in (section 8); the steepening as in section 5 |
| ADR-0008, 4.2, 6.3, 6.5, 7 | "Not a line of the program that moves the modes has to change"; a hole's plug shares the ball of its head; the joint is worked out beforehand; resonances "that move from one fingering to the next" | for the winds: a mode carries relaxations; each tone hole has a ball of its own; the openings' table is made anew in every step while a pad moves; no resonance moves, the openings do |
| DESIGN.md, tier A and host automation; ADR-0014, 3.1 | "evaluated at ticks"; "sample-accurate automation is not required" | stay for knobs; breath, tongue and pad messages act at their own sample |
| DESIGN.md, voice pool, and percussion's "use the voice pool ... so nothing is recomputed" | "Retune by scaling a dimensionless mode table" | a table for each note; the pool comes after M9 |
| DESIGN.md, mode discretization | | add: a mode of a tube carries relaxations for the walls' friction and heat; they are passive and take part in the step |
| DESIGN.md, budgets | 8 voices 15% of a core | 8 clarinets some 100% on two threads; a loud trombone 32 to 49%, a loud horn 47 to 72% (estimates); set after step 4 |
| DESIGN.md, M9 row and T17 | transfer-matrix bores and vector fitting, reed, lip and jet exciters, breath control, legato, voice pool, organ, brass spike, BDSM Winds target; T17 passes | the order of section 9, with the French horn; T17 with its two changes and W1 to W14; oboe and bassoon, organ and pool after M9 |
| DESIGN.md, M11 row | "threading ... for the kit and winds" | winds on several threads, one voice to a thread, come in M9 |
| DESIGN.md, risks, "Brass brassiness" | M9 spike with two candidates | loud air along the tube, checked by W10 |

## Appendix A

### A.1 A tube with openings

Let $\phi_n(x)$ be the pressure shapes of the shut tube, scaled so that $\int \frac{S}{\rho c^2}\phi_n^2\,dx = 1$,
and $\omega_n$ their frequencies, $\omega_0 = 0$ for the air that is squeezed as a whole. With the pressure
$p = \sum\phi_nP_n$ and flows $Q_j$ into the tube at the ports $x_j$,

$$\dot P_n = \omega_nU_n - \mathcal H_nP_n + \sum_j\phi_n(x_j)\,Q_j,\qquad \dot U_n = -\omega_nP_n - \mathcal R_nU_n,$$

and the stored energy is $\tfrac12\sum(P_n^2 + U_n^2)$, with $\tfrac12Q^{\mathsf T}\mathbf LQ$ of the lump below and
what the walls' relaxations hold. $\mathcal H_n$ and $\mathcal R_n$ are what heat and friction take (A.2). The
pressure at a port is $p_i = \sum_n\phi_n(x_i)P_n + \sum_jL_{ij}\dot Q_j$ with
$L_{ij} = \sum_{\text{left out}}\phi_n(x_i)\phi_n(x_j)/\omega_n^2$, a positive matrix. In a step of length $2h$ all
means are linear in the ports' mean flows, $\bar p = p_{\text{free}} + \mathbf G\bar Q$. Mass and friction of the
openings are eliminated first, in one small matrix that is made anew only while a pad moves. Then the reed's valve is
solved (R1), the eddies in the slits are corrected, and the valve is solved again: five to six rounds. That order is
the prototype's, and its search for the valve's root has no bounds yet. The engine solves the eddies inside, for each
value that the valve tries between its bounds, as R1 asks. The valve's one unknown is the drop of pressure across it;
reed and lay are solved for each value of that. So the lopsided table that ADR-0008 (4.2) expects of a reed never
arises.

With this step every mode gives way too much far below its pitch, by $h^2/\sin^2(\omega_nh) - 1/\omega_n^2$ times its
shapes at the two ports. That is taken from $\mathbf L$. With two small steps a sample $\mathbf L$ stays positive;
with one it does not, and with nineteen or twenty holes open, or the register hole, the voice then runs away. So two
are the least. The left-out modes in $\mathbf L$ carry what the walls add to their weight at 2 kHz, but not yet what
they lose there. For that the engine keeps a second small table beside $\mathbf L$, of resistances
(`review/2/out/lumploss.txt`).

### A.2 Walls that remember

In a tube of radius $r$ friction adds to the air's mass the share $\varepsilon_v = F/(1-F)$ and heat to its spring
the share $\varepsilon_t = (\gamma-1)F_t$, with $F(\zeta) = 2J_1(\zeta)/\zeta J_0(\zeta)$ at
$\zeta = r\sqrt{-i\omega\rho/\mu}$, and $F_t$ the same with the square root of the Prandtl number in $\zeta$ (Zwikker
and Kosten). Both fall as $1/\sqrt\omega$. A mode takes the mean of $\varepsilon_v$ over where it moves, and of
$\varepsilon_t$ over where it presses. Then

$$i\omega\,\varepsilon(\omega)\approx g_0 + \sum_{k=1}^4g_k\frac{i\omega}{i\omega+s_k} + i\omega m,\qquad g_k, m\ge 0,$$

fitted from 30 Hz to 16 kHz with $s_k$ from $2\pi\cdot60$ to $2\pi\cdot12{,}000$ s⁻¹. Each term is a spring behind a
dashpot (heat) or a weight behind one (friction), so none can give energy. What two modes do to each other through
the walls is left out. It is least if the walls' share at 300 Hz is put into mass and spring before the shapes are
computed: the first resonance then lies within 2 cents. Otherwise it is 2 to 4 cents off, and 7 with the register
hole open (`review/1/out/tube.txt`).

### A.3 A slit

For a pad of radius $1.3\,b$ at the height $y$ above a hole of radius $b$, flow $u$, $\ell = \ln 1.3$:

$$M = \frac{\rho\,\ell}{2\pi y},\qquad R = \frac{6\mu\,\ell}{\pi y^3},\qquad k = \frac{\rho}{2\,(0.7\cdot2\pi b\,y)^2},\qquad p = \frac{d(Mu)}{dt} + Ru + k\,u\lvert u\rvert .$$

The flow keeps its momentum $Mu$ while $M$ changes; what the pad takes from it or gives, $\tfrac12\dot Mu^2$, is
booked as work from outside. Behind the slit stands the ball of ADR-0015 A.3 with the radius $b/(4\cdot0.6133)$. It
has the weight and the loss of a pipe's open end.

### A.4 Loud air

Let $s$ be the share by which the density is raised, $u$ the speed and $S(x)$ the area. Air that keeps its heat moves
by

$$s_t=-\frac1S\bigl(S(1+s)u\bigr)_x,\qquad u_t=-\bigl(h(s)+\tfrac12u^2\bigr)_x,\qquad h=\frac{c^2}{\gamma-1}\bigl((1+s)^{\gamma-1}-1\bigr).$$

With $\rho c^2s=\sum\phi_nP_n$ and $u=\sum\nu_nU_n$, $\nu_n=\phi_n'/\rho\omega_n$, the modes of A.1 get

$$\dot P_n=\omega_n(U_n+F_n)-\dots,\qquad\dot U_n=-\omega_n(P_n+G_n)-\dots,$$

$$G_n=\int\frac{S}{\rho c^2}\,\phi_n\bigl(\rho h+\tfrac12\rho u^2-\rho c^2s\bigr)\,dx,\qquad F_n=\int\rho S\,\nu_n\,s\,u\,dx .$$

These are the derivatives, by $P_n$ and by $U_n$, of one energy beside the modes' own $\tfrac12\sum(P_n^2+U_n^2)$:

$$V=\int S\Bigl(\tfrac12\rho\,s\,u^2+\frac{P_0}{\gamma-1}\bigl((1+s)^\gamma-1-\gamma s\bigr)-\tfrac12\rho c^2s^2\Bigr)dx .$$

The integrals are sums over the places, a cosine transform for $s$ and one for $G$, a sine transform for $u$ and one
for $F$.

*The step.* Modes, walls and ends go in two small steps a sample of length $T$. Between them every mode gets one
kick, $\Delta P_n=2\sin(\tfrac12\omega_nT)F_n$ and $\Delta U_n=-2\sin(\tfrac12\omega_nT)G_n$, with $F$ and $G$ worked
out half a kick ahead (the last kick, turned by a sample). Between two small steps the engine's modes stand lower
than the real ones, by $\cos(\tfrac14\omega_nT)$ (ADR-0005). So the sums over the modes, and the way back, are
divided by it. With that a kick drives a mode at its own pitch too strongly, by $H=\sin x/(x\cos^2\tfrac x2)$ with
$x=\tfrac12\omega_nT$, a tenth at 16 kHz. The factor $H^{-1/2}$ on each of the two ways takes that back. From 14 to
16 kHz the kicks fade out. A loss above 8 kHz, which opens with the cube of the loudest pressure in the tube, takes
what a steep front hands on upwards.

*The books.* The program keeps $V$ as a number of its own and pays each kick out of it, and what the walls take from
$V$. In the middle of each kick that number is set to what the places say. The difference goes to all modes, or comes
from them, by one factor, at most $2\cdot10^{-4}$ away from one. In a closed tube without losses it would hardly be
needed before a shock: a standing wave of 3 kPa is off by a hundred-thousandth after 20 ms. Beyond the shock the end
of the band swallows energy, 2% in those 20 ms at 10 kPa (`blare_closed.txt`).

*The ends.* A flow at an end brings a mass $q$ a second, over $\rho$. The modes put the effort
$e=\sum_{n\ge0}\phi_n(P_n+G_n)$ against it, with the lump's share. That is $\rho h+\tfrac12\rho u^2$ of the air
there. (The mode of pitch zero never gets a kick, but its $G_0$ belongs to this sum. The $G_n$ are those of the last
kick, a quarter or three quarters of a sample old.) So lips and bell feel the pressure that belongs to
$e-\tfrac12\rho u^2$, and they move the volume $q/(1+s)$.

*A tube that grows wider.* $\sqrt S\,\phi_n$ is nearly one cosine and $\sqrt S\,\nu_n$ nearly one sine, the more so
the higher the mode. So a narrow band of numbers before and behind each transform does for the horn what one number a
mode does for a plain tube.
