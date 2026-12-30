# ADR-0021: The full soundboard, live

- Status: accepted on 2026-12-28, the day it was proposed. Question 1 as recommended. Question 2 was not granted: the
  board's tables and the solution are in double like everything else (section 13).
- Decides: how the strings and the whole computed soundboard meet, so that the piano plays on it in real time; which
  simplifications that takes; a third choice of soundboard in the plug-in.
- Changes: a second exception to "no reduced-order models" (ADR-0003 2.1), beside the live board of ADR-0012. A second
  way to solve a junction: once for 32 samples, without a delay, instead of once in every sample. Section 6 lists the
  rules that this board does not keep in full, and Appendix B the sentences that change.
- Leaves as they are: double in the whole audio path and for coefficients, "no unit delays inside a cluster", one wake
  and one park per buffer, the contact laws, how a mode is stepped, the plug-in's targets, and the exact step as the
  default of `bdsmrender` and of a bounce.
- Builds on ADR-0003 (threads), ADR-0004 and ADR-0010 (the board), ADR-0007 (microphones), ADR-0012 (the live board and
  its limits) and ADR-0017 (strings in blocks, damped strings by their own partials).
- Evidence: three rounds of research in `artifacts/fullboard/` (not in the repository), of which the last mended a
  finished prototype, attacked it twice and joined it into one program; and the engine's own code on the branch
  `m3/full-piano`, called the core here. Board, loop and calm strings were written twice, apart; hammers, the strings'
  tables and the control layer are the engine's in both. On one table the two play alike: fifteen passages at two rates,
  the forces between strings and bridge the same to -126 dB or better.
- Numbers: the first piano, a Steinway B on its computed soundboard, 48 kHz, an M2 Pro, unless it says otherwise. (m) is
  measured, (c) computed, (e) an estimate. The tables, their proof and the times were made again in double on the day
  question 2 was answered (sections 3, 5 and 7). The playings that sections 1 to 5 compare are older: in them the
  board's tables and the solution were in single, and a small friction at the points covered the rounding.

## 1. In one page

**The piano can play live on its whole soundboard,** at 44.1 and 48 kHz, on six of your Mac's eight fast cores: the
4,607 *modes* of the wood up to 16.2 kHz (the patterns in which it can swing), each by itself, a spring in place of the
3,399 above them, both bridges, 236 strings with hammers and dampers, and four microphones that you can move. There is
no delay beyond the buffer's own. The piano itself is built and tested, on a branch. The plug-in's side is not begun,
and section 9 lists what else is missing.

ADR-0012 (7.3) said that this Mac could not do it, and for a program that asks every mode in every sample that is still
true. This program asks differently. Strings and board settle with each other once for 32 samples, not 32 times, and
neither hears the other late. That works because each side can say beforehand what it would do by itself during those
0.67 ms, and because its answer to the other side is the same few numbers in every block.

**What you gain is fine, not dramatic.** Do not expect a new sound. The microphones hear the strings' forces through
tables of the whole board, whichever board the strings stand on, and the small live board, which comes with the next
build, has those tables too. So on music the two are equally loud within 0.2 dB in every third of an octave, and what
separates them lies 28 to 38 dB below the music (m, four passages). What the small one gets a little wrong is how the
strings pull on each other, and so how a note dies. In the first half second that is next to nothing. After it, it is
most in C5 and C6, where strong partials lie 1 to 3 dB apart (m). There the full board keeps ADR-0012's limits (section
3). It also leaves time: with buffers of 128 its longest ones in music take less than half of what there is, but for one
in 50,000, and those of the small one nearly all (section 7). That is the room which the metal in the bass or the
concert grand needs.

**What is left out.** Beside the exact step the difference lies 45 to 54 dB below the sound (m, twelve passages), about
half a percent of it or less. That was measured at two test ears that listen to the board itself; through the four
microphones nobody has compared the two yet. It is the sum of these:

| What | Why it may go | By itself |
| --- | --- | --- |
| Above 16.2 kHz the board gives way like a spring instead of ringing (3,399 of its modes) | no string has a partial there | at most 45 dB SPL (c); the live microphones end at 14 kHz |
| 176 points carry the motion of both bridges, for 236 string ends in two directions each | a bridge is stiff between them | together with the next line nearly all of the 45 to 54 dB (m) |
| within 0.67 ms, 300 Hz of modes move by 6 to 8 patterns in time | they have no time to part | |
| a small friction in every mode that is not in the wood | without it the closed loop could feed on what is left out (2.4) | in the 45 to 54 dB |
| a struck key is asked once, not until nothing changes any more | a second look moves it little | -72 dB in dense chords at half pedal (m), less elsewhere |
| a felt's answer to the bridge that would be back at the bridge within the same 0.67 ms | a felt sits far from the bridge | -96 to -101 dB (m) |

**Can it run away?** The board cannot. For every mode, and for the very numbers that are played, it is proved that no
pattern of forces gets more energy out of it than it put in. The line about the felts has no such proof, only a margin:
with a hundred times as much left out the piano still gains no energy in any test, or with twenty times as much under
felts of four times the strength (section 5).

