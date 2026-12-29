# ADR-0007: From the soundboard to the listener: microphones, the lid and radiation

- Status: accepted on 2026-12-23, the day it was proposed. The owner approved all five questions as recommended
  (section 12). Nothing of this is in the engine yet: it comes in M4, and free places in a step of their own right
  after it. The numbers come from test programs. The board, the strings and the tuning of the unisons have the data
  decided on 2026-12-23. Later that day 3.2, 3.6 and test 14 were brought up to date with measurements on a second
  recorded grand and with the computed board of a concert grand (ADR-0010). No decision changed. On 2026-12-24 the
  owner moved the microphones forward into M3, because playing live comes first. Section 7 has the note; where the text
  says M4 or M4b for what the note names, read M3. Section 13, of 2026-12-25, says how these microphones follow the hand
  and what they cost.
- Scope: what a virtual microphone reads and which kinds the piano offers; how the board's sound reaches it past the
  lid, the rim and the floor; how microphones and lid change while notes ring; the form in which the running program
  computes all this. M4 is the next milestone of DESIGN.md. M10 is a late one, which brings a board computed from its
  real shape.
- Not here: how the air acts back on the board (ADR-0008), and the room, which stays out of version 1.
- Evidence: `artifacts/adr0007/`, on the machine that made it. Its `INDEX.md` names the script behind the numbers of
  this text, and `listen/matched/` holds one passage heard by the microphones described here. The formulas are in
  [0007-derivations.md](0007-derivations.md). A number in brackets, such as [3], points to the notes at the end.

## 1. In short

When you record a piano you choose microphones, decide where they stand and where they point, and decide how far the
lid is open. This ADR gives the virtual piano the same choices, worked out from the physics of the air around it.

| You will be able to | At M4 | Later |
| --- | --- | --- |
| use up to eight microphones of eight kinds, and aim, mix, pan, delay and flip each of them | yes | |
| choose where a microphone stands | at one of eighteen places (section 6) | anywhere |
| set the lid | shut, short stick, long stick or taken off | any angle |
| record the microphones on tracks of their own | as four stereo pairs | |

All of this can change while notes ring. A change is heard within a third of a second, and after a change of the lid
the last of eight microphones has followed within about a second. For that the plug-in computes the listed places for
all four states of the lid when it first runs, which takes about a quarter of an hour in the background, and longer
while you play.

### 1.1 What was decided

Two questions decide what you hear and when things come. You answered both on 2026-12-23 as we recommended. Section 12
has them in full.

| Question | Decided | The price |
| --- | --- | --- |
| Q1 How exact are the microphones? | exact: what reaches each microphone is worked out from the force of every string on the bridge, from M4 on. In the simpler way of DESIGN.md a typical *partial*, one of the overtones that make up a note, is 3 to 4 dB too loud or too soft. | 58 % of a performance core for four microphones; an FFT, the usual fast way to filter a sound in blocks, in the audio path, where DESIGN.md allowed none; work at M4 that DESIGN.md had at M10 |
| Q2 When can a microphone stand anywhere? | right after M4, as a step of its own, called M4b. DESIGN.md had it at M10. Until then you choose from eighteen places. | the milestones after M4 come later by this step |

Three minor questions were settled the same way: eight microphones in four pairs, of eight kinds (Q3), four states of
the lid (Q4), and four stereo outputs beside the main one (Q5).

### 1.2 What you will hear

Over the strings, the short stick adds 4 to 5 dB up to 500 Hz, compared with the long stick. In the audience, shutting
the lid takes 3 to 6 dB from 250 Hz up, and taking it off takes 2 to 4 dB of the treble. With the lid off, a cardioid
10 cm over the strings hears the lowest octave 3 dB louder than an omni at the same place. Near a small source as far
away as the board it would be 9 dB.

Some things are still missing. There is no room, only a hard floor in the open. The piano is a rectangular box with a
flat board. Above 2 kHz the level of a band is right within 2 to 4 dB, and a single partial is typically 1 to 4 dB
off. The strings do not feel the air before ADR-0008 is built, so that in the bass the wrong partials ring long.
Beside recordings made close to the strings of a real grand our notes come up as quickly as the real ones and begin as
bright, up to 4 kHz. But then their high partials die too fast (3.6). The few published measurements of what a lid
does agree with ours only in part (3.3).

### 1.3 How it works

The soundboard can vibrate in thousands of ways, its *modes*. The plan in DESIGN.md was to give each mode one loudness
and one delay per microphone. Against our full calculation of the air this would make a typical partial 3 to 4 dB too
loud or too soft, and one in ten 10 dB or more. Instead we filter the force of each string on the bridge by the way
through board and air to the microphone. This follows the full calculation within 0.1 dB. When a later milestone
brings a better board or better air, only the filters change, and the program stays.

The full board is too heavy to run live, so today a simplified one carries the strings. The microphones can hear the
full board all the same, because their filters are computed beforehand. The attack of a note then comes from the full
board. How long it rings, and how its colour changes while it dies, still comes from the simplified board. Below
middle C that makes little difference. Above it a single note can be up to 16 dB too loud or too soft between a tenth
and half a second after its stroke. The live board of ADR-0012 mends this.

### 1.4 What it costs

| Microphones in use | 2 | 4, as the plug-in starts | 8 |
| --- | --- | --- | --- |
| share of one performance core of an M2 Pro at 48 kHz | 41 % | 58 % | 103 % |
| memory | 0.3 GB | 0.4 GB | 0.5 GB |

A live piano is heavy by itself. ADR-0012 gives four of this Mac's eight performance cores to its strings and three to
its board. The microphones share the board's cores, and four microphones do not fit there beside the board. They need
the eighth core as the board's fourth. The four are then busy for 69 % of the time. Eight microphones make it 80 %, a
little more than ADR-0012 wants to allow. On three cores two microphones just fit, or four with the cheapest setting
of section 4.5. The listed places take 3 GB on the disk. The sound comes 1.5 ms after the string at the earliest,
which is the time it needs for half a metre. At the end of M4 ADR-0009 adds a third force per string, the pull along
its length. The first line of the table then grows by half at most.

The microphones that you play with in M3 take less, 16 % of a core for one and 31 % for four, and need no listed places
(section 13).

## 2. What a microphone reads

### 2.1 Four numbers at one point

Sound makes the pressure of the air swing a little above and below its resting value. We write $p$ for this small
difference. The air also moves back and forth, with a velocity $\mathbf v$. A velocity has a direction, so it takes
three numbers. It is convenient to write it as $\mathbf U = \rho c\,\mathbf v$, with $\rho$ the density of the air and
$c$ the speed of sound. Then $\mathbf U$ has the unit of a pressure, and for a sound that comes from far away and
travels along the unit vector $\mathbf d$ it is simply $\mathbf U = p\,\mathbf d$.

A microphone turns these four numbers into one. A capsule that is closed at the back feels only the pressure, from
wherever the sound comes, and is called an omni. A ribbon that is open on both sides feels only the motion through it,
and is called a figure-8. All patterns between the two are mixtures. If $\mathbf u$ is the direction in which the
microphone points and $\alpha$ the share of pressure, the microphone's signal is

$$ s = \alpha\,p - (1 - \alpha)\,\mathbf U\cdot\mathbf u . $$

A sound from the front travels against $\mathbf u$, so there $-\mathbf U\cdot\mathbf u = p$ and the microphone gives
$s = p$. A sound that comes in at the angle $\theta$ from the front gives $p\,[\alpha + (1 - \alpha)\cos\theta]$, and
this function of the angle is the polar pattern.

| Pattern | $\alpha$ | from the side | from behind | silent at |
| --- | --- | --- | --- | --- |
| omni | 1 | 0 dB | 0 dB | nowhere |
| wide cardioid | 0.70 | −3 dB | −8 dB | nowhere |
| cardioid | 0.50 | −6 dB | silent | 180° |
| hypercardioid | 0.25 | −12 dB | −6 dB | 109° |
| figure-8 | 0 | silent | 0 dB | 90° |

Four signals at a place therefore hold every pattern and every direction there. Turning the pattern or swinging the
microphone round only changes the proportions in which they are mixed. Pianoteq works in the same way: its manual says
that it computes the pressure and its gradient at the microphone [1].

### 2.2 The bass of a close microphone

Close to a small source the air moves more than its pressure suggests. At the distance $r$ the velocity is larger by
the factor $1 + 1/(ikr)$, where $k = 2\pi f/c$, and the $i$ says that the extra motion lags a quarter of a swing
behind the pressure. At 50 Hz and 10 cm this lifts a figure-8 by 21 dB and a cardioid by 15 dB. Singers know it as the
proximity effect.

A soundboard is not a small source. How much the air over it moves is set by the size of the board and hardly by the
height of the microphone. In the lowest octave the velocity does lag a quarter of a swing behind the pressure, as it
does near a small source. But from 10 to 40 cm over the strings it is only as large as it would be 40 to 50 cm away
from a small source. We computed the effect over the full board, for all 88 keys together and with the lid taken off.

| Cardioid looking down at the board, against an omni at the same point | 63 Hz | 125 Hz | 250 Hz | 500 Hz |
| --- | --- | --- | --- | --- |
| 10 cm over the strings, at the hammers | +3 dB | −1 dB | −4 dB | −4 dB |
| 40 cm over the strings | +1 dB | −1 dB | −2 dB | −2 dB |
| 1 m over the strings | −1 dB | −1 dB | −1 dB | −1 dB |
| for comparison, a small source 18 cm away, as far as the board is from the first microphone | +9 dB | +4 dB | +1 dB | 0 dB |

The cardioid is mostly the weaker of the two, because it hears less of what comes from the sides and from the floor.
Only in the lowest octave is it the louder one, and there it matters little how close it stands. When it comes down
from 40 cm to 10 cm it gains 1 dB of bass, where near a small source it would gain 6. A maker of microphones who
measured this 2 to 16 cm over the strings of a grand piano found no proximity effect at all [2]. A plug-in that added
bass by the distance alone would put 6 dB too much there. Computed from $p$ and $\mathbf U$, the right amount appears
by itself at every place.

### 2.3 What real microphones add

A real capsule does not hear all frequencies equally well. Its two shares change with frequency, and its response to
sound from the front has bumps. One formula with two curves describes both,

$$ s = A(f)\,p - B(f)\,\mathbf U\cdot\mathbf u . $$

The formula is more than a convenient guess. For low frequencies, the equations that Shure's engineers published for
condenser capsules turn into exactly this form [3]. In the treble the two curves are a fit. Together they explain
differences that can be heard:

- A small cardioid has one diaphragm. Far from the source it loses bass, 2 dB at 100 Hz and 5 dB at 50 Hz.
- A large condenser set to cardioid has two diaphragms. Below about 100 Hz the second one shuts the rear entrance, and
  the cardioid slowly turns into an omni.
- Every body casts a shadow at high frequencies. A small omni 19 mm thick is 5 dB weaker at the side and behind at 10
  kHz.

