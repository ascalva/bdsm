# ADR-0018: The drum kit

- Status: proposed (2026-12-23). For milestone 7. Nothing here is built.
- Decides: what the kit is made of and how each part is computed; what a live kit may leave out; what is built first,
  and how it is tested.
- Needs your approval because it changes what milestones 7 and 8 contain (question 1), and because a live kit leaves
  something out (question 2).
- Builds on ADR-0015, the rules that drums and winds share: new kinds of contact, sound that takes its time, hundreds
  of contacts, small steps, how accuracy is judged. Places that hang on one of its answers are marked (R1) to (R7),
  after its rules. Also on ADR-0008 (the air in and around a drum), ADR-0017 (computing in blocks), ADR-0006 and
  ADR-0009 (what stretches when it is loud), ADR-0007 (microphones), ADR-0013 and ADR-0014 (tuning, knobs).
- Evidence: `artifacts/adr0018/`, not in the repository, with an `INDEX.md`; files named here lie in its `out/`. "The
  survey" is the drum research of 13 December (`artifacts/research/drums/`), which has the literature.
- Numbers: 48 kHz, M2 Pro. What a head's modes, the live snare wires and the live hi-hat cost is measured with
  prototypes on one core of a busy Mac, which ran at some 3 GHz; a quiet one runs up to a sixth faster. The sums for
  the kit are estimates.

## 1. In one page

A drum kit is ten skins, a few bronze plates, twenty steel wires and the air between them. Each drum and each cymbal
is an instrument of its own. They hear each other through the air, a little late. So the kit is not one big model
like the piano. It is eight smaller ones side by side.

A skin or a plate can swing in thousands of ways at once, its *modes*. Each has its own tone and dies in its own
time, and their sum is what one sees and hears. The program keeps every mode by its place and its speed. The *table*
of a head says how fast each of its modes swings, how fast it dies, and how strongly it moves at a given place.

| Part | How it is computed | What it gives |
| --- | --- | --- |
| **Heads**: kick, snare, three toms, two heads each | every mode up to 21.6 kHz, some 84,000 in all; the weight of the air outside is in their tables; the air in the drum is a body of its own | the right overtones, the two heads talking to each other, the sharp start of a stroke |
| **Loud heads** | the tension rises with the swing, in every sample | the pitch that falls after a hard stroke, in the model: by some 30 cents on a snare, 120 to 270 on toms, 90 on the kick |
| **Sticks and beaters** | bodies that bend and bounce, thrown like the piano's hammers | rebound, double touches, the difference between middle and rim |
| **Snare wires** | twenty small strings that touch the lower head in 600 places | buzz, also when another drum is hit |
| **Hi-hat** | two plates that meet along the rim in 130 places; the pedal moves them | tight, sizzling, open, and the foot's "chick" |
| **Crash and ride** | plates with every mode | the ping. The wash that swells after a hard stroke comes with milestone 8 |
| **The kit** | drums push each other through the air after the sound's travel time; microphones stand where you put them | bleed, a snare that answers the kick |

**Does it play live?** Just at the limit, on all eight fast cores of this Mac, and with something left out. Rendered
with everything, a song of four minutes takes half an hour to forty minutes.

The table counts in µs of one core for each sample. A sample lasts 20.8 µs. 17.2 of them are safe, because some
buffers take longer than others.

| µs per sample on one core | Everything | Live |
| --- | --- | --- |
| Ten heads, in a hard groove (95 of 100 samples lie below) | 112 | 15 |
| Snare wires | 670 to 940 | 20 to 23 |
| Hi-hat, closed | 135 | 11 to 14 |
| Crash, ride, the air, eight microphones | 80 | 21 |
| **Together** (`budget_kit.txt`) | **990 to 1,260** | **68 to 73** |

Most of this can be shared out among the cores. Two pieces cannot: what the wires do to each other in a sample, and
what the hi-hat's plates do at their rim. Each is one chain of small sums that wait for each other. In the dearest
moments the hi-hat's chain takes 16 of the 17.2 µs. The wires' takes 13, and with what has to be ready before it the
snare needs up to 17.5. So the live kit just reaches the limit. A step that brings the snare below it is ready
(question 2).

**What I ask you** (section 12 has the choices):

1. *Cymbals without a stand-in.* DESIGN.md builds a simple stand-in for the cymbals first, with noise added when they
   are hit hard, and lets the real thing compete against it. May we skip the stand-in and the noise? In milestone 7
   the cymbals then ring as plates do, right at low strength and too clean in a crash, until milestone 8 brings the
   true swell by ADR-0009's method. (That ADR still had the swell compared with the stand-in by ear. That would go,
   too.) That method makes the swell today, but too late: it peaks after 186 ms, and a real crash after 10 to 100.
   **Yes**, I recommend.
2. *What the live kit leaves out.* Offline nothing. Live I recommend these four: **modes that have died away sleep;
   on a loud head the modes above 5 kHz follow the tension but do not add to it; ten snare wires of double weight
   stand for twenty, with 15 places on each instead of 30 and one step a sample instead of two, and they feel the
   head only up to 15 kHz; the hi-hat's plates touch in 65 places instead of 130, with two small steps a sample
   instead of eight.** In the model, on the mean of twelve strokes from medium to hard, no octave of the first 60 to
   80 ms moves by more than 1.5 dB (2.6 at one of the strengths), but for the highest of a closed hi-hat, whose push
   is 3.4 dB too loud. After that the snare's buzz dies a little too slowly, up to 4 dB too loud in the push,
   although each touch of its fewer wires takes ten times the loss (section 9).