**How fast.** A sample lasts 20.8 µs. With four microphones and buffers of 128 the host waits 5.5 to 7.1 µs of it for
the sound in the median and about 9 at the longest, half pedal and a trembling pedal included. One buffer of 50,000 took
16.4, and none came late (m, the core's program, all in double, six threads, a Mac with little else to do). All 88 keys
struck at once take 15.6 at the longest, and that is in time too. The threads finish the rest behind the host's back; in
all they keep three to four of the eight fast cores busy (m). One thing is not in time by itself: a piano that has
fallen asleep takes a moment to wake, on cores that have slowed down, and the first blow after such a rest comes one or
two buffers late (m). So it stays awake while you play (section 9).

**What it cannot do.** It does not run above 48 kHz. It leaves no room for a second heavy instrument. And a change of
tuning takes some seconds, since the strings' tuning is part of the solution. So on this board you cannot bend the pitch
of ringing notes, as ADR-0014 promises it for milestone 4 (section 8). For all of that the smaller boards stay.

**What was asked** (section 13): whether the full board comes into the plug-in in this form, and it does; and whether
its tables may be stored in single precision, and they may not.

## 2. How it works

### 2.1 One meeting for 32 samples

In the exact step, strings and board settle with each other in every sample: the bridge moves, the strings pull, and
both must be true at once. Here they settle 1,500 times a second, for a block of 32 samples at a time.

Before a block, the board says how the strings' ends will move during the next 32 samples if no string pulls. Each
string says how it will pull if its end keeps its present speed. Each side also knows how it answers a change inside the
block: what a push of one newton moves after one, two or 31 samples, and what a change of speed does to the pull. These
answers are the same in every block. What the two do to each other is then a linear system with constant matrices, and
its solution is one matrix, made once. Multiplying by it closes the loop for all 32 samples together (A.1).

Nothing is guessed and nothing comes late. A force in the third sample moves the bridge from the third sample on, and
every string feels that in this same block. The rule "no unit delays inside a cluster" holds word for word.

### 2.2 Fewer points, fewer patterns

The 236 strings end at 236 places, and each pulls up and down and across. That makes 472 *rows*. But a bridge is a stiff
piece of maple, so 176 points say nearly all of how it moves: 16 on the bass bridge up and down and 20 across, 66 and 74
on the treble bridge. Every row reads four of them through a smooth curve. What is too fine for the points, the give of
the wood right under a string, stays with the strings of a key as small springs of their own.

The modes are led in bands. In 0.67 ms two modes that lie 100 Hz apart hardly part from each other. So what a band of
300 Hz takes from the forces, and what it gives back as motion, is said by six or eight patterns in time; and over the
points, 58 to 110 patterns do for every 1.8 kHz. The modes themselves are all there, up to 16.2 kHz: each has its own
pitch and its own decay, and goes on by 32 samples at once, exactly.

### 2.3 A push that lasts

Two kinds of force do no work on a mode however long they last: one that stays the same, and one that only changes its
sign from sample to sample. No friction could pay for an error there. Both are therefore taken out before anything is
simplified, and what they do is known exactly. So a bridge under a steady push stands still: after 1 N for 20 s nothing
is off by more than 0.0008 nm two seconds later (m).

### 2.4 A little friction pays for the rest

What the patterns leave out is an error, and an error inside a closed loop can feed it. So every mode gets a small
friction of its own, enough that its balance cannot come out in its favor (A.3). It acts only on what changes within a
block, so the bass hardly feels it: 0.7% of its share is left at 27.5 Hz and 9% at 100 Hz (c). The rounding of the
solution is an error too. In single it asked for a second small friction, at the points. In double it asks for some two
hundred thousand times less, and a small part of the modes' own friction pays for that (section 5). The points have none
any more, and the lowest notes are the truer for it (section 3).

### 2.5 The strings

Each string goes the cheapest way that is right for it. Asleep: a look at the bridge. Free: its partials, each for
itself, as in ADR-0017. Under a resting damper: by the partials that string and damper have together, which cost as
little as free ones (ADR-0017, question 2). Under a damper that moves: in small steps. Struck: sample by sample with its
hammer.

**Who is asked twice.** The solution takes every string as free, or every string as damped. A struck key answers
otherwise, so it is asked, and the loop is closed a second time with its answer, always. A string under a moving felt,
or one that is held beside damped ones, also answers a little otherwise. There are two ways to deal with that:

- *Everybody is asked,* as often as wanted. That is for renders that ask for this board by name; the exact step stays
  their default. With the pedal held halfway it needs 19.6 µs in the median, and one buffer in six comes late (m, in
  single, on a busy Mac, where the live rule took 8.6).
- *The live rule: only struck keys are asked.* All other strings go through the block under the bridge's final motion of
  that very block, their felts with them. So a felt hears the bridge in time, and what happens in string and felt is
  right. Left out is only the part of their answer that would be back at the bridge within the same 0.67 ms.

Beside three rounds of asking everybody, the live rule lies 96 to 101 dB down. In dense chords at half pedal it lies
72 dB down, and so does one round of asking everybody, for there the single second look at the struck keys decides. Held
strings ring as long as with three rounds of asking everybody, to 0.003% in the median and 0.05% at worst, up to 8 kHz
(m).

## 3. How close it is

ADR-0012's limits, median and 95 of 100, for the Steinway B, computed from the tables of both boards by the project's
own tool (c). The two boards are held against the whole board as its table describes it, as ADR-0012 does it. The last
column holds the full board against the exact step, which is the piano of a render. That step runs at 48,000 samples a
second too, and so is itself a little off the table. The small board has not been held against it.

| | Limit | Small live board | Full board, live | Full board, beside the exact step |
| --- | --- | --- | --- | --- |
| Decay of every partial below 8 kHz; 8 to 10; above | 1 / 5; 3 / 10; 5 / 25% | 0.6 / 2.4; 1.4 / 5.7; 3.5 / 10% | 0.55 / 1.7; 1.0 / 2.3; 1.1 / 8.5% | 0.13 / 0.66; 0.37 / 1.3; 1.6 / 7.4% |
| The same, C6 to C8 | 2 / 6; 6 / 12; 10 / 30% | 1.7 / 4.5; 3.6 / 9; 5 / 12% | 1.7 / 2.6; 2.0 / 3.4; 1.9 / 11% | 0.35 / 1.2; 0.84 / 2.0; 1.9 / 15% |
| Pitch, at worst | 0.2 cent | 0.17 | 0.17 | 0.08 |
| How the strings of a key share a blow's energy, below 8 kHz; C6 to C8 | 1 / 5; 1 / 5% | 0.85 / **7**; **2.5 / 11%** | 0.23 / 1.7; **1.1** / 3.3% | 0.12 / 1.2; 0.57 / 2.4% |
| The sound after a blow, below 8 kHz; C6 to C8 | 1 / 5; 2 / 12% | **1.1 / 14; 3.3 / 17%** | 0.26 / 3.4; 1.2 / 6.1% | 0.19 / 2.9; 1.1 / 6.2% |
| Level below 8 kHz; 8 to 10 | 0.5 / 2; 1 / 5 dB | 0.3 / 1.7; **1.2** / 4.5 dB | 0.16 / 0.7; 0.37 / 1.2 dB | 0.11 / 0.55; 0.33 / 1.4 dB |
| Error in how any string moves any other, against what both feel of the board by themselves: median, 95 of 100, worst | -49, -28, 5 dB | **-47, -26, 11 dB** | -50, -36, -6 dB | -50, -35, -4 dB; as it plays **5.3** |

In bold what is over its limit. The small board misses 8 of the tool's 18 limits, the full one misses 1 by a hair (2 at
44.1 kHz, where the decay of C6 to C8 is a hair over the 2% that are allowed). Beside the exact step it holds all of
them. So single partials ring about as they should on both boards. What the full one gains lies in how the strings of a
key die away together, and in how strings far apart move each other. Without a friction of their own at the points the
lowest notes are truer as well: the fundamentals of A0 to E1 decay within 0.01% of the exact step at worst, and with it
that was 0.07% (c).