One thing does not fit into two curves. A diaphragm 26 mm wide averages over short waves, so that a published plot has
it 17 dB down at 60° to the side at 16 kHz. For this the program needs the field at seven points of the diaphragm
instead of one, which comes with free placement (M4b). Until then the large condenser is too bright for sound that
arrives along its diaphragm. The averaging that is left out would take away 1 dB there at 4 kHz, 3 dB at 7 and 7 dB at
10. (Corrected on 2026-12-27; it said "above 10 kHz" here. Between 2 and 10 kHz the side of the large condenser has been
compared with published values for the cardioid only, and with the widest curve of three.)

There are eight kinds, named by what they are instead of by brands.

| Kind | Patterns | Its character | Where the two curves come from |
| --- | --- | --- | --- |
| ideal | any, without steps | none, it is the formula of 2.1 | — |
| small omni | omni | even; leans forward above 5 kHz | diffraction at a 19 mm body, computed |
| small condenser | wide cardioid, cardioid | even; thin bass from afar | one-pole bass law; published curve on axis |
| large condenser | omni, cardioid, figure-8 | a lift at 9 kHz; as an omni, full bass | two-diaphragm law; published curves on axis |
| ribbon | figure-8 | soft treble | ribbon resonance; the BBC's published curve |
| moving coil | cardioid | thin bass, a lift at 6 kHz | published curves on axis and round about |
| boundary | half sphere | lies on the lid or the floor, where the pressure is twice that of the wave that arrives | pressure at the surface |
| contact | — | sits on the board and hears its motion instead of the air | the board's own velocity |

Where the makers publish polar plots, the curves agree with them within 1.3 dB up to 4 kHz and within 2.5 dB at 8 to
10 kHz, with two exceptions. Straight behind a cardioid they differ more, mostly because the curves are quieter than a
real one, and between 2 and 8 kHz the published plot of the large cardioid is at least 4 dB wider at the side than any
model we know can explain. We read single values off the published plots and draw curves of our own through them. No
plot is copied, and no brand name appears in the interface. The University of Surrey's measurements of 25 microphones,
free for anyone who names the source [4], would allow a much better check. We will ask for them when the kinds are
built.

## 3. The way from the board to the microphone

### 3.1 One calculation per place, and the push of the air

For each of the thousands of modes we need to know how loudly the microphone hears it. A symmetry of sound, called
reciprocity, spares us from computing them one by one. If a small source and a microphone change places, the
microphone reads the same as before. So we put a source at the *microphone's* place and calculate the pressure that it
makes all over the board. This one calculation tells how loudly every patch of the board, and so every mode, is heard
at that place. Three more give the three directions of the velocity.

The air also pushes back on the board. It hangs on the slow motions as extra weight, carries energy away, and is a
spring where a shut lid locks it in. We computed this push for every state of the lid, with the board itself as the
source, and the filters contain it up to 1 kHz (derivations, 2). Without it the microphones would hear the octaves of
63, 250 and 500 Hz up to 5 dB too loud with the lid on the long stick, and near 75 Hz more than twice as much energy
would leave as sound as the strings put into the board. The board still loses about 2 % of its energy per radian in
all. That number was measured in air (ADR-0004, 3.4), so the wood keeps only what the air leaves of it. The strings do
not feel the push yet. How it changes the notes themselves is the subject of ADR-0008.

### 3.2 Lid, rim and floor

On its way the sound meets the lid, the walls of the rim, the board and the floor. For now the piano is a box, 2.1 m
long, 1.45 m wide and open at the bottom, with a flat board 78 cm above the floor. The lid is hinged at the bass side.
On the long stick it stands at 35°, on the short stick at 12°.

Up to 2 kHz we solved the way of the sound with *boundary elements*. Every surface is cut into small pieces, and the
pressure on both sides of all pieces is found at once, so that the waves bend round every edge as they should. Above 2
kHz we followed the sound along straight lines, over as many as six reflections. We assume that each bounce inside the
instrument takes 7 % of the energy, which stands for varnish, felt and strings.

We checked these numbers in three ways. A second program, which follows the wave step by step through a grid of air,
gives the octaves up to 500 Hz within 1 dB. Up to the same pitch the power that the board gives to the air passes
through a box drawn round the piano, within 3 %, except right on a tone of the shut case. When source and receiver
change places, the result changes by 3 %, up to 2 kHz.

Above 2 kHz they are weaker, because straight lines do not bend round edges. With the long stick the level of an
octave is right within about 2 dB. On the short stick it is up to 3 dB too low over the strings and 4 dB in the
audience, and without the lid 3 dB in the audience. A single partial is typically 1 to 4 dB off. A faster version of
the elements told us what the straight lines miss in the octaves of 4 and 8 kHz, and the tables of 3.3 and 3.4 count
it in, except at the rim and with the lid shut, where this version does not work. Behind the shut lid the treble may
be too weak here by some dB. The tests are in the derivations (6). Better numbers can replace all of this later
without a change to the program.

The board is the calculated spruce board of ADR-0004, with a bridge on it and each of the 234 strings at its own place
on the bridge. Its plate is seven times as stiff as that ADR had it, by your decision on ADR-0012, and has 7,835 modes
up to 21.6 kHz from the theory of thick plates. It is still not the board of a real piano. There is no iron frame over
it, and it is smooth where a real one has ribs.

So stiff and smooth a plate is too good a loudspeaker. Around 1 kHz it would give the air twice the energy that the
strings put into it. We therefore let no mode above 500 Hz give the air more than half of the 2 % that a board loses
(ADR-0008, 5.1). At every microphone that we tried and under every lid this makes the octave of 500 Hz 2 to 5 dB
softer, that of 1 kHz 6 to 7 dB and that of 2 kHz 2 to 4 dB. ADR-0010 computes the board of a concert grand whose sizes
have been published, with its ribs. For the same force at the bridge that board is quieter still, by 1 to 4 dB from 500
Hz to 1.25 kHz and by 3 to 6 dB above. So our correction is rather too small than too large.

The recordings from which you chose the new data did not have this correction. You can hear what it does.
`0c_both_pairs.wav` has it, and `0d_both_pairs_uncorrected.wav` is the same without it. When both are equally loud, the
first has 3 to 4 dB less around 1 kHz and 3 dB more bass and treble. It is a matter of data only, so if you prefer the
sound without it, nothing else changes.

### 3.3 What the lid does

The table compares the other three states with the long stick. It gives the level of the board's sound per octave,
over all 88 keys.

| Microphone, lid | 63 Hz | 125 Hz | 250 Hz | 500 Hz | 1 kHz | 2 kHz | 4 kHz | 8 kHz |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 20 cm over the strings, short stick | +4 dB | +5 | +5 | +5 | +2 | +2 | +5 | +5 |
| 20 cm over the strings, lid off | −3 dB | −4 | −2 | −1 | −1 | −2 | −3 | −4 |
| 2 m from the rim, short stick | 0 dB | 0 | +1 | −2 | −1 | −2 | −1 | 0 |
| 2 m from the rim, lid off | −4 dB | −1 | 0 | −3 | −2 | −2 | −3 | −4 |
| 2 m from the rim, shut | +6 dB | +2 | −6 | −3 | −6 | −3 | −3 | −6 |

In the bass it is the narrow space between board and lid that counts. It holds the pressure in, the more so the lower
the lid stands, and lifts the bass for a microphone inside. In the treble the open lid works as a mirror, and gives a
microphone in the audience 2 to 4 dB more than it would hear without a lid. When the lid is shut, the audience hears
only the lower side of the board. The lowest octave then grows by 6 dB, because the sound of the upper side no longer
cancels it. A real lid leaks and swings, and will do less.

The few published measurements fit this only in part. J. Meyer found about 5 dB less at 65 Hz when the lid is off,
where we have 4, but at 4 kHz about 6 dB less under the short stick, where we have 1 [9]. DPA compared a microphone 60
cm in front of the open side with one 10 cm over the strings [2]. On the two shorter of their three sticks our levels
agree with theirs within about 2 dB, on the longest ours are up to 6 dB higher. Without the lid theirs are 5 to 7 dB
higher. So their lid makes the piano 5 to 8 dB softer in front, while ours changes it by 3 dB at most. A room would
lift their levels, but their page does not say where the piano stood. It is the first thing to look into when a real
grand can be measured.

### 3.4 What "farther" can mean without a room

The microphones hear the piano on a hard floor in the open, with nothing else around it. The table shows what is left
of the sound with the distance, against the microphone 20 cm over the strings.

| Microphone, long stick | 63 Hz | 125 Hz | 250 Hz | 500 Hz | 1 kHz | 2 kHz | 4 kHz | 8 kHz |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| at the open side, 25 cm outside the rim | −12 dB | −9 | −9 | −7 | −6 | −8 | −9 | −5 |
| 2 m from the rim | −23 dB | −24 | −14 | −16 | −12 | −10 | −13 | −16 |
| 5 m from the rim | −28 dB | −25 | −27 | −22 | −20 | −19 | −22 | −24 |

So "farther" means quieter and later, a narrower stereo picture, and more of the reflections from lid and floor. From
the strings to 2 m the two lowest octaves fall most, because they leave the two sides of the board with opposite
signs, and near 2 m they almost cancel. Farther out the octave of 125 Hz hardly falls any more and that of 63 Hz by 5
dB, the others by 6 to 13. The air itself takes 0.8 dB at 10 kHz over 5 m, and this goes into the filters as one more
curve. The growing share of a room's reverberation, by which we usually judge distance, is not there. Until the room
has an ADR of its own, a room plug-in behind the separate outputs can supply it.

### 3.5 The sound the strings make themselves

A string moves the air directly too, but it is so thin that the air flows round it instead of being pushed. The table
compares its own sound with that of the board, for one string of each key, all keys together. Lid, rim and floor
reflect both.

| Microphone, long stick | 1 kHz | 2 kHz | 4 kHz | 8 kHz | 16 kHz |
| --- | --- | --- | --- | --- | --- |
| 20 cm over the strings | −37 dB | −32 | −25 | −10 | +3 |
| 25 cm outside the rim | −41 dB | −36 | −26 | −18 | −5 |
| 2 m from the rim | −44 dB | −44 | −31 | −18 | −8 |

Up to 4 kHz it hardly counts anywhere. Above 11 kHz the strings are louder at a close microphone than the board, and
the two together are 5 dB louder there than the board alone.

It costs almost nothing to have this sound. While a string rings freely, its whole shape follows from the force that
it puts on the bridge. A wave leaves the bridge, runs to the other end and comes back, and only then pushes on the
bridge again. The sound that the string makes meanwhile, and all its reflections, are therefore the force on the
bridge, filtered, just like the sound of the board, and both can go through the same filter (section 4.3). Only the
first wave is missing, the one that runs from the hammer to the bridge.

### 3.6 Beside real instruments