3. *Where the unknown numbers come from.* Nobody has published how fast drumheads lose their sound above 1 kHz, how
   stiff the double heads of toms are, or how tightly kits are tuned. What the live kit costs hangs on the first of
   these. May milestone 7 take them from recordings that are free to use, which I would name to you one by one before
   anything is downloaded? Or have you got a kit that we could record in an afternoon? You can answer this one later.

## 2. Heads

### 2.1 Every mode

A head's modes stand close together: a 14-inch snare batter has 5,800 below 21.6 kHz, a 22-inch kick 16,700.
DESIGN.md planned 100 to 250. They would end at 1 to 3 kHz, and the stick itself would feel it: on a head with 250
modes a stroke is 4 to 14% shorter, and it starts as a train of short, hard blows (survey). Snare wires that know
only the 258 modes of the head below 5 kHz shake it 5 dB too weakly between 4 and 8 kHz, and hardly at all above. So
a head has them all (ADR-0015, question 4).

Most of them live briefly. In a hard groove of four bars, with every stroke at full force, 5,700 of the 84,000 modes
are awake on average (`groove.txt`). *Awake* means: the mode's group of 64 neighbours still holds more than a hundred
billionth (−110 dB) of what the loudest stroke gives its drum. The rest sleeps and costs nothing. A group wakes when
something pushes it by as much again: a stick at once, the air or the wires when their push has added up to that. How
many are awake hangs on how fast high modes die, and that is an assumption so far (question 3).

### 2.2 The air outside

A moving skin drags air along. That lowers its main modes by 150 to 850 cents, each by another amount. So the air
makes the sound of the note, and tuning cannot replace it: a timpani owes its clear pitch to it. ADR-0008 settles how
it enters.

- *Outside.* The weight of the outer air is folded into the head's table, once for all pitches. When the head is
  tuned, or when a stroke stretches it, its modes keep their shapes and move by one factor, but for the skin's own
  little stiffness.
- *What the head breathes out as a lump* is not in the table. It is the ball of air of ADR-0015, section 4, which
  takes the head's loss and which the neighbours hear (R3). The table gives up exactly that part.
- *Inside* the air is a body of its own (2.3).

### 2.3 Two heads and the air between them

The two heads of a drum feel each other through the enclosed air in three ways. As a spring, when both move apart:
that splits the lowest mode into a pair, 120 and 228 Hz on a 12-inch tom. As a mass, when the air sloshes from side
to side: that splits the next one. And as a small room with resonances of its own from 360 Hz up on a kick and 660 on
a small tom, in the middle of the heads' range (survey). An air that is only a spring is not enough: a timpani's low
modes then lie between 184 cents flat and 455 sharp once its main tone, the mode (1,1), is in tune.

So the air in a drum is a bank of modes of its own, 20 to 130 of them up to 2 kHz, with ADR-0008's *air joint* to
each head: what the skin moves flows into the air, and the air's pressure pushes the skin. The air's higher modes
stay as weight at the joint, on each head and between the two. Nothing of the inner air is in the heads' tables. The
two heads stay free: one glides while the other rests, and each has its own tuning. A head and the air meet pattern
by pattern: a pattern with three nodal lines across the head meets only the air's patterns with three. Of the 11,400
modes of the 12-inch tom's two heads 840 touch the air at all.

The hole in a kick's front head is a plug of air (ADR-0008, 6.3) with the narrow opening of (R1) when it is loud. It
breathes through the ball of its head. A cushion in the kick, a ring or a strip of gel on a head is a patch that
rests on it for good; its spring and its loss go into the head's modes when the plan is made.

### 2.4 A head that is hit hard

A head that swings far is stretched, its tension rises, and so does its pitch: that is the falling "doong" of a tom.
It is the same law as in the piano's strings: one number per head and sample, the stretch, from all modes together
(ADR-0006, section 8). The step keeps the energy exactly, and it asks the modes once a sample. In the model a hard
stroke, 6 m/s with the stick and 3 with the kick's beater, raises the lowest tone by 31 cents on the snare, by 117,
210 and 273 on the three toms and by 89 on the kick (`review/2/t5_full.txt`).

*How much* tension a stretch makes: ADR-0006 leaves that number to this milestone. If the skin's stretch spread
evenly it would be $c=Eh/2(1-\nu)A$, with the skin's stiffness $E$ and $\nu$, its thickness $h$ and its area $A$. It
does not quite. I take 1.18 times that, which is right for the lowest mode, the one whose glide one hears.

In truth the tension is highest where the head is bent most, and that moves energy up to high modes in a hard stroke.
ADR-0009 has the method for it, a few shapes in the skin's own plane. It comes with milestone 8, for heads and
cymbals together. Until then loud heads have the glide and lack that brightening.

### 2.5 How a head is computed

