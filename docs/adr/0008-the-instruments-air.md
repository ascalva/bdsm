# ADR-0008: The instrument's air: what acts back on the board, the drumhead and the bore

- Status: accepted on 2026-12-23, the day it was proposed. The owner approved all three questions as recommended
  (section 12). Nothing here is built.
- Scope: how the air acts back on whatever moves it, a soundboard, a drumhead, a guitar's top; the air shut in under a
  lid, between two heads or behind a sound hole; and the one form in which the engine holds all this, for the piano,
  the drums, guitars and winds. Of the milestones named here, M4 is the next one, M7 brings the drums, M9 the winds,
  and M10 a piano computed from its real shape.
- Not here: what a microphone hears (ADR-0007), the time that sound needs from one drum of a kit to the next
  (ADR-0015), the room.
- Evidence: `artifacts/adr0008/`, on the machine that made it. Its `INDEX.md` names the script behind every number of
  this text. A number in brackets, such as [3], points to the notes in appendix B.

## 1. In short

A kettledrum has a pitch and a tambourine has none, although both are a skin stretched over a ring. Two drumheads on
one shell sound like one drum, not like two. A guitar without its hole loses its bass. In all three it is the air that
makes the difference. It hangs on to everything that moves and makes it heavier. It carries energy away as sound.
Where it is shut in, it pushes back like a spring and has tones of its own.

The engine leaves this out so far. The board of the piano moves as if in empty space, and only the microphones know
that there is air. This ADR says how the air comes in, once for all instruments.

| | Without the air | With it |
| --- | --- | --- |
| piano, lid open | the board's lowest tone lies at 40.2 Hz; the fundamental of E2 is gone after half a second | 34.6 Hz; 13 s; the lowest octave of the board's sound is 1 to 5 dB softer |
| piano, lid shut | nothing changes for the strings | the same fundamental rings for 26 s; below 120 Hz about half of the partials ring more than twice as long or less than half as long as with the lid open |
| kettledrum | tones at 1 : 1.34 : 1.67 : 1.98 : 2.29, no pitch | 1 : 1.51 : 1.99 : 2.46 : 2.92, close to 2 : 3 : 4 : 5 : 6, a pitch |
| a tom with two heads (example) | two heads, 233 and 255 Hz | one drum, 191 and 297 Hz |
| a guitar (example) | the top alone, 150 Hz | 107 and 193 Hz |

A word on the boards. A soundboard can vibrate in thousands of ways, its *modes*. The engine reads their pitches,
losses and shapes from a *table* that is made beforehand. The *full board* has all of them and plays in renders. The
*live board* of ADR-0012, a lighter copy for playing, is not built yet. Both get the air. The simplified board, on
which you play today, stays as it is. So what you play live changes only when the live board arrives.

### 1.1 What was decided

Two questions needed your word. The first changes what you hear, and the second is a rule of the engine. You answered
both on 2026-12-23 as we recommended. Section 12 has them in full.

| Question | Decided | The price |
| --- | --- | --- |
| Q1 When do the strings of the piano begin to feel the air? | with the next table of the full board, and from M4 on in every state of the lid | the bass of all renders on the full board changes, and M4 needs a table of the board for each state of the lid |
| Q2 May the engine get a new kind of joint, between something that moves and the air? | yes, to be built with the drums (M7) | a fourth kind of junction beside the three that the engine has |

A minor question was settled the same way: a shut lid acts back on the strings up to 1 kHz (Q3).

### 1.2 What it costs

For the piano it costs almost nothing while you play. The air goes into the board's table, which is computed
beforehand. With the lid open the table grows by 20 to 40 modes. With the lid shut it grows by about 110, which make 3
% more work for the live board. For a drum the air between its heads takes 2 to 6 % of a core in our test program,
which nobody has tuned yet, with 150 modes for each head.

## 2. What the air does

### 2.1 It is heavy

A board that moves pushes the air before it aside, and pulls after it the air behind it. This air moves with the board
and has to be set in motion with every swing, just as if some of it were glued on. Physicists call it *added mass*. A
piano's board is heavy, about 5 kg for each square metre, and the air adds a third to the slowest motions and a few
per cent to the fast ones. The lowest tone of the board falls by two and a half semitones, those near 100 Hz by one.

A drumhead is a different matter. The skin of a kettledrum weighs 0.26 kg per square metre, less than the air that
moves with it. Its main tone, in which one half of the skin goes up while the other goes down, falls by 7 semitones.
The higher ones divide the skin into more and smaller parts, which move less air. They fall less, the fifth of the row
by only 3. This unequal push is what sorts the tones of the kettledrum into the harmonic order that we hear as a
pitch.

### 2.2 It carries energy away

Whatever makes a sound pays for it. A drumhead that moves up and down as a whole radiates so well that its tone is
gone after two tenths of a second. That is why a kettledrum is struck near the edge, where the stroke hardly moves it
as a whole, and why its lowest tone is heard only as the thump of the attack. The board of a piano radiates most of
its low tones badly, because air slips round the rim from one side to the other, and pays little for them.

### 2.3 Shut in, it is a spring

Air that cannot get away is pressed together. If a surface pushes the volume $\Delta V$ into a closed space of the
volume $V$, the pressure rises by $\rho c^2\,\Delta V/V$, with the density $\rho$ of the air and the speed of sound
$c$. Under the shut lid of a grand lie some 0.6 cubic metres. They hold the lowest motion of the board back more
strongly than the board itself does.

### 2.4 It has tones of its own

A closed space also has resonances. Under the lid the sound runs to and fro along the length of the piano, and the
first of these tones lies at 82 Hz. Up to 1 kHz there are 118 of them. Where such a tone lies close to one of the
board, neither is left alone. They push each other apart and become two new tones, each of them partly wood and partly
air.

### 2.5 An opening is a plug of air

The air in a sound hole or in the port of a kick drum is too short to be pressed together. It moves to and fro as one
piece. Together with the spring of the air behind it, it makes one more tone, the low one that a guitar owes its bass
to.