The University of Iowa offers recordings of single notes of a Steinway B, a grand about as long as ours [10]. Two
small cardioids stood 20 cm over the strings, one over the middle of the bass strings and one over the middle of the
treble strings, in a room. The lid is not mentioned. We solved the air for these two places, let our piano play seven
of the notes, C2 to C5, loud and medium, and compared partial by partial. Both sides count from their own mean level
between 260 Hz and 1.5 kHz.

How hard the recorded notes were struck is not written down, but their pitch tells it. A string that is struck hard is
stretched, and so it starts a little sharp. By this measure the hammers flew at 1.2 to 3 m/s for the loud notes and at
0.6 to 1 m/s for the medium ones, and their felts were half as hard as ours (from the work on ADR-0011). For this
comparison our hammers do the same.

| Our level less that of the recording | 110 to 260 Hz | 260 to 1,480 Hz | 1.5 to 2.1 kHz | 2.1 to 3 kHz | 3 to 4.2 kHz | 4.2 to 6 kHz | 6 to 8.5 kHz |
| --- | --- | --- | --- | --- | --- | --- | --- |
| from 10 to 70 ms after the stroke, without C2 | +7 to +11 dB | −4 to +4 | −1 | −2 | 0 | −5 | −15 |
| from 50 to 170 ms | +5 to +13 | −5 to +8 | −8 | −6 | −5 | −5 | −10 |

So our notes begin as bright as the recorded ones, up to 4 kHz. They also come up as quickly. A note of the Steinway
is within 3 dB of its full level 4.0 ms after its first sound, and one of ours after 3.5 ms (medians). The microphones
of today's engine hear every part of the board at the same instant. There it takes 0.8 ms, and every stroke sounds
sharper than it should.

A second recorded grand agrees with the first, a Yamaha C5 with two microphones 12 cm over its strings [12]. The table
follows a note from the moment at which it is 20 dB below its loudest. It has the medians of the loud notes from C4 to
B6, and for the microphones of this ADR those of six notes from C4 to C6, struck at 2.2 m/s, the Steinway's median.

| Level after | 0.5 ms | 1 ms | 2 ms | 3 ms | 4 ms |
| --- | --- | --- | --- | --- | --- |
| **Octave of 2 kHz:** Steinway B | −12 dB | −6 | −3 | −1 | 0 |
| Yamaha C5 | −11 | −5 | −2 | −2 | 0 |
| ours, with the microphones of this ADR | −8 | −6 | −5 | −1 | −1 |
| the same strings on a concert grand's computed board | −10 | −5 | −2 | 0 | +1 |
| ours, with those of today's engine | −14 | −1 | +1 | +3 | +3 |
| **Octave of 4 kHz:** Steinway B | −10 | −6 | −1 | +1 | +2 |
| Yamaha C5 | −9 | −5 | −1 | +2 | +2 |
| ours, with the microphones of this ADR | −3 | 0 | +2 | +2 | +3 |
| the same strings on a concert grand's computed board | −7 | −3 | 0 | +2 | +3 |

In the octave of 1 kHz our notes come up like the recorded ones as well. In that of 4 kHz they do so too quickly,
whatever the felt, and our board is to blame. Waves of this pitch run through its smooth plate one and a half to two
times as fast as through the air, so all of it sounds almost at once. ADR-0010 computes the board of a concert grand
with its ribs and bridges. On that board, in a case of the same outline, the same strings come up as the recorded ones
do. From the first millisecond on they stay within 2.5 dB of the mean of the two pianos in all three octaves. What is
left is the first half millisecond, which is still some 2.5 dB too strong at 4 kHz.

Before the note itself both recorded grands have something that ours lacks. A weak sound comes first, on the Steinway 11
ms ahead of the note in the lowest keys, 6.5 ms around C2 and 3 ms around C3. That is just how much sooner a wave along
the string reaches the bridge than the wave across it. For a hammer's blow also stretches the string, and the stretch
travels many times as fast. ADR-0009 gives our strings this motion. A prototype with it begins as the recorded notes do,
as long before and about as strong, without anything fitted to a recording. Below 700 Hz something remains that must
come by another way, perhaps through the other end of the string into the iron frame. The knock with which the notes of
the top two octaves begin may come by it too. It is 5 to 11 dB stronger in the recordings than in our piano, and we have
no model for it yet.

Then our high partials die too fast. From 40 to 110 ms after the stroke a partial between 3 and 4.2 kHz loses 8 dB in
our piano and 3 dB in the Steinway. Two of our numbers are to blame. Our strings lose too much by themselves: on both
recorded grands most partials of the bass ring longer than ours would on a bridge that took nothing. And above 1.5 kHz
our bridge gives way about twice as easily as a real one. The first is a matter of the strings' data, the second of the
board, and ADR-0010 computes a better one.

In the bass single partials decide. The fundamental of C3 happens to meet a tone of our board at 132 Hz and comes out
14 dB louder than in the recording, that of E3 only 5 dB. In recordings of two grands the fundamentals jump by 10 to
15 dB from one key to the next as well. So seven notes cannot tell whether our bass as a whole is too strong. Nor do
we know yet what is missing above 6 kHz in the loud notes. A part of it may be the motion of the strings along their
length (ADR-0009).

Such a comparison says as much about the hammers as about the microphones. With our own felts at the same speeds our
notes would begin 8 dB too bright between 3 and 4.2 kHz, and with hammers twice as fast 17 dB.

On an upright the way from the bridge to a microphone has been measured by itself. K. Wogram shook the bridge of an
instrument in playing condition and recorded the sound 2 m away [11]. By our reading of his figure the same force
makes about the same sound at all frequencies from 250 Hz to 8 kHz, within some 4 dB. Our piano 2 m away does so too
up to 1.4 kHz. From there to 2.8 kHz it is 4 to 5 dB louder, and above 4 kHz 4 to 8 dB softer.

All of these are data. When they get better, the filters are computed again and the program stays as it is.

## 4. The form in the running program

### 4.1 One loudness and one delay per mode

DESIGN.md gives every mode of the board a pair of numbers per microphone, one for its acceleration and one for its
velocity, together with a delay for the travel time. The pair is worked out at the mode's own frequency. For a mode
that rings by itself this is right, and so it remains the right form for the drums of M7, whose modes do ring by
themselves after a stroke.

A piano string, however, shakes the board at the *string's* frequencies. At each of its partials several modes of the
board answer together, one or two of them at 1 kHz, four at 2 kHz and 13 at 4 kHz, and hardly one of them at its own
frequency. The way from a mode to the microphone changes quickly with frequency, because the sound arrives by many
paths, spread over 5 to 30 ms: straight, off the lid, off the floor, and out of the box that the rim makes. A pair of
numbers that was worked out at another frequency is therefore a little wrong for every mode, and the errors do not
cancel when the modes are added up.

### 4.2 How far off it is

We compared this form with the full calculation, for the middle string of all 88 keys and the lid on its long stick,
both without the push of the air. In the table, "third octaves" is the level in each band from 60 Hz to 13 kHz, which
a knock on the bridge would show. "Partials" is the level of each key's own partials, which a held note shows.

| Error of one loudness and one delay per mode | 20 cm over the strings | at the open side | 2 m from the rim |
| --- | --- | --- | --- |
| third octaves, typical (median) | 1.1 dB | 1.2 dB | 1.3 dB |
| third octaves, one in ten is worse than | 3.0 dB | 3.1 dB | 2.8 dB |
| third octaves, the worst | 18 dB | 23 dB | 14 dB |
| partials, typical | 3.2 dB | 3.6 dB | 3.4 dB |
| partials, one in ten is worse than | 9.5 dB | 10.5 dB | 10.0 dB |

The errors are of this size from 100 Hz up, and for a cardioid as for an omni. Between 60 and 80 Hz a whole band is 8
dB too weak over the strings and at the open side. With the lid off or shut the form gets worse at the top. Above 10
kHz it is then typically 2 to 9 dB off, mostly too loud. More delays per mode help only slowly. With eight delays and
sixteen numbers for each mode, which is eight times the work, a third of the bands or more is still more than 1 dB
off. The files `5_2m_exact.wav` and `5_2m_modal.wav` let you hear the difference.

### 4.3 The strings' forces, filtered

The board is linear. Twice the force makes twice the sound, and the sounds of two forces add. All that a microphone
hears from the board is therefore

$$ p(t) = \sum_r \int_0^\infty h_r(\tau)\,F_r(t - \tau)\,\mathrm d\tau , $$

where $F_r$ is the force of string $r$ on the bridge and $h_r$ the *response*, which is what the microphone hears
after one tap at the place where that string lands, on the board with its air but without its strings. What the
strings do to the board is already in their forces. The response holds the modes of the board, the lid, the rim, the
floor and the travel time, the strings' own sound of 3.5, and leaves out nothing that the full calculation contains.
There are 468 responses per microphone, because each of the 234 strings pulls on the bridge in two directions, up and
down, and sideways across the strings.

The modes of the board still run in the engine, because the strings must feel them.

### 4.4 Making it cheap

To filter 468 signals with responses that ring for three seconds is expensive. Three properties of the piano make it
cheaper.

The first is that strings which land close together on the bridge sound almost alike at the microphone. The strings of
one key land 4 to 12 mm apart, and the bridge is stiff over several centimetres. We can therefore gather the forces
onto points that are shared along the bridges, where each string feeds the four points nearest to it, and then filter
the points. With 30 points per metre the error is −56 dB in the octave of 2 kHz, and with 15 points −52 dB in that of
1 kHz. Above 5 kHz it does not work so well, because there even close neighbours differ, and in their own sound (3.5)
still more than in that of the board.

The second property is that just these high frequencies die away first. The board loses about 2 % of its energy per
radian of the swing at every frequency, so it falls by 100 dB in $183/f$ seconds: after 18 ms at 10 kHz, after 0.18 s
at 1 kHz and after 1.8 s at 100 Hz. The strings' own sound is over even sooner. Less than half a per cent of its
energy comes later than 21 ms, with all its reflections. For the first 21 ms the program therefore filters every
string by itself. After that only low frequencies are left in a response. They can be stored with fewer numbers, and
30 points per metre are enough for them, and after 160 ms 15.

The third is that the sound needs time to reach the microphone, and the program can use this time. The fast way to
filter collects a block of 64 samples, takes its spectrum with an FFT, multiplies, and transforms back. With a few
samples of margin the result is ready 1.5 ms after the force. A microphone half a metre from the board hears nothing
before that anyway, so the program adds no delay. What is left of the travel time waits in a plain delay line behind
the filter, and a far microphone costs no more than a near one. A closer microphone is heard after 1.5 ms too, up to 1
ms late, and a contact microphone by the whole 1.5 ms.

The late blocks have to be cut with care. A block that simply ends at some frequency leaks, with a rough sound of its
own 40 to 56 dB down. Smooth band edges, a small guard round each block and a fade in the last block of every band
avoid this (derivations, 4). For the strings' own sound the bands are kept 20 ms longer than the board needs them. The
error of the cut is then below −85 dB up to 2 kHz, and −73, −58 and −46 dB in the three octaves above.