| State of the head | How | ns per mode and sample |
| --- | --- | --- |
| it is quiet, and nothing touches it | 16 samples ahead (ADR-0017) | 0.38 |
| it is quiet, and a stick is on it | the same; the stick is solved against a short sum, as ADR-0017 does with struck keys | 0.38 (not timed) |
| loud, every mode adds to the tension | sample by sample, as ADR-0006 steps a loud string | 2.2 to 2.6 |
| loud, above 5 kHz the modes only follow (live) | the modes below 5 kHz make the tension of 16 samples; then the others take these 16 samples one after the other, by themselves | 0.74 |
| the same while a stick is on it | sample by sample, because the stick's force hangs on all of them | 1.14 |
| the modes that meet the air in the drum or the ball in front, 250 to 760 a head and 1,400 on the kick | sample by sample at all times | 1.0 to 1.4 |
| each microphone besides | the same pass, two numbers for each mode (ADR-0007) | 0.1 |

(`heads.txt`; ADR-0006, section 9.) Head, stick and enclosed air are one system while they touch (R1; ADR-0016,
section 6). A loud head with a stick on it, for 5 to 16 ms, is the dearest of all: a kick's batter needs 18 µs a
sample then. Its sums split well, so two threads share it for that time.

## 3. Sticks, beaters, hands

A stick is not a lump. It bends, at about 400 Hz, 1, 1.7 and 2.8 kHz, and at the rim its lowest bending is 6 dB
stronger than in the middle (survey, after Wagner 2006). So a stick is a small body with ten to twenty modes. It is
thrown at the head with the speed that the note's velocity asks for, touches through the law of its wooden or nylon
tip, bounces, and is caught by a hand, a spring with a loss at the grip. A hand that grips harder shortens the touch
and makes the sound thinner. Rebounds, double touches at full force and the buzz of a pressed roll follow from that
and need no rule of their own.

- *The tip.* What touches is a patch that grows with the force, 1 to 6 mm in radius. A head reads it as a filter for
  short waves. The patch takes the radius of the mean force; a growing one is a check for milestone 7 (D5).
- *Two hands.* Each drum has a left and a right stick. A note takes the one that is free. So fast rolls never pull a
  stick out of a touch.
- *The kick's beater* is a felt or plastic head on an arm with a spring. It can stay on the skin after the stroke,
  the "buried" beater. Where the arm's own swing matters, it is one more small body.
- *Rimshot and cross-stick.* The shaft of the stick meets the steel hoop. That is short, 10 to 15 samples, and takes
  small steps (R6). The hoop is a ring with a few dozen modes of its own. The shell comes with milestone 10; its
  places on the rim are planned for now, so that it fits in later.
- *Hands* are soft, damped contacts. *Brushes* wait for a study: a hundred wires that scrape (R1, R2), of which
  nobody has published a measurement.

## 4. Snare wires

Twenty coiled wires lie across the lower head, each pulled with about ten newtons. A strand is a small string. It
lifts off when the head falls away faster than it can follow, and comes back. So the wires rattle, and no two strokes
sound the same. The strainer's screw is the strands' tension, the throw-off a gap.

**Offline** each strand has 30 places where it can touch, 600 in all, the head has every mode, and a sample has two
small steps (R6). The contacts are solved group by group (R5). In the first 60 ms four small steps instead of two
move no octave by more than 0.8 dB. Twice as many places move none by more than 0.8 below 8 kHz; above, the wires
then are 1.3 dB louder at a point of the head and some 3 in the push (`tails_snare.txt`, `review/3/t11_places2.txt`).
Against four small steps the wires still ring 2 to 3 dB too loud between 1 and 4 kHz after 60 ms. One step a sample
is not enough: above 8 kHz the wires are then 1 to 5 dB too loud, in every window of the first 150 ms
(`live_forms_snare.txt`).

The dear part is not the wires but the way to them: the motion of 4,900 modes at 600 places, and back. A quarter of
it is enough. The wires lie symmetrically about two axes of the head, so modes that are even or odd about each axis
are added up apart (A.2). The result is the same to the last digits, as long as the head is as even as the wires. On
a head whose lugs are tuned unevenly the patterns no longer lie along the wires. The program then turns them back
first, for two more products a mode. This is the form for rendering, 670 to 940 µs a sample.