## 3. How it is computed, and how far it can be trusted

### 3.1 The answer of the air

All of this fits into one quantity. Let the surface of the instrument move in some pattern with a certain speed. The
air answers with a pressure on it, and because the air is linear, twice the speed gives twice the pressure. The answer
depends on the frequency and is called the *impedance* of the air, $Z(\omega)$. One part of it keeps step with the
speed. That is the part that takes energy out, the sound and the losses on the way. The other part is a quarter of a
swing ahead or behind, and is mass or spring. The board can move in many patterns, so $Z$ is a table with a row and a
column for each: what the motion in one pattern does to another.

Two properties of this table matter later. It is symmetric, which is the reciprocity of ADR-0007 once more. And its
first part can only take energy and never give any. An engine that respects both cannot blow up on account of the air.

### 3.2 For the piano

We used the solver of ADR-0007, which cuts all surfaces of the instrument into small pieces and lets the sound bend
round every edge. This time the board itself is the source. For 294 patterns of motion, and for each state of the lid,
we computed the pressure on the board every 2.5 Hz up to 600 Hz and every 10 Hz up to 1.2 kHz (`bem/impedance.py`).

The shut box gives a good test. The air in a rigid box is simple enough for a formula, and the solver knows nothing
about the formula. When we subtract the one from the other, all resonances of the box must vanish and leave the smooth
answer of the air outside. They do: seven eighths of the roughness over frequency go away, and at the tones of the box
up to 160 Hz the strongest entries of the two tables agree within 4 %, at 350 Hz within 12 %, the air outside included
(`bem/cavity.py`). With pieces of 4.5 cm in place of 2 cm the answers to the slower half of the patterns typically
change by 3 % at most, those to the fastest by 6.5 % (`bem/converge.py`).

This test also gives us the better numbers. Under the shut lid we take the formula inside, and the solver's answer,
smoothed over frequency, only for the air outside.

### 3.3 For a drum

For drums there are measurements. T. D. Rossing measured a 26-inch kettledrum of 140 litres [1]. We computed such a
drum with the air above the head and in the kettle, and tuned the skin once, so that its main tone lies at 150 Hz as
his did (`ports/timpani.py`). Everything else follows.

| Tone: lines across the skin that stand still, and circles | (1,1) | (2,1) | (3,1) | (4,1) | (5,1) |
| --- | --- | --- | --- | --- | --- |
| computed | 150 Hz | 226 | 299 | 369 | 438 |
| measured [1] | 150 Hz | 227 | 299 | 366 | 434 |

The largest difference is 1 %, a sixth of a semitone. The source prints a sixth tone of this row as well, (6,1) at
3.08 times the first or 462 Hz, where we compute 506. It would lie only 28 Hz above the fifth, while all the others
are about 70 Hz apart. We do not know whether this is a slip in the printed table or something that our drum lacks.

## 4. How the air gets into the engine

The engine knows only one kind of thing that can sound: a bank of modes, each of them a mass on a spring with some
loss. The air can enter it in two ways. We use both, each where it belongs.

### 4.1 Folded into the modes

When nothing about the air changes while you play, the instrument and its air are one thing with modes of its own.
These modes can be computed beforehand. Every one has its frequency, its loss and its shape, and the engine runs them
as it runs the modes of the bare board. We call this *folding*. It costs next to nothing at run time.

To find the modes we look for the frequencies at which the board and the air together can move without being pushed
(appendix A.2). The air makes this harder than usual, because its answer changes with the frequency. Below 1 kHz the
board alone has 64 modes. With its air it has 65 when the lid is open and 182 when it is shut. The additional ones
belong mostly to the air.

A table for the engine has to be simpler than these modes in two ways. In a true mode with losses, not all parts of
the board pass through zero at the same moment. The modes of the engine can only do that. And between its tones the
board loses a little more to the air than any of its modes says, because a slow mode that is shaken faster than its
own pitch radiates better than at its pitch. So we enter the modes that are far from simple as two, add a few broad
ones for what is lost between the tones, and leave out those that add next to nothing. Then we move frequencies,
losses and shapes a little until the motion of the bridge fits best. The table has 87 modes with the lid on its long
stick, 98 on the short one, 84 without the lid and 172 when it is shut. This is what remains.

| Error of the bridge's motion, typical and one key in ten | 40 Hz | 63 Hz | 100 Hz | 160 Hz | 250 Hz | 400 Hz |
| --- | --- | --- | --- | --- | --- | --- |
| folded, lid open | 1, 3 % | 1, 3 % | 7, 37 % | 5, 11 % | 8, 15 % | 7, 9 % |
| folded, short stick, the worst of the four | 2, 4 % | 3, 4 % | 13, 31 % | 5, 12 % | 10, 17 % | 8, 13 % |
| folded, lid shut | 1, 4 % | 4, 8 % | 3, 14 % | 3, 14 % | 5, 13 % | 4, 7 % |
| each mode with its own mass and loss of air only, lid open | 7, 8 % | 4, 15 % | 20, 58 % | 40, 49 % | 17, 25 % | 13, 19 % |
| the same, lid shut | 36, 101 % | 35, 67 % | 63, 95 % | 83, 99 % | 49, 80 % | 28, 47 % |
| the board without its air, lid open | 345, 401 % | 182, 193 % | 138, 146 % | 113, 131 % | 104, 125 % | 105, 122 % |

The fourth and fifth lines are the form that DESIGN.md and our earlier study had in mind, in which every mode gets a
little heavier and loses a little more. With the lid open it is a rough approximation. Under a shut lid it fails,
because there the air ties the modes of the board together. The last line shows how far today's engine is from this
calculation. An error of 100 % says that the bridge moves in another way altogether, because the tones of the board
lie elsewhere.

What one hears of such an error is how long the partials ring. On the four tables eight partials in ten below 800 Hz
ring 0.91 to 1.07 times as long as they should, the worst 0.55 and 1.36 times (`coupled/ring.py`).