We ran the whole stage, from the forces to the microphone's signal, and subtracted its output from that of the full
calculation. Once the strings played a passage of music, and once every tenth of the 468 forces was white noise. This
is what remained:

| Error, dB against the full calculation | 63 Hz | 125 Hz | 250 Hz | 500 Hz | 1 kHz | 2 kHz | 4 kHz | 8 kHz | 16 kHz |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| music, 20 cm over the strings | −90 | −86 | −76 | −78 | −76 | −72 | −75 | −60 | −45 |
| music, 2 m from the rim | −90 | −75 | −77 | −78 | −72 | −72 | −81 | −68 | −64 |
| white noise, 20 cm over the strings | −79 | −84 | −80 | −77 | −69 | −73 | −67 | −43 | −37 |
| white noise, 2 m from the rim | −79 | −78 | −79 | −74 | −67 | −74 | −73 | −64 | −57 |
| the worst single string and direction, 20 cm over the strings | −47 | −60 | −56 | −58 | −47 | −58 | −48 | −31 | −17 |

An error 60 dB down changes the level by less than 0.01 dB, and one 37 dB down by at most 0.12 dB. The last line
belongs to single strings of the bass. With the lid shut, on the short stick or off, the error of the board's sound 2
m away stays below −69 dB in every octave. For one string and one frequency alone the level is right within 0.2 dB up
to 8 kHz and within 1.2 dB up to 17 kHz, in 99 of 100 cases.

### 4.5 What it costs

We wrote the stage in C++ as the engine would have it and timed it on one performance core. The table gives the
fastest of fifteen rounds and, in brackets, the median.

| Share of one performance core at 48 kHz | 2 microphones | 4 | 8 |
| --- | --- | --- | --- |
| the stage of 4.4 | 41 % (42) | 58 % (61) | 103 % (112) |
| with shared points from 5 ms on, 60 per metre at first | 36 % | 50 % | 88 % |
| the same with half the points | 25 % | 35 % | 60 % |
| at 96 kHz | 90 % | 120 % | 205 % |
| one loudness and one delay per mode, for the full board's 7,835 modes | 14 % | 22 % | 37 % |

The forces are gathered and transformed once for all microphones. One microphone alone therefore takes 32 %, and each
further one adds about 10 %. A microphone that is switched off costs nothing.

When the strings are gathered, and onto how many points, is a setting and not a part of the design (4.7). With white
noise in the forces, the two cheaper settings of the table have errors of −26 and −21 dB in the octave of 8 kHz, and
of −18 and −10 dB in that of 16 kHz.

The form with one loudness and one delay per mode was timed in blocks of 32 samples with 3,535 and with 9,264 modes,
and the table gives what follows for 7,835. The engine computes it sample by sample today, and two microphones would
then take about nine tenths of a core (from ADR-0003, requirement 6).

### 4.6 Which board drives the strings

The full board is too heavy to run in real time today, so live playing uses a simpler one. In the present plug-in that
is the simplified board, with a bridge of 16 segments and a delay network that stands in for its treble. It can carry
the strings while the microphones hear the full board through their filters. The sound of the simplified board itself
is then no longer used.

How well this works depends on what the strings notice of the change. We played each note of our passage on both
boards and compared. During the first 20 ms, which hold the attack, the vertical forces on the bridge agree to 2.5 %
for a typical note and to 16 % for the worst. After that every partial dies as the live board makes it die. For the
level of the notes below middle C this hardly matters. Between 0.1 and 0.5 s their forces agree within 0.4 dB. The
higher notes meet other tones in the simplified board, and single ones are then up to 16 dB too loud or too soft. In
our passage too loud has the upper hand. At the microphone over the strings the octaves of 500 Hz and 1 kHz are 7 and
11 dB louder by then, while all the others are right within 1.5 dB. So a note has its attack from the full board. Its
length, and after the first tenth of a second its colour, come from the live one. The live board of ADR-0012 comes
much closer to the full one in just this respect, and the microphones need no change when it arrives.

### 4.7 Settings for live playing

The designs of this week together are too slow to play live on this Mac. These parts of the microphone stage could be
a setting for live playing, while a render keeps the first line.

| For four microphones | Share of a core | What you would hear |
| --- | --- | --- |
| as proposed | 58 % | |
| strings gathered after 5 ms instead of 21 | 50 % | almost nothing: bright notes up to 0.5 dB off around 8 kHz, 1 dB around 16 kHz |
| the same with half the points | 35 % | the octave of 8 kHz up to 1 dB off, that of 16 kHz up to 3 dB |
| two microphones, as proposed | 41 % | one pair alone, without the blend of close and far |
| two microphones with half the points | 25 % | both |
| no filters: one loudness and one delay for each of the 1,884 modes of ADR-0012's live board | 3 % | a single partial typically 3 to 4 dB too loud or too soft, one in ten by 10 dB |

Beside a live board on three cores the third line lets four microphones just fit (1.4). Shorter filters would save
next to nothing, because the last layer takes only a twentieth of the work, and the strings' own sound costs nothing.
A render can also go the other way and filter every string by itself throughout. For four microphones that takes 90 %
of a core, and only the error of the cut is left.

For M3 there is a better way than any of these (section 13). On the live board of ADR-0012 four microphones take 31 %,
and a single partial is typically right to 0.3 dB up to 9 kHz.

## 5. Changes while notes ring

| You change | What the program does | You hear it |
| --- | --- | --- |
| level, pan, polarity | moves a number smoothly | at once |
| trim | lets the travel time glide, or fades to the new one | at once |
| pattern, aim, kind | makes a new filter table from the four responses of the place and fades over | after a quarter of a second |
| place from the list | reads the four responses of the new place from the disk, then the same | after a quarter of a second |
| lid | the same for all microphones, one pair after the other | the first pair after a quarter of a second, the last of four after one second |

At each place the program keeps the responses of the four signals of 2.1. From these it makes the *filter table*, the
form in which the stage uses them. It mixes the three directions of the motion into one, as the microphone points,
applies the two curves of the kind, adds the pressure, and cuts the sum into blocks. All this happens in the
background and takes 22 ms. Then the program waits until its longest block works with the new table, which can take
0.15 s, and fades over in 0.05 s. Meanwhile the microphone is computed twice. When the lid changes, the pairs of
microphones fade one after the other, so that the load stays bounded and two spare tables are enough. A change that
comes while another one is under way waits for it, so a knob that you keep turning is heard in about four steps a
second, each faded into the next.

Before and after a fade the sound is exact. The fade begins at a fixed time after the request (ADR-0014), so that a
render of the same events repeats it. A render waits for a table if it has to, and live a late one begins its fade
when it is ready.

A fade between two patterns passes only through true patterns, because every mixture of two patterns is again a
pattern. Half-way through a turn by 90° a cardioid is 1.4 dB quieter. A fade between two places does not pass through
the places between them. In its middle we hear the average of the two, and in the average the treble grows thin, the
more so the farther apart the places are. For places 5 cm apart it is thinner by up to 1.8 dB close to the strings and
by up to 0.6 dB 2 m away (derivations, 7).

A travel time can change by a move, by the trim, or because another microphone is now the nearest (section 6). As long
as that bends the pitch by less than 3 cents, which allows a move of 0.6 m in a second, it glides. When it has to
change faster, the old and the new travel time fade into each other, because a quick glide would be heard as a slide
of every note.

A path in steps of a centimetre, with a glide, thins the treble by at most 0.8 dB up to 6 kHz close to the strings,
and not at all 2 m away, and even its Doppler shift is there. For the highest octaves a microphone close to the
strings needs steps of about 3 mm. Live, a free movement has to wait for the responses of each new place. From M4b on
a microphone that you drag is heard at its new place about ten seconds after you let it go, or perhaps half a minute
while the piano plays and needs the same cores. A path drawn beforehand can be rendered offline in steps as small as
you like. (With the filters of section 13 the microphones of M3 do not wait. They follow the hand by about a tenth of a
second.)

No string and no mode is touched in any of these cases, so the notes go on ringing. When another board takes the
strings over (ADR-0014), the filters follow by the same path, one pair after the other. The old filter and the new one
both get the whole force of the strings, as if either board had carried them all along, and only their outputs are
faded, with weights that add up to 1. In a test with 88 strings an equal board then strayed by 1 dB at most, and only
below 120 Hz (`artifacts/adr0014/py/whole_force.py`).

At M4 the lid works in the same way. When it is shut, there is no room for a pair over the strings. The pair moves to
the open side until the lid opens again, and the window shows it there. Microphones inside the shut case, as on a loud
stage, come with ADR-0008. There the sound runs to and fro between lid and strings for a third of a second, and a
filter that follows it needs six times the memory of the others.

The lid and the air also act back on the strings, through the board. ADR-0008 will give the board other modes for each
state of the lid, and says how they take over while the notes ring.

## 6. In the plug-in

There are eight microphones, in four pairs A to D. The two of a pair can be linked, so that they move, turn and change
kind together, and pair tools set the usual arrangements: spaced (AB), crossed (XY), ORTF, Blumlein and mid-side. Two
pairs are on by default, a spaced pair of small omnis over the hammers and another one in the audience.

At M4 a microphone can stand at six positions, each with a left, a middle and a right point. The outer two are for
spaced pairs, the middle one for crossed pairs and single microphones. A boundary microphone lies under the open lid
or on the floor below the board, and a contact microphone sits on the board.

| Position | Where |
| --- | --- |
| hammers | 20 cm over the strings, along the line where the hammers strike |
| tail | 20 cm over the bass and treble strings, half-way to the tail |
| open side | 25 cm outside the rim, 20 cm over its top |
| audience | 2 m from the open side, 1.6 m over the floor |
| player | at the player's head, the outer points at the ears |
| under | 40 cm under the board |

The main stereo output carries the mix. Four optional stereo outputs carry the pairs with polarity, trim and travel
time, but before level and pan. Every host handles stereo outputs, and a single microphone is then one side of a pair.

**Note, 2026-12-27.** The four outputs come in M3 already, and any microphone may go to any of them, because you asked
for microphones whose outputs can be sent to different destinations. There is a switch for each microphone and each
of the five outputs. At first every microphone is in the mix, pair A is on the second output as well and pair B on the
third, so without a hand on the switches all is as said above. The left microphone of a pair is on such an output's
left side and the right one on its right side, and two on one side are added. Mute and solo belong to the mix, like
level and pan. A microphone may leave the mix and keep an output of its own, and one that goes nowhere is as good as
switched off and costs nothing. The host sees the four as "Output 3-4" to "Output 9-10" and has them when it switches
them on. The limiter works on each output by itself, and the plug-in's output level belongs to the main one alone. The
project keeps the switches together with the places.