**Live** it must be a thirtieth of that: fewer strands, fewer places, one step a sample, and wires that feel the head
only up to a certain pitch. Half as many strands with half as many places touch the head a quarter as often, each
time harder, and then they rattle on too long; the single step adds 3 to 4 dB to that above 8 kHz. So the live
contacts get ten times the loss of the full ones. (How much real wires lose in a touch I found measured nowhere. The
full form's value is a guess, too; milestone 7 has to hold it against a real snare.) Twelve strokes at three
strengths, against the full form (level of each octave over the first 60 ms in dB, uncertain by up to 0.9 at a point
and 1.1 in the push; *pushed* is the air that the whole head moves):

| Wires, places on each, head felt up to | µs | At a point of the head: below 1 kHz | 1-4 | 4-8 | 8-16 | Pushed: below 1 kHz | 1-4 | 4-8 | 8-16 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 20, 30, all: the full form, but one step a sample | | +0.2 | −0.3 | −0.4 | +1.0 | −0.3 | −0.2 | 0.0 | +1.1 |
| 20, 15, 15 kHz | some 55 | +0.6 | +0.2 | −1.2 | −0.9 | +0.6 | −0.4 | −2.2 | −0.5 |
| **10 of double weight, 15, 15 kHz** | **20-23** | +0.4 | +1.3 | +0.6 | +0.5 | +0.4 | +1.5 | −0.8 | +0.6 |
| the same without the greater loss | | +0.4 | +1.6 | +1.7 | +2.9 | +0.5 | +1.8 | −0.3 | +2.4 |
| 10 of double weight, 15, 10 kHz | 17-20 | +0.4 | +0.7 | 0.0 | −2.5 | +0.4 | +1.1 | −1.7 | −0.9 |
| 7 of nearly triple weight, 15, 15 kHz | | +0.3 | +2.2 | +1.2 | +0.8 | +0.4 | +2.3 | 0.0 | +2.3 |

(`live_forms_snare.txt`, `wires.txt`; of two octaves in one column the larger figure.) I recommend the third row. The
fifth does not help: it saves work that can be shared and makes the chain longer. The sixth, with fifteen times the
loss, is the next step if the kit comes late (question 2). Ten places on a strand are too few: after 60 ms they
rattle on 9 to 13 dB too loud above 4 kHz.

*How the sound dies.* The same strokes in four windows, 1-4, 4-8 and 8-16 kHz one after the other, in the push:

| | 0-30 ms | 30-60 | 60-100 | 100-147 |
| --- | --- | --- | --- | --- |
| the full form falls by [dB] | 0 | −20, −15, −12 | −32, −32, −33 | −37, −42, −48 |
| the live form against it | 0, −1, 0 | +3, +2, +2 | +1, +2, +4 | 0, 0, 0 |
| without the greater loss | 0, −1, +2 | +5, +5, +7 | +3, +7, +13 | +1, +5, +9 |

The greater loss takes away most of what was wrong, and twenty times instead of ten would change little. What stays:
after the first 30 ms the live wires are up to 4 dB too loud in the push, and up to 6 at a point of the head, while
the sound itself falls by 10 to 48. The full form itself is no surer there: with twice the places, or four small
steps, it moves by up to 3 dB until 100 ms and up to 5 later (four strokes, `tails_snare.txt`).

The live contacts are simpler, too. Within one sample a push at one of these 150 places hardly reaches the others.
None of them moves by more than 3% of what the pushed place does, and all together make a tenth. So no groups are
needed: each place looks for its own force, all changes go round together, and after some seven turns every contact
fits to a ten-millionth of its force. The dear moments come after every stroke, hard or soft, 30 to 70 ms later, when
the wires settle back on the skin and most places are shut while the rest still chatters. Then the contacts take 11
µs, and with the sums between them and the air in the drum 13: a chain that no second thread can shorten. Four
threads share the rest of the drum, as the threads of the live board do (ADR-0012). That makes up to 17.5 µs a sample
in the dearest 256 samples in a row (estimate, `budget_kit.txt`).

## 5. Hi-hat

Two plates, the upper one upside down. They meet along the rim in 130 places, and the contacts are solved like the
snare's (R5), with eight small steps per sample, because metal on metal is short (R6). The pedal is a wall that moves
(R1): its height sets the gap or presses the plates together, and its speed makes the "chick". The upper plate hangs
on its clutch, the lower one lies on felt. The air between the plates is an enclosed air like a drum's, with a leak
along the rim. It gives the closed hat part of its dryness; how much is not known (D9).

The rim is a circle, and that saves most of the work. A place on it hears a mode through one number and through how
many nodal lines the mode has. So the 1,150 modes of a plate are first added up into the 127 patterns that a rim can
have, and only those go to the places: 18,000 products instead of 150,000 (A.2).

**Live** it does with half the places and two small steps instead of eight. 65 places can tell only 65 patterns
apart, so the sums shrink as well, and all places are solved at once, as with the live wires. Leaving out high modes
would save next to nothing. One thing has to be made up for. A touch of metal on metal lasts hardly longer than such
a small step, so part of it falls between two steps, and part of its loss with it. A half-open hat would then be 3 to
9 dB too loud after 60 ms (`tails_hat.txt`). So the live contacts get twice the loss. Twelve strokes of 60 to 170 N
against the full form, as in section 4 (six for the open hat; uncertain by up to 0.8 dB at a point and 1.8 in the
push):

| Places, small steps | The hat is | µs, dearest | At a point of the plate: below 4 kHz | 4-8 | 8-16 | Pushed: below 4 kHz | 4-8 | 8-16 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| **65, 2** | closed | 11-14 (18) | −0.2 | +0.5 | +1.5 | −1.0 | +1.3 | +3.4 |
| | half open | 10-13 (16) | −0.4 | +0.2 | 0.0 | −0.5 | +1.4 | −0.2 |
| | open | 5 (6) | +0.2 | −0.1 | −0.8 | +0.5 | +0.7 | +1.3 |
| 90, 2 (µs counted) | closed | 20-25 (32) | +0.1 | −0.4 | +0.5 | −0.5 | +0.1 | +1.8 |
| | half open | | −0.1 | −0.2 | −0.3 | −0.3 | −0.3 | −0.1 |

(`live_forms_hat.txt`, `hat.txt`.) And it dies as the full form does. In each of four windows of the first 150 ms the
half-open and the open hat are within 2.1 dB in every band, the closed one within 2.8 (the last of them uncertain by
up to 3.5). Only the start of a closed stroke is farther off: its first 30 ms push 4 dB too much air above 8 kHz.
With 90 places that would be 2.4 dB, but at their dearest they need more time than one thread has. Four small steps
instead of two hardly help, and with 33 places a closed hat pushes up to 29 dB too much (`hats.txt`). The full form
itself moves by up to 1.8 dB in such windows when one gives it twice the places or twice the small steps.

## 6. Crash and ride

A cymbal is a plate with a bell, a bow and an edge, held loosely in the middle. Its modes come from the Python tools,
every one below 21.6 kHz, live too: about 1,500 for the crash and 1,900 for the ride (counted as flat discs). In
milestone 7 the tools compute a shape that I design, with bell and bow; measured cymbals come with milestone 10. A
stick on it is short, 14 to 76 samples, and takes up to eight small steps while it lasts (R6). A hand that chokes it
is a soft contact with friction (R1).

At low strength that is a cymbal. Hit hard, a real one is bent by more than its own thickness, and then its modes
feed each other: the sound swells and grows brighter for a tenth of a second, the "wash". ADR-0009 (section 8) has
made that swell with the method of its strings, on a flat disc, with the energy kept. It is not right yet: it peaks
after 186 ms or more, where real ones take 10 to 100, so it would fail DESIGN.md's test T16 as it stands. And it
costs far more than everything else here. Both are milestone 8's work, as DESIGN.md plans: the time of the swell on a
shape with bell and bow, and how far up it can go live.

Until then a crash rings too clean. DESIGN.md bridges that time with a stand-in: noise that is added in proportion to
the energy. I recommend not to build it (question 1). It would be tuned by ear to sound like something it is not,
thrown away a milestone later, and every test against it would ask which of two sounds is nicer, not which is right.
Milestone 8 is judged against its own full computation offline, and against T16.

## 7. The kit

**The air between the drums** is ADR-0015's section 4 (R3): one ball of air in front of each head, that takes the
head's loss and gives it to the others after the time sound needs. A drum therefore never waits for another within a
block of some 28 samples, and each can be computed by its own thread. Cymbals and the hi-hat breathe through balls of
their own. They hang close over the drums, and the way down is only 10 to 22 samples, so with them a block has 8 to
16 samples. The floor is a mirror: every ball has an image below it. A control from 0 to 1 sets how much the drums
hear of each other.

**Microphones** stand where you put them (ADR-0007): close above and below, inside the kick, two overheads, one in
the room. A microphone hears each mode of a head with two weights, one for its speed and one for its acceleration,
and a delay. Close to the skin the high modes count that do not travel, so the weights come from the near field. Not
all modes are needed: with 1,300 of the 2,900 that a stroke drives on a snare, what is left out is 40 dB softer in
every octave at a close microphone, and 800 are enough at an overhead (`heard.txt`).

**Threads.** Each drum is one piece of work for a block, with three exceptions. The snare's wires and the hi-hat are
each a chain on a thread of its own; other threads run their modes four samples ahead (sections 4 and 5). And a
kick's or floor tom's batter is shared by two threads while a stick is on it. The rest goes to whoever is free, the
heavy pieces first. The bits do not depend on who does what.

## 8. How it is played

- **Notes** follow the General MIDI map: which drum, which stick, which place. Velocity is the stick's speed, on
  DESIGN.md's exponential curve. A pad that sends where it was hit (CC16 or MPE slide) moves the place between middle
  and rim.
- **The pedal of the hi-hat** is CC4, read as a height. A pedal sends a new value every few milliseconds. The plates
  must meet at the foot's speed, not at the speed of a jump, so the height goes in a straight line from one value to
  the next, over the time between them, and the pedal has a weight.
- **Every drum is there all the time.** A new stroke meets a head that still rings. Nothing is cut off, no voices are
  counted.
- **Choke:** aftertouch puts a hand on the cymbal. Note-off does so only if one asks for it, because many pads send
  it right after every stroke.
- **Tuning** is per head: a target pitch for the drum's main mode (ADR-0013), a second one for the lower head, the
  evenness of the lugs. An uneven head splits each pair of modes by some cents: the slow beating of a real tom.

## 9. What a live kit leaves out

Everything here is off when you render. A live take renders with the same strokes.

| Left out live | Saves | What it changes in the model |
| --- | --- | --- |
| **Modes that have died away**, in groups of 64, below −110 dB of the drum's loudest stroke | 112 → 24 µs for the ten heads in a hard groove | nothing that can be heard. (At −90 dB it would be 19 µs.) How much it saves hangs on losses that nobody has measured (question 3) |
| **On loud heads the modes above 5 kHz follow** the tension that the lower ones make | 24 → 15 µs | the first mode of a tom hit at 6 m/s is off by 3.5 cents at most, in a glide of some 200; on a snare by less than 1. Octaves within 0.3 dB. (Above 3 kHz: 8.5 cents and 0.8 dB.) The followers also gain a little energy from a tension that is not theirs, 2% of what the stroke leaves in the head. It is counted, but the balance of a loud live head no longer closes by itself |
| **Snare wires:** ten of double weight for twenty, 15 places on each instead of 30, one step a sample instead of two, ten times the loss in the contacts; they feel the head up to 15 kHz | 670 to 940 → 20 to 23 µs | within 1.5 dB in every octave of the first 60 ms (mean of twelve strokes; 2.6 at one of three strengths), at a point of the head and in the push. After that up to 4 dB too loud in the push and 6 at a point, while the sound falls by 10 to 48. With all twenty wires, for some 55 µs, within 2.2 dB at first and 3.2 until 100 ms |
| **Hi-hat:** 65 places instead of 130, two small steps instead of eight, twice the loss in the contacts | 135 → 11 to 14 µs | within 1.5 dB in every octave of the first 80 ms, at a point of the plate and in the push. Only a closed hat pushes 3.4 dB too much air above 8 kHz, most of it in the first 30 ms |

(`groove.txt`, `stretch_split.txt`, `live_forms_snare.txt`, `live_forms_hat.txt`, `budget_kit.txt`.) Each is compared
with the full form by itself, at a point of the skin or the plate and in the push. They have not been tried all
together, nor at a microphone.

*It just reaches the limit.* A block is ready when its slowest piece is. Of the 20.8 µs of a sample 17.2 are safe
(ADR-0012). In the dearest 256 samples in a row the snare needs up to 17.5 on four threads and the closed hat 12 to
18 on one, or 10 to 16 if another thread takes its modes. The kick needs 18 on one or 9 on two, while its beater is
on the skin. Toms, cymbals and microphones, some 30 µs, go into the gaps that the snare's helpers have. The dear
moments last for thousands of samples, so larger buffers do not help much. All this was measured on a busy Mac; a
quiet one has up to a sixth more. The numbers of places are settings; milestone 7 measures them on the finished kit
before they are chosen.

*Live the contacts are also solved less finely*, to a ten-millionth of their force instead of a billionth. That saves
each chain some 2 µs. A step then leaves at most $3\cdot10^{-10}$ of the energy unaccounted for, which DESIGN.md's
test T3 allows ($10^{-9}$; `live_balance.txt`). In the snare's twelve strokes even a millionth moves no octave by
more than 0.1 dB (`live_snare_more.txt`).

*Rendering.* A song of four minutes takes three and a half hours of one core. The hi-hat is one piece of work, 26
minutes if it is hit all the time. The wires take half an hour on five threads, and everything else fits beside them.
So with eight cores it is half an hour, or forty minutes with the waits of threads for each other.

*What is not left out:* the air, the enclosed air, the glide, the real sticks, the microphones' places. They cost
little and are heard in every stroke.

## 10. Order of work

1. **Tables of heads with air**, in the Python tools, tried on a **timpani**. It is the one drum with published
   frequencies and decays, and its air matters most.
2. **One tom**, 12 by 8 inches, with everything that heads need: two heads, the enclosed air, the stick, the glide,
   sleep, microphones. First listening.
3. **The kick:** beater, hole, cushion, 33,600 modes, two threads while the beater is on the skin.
4. **The snare:** the wires, group by group; then their live form.
5. **Hi-hat, crash, ride:** plates, small steps, the pedal, hoops and rimshots.
6. **The kit:** air between the drums, floor, microphones, the MIDI map, threads by drum, PM Kit.

Milestone 8 follows with the swell of cymbals and the brightening of hard-hit heads. Brushes come after a study.

## 11. Tests

DESIGN.md's T13 (heads), T14 (snare), T15 (hi-hat) and T16 (cymbals, milestone 8) stay. Besides:

| Test | Passes when |
| --- | --- |
| D1 Air, on the timpani | the ratios of modes (2,1), (3,1), (4,1) to (1,1) within 30 cents of the published ones, the decay by radiation within 25% of the published computation |
| D2 The drum against the coupled solution | as ADR-0008's test 7: heads and enclosed air within 5 cents below 600 Hz; tables, tuned three semitones up and down, within 15 cents of tables made there |
| D3 Two heads | the lowest mode is a pair, 0.5 cents and 5% of the loss from an offline solution; with one head damped only one is left |
| D4 Glide | the struck mode's pitch over the first 150 ms within 2 cents of an offline run at 192 kHz; the energy balance as T3 |
| D5 Stick | contact of 3 to 8 ms in the middle, shorter towards the rim and at higher speed; the force after its first quarter of a millisecond within 5% of a run at 192 kHz with a growing patch; how far off its onset is, where a patch of fixed size is too hard, is measured first |
| D6 Sleep | a render with sleeping modes against one without: the difference 90 dB below the stroke, at every microphone |
| D7 Followers | first mode within 5 cents, octaves within 1 dB, on every head at the hardest stroke; what the followers gain is booked, and stays below 5% of what the stroke leaves in the head |
| D8 Snare | forty strokes at three strengths, one of them a ghost note. The offline form against twice the places, and against four small steps: octaves of the first 60 ms within 1 dB on the mean below 8 kHz (R7), above within 2 at a point of the head and 4 in the push; until 150 ms, in windows of 30 to 50 ms, within 5. The live form against the offline one: the octaves of the first 60 ms within 2 dB on the mean, in the windows within 5 dB in the push and 7 at a point |
| D9 Hi-hat | as D8, closed, half open and open, the live form's octaves of the first 80 ms within 2 dB, but 4 for a closed hat's push above 8 kHz; in the windows within 3 dB, and 5 there; closed T60 under 150 ms (T15), measured against a real one |
| D10 The kit's air | the plan's check of ADR-0015 passes for every kit layout that the user interface allows; two toms that push against each other die away |
| D11 Same bits | 1 to 8 threads, buffers of 1 to 1,024 samples |
| D12 Live | a groove of four bars at full force, and one of ghost notes, on a quiet Mac without a late buffer: at 256 samples, and at 128 if the chains of sections 4 and 5 allow it |

## 12. Questions

**Q1. Cymbals without a stand-in?** (a) *Yes: recommended.* Milestone 7 has cymbals that ring as linear plates,
milestone 8 the swell, once it comes at the right time (section 6). Neither the stand-in nor DESIGN.md's bank of
random high modes is built, and the comparison by ear that ADR-0009 (question 5) kept falls away. If milestone 8
fails, you decide anew. (b) As DESIGN.md has it: stand-in first, and milestone 8 must beat it in a blind test. (c)
Milestone 8's core before the hi-hat and the cymbals, so that no kit ever plays without the swell; the kit is then
finished later.

**Q2. What may the live kit leave out?** (a) *The four reductions of section 9: recommended*, their sizes to be
settled by milestone 7's measurements and your ears. If the finished kit still comes late, the next step is ready:
seven wires of nearly triple weight instead of ten. That cuts the wires' chain to some 60% (estimate). The first 60
ms stay within 2.3 dB; after that the buzz is up to 6 dB too loud in the push and 8 at a point of the head. (b) Only
the sleeping modes, which nobody hears. Then kick, toms, crash and ride play live. The snare does not: its wires'
contacts alone would take 12 to 25 times the time there is. Nor does a closed hi-hat. (c) No live kit in milestone 7;
it renders.

**Q3. Where do the unknown numbers come from?** They are three: how fast heads lose their sound above 1 kHz, how
stiff double heads are, how tightly kits are tuned. (a) *Free recordings, each named to you first: recommended.* (b)
A kit of your own or a friend's, one afternoon, one microphone and a list of strokes that I write: better than (a),
because the head, its tuning and the microphone's place are then known. (c) By ear alone.

*Decided unless you object (minor):* groups of 64 modes and −110 dB; live contacts solved to a ten-millionth of their
force; a head counts as loud while its pitch is off by more than 0.2 cents; 1.18 times the even stretch; two sticks
per drum; the default kit (22, 14, 10, 12, 16 inches, 14-inch hi-hat, 16-inch crash, 20-inch ride, single heads below
and double ones on toms); shells and measured cymbals in milestone 10, with their places on the rim planned now; the
order of section 10.

## 13. What changes in approved texts

| Text | Today | Then |
| --- | --- | --- |
| DESIGN.md, cymbals | "High-frequency wash: a stochastic mode bank ..."; "Fallback, built first and shippable: linear modes plus energy-dependent damping and frequency drift, plus noise ..." | both go (question 1). In their place: milestone 7 has the linear plate, milestone 8 the swell |
| DESIGN.md, cymbals | "Linear part: every mode to 0.45 fs ...; live as many as fit, which M8 decides" | every mode, live too, from milestone 7 on |
| DESIGN.md, cymbals (as ADR-0009 has it) | "Nonlinear core (spike M8): the core of ADR-0009 with von Karman's coupling among the lowest N_w = 32-48 transverse modes and N_phi = 16-24 in-plane stress modes" | the same core over as many modes as fit, judged against its full form offline |
| DESIGN.md, heads | "Every mode to 0.45 fs per head; offline where that does not fit" | live too; but groups of 64 modes sleep, and on a loud head those above 5 kHz follow (2.5, section 9) |
| DESIGN.md, snare wires | "at 20 points each and more; how many a live kit takes is M7's choice" | 30 points each and two small steps a sample; a live kit starts with the form of section 4, and M7 settles it |
| DESIGN.md, hi-hat | "about 130; how many a live kit takes is M7's choice" | 130 and eight small steps; a live kit starts with the form of section 5, and M7 settles it |
| DESIGN.md, M7 row and tests | "linear cymbal fallback"; "T13, T14, T15 pass" | "linear cymbals"; add: "the kit on several threads"; and D1 to D12 pass |
| DESIGN.md, M8 row | "nonlinear modal core and high-frequency wash, compared blind against the fallback"; "T16 passes, or an ADR keeps the fallback" | "the swell of cymbals and the uneven stretch of heads, by ADR-0009's method"; "T16 passes; the live form is judged against the full one" |
| DESIGN.md, M10 row | "FEM tables for soundboard, shells, cymbals and bars" | milestone 7's tools compute a cymbal that I design; measured cymbals come here |
| DESIGN.md, M11 row | "threading beyond one core cluster and for the kit" | the kit's threads, on two groups of fast cores, come in milestone 7 |
| DESIGN.md, risks, "Cymbal realism in real time" | "M8 spike; shippable fallback built first" | "the linear cymbal plays until the swell fits live" |
| DESIGN.md, global nonlinearities, and T3 (as ADR-0006 has them) | the stretch of a head runs over all its modes, and the energy closes | add: live, on a loud head, it runs over the modes below 5 kHz. The others feel the tension, and what they gain by it is booked as work from outside |
| DESIGN.md, sleep and wake | "A resonator sleeps when its output contribution stays below the equivalent of -110 dBFS for 50 ms and its ports receive no effort" | add: heads and plates sleep in groups of 64 modes, by their energy against the drum's loudest stroke. Their ports always feel the air, so a group wakes when its push has added up to as much |
| DESIGN.md, "Nonlinear contacts", per-sample schedule, Newton | "above some thirty contacts on one body group by group to the same tolerance"; "relative tolerance 1e-9" | add: on the live snare and the live hi-hat all places are one group, solved to $10^{-7}$ of the force; the energy of a step still closes as T3 asks |
| DESIGN.md, exciters | "Later: the stick as a pivoting rigid body with grip" | the stick bends and is held, in milestone 7 |
| DESIGN.md, budgets | "Kit, full: 40%" of a core; "a 128-sample buffer" | the live kit takes eight cores in buffers of 256, of 128 if test D12 allows it; the budget is set after step 6 |
| DESIGN.md, real-time rules | one wake a block for each group of workers, "a second group only with the live board, ADR-0012" | "... and the live kit, ADR-0018". CLAUDE.md's sentence on it changes when the second group is built, as ADR-0012 (B.1) has it |
| ADR-0003, 5.2 to 5.5 | at most one core cluster | two for the kit, as ADR-0012 and ADR-0017 ask for the piano |
| ADR-0006, 8 | "Milestone 7 has to choose $c$ accordingly" | 1.18 times the even stretch (2.4) |
| ADR-0009, 8 and question 5 | the spike of milestone 8 "is compared by ear with the simple cymbal, and T16 decides" | T16 decides; the comparison goes (question 1) |
| ADR-0009, 7 and 11 | "Milestone 7 may start with ADR-0006's one number and go to a few shapes if the glide of hard hits asks for it" | milestone 7 stays with the one number; the shapes come with milestone 8, for heads and cymbals together |
| ADR-0015, 6.1, question 5 and test S6 | many contacts are solved group by group, to $10^{-9}$ of the force | live, all places are one group, for which that ADR's own check passes (least eigenvalue 0.89 for the wires, 0.91 for the hat), and $10^{-7}$ is enough |

## Appendix A

### A.1 A loud head in two parts

The stretch $S=\tfrac12\sum_n\kappa_nq_n^2$ raises the tension by $cS$; $\kappa_n$ says how much mode $n$ stretches
the skin, and carries ADR-0006's factor for the top of the band (2.5 there). ADR-0006's step takes the mean of the
step's two ends, $\tau=c\,(S^0+S^1)/2$, and gives each mode the force $-\kappa_n\tau\,(q^0_n+q^1_n)/2$. That closes
the energy exactly when $S$ runs over all modes. In the live form $S$ runs over the modes below 5 kHz. Each of the
others then has

$$v^1=\frac{v_f-r_n\tau\,(q^0+\tfrac h2v^0)}{1+\tfrac h2r_n\tau},\qquad r_n=Y_n\kappa_n,$$

with $h$ half a step, $v_f$ the speed that it would reach without the stretch, and $Y_n$ the speed that a push of one
newton gives it within a step. That is one division for each mode and sample. It cannot be prepared as a series,
because $\tfrac h2r_n\tau$ reaches 2 at the top of a loud tom. The followers see a tension that changes with time and
is not theirs, so their energy moves by what that tension does to them. In every run they gained: on a tom at 6 m/s
half a hundredth of the stroke's energy, which is 2.3 hundredths of what stays in the head. It is booked as work from
outside.

### A.2 A rim's patterns

A mode with $m$ nodal lines moves the rim as $\phi_n\cos m(\theta-\theta_n)$. So the motion at the place $\theta_j$
is $\sum_m\bigl(a_m\cos m\theta_j+b_m\sin m\theta_j\bigr)$ with $a_m=\sum_{n\in m}\phi_nv_n$. A contact of the hi-hat
feels only the difference of the two plates, so one such sum serves both. The forces go back the same way. $P$ places
tell $P$ patterns apart; a mode with more nodal lines falls onto one of them. Twenty snare wires that lie
symmetrically about two axes of the head save a factor of four in the same spirit: modes that are even or odd about
each axis are added up separately. That holds while the head is as even as the wires (section 4).

### A.3 What the trial runs leave out

Heads, plates and strands are driven at their resonances, so in the engine their modes take ADR-0005's weights for
that. The runs behind sections 4 and 5 have plain weights, which make a mode at 12 kHz 3 dB too weak with one step a
sample and 0.7 with two. With the right weights in both forms of the wires their difference stays the same within its
uncertainty (three strokes, `review/3/t6_show.txt`).