We fold up to 1 kHz, where the typical error of the bridge's motion has grown to 12 to 14 %. Above that the air lowers
the board's modes by less than 5 cents, and from 1.1 kHz on by less than one. What it takes there is contained in
their loss (5.1).

These are the numbers of the test programs with which this ADR was written. The step that the board's table really takes
is `tools/bdsmtools/air/fold.py`, written afterwards for the three open states of the lid. It looks for the same modes
and differs in two ways. A tone that rings keeps its pitch and its loss, where the first fit was free to move it. And
the bands do not end right at a mode, so that the typical error at 1 kHz is 4 to 6 %. The other errors are as
in the table or smaller.

### 4.2 The air as a body of its own

Folding fails where something between the instrument and the air changes. A drummer tunes one of the two heads. A
pillow goes into the kick drum. A reed opens and shuts. For these cases the engine holds the air as a second bank of
modes beside that of the skin, and joins the two while they run.

A closed space of air fits the engine's modal bank better than one might expect. A string answers a *force* with a
*speed*. A space of air answers a *flow of volume* into it with a *pressure*. If we let the flow take the place of the
force and the pressure the place of the speed, the equation is the same, letter for letter. The mass of a mode becomes
the volume of the space divided by $\rho c^2$. Not a line of the program that moves the modes has to change. The bore
of a clarinet is a bank of the same kind.

New is only the joint between the two. When two strings are tied together they share a speed, and their forces cancel.
When a skin meets the air, the speed of the skin is the flow into the air, and the pressure of the air is the force on
the skin:

$$ \text{pressure on the skin} = -\,\text{pressure of the air}, \qquad \text{flow into the air} = +\,\text{flow of the skin}. $$

Electrical engineers know this joint as a *gyrator*. What the skin does to the air per second, pressure times flow, is
exactly what the air takes up. The joint itself neither makes nor loses energy, and this stays true in the engine's
steps, to the last bit but for rounding. We built a tom, 25 cm deep, from two heads and the air between them in this
way (`ports/network.py`).

| Tom, 12 inches | |
| --- | --- |
| energy after ten seconds without losses | changed by 6 parts in 10¹² |
| energy balance of each step, with losses | closed to 7 parts in 10¹⁶ |
| its tones against the exact solution of the same model | within 0.6 cent |

A stick that hits the skin notices nothing of the construction. To it the skin looks a little stiffer than without the
air, and the numbers it needs still form a symmetric table (appendix A.3). The solver for contacts stays as it is
wherever the thing that is touched moves. The two heads of a drum are solved together from then on, so that what hits
the one is felt by the other within the same step. The reed of a wind instrument is another case. It acts on the air
itself, where pressure and flow have changed places, and its table is no longer symmetric. That is for the winds to
solve (M9).

### 4.3 Which way when

| | Folded | A body of its own |
| --- | --- | --- |
| piano's board, each state of the lid | yes | |
| air outside a drumhead | its weight, once for all pitches; its loss and what reaches the neighbours come from ADR-0015 | |
| air between two heads, in a kettle, in a port | | yes |
| guitar body | yes; as a body of its own where hole or cavity should be adjustable while playing | |
| bore of a wind instrument | | yes |

## 5. The piano

### 5.1 The lid open

The air makes the tones of the board lower. The lowest falls from 40.2 to 34.6 Hz, and those near 100 Hz by a
semitone. A string feels this wherever one of its partials lies close to a tone of the board. There it gives its
energy away quickly and is pulled out of tune, and when the tones of the board move, other partials are hit. The table
shows how long single partials ring, for one string alone (`coupled/notes.py`).

| Partial | the board without its air | with it, long stick |
| --- | --- | --- |
| A0, second (55 Hz) | 187 s | 34 s |
| E1, second (82 Hz) | 1.3 s | 33 s |
| A1, first (55 Hz) | 50 s | 3.5 s |
| E2, first (82 Hz) | 0.5 s | 13 s |
| A2, first (110 Hz) | 6.4 s | 51 s |
| A3, first (220 Hz) | 29 s | 36 s |
| A4, first (440 Hz) | 2.3 s | 2.5 s |

Some of these times are very long, because by ADR-0006 a string by itself loses little. For four partials in five it
is the board that decides how long they ring.

Below 120 Hz nearly half of the partials ring more than three times as long or less than a third as long as without
the air, and their pitch moves by some seven cents. Between 240 and 480 Hz the factor is still 0.3 to 2 for eight
partials in ten, and the pitch moves by nearly a cent. So the air decides in the bass which notes are long and which
are short. It does not make the bass more beautiful by itself, because the tones of our box-shaped board do not lie
where those of a real piano do. The air draws one of them down from 139 to 132 Hz, right onto the fundamental of C3. A
microphone close to the strings hears this partial 7 dB louder for it, and the fundamental of E3 12 dB softer
(`forms/bass_tones.py` of ADR-0007). Beside a recorded Steinway this partial is 14 dB stronger in our piano, and the
fundamental of E3 only 5 dB (ADR-0007, 3.6). The air is one of the two halves that a real bass needs, and M10 brings
the other.

At the microphones the lowest octaves change (`coupled/at_mics.py`).

| What the push of the air does to the level of the board's sound | 63 Hz | 125 Hz | 250 Hz | 500 Hz |
| --- | --- | --- | --- | --- |
| long stick, 20 cm over the strings | −3 dB | +2 | −4 | −3 |
| long stick, 2 m from the rim | −1 dB | −1 | −2 | −2 |
| short stick, 2 m from the rim | −2 dB | 0 | −1 | −2 |
| lid off, 2 m from the rim | −3 dB | −1 | −1 | −1 |

The push mends a mistake. Near 75 Hz our board radiates so well that without it the air would carry away more than
twice the energy that the strings put into the board, which cannot be. With the push it takes seven tenths there at
most, and a half on average from 200 Hz up (`coupled/energy.py`). The air hangs on the board as a mass, and draws its
tones down. Where it takes much of the energy of a tone, that tone also dies faster.