| Parameter of each microphone | Range | When you change it |
| --- | --- | --- |
| kind | the eight of 2.3 | fades to new tables |
| pattern | omni (1) to figure-8 (0) for the ideal kind, the patterns of 2.3 for the others | fades to new tables |
| aim | −180° to 180° round, −90° to 90° up; or "at" the hammers, the middle of the board or the edge of the lid | fades to new tables |
| place | from the list; from M4b on also free: x from the middle of the keyboard and y from the hammer line, up to 5 m each way, z from the floor to 4 m | fades to new tables |
| level | −60 to +24 dB, and mute | moves smoothly |
| pan, polarity | left to right; normal or flipped | moves smoothly |
| trim | −10 to +10 ms, but never earlier than 1.5 ms after the string | glides or fades (section 5) |

Three choices hold for all microphones. The first is the lid, with its four states. The second is the travel time. By
default the nearest microphone that is switched on is heard 1.5 ms after the string and the others later by their true
difference, so that a player does not feel a far microphone as a delay while the stereo image stays true. Muting a
microphone does not change this, switching it off does. The other settings are "true", each as far away as it stands
(all of them up to 1.5 ms late if one is closer than half a metre), and "aligned", all together. The third is the
level. By default every microphone is turned up or down until the piano is as loud in it as at 1 m with the lid on its
long stick, and "true" leaves the levels as they are.

When the plug-in runs for the first time it computes the responses of all listed places for the four states of the
lid, in the background, about ten seconds each if it has the eight performance cores to itself. They fill 3 GB on the
disk, and other instances and projects share them. A place that you choose before its turn is computed first. Until it
is ready the microphone stands at the nearest position that is. A render waits. Another board, of another wood for
example, needs responses of its own, and so does another sample rate. At 96 kHz they fill 5 GB.

ADR-0014 has the rules for automation. It gives the host level, pan, trim and mute of every microphone and the lid, 33
parameters in all, and lets the modulation matrix reach level, pan and trim. Kind, pattern, aim and place belong to
the state of the plug-in. A dummy head for listening with headphones is left out for now. It needs the direction of
every arrival and open data for the ears.

## 7. What comes when

**Note, 2026-12-24.** The microphones belong to M3 now. Asked whether playing live should come first, the owner
answered: "yes, live should be the priority with mics, full soundboard, and air included". So M3 brings up to four
microphones that can be moved while one plays, with their kinds and patterns, beside the live board of ADR-0012. How a
moved microphone is heard at once is in section 13. The rest stays where it was:
the other four microphones, the four states of the lid and the outputs of their own in M4, any angle of the lid in M4b.
What follows is the plan as it was accepted on 2026-12-23.

**Note, 2026-12-27.** The kinds of 2.3 are curves drawn through published plots. Once the full piano of M3 is in, they
are to follow from the dimensions of real capsules instead: the diaphragm and its tension, the gap behind it, the holes
and the chamber of the backplate, the rear opening, and the body. This gets a design of its own before any code, and it
comes before the rest of what is listed here for M4. What has been solved for the air and the board stays as it is,
because a kind enters only when the table of a microphone is built.

At M3 nothing changes. The two microphones of today keep their pair of weights per mode (ADR-0004, question 4).

At M4 the microphone stage and its FFT go into the core, together with the class of deferred work that section 8
describes. A background program, the *builder*, makes the responses and the filter tables. The plug-in brings the data
of the air below 2 kHz for every listed point and state of the lid, about 120 MB, and its push on the board, about as
much again (an estimate). The builder computes the rest. The eight kinds, the pairs, the outputs and the strings' own
sound belong to this step.

In M4b, right after M4, the boundary-element solver becomes part of the builder and gives any place, any lid angle,
and the seven points of a wide diaphragm. Nothing in it waits for a later milestone, because the data of the air
depend on the outline of the piano and on its lid, and not on how the board vibrates. ADR-0008 lets the strings feel
the air, at M4 in every state of the lid, and lets one pair of microphones stand inside the shut case. M10 brings the
real shape of board, rim and case. Each time the responses are computed again and the program stays. ADR-0009 adds the
strings' pull along their length at the end of M4, which gives the stage three forces per string to filter instead of
two.

## 8. In the engine

The stage reads the strings' forces at the end of each step and gives nothing back. It cannot disturb the energy
balance of the strings and the board, so the engine's energy checks stay as they are and the stage lies outside them,
as ADR-0003 asks in its requirement 9. The noise of the case and the transducer of the resonator mode come in as
further inputs with responses of their own.

Four layers of blocks do the work, with FFTs of 128, 256, 1,024 and 8,192 samples. The first layer has to be ready at
once, the others 128, 512 and 3,648 samples after their input is complete. Their work is split into parts. The parts
of a block fall due one after the other, evenly by their cost over the time until the layer's next block, which is
128, 448 and 3,584 samples. Each part depends on nothing but its inputs, so any thread may compute it. What falls due
within the same block of the host belongs to that block's job. On the live board of ADR-0012, with its two groups of
threads, it goes to the board's group, which then needs four threads (1.4). What falls due later goes to a second
class of work, which the workers take up between the blocks, and which the audio thread computes itself if it is still
missing when it is needed. ADR-0003 reserved this class in its requirement 6 and left it unbuilt. M4 has to build it.

ADR-0003 also left open how much the audio thread may have to do in one block when no worker helps. If the blocks of
the host are a multiple of 64 samples, it is the average cost of section 4.5 and at most one part more. The largest
part is one FFT of 8,192 samples over eight points, 0.15 ms, which is 6 % of a block of 128 samples. With shorter or
odd blocks one block of the first layer can come on top, 0.3 ms for eight microphones. While a pair fades, it is
computed twice, which takes about 20 % of a core more.

At 96 kHz the blocks have twice as many samples and last as long, and a table is half as large again. At 44.1 kHz they
have as many as at 48 kHz, and the first sound comes 1.6 ms after the string.

The FFT is written in-house, and all sums run in a fixed order, so the output does not depend on the number of threads
(T21). A live run and an offline render of the same events agree bit for bit if the same board carries the strings, if
the events fall on the same samples of the stage's longest block (3,584), and if no table came late.

A filter table takes 18 MB. The tables lie in a pool of ten, eight and two for fades, which is allocated with the
plan. The four responses of a place, 39 MB in single precision, belong to the builder and never to the audio thread.
The stage sleeps when its inputs have been silent for 3.1 s. A reset only marks the past inputs as void, because
clearing them would take too long.

## 9. Tests

| | Test | Passes when |
| --- | --- | --- |
| 1 | the stage against the direct sum of exact responses, on the passage, with white noise, and for every string alone | error below −50 dB to 11 kHz on the passage; −38 dB to 11 kHz and −34 dB to 20 kHz with noise; −30 dB to 5.6 kHz and −25 dB to 11 kHz for a string alone |
| 2 | the FFT against the direct sum, and there and back | below 10⁻¹⁴ of the largest bin |
| 3 | patterns, with plane waves from every side; proximity, with a small source at 10 cm | within 0.01 dB and 0.1 dB of the formula |
| 4 | proximity over the full board | within 1 dB of the table in 2.2 |
| 5 | kinds against published plots, and against the Surrey data if we may use them | within 1.5 dB to 4 kHz and 2.5 dB to 10 kHz, but for the two exceptions of 2.3 |
| 6 | the strings' own sound over an endless mirror | at the partials within 1.5 % of the direct sum over the string |
| 7 | time | the first sound arrives at the travel time, to the sample, from half a metre on |
| 8 | a change of pattern, place and lid under a held chord | no click (T10's detector); within the times of section 5; after the fade equal to the new state's own render, to rounding |
| 9 | the pair outputs | their sum with the mix's levels and pans is the main output, to rounding |
| 10 | threads | T21's list with the stage on |
| 11 | the solver of the air | a moving plate within 2 % of an independent solution, with nine elements to a wave; source and receiver exchanged, within 4 % |
| 12 | energy | the power that leaves through a surface round the piano is the power that the board gives to the air, up to 500 Hz within 3 %, for every state of the lid (the shut one between the tones of its case), and with the push of the air never more than the string puts in |
| 13 | cost | the table of 4.5 within 15 %, on the reference machine |
| 14 | the start of loud notes from C4 up, 20 cm over the strings, by the measure of 3.6 | within 3 dB of the mean of the two recorded grands in the octaves of 1 and 2 kHz, after 1, 2, 3 and 4 ms; with a computed board (ADR-0010) in that of 4 kHz as well |

## 10. Text for DESIGN.md

DESIGN.md has carried this text since 2026-12-23. The line numbers are those of `main` at 38d15c4, before the change.

| Line | New text | Question |
| --- | --- | --- |
| 95 | `-> Radiation and mics (bridge forces filtered by each mic's transfers; lid, rim, floor, travel time, air absorption)` | Q1 |
| 99 | "resonators radiate to the mics" becomes "the output stage takes the ports' forces, or the modes' motion, to the mics" | Q1 |
| 229, "the mics' weights come from the near-field Rayleigh integral at the mic positions (ADR-0004)" | adds: "until M4; from M4 on the mics hear the board through the filters of ADR-0007" | Q1 |
| 230, "Until the full board runs in real time, the plugin keeps the simplified board ..." | adds: "From M4 the mics hear the full board through ADR-0007's filters whichever board carries the strings, and the simplified board's delay network is no longer mixed into the output." (ADR-0012 changes the same line.) | Q1 |
| 240-243, "Lid and mics" | the four bullets below | Q1-Q5 |
| 289 | "No lookahead anywhere in the audio path, and no FFT except in the one-way microphone stage, whose delay lies within the sound's travel time (ADR-0007)." | Q1 |
| 468 | "lid" leaves the examples of Tier B, as in ADR-0014 | Q4 |
| 502 | "stereo, and four optional stereo outputs for the microphone pairs" | Q5 |
| 521, 623, 627 | the board tool writes the modes' shapes over the board's face; the core gets `output/mic_stage` and an FFT; a new tool `air` holds the solver and the builder | Q1 |
| after 540 | a row "Microphone stage, piano: 2, 4, 8 microphones" with "41, 58, 103 % of a core" | Q1 |
| after 587 | a row T31, microphone stage: section 9's tests (T24 to T30 are the strings', ADR-0006 and ADR-0009) | Q1 |
| 599, M4 | scope adds: "the microphone stage (ADR-0007): eight microphones, eight kinds, listed places, four lid states, the strings' own sound, four pair outputs"; done: "T31 passes" | Q1-Q5 |
| after 599 | a step M4b, "Free placement": the solver in the builder, any place, any lid angle; done when T31's test 8 passes for a new place and a new angle | Q2 |
| 605, M10 | "lid and mic radiation" becomes "the mics' filters for the FEM body and case" | Q2 |

ADR-0003 (4.9 and requirements 6, 8, 9 and 10) and ADR-0004 (questions 4 and 10) speak of weights per mode for the
microphones. Each has a line that points here for M4 and later.

The section "Lid and mics" becomes:

- A mic reads the air's pressure and velocity at its place; its pattern and direction are mixtures of these four
  signals, its kind two curves over frequency. Eight mono mics, linked as four pairs.
- The mics hear the board through transfers from every string's landing place on the bridge, computed off the audio
  thread with the lid, the rim, the floor, the air's push on the board and its absorption (boundary elements by
  reciprocity below 2 kHz, geometry above, until the elements reach further), and applied by a one-way partitioned
  convolution whose delay lies within the travel time. The same filters carry the strings' own sound. The case's sound
  enters as further inputs.
- Mic positions at M4: hammers, tail, open side, audience, player, under, each with a left, a middle and a right
  point; the lid and the floor for boundary mics, the board for contact mics; any place with M4b. No room: the mics
  hear the piano on a hard floor in the open.
- Lid states: shut, short stick, long stick, off; any angle with M4b. A change of mic or lid fades in; no string or
  mode is touched (ADR-0008 adds what the lid does to the strings, and mics inside the shut case).
- Outputs: stereo, plus four optional stereo outputs, one per mic pair.

## 11. Other ways, and what is open

One loudness and one delay per mode is the simplest form and needs no FFT. It was answer (b) of question 1. A delay
for each path, straight, by the lid and by the floor, sounds like its natural repair, but 4.2 shows how little even
eight delays gain. One response per mode would be as exact as one per force, but it leaves 7,835 signals to filter.
Four signals per place, filtered live and mixed afterwards, would make turning a pattern free, at up to four times the
cost of every microphone at all times. A program that follows the air wave by wave needs hours of work for each second
of sound [5].

Four points are still open.

1. Above 2 kHz our filters leave out the waves that bend round edges (3.2). For the places of M4 the elements can be
   taken to 4 kHz in about five hours of computing per lid state (estimate). Beyond that it takes a faster form of the
   same method, such as the one with which Yamaha's published model reaches 12 kHz [6].
2. The outline of the piano is still a box with a flat, smooth board. M10 brings the real shape. Nor is there an iron
   frame over the board. A rough test, with a solid sheet along the border and four struts, changed levels between 250
   Hz and 1 kHz by 1 to 7 dB, and the effect of the lid on them as much. A real frame has holes and will do less.
3. One recorded grand is little to go by (3.6). There are also published measurements of a grand piano's directivity
   and of levels close to the strings [2] [8] [9], but the only one we know that gives the force at the bridge as well
   was made on an upright [11]. A real instrument with microphones at measured places would settle most of this.
4. The strings' forces come from the engine's step. Their upper partials fall short by 0.4 dB at 8 kHz and 1.7 dB at
   16 kHz until ADR-0004's question 9 is built.

## 12. Questions and answers

Answered on 2026-12-23. You wrote "yes to all your recommendations for the current open decisions", and questions 1
and 2 were two of them: 1 (a), 2 (a). The three minor ones were decided the same day, also as recommended, under your
permission to settle minor changes without asking: 3 (a), 4 (a), 5 (a). The questions stand here as they were asked.

### 12.1 For you

**Q1. How are the microphones computed while you play?**

- (a) The strings' forces, filtered by the way through board and air (section 4), from M4 on. This follows our full
  calculation within 0.1 dB. Above 2 kHz that calculation is itself still rough (3.2). It takes 41 % of one core for
  two microphones, 58 % for the four that are on by default and 103 % for eight, and up to 0.5 GB of memory. Beside
  the live board of ADR-0012 four microphones need all eight performance cores of this Mac (1.4). The sound comes 1.5
  ms after the string at the earliest. It brings work into M4 that DESIGN.md has at M10, and it needs an FFT, which
  DESIGN.md forbids in the audio path because it can make the sound late and the load uneven. Section 8 shows how both
  are avoided. Section 4.7 has the cheaper settings for live playing.
- (b) One loudness and one delay per mode, as DESIGN.md has it. It is simpler and needs no FFT. On the full board it
  takes 14 to 37 %, and next to nothing on today's simplified board. A typical partial is 3 to 4 dB off, and one in
  ten by 10 dB or more.

*We recommend (a).* You can hear one passage in (a) and in (b): `5_2m_exact.wav` and `5_2m_modal.wav`.

**Q2. When can you put a microphone anywhere?** At M4 you choose from the eighteen places of section 6. To drag a
microphone freely, the plug-in must solve the air around the piano itself, in the background. On this machine that
takes about six minutes on the eight performance cores for each new lid angle, and then about ten seconds for each new
place. The solution of one lid angle takes 4 to 8 GB on the disk.

- (a) As a step of its own right after M4. The solver exists as a test program and passes its checks. It has to become
  a part of the plug-in, with a cache on the disk, the handling in the interface, and a way to leave the audio alone
  while it works. The resonator mode, the preparations, drums and winds come later by this step. When M10 brings the
  real outline of the piano, all places are computed again.
- (b) At M10, with the board of its real shape, as DESIGN.md has it. Until then you have the places of the list.
- (c) At M10, but with a longer list at M4. Each further point adds 6.4 MB to the plug-in for the four lid states, so
  fifty of them make about 320 MB.

*We recommend (a).* You asked on 2026-12-13 to keep the order for now, so the decision is yours.

### 12.2 Minor ones

**Q3. How many microphones, and which kinds?**

- (a) Eight, linked as four pairs, with the eight kinds of 2.3 under plain names. Each one in use takes about 10 % of
  a core and 40 MB.
- (b) Four, as two pairs, with the same kinds. They take 58 %, and for a moment 20 % more while a pair fades.

*We recommend (a).* What is switched off costs nothing.

**Q4. What does the lid do?**

- (a) Four states at M4: shut, short stick, long stick, off. A change is heard after a quarter of a second, one pair
  after the other, and fades in while the notes ring on. Any other angle comes with Q2. A controller or an LFO can no
  longer sweep the lid, as DESIGN.md had planned. The shut lid is the least certain of the four. Its treble may be too
  weak by some dB, it is rigid and tight where a real one swings and leaks, and no microphone can stand inside the
  case before ADR-0008.
- (b) As (a), but without the shut lid until ADR-0008 is built.

*We recommend (a).*

**Q5. Outputs.**

- (a) The stereo output, plus four optional stereo outputs, one per pair of microphones.
- (b) Eight optional mono outputs.
- (c) Stereo only.

*We recommend (a), because every host handles stereo outputs.* The answer changes the plug-in's outputs, which hosts
remember with a project, so it should be settled once.

## 13. The microphones that you play with (M3)

Added on 2026-12-25. On 2026-12-24 you put playing live first, "with mics, full soundboard, and air included", so the
microphones come in M3, on the live board of ADR-0012. This section says how, and what they cost. It was tried with
programs beside the engine first. The filters, the builder that makes them and the part that follows the hand are in
the core now. The piano does not use them yet. Nothing that was decided above changes. A render keeps the filters of
section 4, one for every string.

### 13.1 In short

You take a microphone with the mouse and move it, and you hear it move. Its new sound follows the hand by about a
tenth of a second, and while you go on dragging the filters are made anew ten to twenty times a second. A change of
its kind, its pattern or its aim takes the same way and as long. A microphone can stand anywhere within five metres of
the piano, over the strings, beside it, in the audience or under the board, but not nearer than 8 cm to a surface.

| | One microphone | Four |
| --- | --- | --- |
| while they stand still, for each sample on one core | 2.8 to 3.0 µs | 5.0 to 5.8 µs |
| while one of them moves | 3.0 to 3.4 µs | 5.3 to 5.8 µs |
| the same as a share of a performance core at 48 kHz | 13 to 16 % | 24 to 28 % |
| and for each new place, on one performance core | 40 to 54 ms | 40 to 54 ms |

Filters and builder were timed on this ADR's machine on 25 December while other programs kept it busy. Each number is
the fastest of many rounds, for the builder the sum of its parts' fastest. With the filters of section 4 one microphone
took 6.7 µs and four took 12.2 µs, and a new place took ten seconds on eight cores.

### 13.2 Fewer filters

Section 4 filters the force of each string by itself, up and down and across, because close neighbours on the bridge
do not sound quite alike in the top octaves. The live board gathers the forces of all strings onto 184 points of the
two bridges before it does anything else with them (ADR-0012, 3.2). The microphones take them from there.

The bridges cannot move in 184 different ways at every pitch. Below 300 Hz the board swings in a few large waves, and
26 patterns describe how its bridges move, up and down and across, to within a hundredth. At 1 kHz it takes 43 of
them, at 4 kHz 88 and at 14 kHz 176. We put the patterns in this order, so that whatever is low needs the first few
only. The filters begin with all 176. After 5 ms the highest tones have died away and 144 are enough, after 21 ms 96,
and after 0.16 s 48.

The price is paid at the very top. The patterns leave out −40 dB of what a string does at 4 kHz, −25 dB at 9 kHz and
−14 dB at 13 kHz. The strings' own sound (3.5) suffers most, since it differs from string to string. It counts only
close to the strings and above 8 kHz, where the octave of 16 kHz loses up to 5 dB without it. The live version leaves
it out for now, and a render has it.

### 13.3 A table in a twentieth of a second

What takes time when a microphone moves is not the filtering but the making of the filters. They say what one newton in
each pattern brings to the microphone at every frequency, over board, lid, rim and floor. The exact way solves the air
anew for the new place and takes ten seconds. Four observations make it fast enough to follow a hand.

**Below 2 kHz the air can be solved once for all places.** One solution of the boundary elements, with the board as the
source, holds the pressure on all surfaces, and from that the sound at any place follows by a sum. Most of such a
solution is of no use to a microphone. At 500 Hz the elements tell 190 motions of the board apart. What reaches the
air, as strong as the strings drive it, are combinations of 37 only. At 1 kHz there are 100 of them, and at 2 kHz 340.
And a few centimetres away from the surfaces, one to three thousand point sources on lid, rim and board give the same
sound as 20,000 elements. Together this leaves 200 MB for one state of the lid. A new place costs a sum over the point
sources, 7 to 8 ms in all.

**Above 2 kHz the straight ways can be found as areas and not point by point.** Seen from the mirror image of the
microphone behind lid, rim or floor, all ways to the board form a cone. Where it meets the board it cuts out a polygon,
less the shadows of what stands in between. For a microphone over the strings under the open lid there are 300 such
polygons. Each small piece of the board, one or two centimetres wide, then has a short list of arrivals, with a time
and a strength for each. One Fourier transform for each piece turns the list into frequencies.

**From one place the board shows only a little of itself.** At a high frequency any motion of the board can be split
into waves of up to 8,600 kinds, each with a number of half waves along the board and another across it. What a newton
in each pattern does to each kind never changes, so it is worked out once and kept, in 500 MB. But a microphone hears
strongly only those kinds whose sound happens to run its way. As soon as the program knows the pressure on the board it
sees which ones these are. One or two thousand of them bring all but a hundredth of the energy, and only those are
multiplied.