As it plays, one place is over the limit (m, the research's program): A1 and B flat 1 (notes 33 and 34), neighbors on
the bass bridge, at 60 Hz. The error in how the one moves the other is there 1.8 times what both feel of the board's own
losses: 5.3 dB, where 5 are allowed, and 6.2 at 44.1 kHz. That is no difference in loudness; of the motion itself it is
less than 5%. I accept it. It is one pair of notes, it should not be audible (e), and more points in the bass would mend
it later.

**As it plays,** beside the exact step, sample by sample, in twelve passages (m, the research's program): -45 to -54 dB
at the board's own two ears, -35 to -49 dB in the motion of the string ends, and every hammer meets its string. The
difference grows with the pitch. Around 1 kHz it lies 39 to 51 dB below the sound of the same band, from 3 to 6 kHz 34
to 37, from 8 to 12.5 kHz 18 to 29, and from there to 16 kHz 10 to 19. The core then had a third of the research's
friction at the points, and its forces lay 64 to 78 dB from the research's; now it has none. Partials below 200 Hz,
followed over ten seconds, decay within 0.2% of the exact ones in the median and 3.1% at worst. When everything is let
go the piano is silent after 4.02 s, the exact one after 4.06.

A C8 at full strength is a second place over a limit. Its first 5 ms are 0.33 dB softer at the board's left ear and
their centroid is 4.2% lower, because its third partial, at 13.7 kHz, comes out 0.66 dB too weak there (m). ADR-0012's
test 5, made with softer blows, allows 0.2 dB and 3%. The live microphones do not hear this ear but the strings' forces.

**Beside the small live board, for your ears.** Both were played through the same four microphones: four passages, each
twice, equally loud, the order drawn by lot. By the numbers a difference is to be looked for in C5 and C6, after the
first half second.

## 4. The sound's way out

The four microphones of ADR-0007 hear the strings' forces through tables that say how a newton at the bridge sounds at
each place. The nearest hears a force after 72 samples, and the filters make 64 samples at a time. A block of 32 fits
inside that. So a buffer's sound is ready when all of it but its last 64 samples, or fewer, has been worked out, for
buffers of any length, and no delay is added (m: from a message to the first sound of A0, C4 and C8 it takes the same
number of samples wherever the message falls, with buffers of 1 to 1,024). The same music gives the same bits however
the host cuts it into buffers, and on any number of threads (m).

## 5. Energy

**Proved,** for the board. For each of the 4,607 modes that ring, and for the spring that stands for the rest, there is
a stored energy that no 32 forces can raise by more than their work. That is two inequalities between small matrices for
each mode, shown with 60 digits for the numbers of the table, at 44.1 and at 48 kHz (c). For the tables in single a
second program, written apart, showed it again with 31 digits. None fails, although the proof lets each mode have only
half of its friction. Without any, 16 modes would fail, so the proof sees what it is there to see. It leaves out the
rounding of the running sums, some 4 · 10⁻¹⁴ of what is in them (c). Every new table of a board goes through it before
it may be played.

The solution, which a new tuning makes anew in the plug-in, does not. For its rounding there is a reserve, the other
half of the modes' friction. At the points that comes to at least 2.7 · 10⁻⁹ in the measure of A.3, and with the strings
of either piano the rounding asks for at most 1.1 · 10⁻¹⁰: where the two are nearest, the reserve is 34 times as large
(c). Strings twice as strong, which is far more than a tuning makes of them, ask for up to two and a half times as much.

**Measured,** for the live rule. Its gap has no proof. Its work is at most two millionths of what the piano loses
anyway. In 31 attacks no block gained energy: all 88 keys struck 14 times a second, dampers in random and in trembling
motion, two minutes at half pedal, felts at four times their strength. If a hundred times as much is left out, still
nothing grows (twenty times under felts of four times the strength). With two hundred times as much in the core, and
three hundred in the research's program, energy is gained, and the books show it, so the test would see it. In double
the core has the same margin on the tables of both pianos and at both rates: a hundred times as much does nothing, two
or three hundred times as much gains energy (m). That is a test now (section 10).

## 6. Threads, and the project's rules

One group of six threads, the host's and five workers, over both groups of fast cores. Two fast cores stay free. The
work is cut into lists of small units, and any thread takes any unit of the list that is open. That is all the waiting
there is, so a thread that does not come costs time and nothing else. One that is stopped inside a unit is waited for,
0.1 s at most. *(Built 2026-12-30:)* in a block's second half there are two such rows of lists side by side: the board's
modes move on in one, and in the other are the case, the microphones and then the strings' next pulls, which need
nothing of the modes. A thread that finds nothing to do in its own row helps in the other.

| Rule | On this board |
| --- | --- |
| No unit delays inside a cluster | kept (2.1) |
| One wake per buffer, one park per worker (CLAUDE.md) | kept. A worker that has waited in vain for half a buffer, and at least 1 ms, goes home until the next buffer, so that it does not keep a stopped thread off its core (section 9) |
| A bounce "as played" gives the live run's bits (ADR-0003 5.7, ADR-0007 8) | kept: such a bounce goes by the live rule too. The default bounce stays the exact step, which takes two minutes for a second of music (m) |
| Nothing changes by itself because the Mac is busy (ADR-0012 8, ADR-0017 7) | kept. If the time does not suffice the plug-in says so and leaves the choice to you |
| Mode state as physical place and speed (CLAUDE.md) | kept in substance. Stored are a mode's place, times its frequency, and its speed, both counted from where the last block's mean force and its swing alone would hold the mode (A.3) |
| No reduced-order models (ADR-0003 2.1) | **the exception that you are asked for,** as with ADR-0012: made for live playing, offline only when asked for by name, never a test's reference |
| Double in the audio path and for coefficients (CLAUDE.md) | kept, tables and solution included (question 2) |
| Every junction reports its energy, and the books close to 10⁻⁹ (CLAUDE.md, DESIGN.md's T3) | **in part.** Strings, hammers and board report what they hold, and no block may gain. What is lost is not booked, and by the live rule up to two millionths of it have no owner (section 5) |
| At most as many threads as one core cluster has, and one fast core left to the host (ADR-0003 5.5) | **the first half is not kept,** as on the small live board: six threads over two clusters. Two fast cores are left |
| In silence no worker is woken, and the piano sleeps (ADR-0003 5.5, ADR-0017 6) | **not at once.** It stays awake while the host's transport runs and for two minutes after its last sound (section 9) |
| Tuning, bends, tension and the strings' losses follow at every tick of 32 samples (DESIGN.md's tier B and ADR-0014, for milestone 4) | **not on this board.** They are part of the solution (section 8) |
| Any sample rate | **44.1 and 48 kHz.** At 88.2 and 96 kHz neither live board fits into the time (ADR-0012, section 12): the simplified one plays, and the plug-in says so. Nothing is lost at 48 kHz, since the board's model ends at 21.6 kHz |

The guard that takes the real-time class from threads that are late (pull request 121) stays as it is, and six real-time
threads are the most that this piano may ever ask for. When a host has fallen a tenth of a second behind, the guard
sends the workers away, for 10 ms at first and for up to a second if it goes on. The audio thread alone needs 2.7 times
the time there is, so for as long you would hear a gap (read in the code, not tried).

## 7. Time

Microseconds a sample, of which there are 20.8, that the host's call lasts. With buffers of 128 the call waits for two
of the four blocks only, and the threads finish the others behind it. The core's own code in a test program, everything
in double, six threads, four microphones, 27 s of playing in each row, on a Mac that was quiet but for one other program
on one core (m, the afternoon of 28 December):

| | Median | 99 of 100 | Longest | Late |
| --- | --- | --- | --- | --- |
| Buffers of 128: Chopin's étude op. 25 no. 12 | 5.6 | 7.5 | 8.5 | 0 of 10,000 |
| The same with the pedal always halfway | 7.1 | 8.4 | 16.4, one buffer; 8.7 in 10,000 more | 0 of 20,000 |
| A pedal that trembles | 6.6 | 7.2 | 7.7 | 0 of 10,000 |
| Clusters | 6.0 | 7.2 | 8.3 | 0 of 10,000 |
| Ten keys held | 5.5 | 7.4 | 8.2 | 0 of 10,000 |
| 40 keys at once | 5.5 | 8.0 | 10.3 | 0 of 10,000 |
| 88 keys at once | 5.2 | 11.8 | 15.6 | 0 of 10,000 |
| Buffers of 256: half pedal; clusters | 10.2; 8.7 | 11.5; 10.2 | 12.3; 11.5 | 0 of 5,000 each |
| 40 keys; 88 keys | 7.8; 7.5 | 11.4; 13.8 | 14.2; 18.2 | 0 of 5,000 each |

(With 256 the audio thread has more of the work to wait for, so a sample takes longer there, not shorter.)

**Double costs 4 to 6% here** (m, four pieces, both forms in turn), and more than that has been saved elsewhere. The
threads now take the units of a list from its two ends, so that each of the two groups of fast cores keeps its own half
of the board's tables in its cache; that saves 13 to 15%. And the knocks of the case go in pieces (section 9), which
helps most when many keys come at once. So in double the piano is 8 to 12% quicker in the median than it was in single
the same morning, and its longest buffer with 88 keys took 15.6 instead of 19.0 (m, in turn within minutes).

What follows is older, measured in single on 27 December and on the morning of the 28th. All six threads together, their
waiting included, keep 3.2 to 4.1 of the eight fast cores busy, most with the pedal halfway (m). Beside another program
that kept two cores busy, none of 110,000 buffers was late either, and the longest took 12.1.

The cores ran at 3.25 GHz all the while. That is worth a line, because under light loads a quiet Mac slows them down:
the simplified board ran at 2.4 GHz in the same quarter of an hour (m).

**Out of sleep it is late.** Four seconds of sleep, then a chord, ten times each (m). With buffers of 128, 7 to 18
buffers in ten chords came late, by up to 1.3 ms, and the fast cores ran at 1.45 GHz. With buffers of 256 it was 5 or 6,
by up to 3 ms, at 1.0 GHz. An awake piano has none of this: ten loud keys after 10 s of silence took 8.9 µs at the
longest, and in double one key, ten and forty after 4 s took 7.3, 9.2 and 11.9. Awake and silent the host waits 5.2 µs,
and the threads keep 2.8 cores busy (m).

**One stall.** In 80,000 further buffers, played to try out hints to the system about when a block is due, the piano was
once held up for some 37 ms, and seven buffers were late (m; the cause is not known). The hints gain nothing and are not
used, but such a stall can happen without them too. Section 9 has what is done about it.

Five threads are not quite enough: up to 39 of 10,000 buffers were late, on a busier day. Beside other tracks the core
has not been tried. The research's program, by an older rule with 6% more work, held on five threads beside one track
but for seven late buffers in its heaviest piece, and broke down on four beside two (m).

| | Small live board (ADR-0012) | Full board, live |
| --- | --- | --- |
| Threads; wakes a buffer | 7, in two groups; 2 | 6, in one; 1 |
| Longest buffer at 128, of 20.8 µs, on a Mac with other work | 19 to 20.6 µs (m, three pieces, in the plug-in) | 9.5 to 12.3 µs (m, other pieces, in a test program) |
| Sample rates in time | 44.1 and 48 kHz | 44.1 and 48 kHz |
| Time to build; memory with four microphones | 1.8 s; 286 MB (m) | 2 s (m); some 340 MB (e) |

## 8. What does not fit, and what comes on top

- **A second heavy instrument beside it.** It wants six of the eight fast cores. For a set with several heavy tracks the
  simplified board stays the choice, with its four threads, or the piano's track frozen. The small live board does not
  help there: it takes seven threads, and "is for playing the piano by itself" (ADR-0012, section 1).
- **Tunings and bends while it plays.** The strings' tuning is part of the solution. For a new one a helper thread works
  3 to 4 s, and between two blocks the strings are handed over, which takes one thread 0.5 to 1.3 ms and so has to be
  shared by all (m, research; that part is not built). The first version may still build the piano anew, which ends the
  notes and takes two seconds of silence. So a tuning comes some seconds after you ask for it. What ADR-0014 promises
  for milestone 4, a bend, a tension knob or an LFO on the pitch that ringing notes follow, does not work here, and
  stays with the other two boards. One way is open that nobody has tried: a bent key could be asked in every block, like
  a struck one.
- **Loud strings, and the metal in the bass.** This form takes every string as linear, as the engine does today. The
  stretch of loud notes (ADR-0006: they begin up to 15 cents sharp) and the motion along the strings (ADR-0009) come in
  as pulls from outside the closed loop, with 24 more points for the motion along. In a prototype this works: one loud
  blow comes within 0.5 dB of the exact form up to 4 kHz; after several hard blows on one key C2 and C3 are 1 to 4 dB
  off (m). It was reckoned to bring the longest buffer to 13 to 19 µs (e), before the piano became a tenth quicker
  (section 7). No real-time thread has played it.
  *(Built 2026-12-30:)* both are in the core, off by default, in the form of ADR-0009, 4.6, which the owner approved
  that day. A string is still linear in the closed loop. If it swings far, it goes through the block a second time with
  its stretch, and only what it pulls more is new to the board. One loud blow comes within 0.8 dB of the exact step up
  to 4 kHz, four in a row within 1.3 dB in the mean on A0, E1, C2 and C3 (m). On six real-time threads the longest
  buffer of 128 in dense music took 7.9 µs a sample without both, 10.4 with the third direction and 10.2 with the metal
  as well, with twenty keys at full force 10.2, 12.4 and 13.0, and none was late (m).
- **The concert grand** has its tables: 7,355 modes that ring, on 176 points, all limits held beside the exact step,
  every mode proved (c). It takes 17% more work. By the times of section 7 that comes to 6.5 to 8.5 µs in the median,
  some 11 at the longest in music and 18 with all 88 keys at once (e); with buffers of 256 those 88 would be late.
  *(Timed 2026-12-30:)* in the plug-in, with four microphones and six threads, by turns with the other piano: a buffer
  of 128 samples takes 31 to 35% of its time in the median and 45 to 56% at the longest, one of 256 takes 44 to 52% and
  53 to 75%; with all 88 keys at once 96 and 91% at the longest. After the first twentieth of each run none was late.
  BDSM Piano offers this piano since then.
- Each of these two fits by estimate, in the heaviest bars only just; **both together probably do not.** The metal comes
  first. Time is looked for where no digit is lost. Three such places have been found: the case in pieces (section 9),
  the patterns of the points stored once and used both ways, and work that stays with the cores that have its tables at
  hand. The search goes on.
  *(2026-12-30:)* as first built, both together did not fit: on the longer grand 94% of a buffer's time was work, in
  dense music in the plug-in with six threads. Since fewer strings are stretched at a time (ADR-0009, 4.6) it is 77%,
  and in a minute of that music no buffer of 128 was late, the longest at 51% of its time (m).
- **Other machines.** It needs six fast cores as quick as this Mac's. With fewer the plug-in says so beside the setting
  (ADR-0012, section 8). Where the board's table is missing the simplified board plays, the log says why, and the
  project keeps its choice. On other Macs and on Linux nobody has timed it.
  *(Built 2026-12-28:)* where its table is missing, or the microphones' files, without which nothing hears it, the
  small live board plays, which is the nearer one. With too few threads it plays all the same: nobody but the player
  changes a soundboard. In both cases the window says so.
- Not in the first version: keys held down silently, the dampers' strength and the soft pedal's felt as live sliders.

## 9. Order of work

The closed loop goes to `main` in double from its first day there, in the branch's own order, as pull requests that
nothing in the plug-in can reach yet: the contract and the board in blocks; the strings; the join. Before the plug-in
offers it, these stand, each with its test:

| | Why |
| --- | --- |
| The board's tables and the solution in double, proved and judged anew, and section 7 measured again | question 2 |
| The knocks of the case in pieces of at most 0.15 ms | after forty keys at once they are one unit of 0.41 ms, and all wait for it (m) |
| A worker that has waited in vain for half a buffer, and at least 1 ms, goes home until the next one | real-time threads that spin can keep a stopped thread off its core (m: an ordinary one for up to 103 ms). Half a buffer, because in a long buffer a short stop is made good as long as all of them stay |
| The full board tells the pool that it needs five threads | after a stall today's rules would go down to one, which needs 2.7 times the time there is (m) |
| The piano's own memory is wired when it is built | macOS takes away pages that have rested for half a minute; ten rested keys then cost milliseconds (m) |
| The piano stays awake while the host's transport runs and for two minutes after its last sound | out of sleep the first blow is late (section 7). The price is 2.8 cores that work in silence (m). A smaller load does not do it: on the small live board, which is late out of sleep too, five to eight of ten first blows stayed late with one, even at full clock, because the waking alone takes the audio thread 0.9 ms (m, 28 December). What stays: the first chord after more than two minutes of silence with the transport stopped may crackle once, and so may the buffer in which the transport starts |
| Times in the plug-in: buffers of 32, 64, 512 and 1,024, buffers whose size jumps, beside one track and beside two, in Live | section 7 is a test program's, with buffers of 128 and 256. In that program buffers of 32 and 64 are in time too. Where a host cuts its buffer into 1 and 127 samples, 4 of 4,000 were late while the workers were in a workgroup of the pool's own, and none without one (m, in single, a busy Mac) |

On 28 December the first three are built, on branches, each with its test, and so is the piano's side of the sixth; the
small live board stays awake on `main` already. The others belong to the plug-in's part. Of these the fourth and the
fifth are built since that evening (ADR-0003, notes in 5.5 and 5.8), and the full board gives the numbers of threads:
six at best, five at least. The memory is read every four seconds instead of being wired, for every piano that a host
plays live: wiring cost up to four hundredths of a buffer's time, reading costs nothing (m).

The times in the plug-in were taken that night (m): the whole of it as a host calls it, from a real-time thread in its
device's workgroup, with six threads, four microphones, 48 kHz and some light work beside it. Of a buffer's time the
host waits:

| Buffers | in the median | at the longest |
| --- | --- | --- |
| 32 | 4% | 17%; 95% with forty keys at once |
| 64 | 2% | 10% |
| 128 | 25 to 27% | 47% |
| 256 | 37 to 38% | 58% |
| 512 and 1,024 | 44 and 47% | 67% |
| 128 to 1,024, cut by the host into pieces of any length | 40 to 50% | 70% |
| 128 and 256, five threads beside a track that is busy half the time | 32 to 41% | 61% |

None of these 610,000 buffers was late. For that the piano plays a buffer at once, as far as nothing but notes and
pedals comes in it; in pieces of 32 the host waited 23% at 64 and 37% at 128. All 88 keys at once are in time from 128
samples on. **The ten minutes of LF8:** the first chord, a tenth of a second after the start, took one buffer of 126%;
after it none of 235,000 took more than 42.5%, and the system did not stall once. Since then a new piano wakes by
itself at that moment, when its threads have come: a chord three seconds after the start takes 33% of a buffer of 128
at the longest, where it had taken 55. Still to be done: the hour in Live, and beside two tracks, which would take
more real-time threads than a test of ours may use on this Mac.

The third is finer since 29 December: the workers go home one after the other, the first after half a millisecond, each
further one after twice as long as the one before it, whatever the buffer's length. If all go at once, too few are left
for the rest of the block. In a model of the six threads with 28 lost cores of 0.4 to 3 ms, 9 buffers of 128 samples were
late by the first rule, 4 if nobody went, and none by this one, or 5 if a free core does not bring the thread back.

Then the third choice in the plug-in's list of soundboards (ADR-0012, section 8), with tunings; then the metal in the
bass and the concert grand, each timed before it is offered.

## 10. Tests

T35 in DESIGN.md's list; the table tool runs LF1 and LF2 on every table and refuses one that fails.

| Test | Passes when |
| --- | --- |
| LF1 Limits | ADR-0012's limits beside the exact step, at both rates (beside the table itself the exact step misses two); and any string at any other, as it plays, at most 7 dB at worst, asked by a test of its own, since the table tool counts only the modes that ring |
| LF2 Proof | every mode and the spring, 60 digits: none can give energy; the rounding of the solution asks for less than half of what the modes' friction comes to at the points, which have none of their own |
| LF3 Beside the exact step | twelve passages: at least 44 dB down at the board's ears, 34 in the string ends' motion; every hammer meets its string |
| LF4 The live rule | beside three rounds of asking everybody at least 90 dB down in tremolo and étude, 70 in dense chords at half pedal; no block gains energy in the attacks of section 5; with a hundred times as much left out none does either (twenty times under felts of four times the strength), and with three hundred times one does |
| LF5 Rest | 1 N on any row for 20 s: at most 1 nm two seconds later; silent at most 1.5 times as late as the exact piano |
| LF6 Same bits | 1 to 6 threads, workers late, stopped or missing, buffers of any and of changing size, calls for no samples that bring messages |
| LF7 No delay | the first sound after a message comes as many samples later as on the live board |
| LF8 Time | a quiet Mac, buffers of 128, four microphones, six threads: ten minutes of playing with the pedal and with rests, a loud chord after each: no buffer above 95% of its time but for stalls of the system, which are counted. Then an hour in Live without a dropout |
| LF9 Your ears | you prefer it to the small live board, or hear no difference |

## 11. Risks

- **The times are a test program's.** In the plug-in, in Live, beside tracks, on battery: not measured.
- **The live rule rests on measurements.** Its margin is a factor of 100, of 20 under felts of four times the strength,
  and LF4 keeps watch.
- **A second way to compute the same piano,** with tables that have to be made, judged and proved for every board and
  rate. The exact step stays the judge of both.
- **One more thing that can be late.** The small live board stays in the list, and so does the simplified one.

## 12. Tried and rejected

| | Why not |
| --- | --- |
| Every mode in every sample | a second of music takes two minutes (m) |
| The board's moving numbers in single precision | 5 to 15% less work, least where the piano is dearest (m); no proof of energy, and no longer needed |
| Strings under felts hear the bridge one block late | -72 to -87 dB, and a delay inside the cluster. In the core it was a seventh cheaper with the pedal halfway, else no cheaper (m) |
| The board's tables and the solution in single | 4 to 6% less time (m, the core; 6 to 15% in the research's program), a rounding at -104 dB (m), and a friction at the points to cover it, some -69 dB (e). Question 2, not granted |
| 160 points | 5% less work; three of the research's marks for nearness are missed by 1 to 2 dB (c) |
| Apple's Accelerate library; the graphics chip | a dependency that the core may not have; a round trip that takes a good part of 0.67 ms, and nobody guarantees it (e) |
| The small live board only | it is there, and stays. But it fills the time that there is, so neither the metal in the bass nor the concert grand has room on it (e) |

## 13. The questions, and your answers

**Q1. The full soundboard as the third choice in the plug-in, in this form?**
(a) *Yes: recommended.* The closed loop goes to `main`, and the plug-in offers it once section 9's table stands. Not for
a new sound, but because it is the whole board, and because it leaves room for what comes next.
(b) No. The small live board stays the best one for playing. What is built stays on its branch, and the full board stays
for renders.
**Answer (2026-12-28):** (a), yes.

**Q2. May the board's tables and the solution be stored in single precision?** On 7 December you decided for double in
the whole audio path, coefficients included, because no mixed form that had been measured kept double's accuracy. Here
the rounding costs -104 dB, and the friction at the points that covers it some -69 dB (e). Both lie far below the 45 to
54 dB of the whole.
(a) *Yes: recommended,* as an exception named in CLAUDE.md. All that moves stays double.
(b) No. Then they are stored in double, and the friction at the points can go. That takes 6 to 15% more time (m, in the
research's program; in the core, which would then read 26 MB in every block instead of 13, not measured). In music there
is room for it. All 88 keys at once would come to some 20 of the 20.8 µs, and the metal or the concert grand would have
less (e).
**Answer (2026-12-28):** (b). Nothing is stored in single, and CLAUDE.md keeps its rule without an exception. The text
above says what that changes. Measured the same day in the core, double costs 4 to 6% of the time, and more than that
was saved beside it (section 7).

*Decided with it (minor):* the live rule of 2.5, for playing and for a bounce "as played"; everybody asked twice in a
render that asks for this board by name; the friction at the points as small as double's rounding allows, which is none;
the points of 2.2; 44.1 and 48 kHz only; the one pair of notes over its limit; half a buffer, and at least 1 ms, until a
worker goes home (since 29 December one after the other, section 9); two minutes until the piano may sleep.

## Appendix A: derivations

### A.1 The loop

Let $m = 0 \dots 31$ count the samples of a block, $l$ a lag, $T$ the time of a sample, and $(x * y)(m) = \sum_{l=0}^{m}
x_l\, y(m-l)$. Per row: $d(m)$ is the change of its speed in sample $m$; $e(m)$ the force of the string on it; $a(m)$
the change if no string pulled in this block; $r(m)$ the value of $-e(m)$ if the row kept the speed that it had at the
block's start; $z_l$ what the string pulls $l$ samples after its end's speed has changed by 1 m/s; $Y_l$ how the rows'
speeds change $l$ samples after a force of 1 N; and $\delta r(m)$ what a string pulls beyond $r + z * d$, because a
hammer or a moving felt is at it. Then

$$d = a + Y * e, \qquad e = -(r + z * d + \delta r),$$

and therefore

$$d = a - G * (r + \delta r + z * a), \qquad G = (1 + Y * z)^{-1} * Y .$$

$G$ is a table of 32 lags, kept as the 33 spectra of a transform of 64 points. There are two, for all dampers down and
for all up. For a string whose partials push $p(m)$ on an end that keeps its speed, with the end's place $u$ and speed
$v$ at the block's start, its stiffness $K$ there, its partials' answer $h_l$ to a move and the exact step's answer $Z$
to the move itself,

$$r(m) = p(m) + K\bigl(u + (mT + T/2)\,v\bigr), \qquad z_0 = Z, \qquad z_l = h_l + K\,l\,T .$$

### A.2 Points and springs

With $S$ (472 rows, 176 points, four entries a row) and the keys' small matrices $y$ of springs,
$Y = S\,Y_\mathrm{points}\,S^{\mathsf T} + y$. The loop is closed at the points, which see the strings through their
springs, $z' = (1 + z * y)^{-1} * z$. With $d'$ the points' share, each key then solves $d = d' + y * e$ for itself,
forward in time.

### A.3 One mode over 32 samples

Let $q$ be a mode's place, $v$ its speed, $\Omega$ its frequency, its mass 1, and $x = (\Omega q, v)$, so that its
energy is $|x|^2/2$. The exact step for one sample is $x^+ = A x + b f$. With $\varphi$ the mean of the last block's
forces and $\sigma = \tfrac{1}{32}\sum_m (-1)^m e(m)$ their swing,

$$g(m) = e(m) - \varphi - \sigma(-1)^m, \qquad x = \xi + (1/\Omega, 0)\,\varphi + (0, -T/2)\,\sigma,
\qquad \xi^+ = A^{32}\xi + B g ,$$

where the $2 \times 32$ matrix $B$ holds what the block's forces leave in the state, less what belongs to $\varphi$ and
$\sigma$. What these two do to the rows is one matrix each over the points. When nothing changes, $g = 0$, and with it
everything that is cut off or rounded.

The modes to 16.2 kHz lie in nine bands of 1.8 kHz. In each, their weights at the points are a product $P M$ with 58 to
110 patterns over the points; $B$ and the speeds are described by 12 patterns in time, and in each of the 54 bands of
300 Hz by 8 (below 3.6 kHz) or 6 made of those. At every block's start each row is led back to the speed and the place
that the modes say, so that errors do not add up.

The energy that is proved is a positive form of six numbers for each mode: the two of $\xi$, the two corrections at the
block's start, $\varphi$ and $\sigma$. Its change over a block is at most the forces' work, for all $g$, if two matrices
are positive; the mode's friction, a mean speed proportional to $g$, is chosen so that they are with half of it. The
other half pays for the rounding of $G$: what that can give is at most what this half takes at the points, over all
blocks together. One block may borrow and give back in the next: in single 1.3 · 10⁻¹² of the energy held, when a steady
load on all strings begins to go (m).

What the rounding asks for is given as a share of $Y_0$ at the points. When all but the eight highest spectra of $G$
were single, it was at most 1.6 · 10⁻⁵ with the piano's own strings and with strings tuned a semitone away (c), and a
friction of 5 · 10⁻⁵ was put there. In double it is 5 · 10⁻¹¹ for the Steinway B and 1.1 · 10⁻¹⁰ for the concert grand.
That is not 2²⁹ times less, for the strings' answers $z$ are themselves known to their last digits only, and this counts
for more than the rounding of $G$. Half of the modes' friction comes to 2.7 to 7.7 · 10⁻⁹ there (c).

## Appendix B: the sentences that change

In the ADRs the old sentences stay, and the new text is added beside them as a dated note.

| Place | Today | New text, or note to add |
| --- | --- | --- |
| DESIGN.md, interaction model | "Every coupling is a junction solved each sample, with no unit delay inside a cluster." | add: "On the full soundboard played live the junction of strings and board is solved for 32 samples at once, with no delay either (ADR-0021)." |
| DESIGN.md, bridge and soundboard, rows of the host system | "... that of the live board (ADR-0012) has one per shared point, about 140 ..." | add: "Played live, the full board has 176 points, and the system is solved once in 32 samples (ADR-0021)." |
| DESIGN.md, the same, boards for live playing | "For live playing the plugin has two lighter boards, and the player chooses (ADR-0012): ..." | add: "Since ADR-0021 there is a third choice, at 44.1 and 48 kHz: the full board in blocks of 32 samples, its modes to 16.2 kHz and a spring for those above, 45 to 54 dB beside the exact step." |
| DESIGN.md, "Energy audits", and T3 | "... to 1e-9 relative." | add: "On the full soundboard played live no block gains energy instead (ADR-0021, LF4)." |
| DESIGN.md, parameter tier B | "pitch and decay of modes (tension, stiffness, tuning, losses)" | add: "Not on the full soundboard played live, where they need new tables (ADR-0021)." |
| DESIGN.md, threading | "... a second group of threads advances the board's modes in blocks of four samples, one block ahead ..." | add: "The full board played live has one group of up to six threads over both core clusters; strings and board meet once in 32 samples (ADR-0021)." |
| DESIGN.md, tests | (none) | "T35 \| The full board, live \| ADR-0021's LF1 to LF8; its table's proof and limits before it may be played" |
| DESIGN.md, M3 | "... the live board (ADR-0012) ..." | "... the live board (ADR-0012), the full board live (ADR-0021) ..." |
| ADR-0003 1.1; 2.1 "Excluded" | "... except ADR-0012's live board ..." | "And ADR-0021's form of the full board: made for live playing, offline only when asked for by name, never a test's reference. Its blocks are not a lag: every force that acts does so in its own sample; a small part of what strings under felts answer is left out (ADR-0021, 2.5)." |
| ADR-0003 4.10 and 12, multi-sample forms; a lag; 5-8 threads across both clusters | rejected but for ADR-0012's board group and ADR-0017's strings | "ADR-0021's piano solves strings and board once for 32 samples, without a lag, on six threads over both clusters." |
| ADR-0003 5.5 | the caps per group; "light blocks run on the audio thread alone, with no wake" | "ADR-0021's piano has one group of up to six threads over both clusters; two fast cores stay free. It stays awake while the host's transport runs and for two minutes after its last sound." |
| ADR-0003 5.7, 8, 9.1 | "the live board of ADR-0012 is your exception ..." | "Beside it, since ADR-0021, the full board in blocks. A bounce \"as played\" goes by its live rule." |
| ADR-0004 1.1, 1.2, 1.4; 10, risk 5 | "Per-string ports do not run in real time on the M2 Pro at 48 kHz yet"; "No form runs the per-string piano in real time on the M2 Pro at 48 kHz" | "Still so for the ports themselves. Since ADR-0021 every string plays live at its own place all the same: 176 points stand for the ports, in blocks of 32 samples, without the motion along the strings." |
| ADR-0012 1 and 7.3 | "Not on this Mac, and not by cleverer programming alone."; "*On this Mac: no.*" | "For a program that asks every mode in every sample. ADR-0021 has another form, which does." |
| ADR-0012 8 | the plug-in's choices "simplified" and "live" | "And, since ADR-0021, \"full, live\": the full board in blocks. \"Full\" among the bounces and in a scene stays the exact step." |
| ADR-0014 2 | "tuning, bend, tension, stiffness, string losses ... from the next tick on" | "Not on ADR-0021's board: a new tuning takes seconds there, and a bend does not work (its section 8)." |
| ADR-0017 4, 6, 7 | the boards; the piano's sleep; the presets for milestone 4 | "Since ADR-0021 the full board is one of them. It falls asleep two minutes after its last sound." |