The filters of ADR-0007 contain this push from the start, so a note begins with the right bass in any case. What this
ADR adds for the piano is that the strings feel it too. Only then the right partials go on ringing.

The loss of the board stays at 2 % of its energy per radian, which is about a sixth of a swing. This number was
measured on the board of an upright piano in playing condition [2], and so contains what the air takes, as ADR-0004
(3.4) decided. Where we compute the air, the wood therefore keeps only what the air leaves of the 2 %, but at least 1
%.

For the higher modes the air needs a correction. By your decision on ADR-0012 the plate is seven times as stiff as
ADR-0004's, which makes its bridge about as hard to move as that of an upright piano. But so stiff and smooth a plate
is too good a loudspeaker. Its waves overtake the sound in the air between 600 and 850 Hz, and from 600 Hz to 1.5 kHz
it would give the air 3 to 4 % per radian, more than a board loses in all. A real board is smaller, and its ribs keep
the waves slower than sound up to several kHz ([2], section 5.1). We therefore let the air see the modes above 500 Hz
weakened, so that none gives it more than half of the 2 % (`coupled/own_air.py`). The strings notice nothing of this.
Every microphone hears the octave of 500 Hz 2 to 5 dB softer for it, that of 1 kHz 6 to 7 dB and that of 2 kHz 2 to 4
dB, whatever the lid (ADR-0007, 3.2). The board that ADR-0010 computes will not need the correction.

### 5.2 The lid shut

On either stick or off, the lid makes little difference to most strings. Above 120 Hz the time that a partial rings
changes by less than half, and for one partial in two by less than 5 %. In the lowest octave a single partial can
differ much more. The fundamental of C♯1 dies in 4 seconds with the lid on the long stick and in 54 on the short one.
The shut lid is another matter. The air under it holds the slow motions of the board back and brings tones of its own.

| Partial | long stick | short stick | shut | taken off |
| --- | --- | --- | --- | --- |
| A0, second (55 Hz) | 34 s | 13 s | 117 s | 51 s |
| E1, second (82 Hz) | 33 s | 32 s | 48 s | 40 s |
| A1, first (55 Hz) | 3.5 s | 1.3 s | 4.8 s | 5.5 s |
| E2, first (82 Hz) | 13 s | 12 s | 26 s | 20 s |
| A2, first (110 Hz) | 51 s | 52 s | 51 s | 54 s |
| E3, first (165 Hz) | 15 s | 16 s | 14 s | 12 s |
| A4, first (440 Hz) | 2.5 s | 2.3 s | 2.4 s | 2.6 s |

How far up does this go? The table compares the shut box with open air over the board. Its second and third lines
count only partials that exist (`coupled/band.py`).

| | 63 Hz | 125 Hz | 250 Hz | 500 Hz | 1 kHz | 2 kHz | 4 kHz |
| --- | --- | --- | --- | --- | --- | --- | --- |
| motion of the bridge, difference for a typical key | 97 % | 98 % | 80 % | 62 % | 13 % | 12 % | 6 % |
| time a partial rings, eight in ten within | ×0.4-3.5 | ×0.1-1.7 | ×0.5-1.3 | ×0.7-1.5 | ×0.94-1.06 | ×0.97-1.05 | ×0.98-1.02 |
| pitch of a partial, nine in ten within | 4.5 cents | 2.6 | 1.3 | 0.3 | 0.03 | 0.03 | 0.005 |
| tones of the air up to here | 0 | 2 | 7 | 25 | 118 | 724 | 4,881 |

At 500 Hz a shut lid still makes partials ring up to a third shorter or half as long again. From 1 kHz up it is 6 %
for eight partials in ten, and their pitch moves by a few hundredths of a cent. Nobody hears that. What one does hear
up there is the sound under the lid, and the microphones of ADR-0007 have it at all frequencies. So the lid acts back
up to 1 kHz (Q3).

### 5.3 The lid moves while notes ring

Each state of the lid has a table, and a change puts a new table under the ringing strings. When a piano gets a board
of another wood, ADR-0014 hands the strings over in a fifth of a second, while both boards are at work. It planned the
same for the lid (its 4.6). But the lid is an easier case. The board itself is the same under every lid, only its air
is another, and above 1 kHz not even that counts. The new table can therefore take over the motion of the old one in a
single step. This takes the place of ADR-0014's plan.

Two things have to stay as they are at that moment: the place of every part of the board, and its momentum together
with that of the air that hangs on it (ADR-0014, 4.6). Both can be read off the old table and written into the new
one, because the two are made of the modes of the same bare board (appendix A.5). Many states of the new table fit,
since the air under a shut lid has motions of its own. We take the one with the least energy, in which the air has
settled round the board. This takes a multiplication by a prepared matrix for each of the two, together 5 to 14 µs on
one core, once. The full board does this between two samples. The live board of ADR-0012 computes a few samples ahead.
There the change waits for the edge of a block, and the modes below 1 kHz, the only ones that change, are carried up
to it sample by sample. We have tried the step on the full board only.

We let seven notes from A0 to A3 ring together and changed the lid 0.08, 0.3 and 1 second after the stroke, from the
long stick to shut, back, and to no lid (`coupled/lid_step.py`). The energy of strings and board changed by 0.02 dB at
most, and there was no click. In the 0.4 seconds after the change the force of the strings on the bridge lay, in every
band up to 1 kHz, between what it is with the one lid from the start and what it is with the other, to within 0.1 dB.
This force is what the microphones of ADR-0007 hear, through filters that fade over by themselves.

The energy that such a step adds or takes is the work of the hand on the lid, and the engine books it so. An
independent check opened and shut the lid again and again at the worst moments it could find, between four pairs of
states. The board gained nothing as long as each state lasted 12 thousandths of a second or more
(`review/round2/N2/toggle.py`). A change of the lid waits until the one before is finished, a quarter of a second at
least (ADR-0007, 5), and so stays far from that.