**The slow tones ring by themselves.** Below 3 kHz a mode of the board rings longer than such a calculation can hold.
There the 276 modes are stepped one by one, each driven by what the air makes of it, and what they still do after a
sixth of a second goes straight into the last blocks of the filters.

| Where the time goes, for a cardioid 30 cm above the board | at rest | while the hand moves |
| --- | --- | --- |
| the straight ways as polygons, and the pieces of the board that they cover | 2.7 ms | 2.7 ms |
| the lists of arrivals | 15.6 | 13.5 |
| their Fourier transforms | 10.0 | 5.3 |
| from the pieces of the board to its waves | 21.5 | 11.7 |
| from the waves to the patterns | 22.0 | 8.3 |
| below 2 kHz: the air's sources, the modes and what they still ring | 9.6 | 9.4 |
| all of it joined, cut into blocks and transformed | 5.6 | 5.3 |
| together | 87 ms | 56 ms |

Farther away there are fewer ways. On the open side, 1.2 m from the piano, the two sums are 69 and 45 ms, and 1.4 m out
on the other side, behind the lid, 56 and 36.

These are the times of the first program. The builder in the core does the same in 71 and 49 ms at the first of these
places and in 60 and 40 ms on the open side. All of this is for the board of this ADR with its 7,835 modes. The board of
the instrument itself has 10,143, and there a table takes 80 ms at rest and 54 ms while the hand moves.

### 13.4 How right it is

We compared these filters with the exact ones of section 4 at the ten places of this ADR, for the middle string of
every key, as an omni, a cardioid and two real kinds. The comparison uses the board of this ADR, for which the exact
filters exist. The error is the difference of the two sounds against the exact one, for a typical string.

| At rest | 80 to 350 Hz | to 1.4 kHz | to 2.8 kHz | to 5.6 kHz | to 9 kHz | to 11.3 kHz |
| --- | --- | --- | --- | --- | --- | --- |
| over the strings | −37 dB | −36 | −31 | −29 | −24 | −17 |
| beside and in front, up to 5 m | −38 dB | −33 | −30 | −26 | −22 | −15 |
| at the player's head | −37 dB | −33 | −27 | −26 | −21 | −15 |
| under the board | −33 dB | −34 | −31 | −29 | −26 | −18 |
| level of a single partial, typically off by | 0.1 dB | 0.1 | 0.1 | 0.2 | 0.3 | 0.8 |
| and one in ten by more than | 0.4 dB | 0.4 | 0.5 | 0.7 | 1.2 | 2.8 |
| level of a third of an octave, typically off by | under 0.1 dB | under 0.1 | under 0.1 | under 0.1 | 0.1 | 0.3 |

For comparison, above 2 kHz the exact filters themselves are 1 to 4 dB off at a single partial, because straight lines
do not bend round edges (3.2). So we do not expect you to hear a difference between a live microphone at rest and a
render of the same take, except for what 13.2 leaves out.

While the hand moves the builder takes fewer frequencies and fewer waves. Up to 3.7 kHz the sound is as right as at
rest. Above, the error is −12 to −17 dB up to 5.6 kHz and −10 to −14 dB up to 9 kHz, which puts a single partial
typically 1 to 1.5 dB off and a third of an octave 0.2 to 0.5 dB. At the player's head, where little treble arrives
straight from the board, the error above 3.7 kHz is nearly as large as the sound, and a third of an octave is about 2 dB
off. As soon as the hand rests the program makes the better table and fades it in.

### 13.5 While the hand moves

Every new table is faded in over 20 ms, and meanwhile the microphone is computed twice. Each layer of the filters goes
over at its own next block. The first one does so after 1.3 ms at the latest, and the last one, which holds only the
low ringing, after 75 ms. There is no waiting for the longest block any more (section 5). If places come faster than
tables, the builder takes the newest and forgets the others.

A table holds the sound from the first arrival on. The way from the board to the microphone is a delay behind the
filters, and it glides from place to place as section 5 has it. So the two tables of a fade are in step, and the
treble does not thin out in between as it would if two sounds with different delays were mixed. What one hears of the
way itself is the small bend of the pitch that a moving microphone really has. When the hand is faster than 0.6 m in a
second, the delay fades instead of gliding. The first sample leaves the filters 1.5 ms after the string at the earliest,
as section 4 has it. The front of the sound follows at 1.7 ms, because a table keeps eight samples free ahead of it for
the ringing at the edges of its bands. What comes in these eight samples is a ten-thousandth of the sound's energy.

The builder has threads of its own, which do not belong to the audio threads. A late table is a late change and never a
gap in the sound. The builder reads some hundreds of megabytes for every table, so it should run on the Mac's
efficiency cores, which have a cache of their own. Its work comes in pieces that do not depend on each other, so that
several threads can share it. However many they are, the table is the same to the last bit.

| One table, 30 cm above the board | 1 thread | 2 | 3 | 4 |
| --- | --- | --- | --- | --- |
| while the hand moves, on efficiency cores | 138 ms | 71 | 52 | 46 |
| at rest, on efficiency cores | 204 ms | 107 | 77 | 80 |
| while the hand moves, on performance cores | 52 ms | 27 | 22 | 16 |
| at rest, on performance cores | 75 ms | 45 | 34 | 28 |

How far is the sound behind the hand? We let a program drag a microphone for three seconds, with a new place every 8 ms,
as a mouse gives them. With four threads in the background there were 15 tables in a second. When a table arrived, its
place was 72 ms old in the median and less than 100 ms in 95 of 100 cases, which is the tenth of a second of 13.1. One
such thread alone gets 6 tables a second, and the sound is 159 ms behind. When macOS may also use performance cores that
are free, three threads make 43 tables in a second, 26 ms old. All of this was measured on the busy Mac.

How loud a microphone is made (section 6) has to be found for every new place too, and faster than one could listen to
music there. The program reads it off the new table. It adds up the squares of all its numbers, each with a weight for
how much of a piano's sound lies at that frequency and how well the ear hears it, which takes 0.2 ms. We held this sum
against a passage of piano music, played to an omni and to a cardioid at twenty places. The loudest of these is 22 dB
above the softest. The sum was off by 0.7 dB rms and by 1.3 dB at worst.

### 13.6 What M3 has and what it leaves

| M3 | M4 and later |
| --- | --- |
| up to four microphones, anywhere, movable while notes ring | eight |
| the kinds of 2.3 that hang in the air, with any pattern and aim | the averaging over a wide diaphragm; the boundary and the contact microphone |
| the lid on its long stick | its other three states, then any angle: a file of 200 MB for each, and about an hour of the solver |
| the main stereo output | an output for each pair |
| the board's sound | the strings' own sound in the live filters |

Since 2026-12-27 M3 has the outputs too (the note in section 6).

The listed places of section 6 stay as a menu, but nothing has to be computed for them beforehand. The 3 GB on the
disk and the quarter of an hour at the first start fall away. In their place there is one file for the board, 670 MB for
the instrument's own, and one for each state of the lid, 220 MB. Another board needs a file of its own, which is made
together with its table.

### 13.7 Tests

T31 (section 9) holds for these filters too, with the limits of 13.4 in place of those of its first test, and its
eighth for a place that moves under a held chord. New are three more. A table made twice from the same request is the
same to the last bit, on however many threads. While the hand moves a table is there within 0.1 s on one performance
core of the reference machine. And the builder allocates nothing and takes no lock once the microphones have been set
up.

### 13.8 A fault found on the way

The program for the straight ways (`bem/rays.cpp`) had lost most of those that run to and fro between the lower side of
the board and the floor, because it looked at the floor only every five metres. With all of them the octaves above 2
kHz are 0.1 to 0.4 dB louder beside and in front of the piano and 1 to 2 dB at the player's head. Over the strings and
at 5 m nothing changes. A single key at a single frequency moves by about 1 dB. The levels in section 3 are from
before, and these differences are smaller than what they are used for.

### 13.9 Beside the board

The filters run on the same threads as the modes of the live board. There the modes come first. They have something to
do every four samples, which is every 83 µs, and the strings wait for it. The filters have work every 64 samples only
and can do it in between, as long as none of it takes long. In their first form some of it did. The transform of the
longest block took 140 µs for eight patterns, and its way back 150 µs, during which the board would have had to wait.

So the work of a round, that is of 64 samples, comes in units of about 5 µs now. A round has four steps: the forces onto
the patterns, the transforms of the shortest blocks, their products with the tables, and the way back. The units of a
step do not depend on each other, so any thread that has nothing better to do takes the next one. The longer blocks go a
little further in every step. Their transforms advance by a pass or two at a time, several threads at one pass, and are
done long before the block is due. With one microphone a round has about a hundred units, with four about 160. On the
busy Mac 99 of 100 took less than 6 µs with one microphone and less than 7.5 with four, and the longest took 7 and 10
µs. The sound is the same to the last bit, whoever does which unit, and into however many the work is cut.

In the whole live piano, with four threads for the strings and four for the board, that leaves little of the cost to
wait for. With one microphone or with four a sample took 0.2 to 0.5 µs longer than without: 16.1 µs instead of 15.7
while nothing is struck and the dampers are down, 12.3 instead of 11.9 with the pedal down, and 17.7 instead of 17.4
just after a hard blow.

### 13.10 The board that is computed from its wood

Added on 2026-12-26. That day you chose the soundboard that is computed from its shape and its wood (ADR-0010), scaled
to the Steinway B. Its microphones are the same as those of the plate, made by the same tool and the same engine. Only
the air around it had to be solved better first, and the walls of the case had to become bent ones.

**Why straight lines do not do for this board.** The first piano's plate is stiff in every direction. At 2 kHz it swings
in waves of about 24 cm, and a wave in the air is 17 cm long there. A surface whose waves are longer than the air's
sends its sound off in one direction, much as a mirror does with light. So one may draw straight lines from the board to
the microphone and add up what arrives along them (3.2). The computed board has ribs, and from about 1 kHz on the wood
between two ribs swings by itself, across the grain, where it is soft. At 2 kHz half of its motion lies in waves
shorter than 15 cm, and two thirds in waves shorter than the air's. Such waves send off next to nothing. The air pushed
away by a hill slips into the valley beside it. What does get away comes to a good part from the edges of the board, of
the case and of the lid, where a hill has no valley to balance it. At an edge sound bends, and a straight line knows
nothing of that.

We held the straight lines against exact solutions at eight pitches between 1.7 and 4 kHz. All strings together come out
right within 1 or 2 dB, but a single one does not. What the straight lines miss is nearly as much as the sound itself,
and the level of one string at one pitch is typically off by 3.6 dB, in one case of ten by more than 10. That does not
get much better between 1.7 and 4 kHz.

**What we do instead.** For such a board the air is solved exactly up to 4.7 kHz. So the own tone of every string is
exact, even the highest one's at 4,186 Hz. It is done as it was below 2 kHz before (13.3), once for all places, and what
comes out is again a few thousand point sources that stand for the piano. Two things had to be found out for it.

*The elements have to follow the bent side.* The first solver covers board, case and lid with small squares, so that a
bent wall becomes a staircase. With eight squares to a wave, which is plenty for a straight wall, the staircase missed a
third to two thirds of the sound at 1.9 kHz. Triangles whose corners lie on the bent line, with a pressure that changes
evenly across each, miss 3 to 9 % of it with as many to a wave.

*The air rings longer than one would think.* Up there the board's own modes have died away after 20 to 40 ms. But the
sound runs to and fro between lid, board and floor. At 2 kHz about a hundredth of its energy is still to come 30 ms
after the first sound, and it dies away by some 6 dB in every 10 ms. How long a response one gets from a solution
depends on how closely its frequencies lie: with steps of 12.5 Hz it is 80 ms, 60 of them after the first sound. So 423
frequencies are solved, which takes two cores a night. That has to be done once for the outline of a case and a position
of its lid. Other wood, other ribs or a crown in the same case need no new night.

Above 4.7 kHz the straight lines stay. An exact solution at 8 kHz would need four times as many triangles, and sixteen
times the memory, which this Mac does not have. So for this board the same holds there as for the plate above 2 kHz
(3.2): an octave comes out right within some 2 dB, while a single partial is typically 3 to 4 dB off. No string has its
own tone up there, only partials. What would mend it is a model of the waves that start at the edges of lid and rim. It
can replace the straight lines later without a change to the program.

**The bent case.** Board and lid have the piano's own outline now, drawn with 13 corners that are nowhere more than 11
mm off the true line, and the rim follows it with a wall for each side. A finer drawing changes nothing that one could
measure. A microphone slides along these walls when one drags it, and the plug-in can draw them.

**Behind another board.** The filters ask the piano only for the force at the end of every string. So they work the same
behind the live board of ADR-0012 and behind a larger one. Which points of the bridges such a force goes to, and in what
shares, stands in the microphones' own file (`string.point`, `string.point_weight`). A board that has other points can
therefore use the same two files.

**How right it is.** Where the air is solved, the finished filters of the Steinway B's board, with crown and steel, have
been held against that solution itself, at every one of its frequencies, for all strings, at nine places, as an omni and
as a cardioid. The errors are what the filters add of their own. The table has the middle one of these eighteen
microphones.

| | 50 to 80 Hz | 80 to 350 Hz | 350 to 1,000 Hz | 1 to 1.5 kHz | 1.5 to 2.1 kHz | 2.1 to 3.3 kHz | 3.3 to 4.2 kHz |
| --- | --- | --- | --- | --- | --- | --- | --- |
| The error, below the sound | 50 dB | 53 dB | 48 dB | 44 dB | 39 dB | 38 dB | 34 dB |
| The level of one string at one pitch is off by, typically | 0.1 dB | 0.02 dB | 0.02 dB | 0.03 dB | 0.06 dB | 0.07 dB | 0.1 dB |
| ... in one case of ten by more than | 1 dB | 0.15 dB | 0.1 dB | 0.1 dB | 0.2 dB | 0.25 dB | 0.35 dB |

(Below 80 Hz, under the lowest tone of the board, next to nothing sounds, and a small error weighs much.) While the hand
moves the numbers are the same within 1.5 dB. From 4.2 kHz on the exact sound fades into that of the straight lines,
which have it for themselves at 4.7.

A tenth microphone stood right at the rim beside the treble strings, 20 cm up and 8 cm outside the board's edge. The
program lets none come nearer to a wall. From so close by, a few thousand point sources are a coarser picture of the
piano. The error lies 21 to 34 dB below the sound, and one string at one pitch is typically 0.2 to 0.4 dB off.

Where the straight lines are used, the filters have been held against the same lines worked out in another way: over the
11,824 points for which the board was computed, with all of its 8,006 modes, at ten places.

| | 4.3 to 5.5 kHz | 5.5 to 7.3 kHz | 7.3 to 9 kHz | 9 to 11 kHz | 11 to 13 kHz |
| --- | --- | --- | --- | --- | --- |
| The error, below the sound | 25 dB | 25 dB | 22 dB | 20 dB | 17 dB |
| The level of one string at one pitch is off by, typically | 0.3 dB | 0.3 dB | 0.4 dB | 0.5 dB | 0.7 dB |
| ... in one case of ten by more than | 0.9 dB | 1.0 dB | 1.4 dB | 1.8 dB | 2.9 dB |

That is as good as for the plate (13.4). While the hand moves the tables are rougher up there, as the plate's are: the
error lies 16 to 18 dB below the sound up to 7.3 kHz and 9 to 11 dB up to 13, which puts a single partial typically 0.7
to 2 dB off. As soon as the hand rests the better table fades in.

**What it costs.** The Steinway B's two files take 625 MB for the board and 396 MB for the air with the lid open (the
plate's 670 and 217). Once the air has been solved, the tool makes both in under four minutes. The program that makes
the tables keeps 104 MB in memory (91 for the plate). For a new place it needs one performance core for 75 to 98 ms when
the hand rests, and for 51 to 64 ms while it moves, on the busy Mac (the plate 57 to 100 and 36 to 56).

### 13.11 The pull along the strings

Added on 2026-12-29. A string that is struck hard gets longer and shorter while it swings. So it pulls its bridge along
itself too, and that pull carries much of the metallic sound of the bass (ADR-0009). The small live board leaves it out.
The full piano is to have it, and a listener hears that piano only through the microphones' filters. So the filters have
to know what a pull in this direction does.

**What is new.** The bridges get patterns for this direction, found in the same way as the others (13.2), and each of
them has answers of its own in all grids and bands. The air around the piano need not be solved again. Its solution says
what sound a given motion of the board makes, and it does not ask what has set the board moving. All that the tool needs
besides is how far each of the board's modes moves the bridges along the strings, and the table of the computed board
has that.

The two kinds of patterns are kept apart. A pull along a string moves only those that are made for it, and what the
files say about the pulls up and down and across stands there as before, number for number. So one pair of files does
for both boards. The small live board asks for two directions and sounds exactly as it did. The full piano asks for
three.

**How many.** The small live board gathers the strings' forces on 68 points of the Steinway B's bridges for the pulls up
and down. The same 68 serve for the pulls along the strings as well. At first sight fewer would do. The full board and
its strings settle their moves among themselves (ADR-0021), and for that 24 points are enough in this direction. For a
microphone they are not. Of the patterns that the 68 points can make we keep 48. (For the concert grand it is 83 points
and 56 patterns.) The table says how far below the sound of all these pulls together the part lies that is left out, for
the middle one of the places and pitches.

| | 50 to 300 Hz | to 1 kHz | to 2.1 kHz | to 3 kHz | to 4.7 kHz | to 7 kHz | to 9 kHz | to 14 kHz |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Steinway B, 48 patterns | 53 dB | 51 dB | 47 dB | 42 dB | 37 dB | 34 dB | 21 dB | 9 dB |
| Concert grand, 56 patterns | 55 dB | 52 dB | 46 dB | 42 dB | 35 dB | 31 dB | 20 dB | 12 dB |
| Steinway B, 24 points | 21 dB | 19 dB | 15 dB | 8 dB | 6 dB | 6 dB | 5 dB | 4 dB |

The other two directions have 67 patterns each, nearly all that their points can make. This one can do with fewer,
because a newton along a string is itself the softer one: up to 1 kHz it sounds 8 to 30 dB softer than a newton down,
and above that 2 to 8 dB. The filters begin with all 48. They go on with 32 after 21 ms, when the highest tones have
died away, and with 16 after 0.16 s.

**What it costs.** The filters have a third more patterns to do, but only while a piano with this pull is heard. A new
place takes the builder a fifth longer: 92 to 118 ms of one performance core when the hand rests and 61 to 75 while it
moves, where two directions take 74 to 98 and 50 to 63 (on the busy Mac). It keeps 124 MB in memory instead of 104. The
two files of the Steinway B grow from 1.02 to 1.40 GB.

**How right it is.** We have held the finished filters of the Steinway B against the exact sound as in 13.10, at the
same places. This time the sum was made with each string's own motion, so what the patterns leave out counts too. From
80 Hz to 4.2 kHz the error lies 32 to 40 dB below the sound for the middle one of the strings and microphones, and at
one pitch a string is typically 0.1 dB too loud or too soft. While the hand moves it is the same within 1.5 dB. Right at
the rim the error lies 19 to 30 dB below the sound. Above 4.7 kHz, against the straight lines, it is 25 dB at first, 23
dB up to 7.3 kHz, 16 dB up to 9 and 9 to 7 dB beyond.

The pulls up and down and across have the same tables as before, bit for bit, whether the files know the third direction
or not, and whether one asks for it or not.

## Notes and sources

1. Modartt, *Pianoteq 9 - User Manual*, section 12, modartt.com/user_manual.
2. DPA Microphones, "Source-dependent proximity effect in microphones" (E. B. Brixen), and "Piano sound fields and
   miking implications", dpamicrophones.com/mic-university.
3. G. Torio and J. Segota, "Unique Directional Properties of Dual-Diaphragm Microphones", AES preprint 5179, 2000.
4. "Multi-Angle, Multi-Distance Microphone Impulse Response Dataset", University of Surrey, version 1.0.0, doi
   10.5281/zenodo.4633508, CC BY 4.0.
5. The physics roadmap's estimate (its evidence A7): 53 hours per second of sound with finite differences to 20 kHz,
   1.1 hours with rectangular decomposition on a graphics processor.
6. Tominaga and Sato (Yamaha), "Time-Domain Simulation using Component Mode Synthesis for a Piano", preprint, 2026,
   doi 10.21203/rs.3.rs-9307819/v1.
7. T. Terai, "On calculation of sound fields around three dimensional objects by integral equation methods", J. Sound
   Vib. 69(1), 1980, after A.-W. Maue, 1949.
8. M. Brandner, N. Meyer-Kahlen and M. Frank, paper 301 of DAGA 2020 (Deutsche Gesellschaft für Akustik): a grand in a
   studio, 22 microphones at 2 m, lid open and shut.
9. J. Meyer, *Acoustics and the Performance of Music*, Springer, 2009, section 4.5. The book is not openly available,
   and we have read excerpts only.
10. University of Iowa, Electronic Music Studios, *Musical Instrument Samples*,
    theremin.music.uiowa.edu/MISpiano.html: Steinway & Sons model B, recorded in 2001 with two Neumann KM 84, 8 inches
    over the bass and the treble strings.
11. K. Wogram, "The strings and the soundboard", in *Five Lectures on the Acoustics of the Piano*, Royal Swedish
    Academy of Music, 1990, speech.kth.se/music/5_lectures/wogram/inputimp.html, figure 5.
12. A. Holm, *Salamander Grand Piano V3*, a Yamaha C5, sixteen loudness steps, CC BY 3.0, distributed by FreePats,
    freepats.zenvoid.org.