### 5.4 Microphones inside the shut case

On a loud stage the lid is often shut and the microphones hang inside. ADR-0007 leaves this place to us. There the
sound is 5 to 12 dB louder than 20 cm over the strings with the lid open, and in the lowest octave 15 dB, and boomy.
The filter of such a microphone is longer than the others. The sound runs to and fro between lid and strings for about
a third of a second, so every band has to be kept longer, and neighbouring strings differ more, so the points onto
which ADR-0007 gathers the strings must lie closer. Its table takes 111 MB instead of 18, and two such microphones
take 76 % of a core instead of 41. We therefore offer one pair inside. The strings' own sound, which rings on in there
too, is gathered onto points after 21 ms like elsewhere, which leaves an error of −30 dB at 8 kHz and −14 dB at 16
kHz. How loud it is in the case depends on the loss at each bounce, which we assume. With twice the loss it is about 3
dB softer.

## 6. Drums, guitars and winds

### 6.1 Two heads and the air between them

DESIGN.md has the air inside a drum as one spring, which only the up-and-down motion of the whole head feels. That is
not enough. When one half of a head moves up and the other down, the air inside sloshes from side to side, and this
lowers the first such tone by 2 semitones on the tom and by 3.6 on the snare drum. The table compares the coupled
tones of a drum with those of a much finer calculation, for different descriptions of the air
(`ports/cavity_order.py`).

| Error of the drum's tones below 600 Hz, the worst, in cents | tom 12 × 8 | floor tom 16 × 16 | snare drum 14 × 5.5 | kick drum 22 × 18 |
| --- | --- | --- | --- | --- |
| one spring | 216 | 389 | 364 | 353 |
| the air's tones to 2 kHz | 54 | 53 | 99 | 56 |
| the air's tones to 2 kHz, the higher ones as mass | 1.6 | 1.6 | 2.9 | 1.4 |

The tones of the air that lie far above those of the drum do not swing by themselves. They only act as mass, on each
head and between the two, because both push the same air. In the last line this mass sits at the joint, where it costs
nothing more (appendix A.3). Without the part of it that ties the heads to each other, the tones of the snare drum
would be 17 cents off (`review/round1/P`). What is left is a bank of 20 to 130 modes.

### 6.2 The air outside

The air outside a head hangs on it as weight, and this weight is folded into the head's modes, as for the piano's
board. It is nearly the same at every pitch. When you tune the head, or when a hard stroke raises its pitch for a
moment, its modes therefore keep their shapes and, but for the little stiffness of the skin itself, move by one common
factor. They need no new table.

What the head radiates, and what of it reaches the other drums of a kit, is another matter. A head that is hit hard
sounds two semitones higher for a moment, or even more, and both grow with its pitch. If its loss stayed at the pitch
of the table, two drums that hear each other could gain energy out of nothing. ADR-0015 therefore gives every head a
small ball of air in front of it. From this ball come its loss, the push on its neighbours and a part of the weight,
while you play. For the motion in which the whole skin goes up and down, this part is all of the weight, and for the
next motion of this kind half of it. The table holds the rest.

### 6.3 Holes and ports

The air in a hole is a plug that moves to and fro as one piece. It is a moving body like a skin, a bank with one
single mode that has a mass and no spring, and the air joint ties it to the space behind it. The guitar of section 1
is built from three such parts, a plate, a space of air and a plug, and its two low tones come out as the textbook
formula has them, 107.25 and 192.73 Hz (`ports/network.py`).

The plug does not radiate by itself. The hole and the plate or head round it lie a fraction of a wave apart, and sound
as one source. The flow of the plug therefore goes into the same ball of air as that of its head (6.2). If the two
were booked apart, the low tone of the guitar would lose three times too much. This corrects ADR-0015 in one point,
because it gives the hole in a kick drum's head a ball of its own. When a hole is opened or closed while the air
swings in it, the plug keeps its momentum, by the same rule as the lid.

Loud strokes push the air so fast through a kick drum's port that it no longer flows back the same way. The law for
that is ADR-0015's "narrow opening", and it connects to the same place.

### 6.4 From drum to drum

A kick makes the snare wires buzz, because the sound crosses the kit. ADR-0015 replaces DESIGN.md's shared "air
resonator" by the sound's own travel time. What arrives is a pressure on the skin, and it enters through the same
joint as the air inside. In our test the sound of a kick whose head reaches 2.8 m/s arrives at the snare drum's lower
head after 1.9 ms, and at its peak it makes 123 dB there (`ports/kit_air.py`).

### 6.5 Winds

The bore of a wind instrument answers a flow of air with a pressure, so it is a bank of the same kind as the air in a
drum. The reed or the lips push a flow into it. Tone holes are the plugs of 6.3. ADR-0015 has the rules for the reed
and for resonances that move from one fingering to the next.

**Amended 2026-12-23 by ADR-0019 (not built yet).** A tone hole has a ball of air of its own, because nothing moves
round it. No resonance moves from one fingering to the next; the openings do, and their table is made anew in every
step while a pad moves. A bore's mode carries eight relaxations for the walls. The reed is solved for the drop of
pressure across its valve, so the lopsided table of 4.2 does not arise.

## 7. In the engine

The bank of modes does not change. A table says of each bank whether it moves (pushed by a force, answers with a
speed) or whether it is air (pushed by a flow, answers with a pressure).

The port contract keeps its form as well. Only at a bank of air the two quantities change places: the volume flow
pushes, and the pressure is the answer. New is one kind of junction, the *air joint*, beside "rigid", "spring-damper"
and "gap contact". It ties one or more ports of a moving bank to as many of an air bank. It is linear, and the plan
works it out beforehand like the other linear junctions. For the solver of contacts it changes only numbers in the
table of what moves, which for a drum then spans both heads and stays symmetric and positive.

A joint has one port for each shape in which the air can move at a skin, 12 to 32 of them for each head. As long as no
hole sits off the centre, shapes with different numbers of nodal lines do not touch each other. With 150 modes for
each head the joint then takes only 470 to 1,420 multiplications per sample. With every mode up to 0.45 of the sample
rate, as ADR-0015 wants it, it takes 3,500 for the tom and 26,000 for the kick drum. With the air's own modes our
simple test program needs 1.8 % of a core for a tom and 6 % for a kick drum (`ports/joint_cost.cpp`). The modes of the
air are tuned by the same rule as those of the bodies (ADR-0005), and two tones near 2 kHz then come out within a
twentieth of a cent. A space of air falls asleep and wakes together with the skins that it touches.

For live playing there is little to save here. The piano's air could act back only up to 500 Hz under the shut lid.
That saves about 2 % of the live board's work. Eight in ten of the partials from there to 800 Hz would then ring 0.8
to 1.3 times as long as they should, the worst half or twice as long. With the lid open there is nothing to save. A
drum whose enclosed air has its tones only up to 1 kHz takes 0.4 to 1.3 % of a core instead of 1.8 to 6. Its tones
below 300 Hz are then up to 6 cents off, and those from there to 600 Hz 3 to 21 cents.

Energy needs two new entries in the audit. One is the work of a hand that moves the lid or opens and shuts a hole. The
other is what the air radiates. It is the part of the folded modes' loss that goes into the air, and the loss of
ADR-0015's balls, booked apart from the loss in the wood or the skin (ADR-0003, requirement 9). The joint itself has
none.

For the parallel engine a bank of air is one more bank in a cluster. The piano gets no new bank at all. With the lid
shut its board has about 110 modes more, which take their place in the live board's table.

## 8. What comes when

**With the next full-board table (Q1).** The board's table is made with the air of the open lid. This is work for the
table tools. The engine does not change.

**M4.** The four lid states of ADR-0007 get a board table each, and the lid acts back on the strings (Q1), under the
shut lid with its tones up to 1 kHz (Q3). One pair of microphones can then stand inside the shut case (5.4). The
microphones' filters are made from the same tables.

**M7.** The air joint, the banks of air and the holes come with the drums, in the core and in the table tools. The
first instrument that uses them is a tom with two heads, the second a kick drum with its port.

**M9.** The bores of the winds use the same banks.

**M10.** The board, the rim and the lid get their real shapes, the lid may give way and leak, and the air is computed
for them again.

## 9. Tests

| | Test | Passes when |
| --- | --- | --- |
| 1 | the solver against the closed form of the shut box | at the box's tones up to 360 Hz the strongest entry of the two tables agrees within 13 %; after subtraction the roughness over frequency has fallen to a seventh |
| 2 | a folded table against board and air solved together, for each state of the lid | the bridge's motion for a typical key within 15 % in every third of an octave up to 1 kHz; in every octave below 800 Hz eight partials in ten ring 0.75 to 1.25 times as long as they should |
| 3 | every folded mode | loses energy; the bridge's resistance is positive at every frequency, and for no key less than a third of the true one |
| 4 | the kettledrum of 3.3 | its five tones within 1.5 % |
| 5 | the air joint without losses, with two heads, the mass at the joint and a hole | energy constant to 10⁻⁹ over ten seconds, for any table |
| 6 | the same with losses | each step's balance closes to 10⁻¹² of the energy |
| 7 | a tom, a snare drum, a kick drum with a port, a guitar | their tones within 1 cent of the exact solution of the same model; with the air's tones to 2 kHz and the higher ones as mass, within 5 cents below 600 Hz |
| 8 | the lid changes under a held chord, and while one tone of the board between 60 and 120 Hz is at its widest | no click (T10's detector); the energy of the chord changes by less than 0.2 dB, that of the single tone grows by less than 5 %; place and momentum before and after agree to 10⁻¹² |
| 9 | the lid opened and shut again and again; a hole opened and shut while it rings | the energy falls in every cycle if each state lasts 12 ms or more; the hole keeps its momentum, and the energy does not grow when it shuts |
| 10 | the audit | T3 closes across a change of the lid and of a hole, with the work of the hand and the radiation booked |
| 11 | threads | T21's comparison for every number of threads, with an air bank |

## 10. Text for DESIGN.md

DESIGN.md has carried this text since 2026-12-23. The line numbers are those of `main` at 38d15c4, before the change.

| Line | New text | Question |
| --- | --- | --- |
| 108, port | adds: "The port of an air bank takes a volume flow as its push and answers with a pressure (ADR-0008)." | Q2 |
| 110, junction | "rigid, spring-damper, or gap contact" becomes "rigid, spring-damper, air joint (a body's flow enters an air bank, whose pressure acts on the body; lossless; ADR-0008), or gap contact" | Q2 |
| 229 | adds: "The board's table carries its air: the modes of board and air together, one table per state of the lid (ADR-0008)." | Q1, Q3 |
| 242, in ADR-0007's new text on the lid | "A change of mic or lid fades in; no string or mode is touched (ADR-0008 adds ...)" becomes "A change of mic or lid fades in at the mics. Each lid state has its own board table, which takes over the board's motion in one step, so the strings feel the lid too (ADR-0008); under the shut lid the air's own tones to 1 kHz act back on the board, and one pair of mics can stand inside the case." | Q1, Q3 |
| 301, air cavity | "the modes of the enclosed air as a bank (pushed by volume flow, answering with pressure), the omitted ones as mass on the wall and between the walls; openings as plugs, a mass without a spring" | Q2 |
| 316, with ADR-0015's addition | "Air loading lowers the low modes ..." becomes "The weight of the air outside is folded into the head's modes by the Python tools, less the part that the ball of outer air at the head brings; from that ball come the head's loss into the air and the push on its neighbours (ADR-0015). Bending stiffness raises the high modes, a correction per mode from the same tools." | Q2 |
| 324, two-head drums | "each head's volume port (only m = 0 modes move net volume) connects to the cavity compliance" becomes "each head joins the enclosed air by one port per shape of the air at the head" | Q2 |
| 371, kit air | as in ADR-0015 | — |
| after 587 | a row T32, the instrument's air: section 9's tests | Q1, Q2 |
| 599, M4 | scope adds: "a board table for each of the four lid states (ADR-0008)" | Q1 |
| 602, M7 | "cavities" becomes "air banks and the air joint (ADR-0008)" | Q2 |

Two accepted ADRs have a line that points here. In ADR-0014 (section 1 and 4.6) the states of the lid stay prepared
versions of the board, but they take over in one step and not on the lever. In ADR-0015 (section 4) the hole in a head
shares the head's ball of air.

## 11. Other ways, and what is open

Every mode with its own mass and loss of air, the simplest form, is a rough approximation with the lid open and fails
under the shut lid (4.1). The shut lid as a bank of its own beside the board would be exact, but it would need a joint
with as many ports as the air has tones, more than a hundred, and a solution of all of them together in every step.
The lid changes only now and then, so this would save nothing. Folding the air inside a drum would save the joint, but
every turn of a tuning lug would need a new table, and a hard stroke could not raise the pitch of one head as it does.

For most strings the two sticks and the lid taken off are nearly one state. Two tables, one for these and one for the
shut lid, would halve the work of making them. But below 120 Hz single partials would ring very wrongly, the
fundamental of F2 up to three times too short and that of C♯1 up to fourteen times (`review/round2/N2/notes_more.py`).
We prefer four.

Our physics roadmap planned to give the lowest motions of the board radiation ports of their own, with an impedance
fitted to the solver's. The modes of 4.1 hold the same physics without them. The feedback delay network of the core
(`FdnTail`) has no use in this design. It stays in the simplified board, and as a reference for tests.

What stays open:

1. The outline of the piano is a box and its lid is rigid and tight. A real lid swings with the air under it, and lets
   some of it out at the keyboard. What this does to the lowest tones we have not computed. M10 brings it in.
2. The loss of the air inside the piano, 7 % at each bounce, is an assumption (ADR-0007, 3.2). It sets how sharp the
   tones under the lid are.
3. The loss of 2 % was measured on an upright. On a concert grand, single tones of the board below 250 Hz lost 3 to 5
   % [3]. ADR-0010 has to settle which number the table takes. The part of the air stays as it is here, and the wood
   gets the rest.
4. We know of no measurement of a piano's bridge or of the decay of its notes with the lid open and shut. One evening
   with a real grand, a small hammer and a contact microphone could settle it.

## 12. Questions and answers

Answered on 2026-12-23. You wrote "yes to all your recommendations for the current open decisions", and questions 1
and 2 were two of them: 1 (a), 2 (a). The minor one was decided the same day, also as recommended, under your
permission to settle minor changes without asking: 3 (a). The questions stand here as they were asked.

### 12.1 For you

**Q1. When do the strings of the piano begin to feel the air?** ADR-0004 (3.4) left this to the present ADR.

- (a) As soon as the full board's table is made anew, for ADR-0012 or for a new board, with the lid open. At M4 each
  of the four states of the lid gets a table of its own. It costs almost nothing while you play, and the bass changes:
  the lowest tones of the board fall by one to two and a half semitones, and below 120 Hz nearly half of the partials
  ring more than three times as long or less than a third as long as today. All renders on the full board change with
  it. The air has to be computed once, 25 minutes on this Mac's eight performance cores for all four lid states, and
  each table takes another 4 to 8 minutes on one core. Every further wood of ADR-0014 needs four tables too.
- (b) With M10, when the board gets its real shape. DESIGN.md has the lid there too. Until then the microphones of
  ADR-0007 hear a board with its air, and the strings feel one without. A note then begins as it should, but in the
  bass the wrong partials ring long.

*We recommend (a).* The table has to be made anew for ADR-0012 anyway, and the reference should have its air before
other things are compared with it.

**Q2. May the engine get a new kind of joint for the air?** It joins something that moves to a space of air (4.2). The
rules for ports and junctions change only with your word.

- (a) Yes, to be built with the drums at M7. The engine gets a fourth kind of junction, with tests of its own, and the
  air in a drum takes 2 to 6 % of a core with 150 modes for each head.
- (b) No. Then the air inside a drum is folded into the skins, and a drum's table is made anew whenever a head is
  tuned, a pillow is moved or a port is opened. The short rise in pitch after a hard stroke could then not be right
  either. When it lifts one head by a whole tone, the three lowest tones of a tom rise by three different amounts, 50
  to 140 cents, and a finished table can only move them all alike.

*We recommend (a).*

### 12.2 A minor one

**Q3. How far up does a shut lid act back on the strings?**

- (a) Up to 1 kHz. The table then has about 110 modes more. What is left out changes the ring of a partial by 6 % and
  its pitch by 0.03 cents, for eight or nine partials in ten.
- (b) Up to 500 Hz, with about 40 modes more. The partials from there to 800 Hz then ring up to a quarter too long or
  too short, for eight in ten.
- (c) As far as the board's modes go. Above 3 kHz the air alone would bring more modes than the live board has, and
  nobody would hear the gain.

*We recommend (a).*

## Appendix A. Formulas

Time runs as $e^{+i\omega t}$, $\rho = 1.2$ kg/m³ and $c = 343$ m/s.

**A.1 The impedance.** The body moves with the velocity $v(\mathbf y) = \sum_n v_n\,\phi_n(\mathbf y)$ in its
mass-normalized modes $\phi_n$. The pressure jump $j$ across it, top minus bottom, that this motion makes in the air
pushes mode $m$ back with the force $\int j\,\phi_m\,\mathrm dA = \sum_n Z_{mn}(\omega)\,v_n$. $Z$ is symmetric, and
its real part is positive semidefinite. Its imaginary part over $\omega$ is the added mass, or, where it is negative,
a spring.

**A.2 The modes of body and air.** With the body's own frequencies $\omega_n$ and decay rates $\sigma_n$,

$$ D(\omega)\,q = f , \qquad D(\omega) = \operatorname{diag}(\omega_n^2 - \omega^2 + 2i\sigma_n\omega) + i\omega Z(\omega) . $$

The modes are the complex frequencies $w_k = \omega_{dk} + i\sigma_k$ and shapes $\psi_k$ with $D(w_k)\,\psi_k = 0$.
We find them by inverse iteration, starting from every mode of the body and then from the places where the exact
response differs most from the sum of the modes found so far. With
$\psi_k^{\mathsf T} D'(w_k)\,\psi_k = -2\omega_{dk}$ the response near a mode is
$-\psi_k\psi_k^{\mathsf T} / [2\omega_{dk}\,(\omega - w_k)]$. The engine's table starts from $\omega_{dk}$, $\sigma_k$
and, at a port where the body's modes have the weights $g$, from the weight $g^{\mathsf T}\operatorname{Re}\psi_k$. A
mode whose shape is more than an eighth imaginary enters twice, once with either part of its shape. Three broad modes
in every octave, with a loss factor of 0.5 and in two shapes each, stand for what is lost between the tones. Then all
frequencies, decays and shapes are moved until the motion of all strings' landing places fits $D^{-1}$ best, by least
squares over frequency, and modes that add less than about 1 % to the motion in their third of an octave are left out.
With several hundred modes on offer the error still stays above 4 % (`coupled/convex.py`, for the long stick), so this
form has little more to give. Modes above the range carry the mass of their own air and the whole measured loss.

**A.3 The air joint.** Let $S$ be the matrix that takes the pressures at the ports of an air bank to the ports of the
bodies round it. Its transpose takes the flows of the bodies to the air. In the engine's step, with means over the
step marked by a bar and the free flows by a zero,

$$ \bar f_b = \bar f_{b0} + \tfrac12 Y_b\,e_b , \quad \bar f_a = \bar f_{a0} + \tfrac12 Y_a\,e_a , \quad e_b = -S\,\bar f_a , \quad e_a = S^{\mathsf T}\bar f_b . $$

The joint does no work, since $e_b^{\mathsf T}\bar f_b + e_a^{\mathsf T}\bar f_a = 0$. Its solution is
$(I + \tfrac14 Y_b S Y_a S^{\mathsf T})\,\bar f_b = \bar f_{b0} - \tfrac12 Y_b S\,\bar f_{a0}$. For everything else
that pushes on the body its $Y_b$ becomes $(Y_b^{-1} + \tfrac14 S Y_a S^{\mathsf T})^{-1}$, which is again symmetric
and positive. The bodies here are all bodies on this air, both heads of a drum for example.

The higher modes of the air whose shapes at the skins the joint keeps add a mass $M_r$, on each of these bodies and
between them. It acts at the joint, $e_b = -S\,\bar f_a - M_r\,(f_b^+ - f_b)/T$ with the flows at the ends of the step
and its length $T$, and turns the table above into $(Y_b^{-1} + M_r/T + \tfrac14 S Y_a S^{\mathsf T})^{-1}$.

**A.4 A bank of air.** In a space of the volume $V$ with rigid walls, mode $l$ has the shape $\psi_l$ and the
frequency $\omega_l$. With the volume flow $U$ entering at a place where the shape is $\psi_l$,
$C_l\,(\ddot a_l + \omega_l^2 a_l) = \psi_l\,U$ and $p = \sum_l\psi_l\,\dot a_l$, where
$C_l = V\langle\psi_l^2\rangle / (\rho c^2)$ stands in the place of the modal mass. The uniform mode, with
$\omega = 0$, is the spring of 2.3. An opening of the area $S_h$ and the length $l_h$, both ends corrected, is a
moving bank of one mode without a spring, whose mass is $\rho\,l_h/S_h$ against volume flow. The modes above the
bank's limit add the mass matrix $\sum_l S_l S_l^{\mathsf T}/(C_l\,\omega_l^2)$ to the bodies. For shapes that the
joint keeps it is the $M_r$ of A.3, and the rest is folded into the modes of each body.

**A.5 The lid in one step.** Let $P$ and $P'$ hold the shapes of the old and the new table over the modes of the bare
board up to 1.6 kHz, one column for each mode of the table, and let $e$ and $\dot e$ be its state. The board's
displacement is $x = Pe$. The momentum of board and air is $\mu = MP\dot e$ with $M = (PP^{\mathsf T})^{-1}$, the mass
that the table implies. Of all states with this displacement and momentum the new table takes the one of least energy.
With the stiffnesses of its modes on the diagonal of $K'$ it is

$$ e' = K'^{-1}P'^{\mathsf T}\big(P'K'^{-1}P'^{\mathsf T}\big)^{-1}x , \qquad \dot e' = P'^{\mathsf T}\mu . $$

## Appendix B. Notes and sources

1. T. D. Rossing, *Science of Percussion Instruments*, World Scientific, 2000, p. 8: two 26-inch Ludwig kettledrums,
   one with its kettle taken off. We know the table from its copy in R. K. Jones, *The Well-Tempered Timpani*,
   wtt.pauken.org/chapter-3/timpani-bowl, which gives 150 and 227 Hz for the first two tones and the ratios 1.99,
   2.44, 2.89 and 3.08 for the others, and the volume of the kettle after R. S. Christian et al., J. Acoust. Soc. Am.
   76(5), 1984.
2. X. Boutillon and K. Ege, "Vibroacoustics of the piano soundboard", J. Sound Vib. 332(18), 2013,
   arxiv.org/abs/1305.3057, section 1: loss factor 2 % ± 1 % over several kHz, measured on one upright piano.
3. N. Plath, *From Workshop to Concert Hall: Acoustic Observations on a Grand Piano under Construction*, dissertation,
   Universität Hamburg, 2019, ediss.sub.uni-hamburg.de/handle/ediss/6308: the widths of single resonances of a concert
   grand's board in its rim, as read off its figures for ADR-0010.
