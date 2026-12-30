#pragma once
// -- Pools / Block pool: workers that park between blocks of audio and take the jobs within them ------------
// OBJECT:    BlockPool<Wait, Holds>, the rt::Executor the engine's pools are built on: workers it creates
//            at start(), parked between blocks on a 32-bit block word that begin_block() opens, and
//            taking, within a block it admits them to, every job run() publishes whose cap includes them;
//            RealtimePool<Wait>, the plugin's real-time instance (a real-time policy only: TimedSpin in
//            production), whose workers start with their class pending until apply_caller_class gives
//            them the caller's; OfflinePool, the non-real-time instance (ParkWait<UnitCount> inside
//            jobs), whose workers also park early between a block's jobs and which run() wakes once more
//            per block; ProcessBudget, the process-wide count of workers the real-time pools may admit;
//            WorkerGroups, the seam through which a real-time pool's workers join their macOS workgroup;
//            the plain values a block leaves behind (BlockInfo, BlockStats, WorkerCounts), with the
//            counter's stamps and participant 0's timed waits; UnitCount, the hooks that count each
//            participant's units; and the tests' two seams, the observer (PoolObserver) and the hold
//            points (the Holds parameter, NoHolds by default).
// INVARIANT: a pool never changes a result: run() publishes exactly the cap it is given, and the job code
//            absorbs absent, late, resting and unadmitted workers, so a job's bits are its serial twin's
//            whoever joins; begin_block() wakes at most once per block id, only when it admits a worker and a
//            worker has counted itself as a sleeper (it may be asleep), and a worker that parks just as a
//            block opens either sees the open block or is woken (the fence pairing); a worker joins only a
//            block that admits it (its class matched, not pending or failed, and within the budget's grant)
//            and takes only jobs published while that block is open, none quiesce() has retired; after
//            quiesce() no worker is inside a job function; the budget's grants never exceed its total;
//            begin_block, end_block, run, set_block_timing, last_block and a worker's in-block loop are
//            nonblocking (the counter, never a clock call), with begin_block's wake the one escape a
//            real-time pool (Wait::kRealtime) instantiates and run()'s rejoin wake a second only in the
//            others; a worker that has gone rest_after without a park that blocked (on Linux: one in which
//            the kernel put it to sleep, the futex says so) sits out the next block whose one rest is still
//            to be had, and half as long after that whatever block it comes to; no real-time worker spins on
//            in its class in a block that is give_up_s later than it was due: it parks, or inside a job gives
//            its class up, and joins no block until apply_caller_class has given it back; one that waits in
//            vain for work in a job that can spare it parks sooner, until the next block; a worker calls its
//            workgroups (WorkerGroups) on itself, outside its regions and its jobs, from its start to its
//            last act before its thread returns; once install_fork_guard() has run (bdsmcore and the tests;
//            never the plugin), a pool from before a fork is dead in the child: it runs jobs on the caller
//            alone, wakes nobody, waits for nothing and never joins its threads.
// ENFORCED:  static: begin_block, end_block, run, set_block_timing and last_block are BDSM_NONBLOCKING, and
//            so are the workers' in_block and take, checked where pools/header_check.cpp and the tests call
//            them from a nonblocking function under -Werror=function-effects (clang 20+), with the wakes'
//            bodies the only ones exempt (BDSM_POOLS_ESCAPE_BEGIN/END); the static_asserts below (no serial
//            policy; a real-time pool's policy real time; the records' and words' granules; UnitCount a
//            WaitHooks; the block word's encoding, its facts' slots alternating across the seq's wrap); the
//            rejoin wake is instantiated only when Wait::kRealtime is false (if constexpr, and a
//            static_assert in its body); test: test_block_pool.cpp's cases, on both of P6.1's pools: the
//            serial twin's bits at every P (blocks of one, random caps, early parks, second wakes, rests, a
//            stopped pool, and in forked children a dead one); every JobCall carrying the cap given; the
//            protocol's misuse fuzz, R12 and the counts' wrap through the pools; the fence pairing stopped
//            between its steps by the hold points ("D6b's order", "the worker's half", "D6a's case"); the
//            rest rule (back to back, each worker blocks within 2 x rest_after + 50 ms of its processor time,
//            a margin: about rest_after measured, and on Linux by the kernel's voluntary switches too; in
//            blocks shorter than 100 us, one rest per worker per rest_after, each blocking; with idle time,
//            it never rests; one worker at a time, and two at once only when one has waited too long for its
//            turn); the parks and wakes per block id, and "the parking pool's second wake";
//            quiesce() with a straggler; the lifecycle fuzz and 1,000 start-stop cycles; the caller handed
//            over between threads; the forks; the statistics' sequence; the block's facts and kind, and their
//            two slots across the seq's wrap; no allocation after start (T5's hook); test_realtime_pool.cpp's
//            cases on RealtimePool<TimedSpin>: the twin's bits with workers failing their class, pending,
//            held, absent, resting and left out by the budget, and with the stall detector and the adaptive
//            cap moving the cap; the class pending, matched, failed and unmatched; "realtime pool: a block
//            far too late ..." (a worker held in a unit, the others out of their class within the bound, kept
//            out of the next blocks, and back with the caller's class; a worker between jobs, which only
//            parks); "realtime pool: a worker that waits in vain goes home until the next block" (from a job
//            that goes ahead, from no other, and back with the next block's one wake), how long each of them
//            waits, and that the caller does not wait for a stuck worker when it has all it needs; the budget
//            across pools; the block's stamps and records, a stop inside the block included;
//            WorkerGroups' calls, each worker's in order, around its regions and never in one; the
//            probe's per-thread checks from block one; RealtimeSanitizer at P = 1, 2 and min(4, cores); the
//            lifecycle fuzz with class failures; test_workgroups.cpp's (macOS), on the same pool with its
//            workers in workgroups; and the pool's mutants, checked patches of this file (scripts/mutants,
//            W1-W6: a wake without the sleeper check, the sleepers read before the word's store, quiesce()
//            without its floor, no rest, a smaller cap published, a dead pool that waits or joins; W8, the
//            wake outside RealtimeOff, which CI's Linux rtsan job reports; W9, a worker whose class failed
//            admitted; W20 and W21, all rests at once, or never two), each of which its case must fail, and
//            W7, a real-time pool instantiated with ParkWait, which must not compile; review: the fences
//            (ThreadSanitizer models none): the fence pairing of begin_block and the workers' park, and of
//            run()'s rejoin, and quiesce()'s seq_cst pair.
// SEE:       ADR-0003 5.2 (the executor interface; its protocol note of 2026-12-19: begin_block's wake
//            and its fence pairing, quiesce; its P6 note of 2026-12-20: items (b) the timed spin, (c) and
//            (f) the class, (i) the rest rule, (j) the offline pool's parks and wakes and (k) the records),
//            5.3 (spinning and parking), 5.4 (absent workers), 5.5 (the budget), 5.6 (the classes), 5.7
//            (the offline pools), 5.8 (the audio-path rules); rt/executor.hpp (Executor, BlockGate,
//            JobSlots: what every pool shares); park_wait.hpp (the same fence pairing inside jobs);
//            timed_spin.hpp (the counter, the records' WaitClock, TimedSpin); escape.hpp (the escapes'
//            marks); thread_class.hpp (the workers' class and stack); participation.hpp (what a front end
//            decides from the records); fork_guard.hpp (the fork epoch); tests/cpp/test_pool.hpp (the test
//            pool, which keeps its own copy of these mechanics until P3 is done).
//
// What a block pool is. The core describes a block of audio as jobs (rt/executor.hpp, rt/job.hpp) and
// leaves the threads to the front ends (ADR-0003 5.1). A block pool is those threads: up to
// max_participants() - 1 workers, made once by start() off the audio thread, which sleep between the
// host's blocks and run each block's jobs beside the caller (participant 0: the audio thread, or the
// thread of an offline render). Its life, per block:
//
//   thread     call or event          what happens
//   caller     begin_block(id, P)     the workers it admits are chosen, the block's facts go into a slot,
//                                     the block word opens, and the workers are woken if one sleeps
//   worker     woken                  reads the facts, and joins if admitted
//   caller     run(job, cap)          publishes the job (rt::JobSlots) and runs it as participant 0
//   worker     in the block           runs fn for every job it finds whose cap includes it
//   caller     end_block()            the block word closes; the block's statistics are taken
//   worker     the block over         parks until the next block opens, or rests (below)
//
// The pool decides nothing about the arithmetic: the job code (rt/job.hpp) shares a job's units out
// through claims and counts, so a worker that is absent, late, resting or left out changes who runs a
// unit, never what it computes. Every decision the pool makes is a decision to leave a worker out.
//
// The block word. One 32-bit atomic word, (seq << 2) | (rejoin << 1) | open: seq numbers the blocks
// that admit a worker (1, 2, ..., 2^30 - 2, then 1 again: never 0, which no block uses), open says a
// block is under way, and rejoin is the second wake's mark (the offline pool, below). Every worker
// sleeps on this word (on macOS std::atomic<uint32_t>::wait, one __ulock call; on Linux the futex
// itself, below), and each new block changes it. A block at P = 1, or one that admits no worker,
// changes no word and wakes nobody: its jobs run on the caller alone, whatever their caps, with every
// worker absent.
//
// Who is admitted. begin_block admits, of the workers 1 .. P - 1, those that are ready, the
// lowest-numbered first, as many as the process-wide budget grants (below). A worker is ready when it
// runs and its class matched: read back as the setup asked at its start, and for the real-time class
// given the caller's (apply_caller_class, below), never while pending or after a class call of its own
// failed. No worker numbered from P up takes a missing one's place: worker w is participant w, so a job
// of the block's cap has no share for it, and it would only spin and hold a worker of the budget. So a
// worker that failed leaves the block one participant fewer (ADR-0003 5.2's P6 note, item (f)). The
// facts carry the admitted workers as a mask, since a failed one may sit among ready ones.
//
// The block's facts, in two slots. begin_block writes the block's facts (its id, the last generation
// published before it, its participants, the workers admitted and their mask, its kind and the front
// end's interval stamps) into slot seq & 1 (block_word::slot), the slot of the block before last, and
// only then stores the word. A worker that loaded the word reads the slot, fences, and accepts what it
// read only if the word's seq has not moved meanwhile: a sequence lock, as rt::JobSlots reads a job's
// descriptor. A reader of block seq finds its slot intact while the next block begins; only the block
// after next rewrites it, and the block between has moved the seq first. That holds across the seq's
// wrap too: the largest seq is even, so block 1, odd, follows a block of the other slot. (With an odd
// largest seq, as before P6.1's check, the two would share a slot, and a reader still on the older
// one's facts as block 1 began would see that block's closed word, the same seq, and keep a mix of
// both.)
//
// The sleeper count and the fence pairing. Waking costs a system call, so begin_block wakes only when
// a worker may be asleep: each worker counts itself in a sleeper count before it parks. The two sides,
// in order:
//
//   begin_block (the caller)                        a worker about to park
//   1  the facts, then the word (release)           1  sleepers += 1
//   2  a seq_cst fence                              2  a seq_cst fence
//   3  sleepers, relaxed; wake if not 0             3  the word, reloaded (acquire)
//                                                   4  park only if it holds nothing new, and only
//                                                      on the value it loaded
//
// All seq_cst fences fall in one total order. If the caller's fence comes first, everything before it
// (the word's store) is visible after the worker's fence, so the worker's reload sees the new block
// and it does not park; otherwise the caller's read after its fence sees the worker's count, and it
// wakes it. Either the worker sees the block or the caller sees the worker. The two halves each guard
// against a defect that a review of the test pool planted and no test caught: a wake without the
// sleeper check (named D6a there: a system call in every block, though nobody sleeps), and the
// sleeper count read before the word's store (D6b: a worker that counts itself in between loads the
// old word and parks, the caller has read no sleeper and wakes nobody, and the worker sleeps through
// the block). ThreadSanitizer models no fence, so review keeps them; the hold points (Holds, below)
// let a test stop each side between its steps.
//
// In a block. A worker that finds a block it has not handled reads its facts and joins only if the
// block admits it. It then spins on the job slots and runs fn for every job published while the block
// is open whose cap includes it, with its own wait_ctx (its record's WaitClock, below): never one
// published before the block (it starts from the facts' last generation) nor after its end (it checks
// the word again after reading a job). It leaves when the word's seq changes or the block closes, when
// the spin cap passes without a job, or at stop(). A job's cap may exceed its block's
// (rt::Executor::run): the workers the block left out are absent, which the job code absorbs. This loop
// is nonblocking (in_block, take): it reads only the duration counter, so RealtimeSanitizer polices it on
// every worker, and its spin cap counts ticks, never a clock call.
//
// The clock: the duration counter (timed_spin.hpp). The spin cap, the rest rule, a park's length and
// the block's stamps (begin_block's start, each worker's join, end_block's end) are counter ticks: a
// register read, no system call, which a nonblocking function may make. Where no counter is usable
// (timed_spin.hpp's fallback, or PoolTiming::spin_clock in tests), the in-block loop counts its spins
// against the spin cap converted at construction (spin_rate()), the workers time their parks and rests
// with steady_clock between blocks, and the blocks carry no stamps: BlockStats::timed says which.
//
// One park per block, and the rest rule (ADR-0003 5.2's P6 note, item (i)). A worker parks once at
// the end of a block it took part in, until the next one opens: the usual case, since a host leaves
// idle time between its callbacks. If the next block is already open when it looks (blocks back to
// back: tests, validators, prefetching hosts, an overload), it joins at once, unless it has not
// blocked for rest_after (100 ms by default: a tenth of the second of computing without blocking
// after which macOS's fail-safe demotes a real-time thread, ADR-0003 3.7). Then it rests: it parks on
// the open block's word, sits that block out, and the next begin_block wakes it. Time inside a job
// function counts as not blocking: a worker that spent rest_after in long jobs (or held in one, as
// tests hold workers) is due for its rest at its next block. So no worker runs for a second without
// blocking, and back-to-back blocks lose one block per worker per rest_after. Whether a park blocked:
//
//   platform   a park blocked if                           how it knows
//   Linux      it lasted rest_min (10 us), and the         FUTEX_WAIT returned 0: it was queued, and
//              kernel put the worker to sleep in it        woken
//   others     it lasted rest_min                          the library polls the word before its wait
//                                                          sleeps (libc++ for 4 us), so a wait of 10 us
//                                                          got into the kernel's
//
// A rest that did not block is tried again at the next block's end (its block is joined first).
//
// One after the other. The workers sleep in the same gaps between blocks, so their rests fall due in the
// same block. If they all took them there, the caller would play that block alone: with five workers, six
// times its share of the work, and just when there is no time to spare, for nobody is due for a rest as
// long as there are gaps. So a block has one rest to give (RestTurn). The first worker that asks has it; the
// others that are due join the block and ask again in the next one. Five blocks then take a fifth longer,
// instead of one that takes six times as long. Blocks may be so long that the last in the row would wait for
// too many of them. So a worker that has not blocked for one and a half times rest_after (150 ms) rests in
// any case, whoever rests beside it.
//
// Why Linux parks on the futex itself (your decision of 2026-12-21: P6.2 makes the rule exact there).
// libstdc++'s std::atomic wait polls with pauses and then sched_yield calls before it sleeps, and a
// yield can let other threads run for rest_min while this one never sleeps; a worker that loses its
// core on full cores waits that long too. Such a park looked like a block by its length: PR #20's first
// CI run saw 385 ms of a worker's processor time without a voluntary context switch in back-to-back
// blocks, where the length measure stayed at 100.4 ms. FUTEX_WAIT says what happened: 0 once the worker
// was queued and woken (it slept), EAGAIN if the word had already moved (it never slept), EINTR if a
// signal came first (counted as not sleeping, the safe side). The other way, the kernel's switch count
// (getrusage before and after), is a system call the per-block rule forbids on a worker (at most one
// park per block, ADR-0003 5.8). The futex says 0 without a sleep in one case, a wake that lands between
// the worker's queueing and its call to schedule() (tens of nanoseconds in the kernel's
// futex_wait_queue); such a wait returns at once, and rest_min leaves it out. Parking on the futex
// directly means waking on it directly too: libstdc++'s notify skips its system call when its own waiter
// table, which a raw waiter is not in, says no one waits. So on Linux the block word's park, its wakes
// and stop()'s are the futex calls (park_word and wake_word, below); the waiter's next reload of the
// word, acquire, is what orders the block's facts for it, as before.
//
// The futex alone would sleep at once, so on Linux a worker first polls the word itself for 4 us
// (kParkPollS), as libc++'s wait does inside: in back-to-back blocks the next block opens within that,
// and the worker joins it without a park or a wake. It polls before it counts itself as a sleeper, so
// such a block costs begin_block no system call at all. (Without the poll, as in this step's first CI
// run, the workers slept in the microsecond between two blocks: under ThreadSanitizer 99% of the workers'
// blocks were a context switch, and begin_block's median was 5.5 us.)
//
// On macOS the length rule stays: the SDK's libc++ polls the word for 4 us and then sleeps in __ulock
// (its atomic_sync.h, no yields between), and a worker that loses its core there for rest_min still
// counts (P6.1's open question; the P6 plan's macOS priority test watches for a demotion instead).
//
// The offline pool: an early park, and the rejoin bit (5.2's P6 note, item (j)). A pool whose policy
// is not real time (Wait::kRealtime false: OfflinePool) has no deadline and may sleep inside a block.
// Its workers spin only 2 ms between a block's jobs, then park early; run() may then wake them once
// per block id, for its job. The wake needs the word to change: a worker parked on the open block's
// word would sleep on through a notify that left it unchanged (atomic wait returns only once the value
// differs). So run() sets the word's rejoin bit (release), fences, reads the sleeper count and wakes
// only if someone sleeps: the same pairing as begin_block's. A worker that joined the block and parked
// early reads the bit as news and joins again; one that rested or was not admitted reads it as nothing
// new and sleeps on. Such a pool may so park twice per block per worker (early, and at the block's end)
// and its caller wake twice (begin_block and run), which ADR-0003 5.8 allows only to pools that are not
// real time. A real-time pool's run() has no wake: its workers that pass the spin cap sit the rest of
// the block out.
//
// Why run() counts only the early parks begun in the open block. A worker that parked early near a
// block's end sleeps on into the next block: the next begin_block wakes it, but it may not have run yet
// when that block's first run() looks. Were it counted, that run() would spend the block's one rejoin
// wake on it, and the workers that park early later in the block would sleep through the rest of it. So
// each worker tags its early park with its block's seq (early_seq), and run() wakes only for a worker
// whose tag is the open block's. (test_block_pool.cpp's "the parking pool's second wake" found the
// defect on 2026-12-20, when its rounds ran block after block on a loaded machine, and now pins it.)
//
// The real-time pool (ADR-0003 5.6; 5.2's P6 note, items (b), (c) and (f)). RealtimePool<Wait> is a
// BlockPool whose policy must be real time (a static_assert: TimedSpin in production, SpinWait in some
// tests); its workers may be real time or, for the test mode realtime-normal, interactive. Real-time
// workers start with their class pending (thread_class.hpp): on macOS each declares a time constraint
// from start()'s pending period on itself as it starts and reads it back, on Linux each is created
// SCHED_FIFO at priority 1. While the class is pending the pool admits no worker: every block runs at
// P = 1 for the word, with the same bits. apply_caller_class (off the audio thread, once the front end's
// monitor has read the caller) gives every worker the caller's own class, from the calling thread
// through each worker's port (macOS) or handle (Linux), and the workers whose call succeeded are ready
// from the next block. A worker whose call failed stays out, one participant fewer, counted
// (class_failed). A class that cannot be matched at all (Linux's EPERM without privilege, or every call
// refused) sets class_unmatched, and the front end asks for P = 1: found at start(), the workers made
// are stopped and joined; found by apply_caller_class, none is ready any more, and they sleep, parked,
// until the owner's stop(). They are not stopped there, because blocks may be running, and stop() writes
// the caller's own state.
// On Linux a pool of real-time workers has at most the usable CPUs less one participants, the caller
// among them (so start() takes at most the usable CPUs less two workers): one CPU stays free of its
// spinning FIFO threads. A FIFO thread runs until it blocks, and one of equal priority never takes its
// core, so with a FIFO thread on every CPU one more anywhere (another image's pool, the host's) could keep
// a participant off its core while the others spin for it (PL7 in the P6 plan).
//
// A block that is far too late. Spinning is safe as long as blocks end: between them every worker parks, and
// a parked thread holds no core. In a block that does not end the workers spin on, each on a core of its own
// at real-time priority, and if those are all the cores that run, nothing else in the machine gets one
// (thread_class.hpp tells what came of it). macOS takes the class from a real-time thread that computes for
// a second without a rest, and Linux keeps a twentieth of each second for the others, but neither is a
// promise that this pool may lean on. So a real-time worker looks at the age of its block, against a bound:
//
//   bound = the longest block's length (WorkerSetup::period_s) + give_up_s (100 ms)     after its start
//
//   where the bound finds the worker   what it does                                    its class
//   between two jobs                   leaves the block and parks, as after the spin   keeps it: a parked
//                                      cap                                             thread holds no core
//   in a wait inside a job             gives its class up, waits on as an ordinary     gone, until
//                                      thread, takes no more units, and leaves with    apply_caller_class
//                                      the job (timed_spin.hpp)                        gives it back
//
// A worker without its class is in no block: begin_block leaves it out, and it declines a block that was
// opened just before it gave up. When it may come back the front end decides. The audio thread goes on alone:
// the job code absorbs a worker that leaves. The interactive workers of the other pools have no bound. The
// system takes their cores away whenever it needs one.
//
// A worker that waits in vain. Much sooner than that a worker may be of no use. In a job that goes ahead of
// the audio thread in lists of units (rt/list_job.hpp) nobody can go on before the last unit of a list is
// done, and if the thread that has it has lost its core, all others spin in vain, on cores that it might go
// on with. So each has a patience. When it has waited so long for work, it leaves job and block and parks, as
// after the spin cap. The next begin_block's wake is the one that fetches it back: one wake and one park a
// block, as ever. (If a newer block is open by then, it joins that at once.) What is left of the block's work
// is done by those who are still there.
//
// They go one after the other, because one core is enough for the thread that has lost its own, and when it
// comes back the others have work again:
//
//   worker            1        2      3      4      5             the audio thread, while it does no more
//   its patience      0.5 ms   1 ms   2 ms   4 ms   8 ms  ...     than see the workers in: 0.1 ms
//
// Reckoned for six threads that play a full piano, one of which loses its core for 0.4 to 3 ms (2026-12-29):
// with buffers of 128 or 256 samples no buffer is late then, if a core that has become free is all that the
// thread needs. If all five went at the same time, after half a buffer, a third of these mishaps would make a
// buffer of 128 late, twice as many as if nobody went at all: two threads, or one, cannot do what is left of
// the block. As the bound, all this is for real-time workers: from the others the system takes a core
// whenever it needs one.
//
// The bound holds for one block of the pool's. A front end that makes several of one block of its host's has
// one for each, and blocks that end, but late, one right after the other, meet none. Both are the front end's
// to look after, with the rules of late_watch.hpp, which are asked before each block and after it.
//
// The budget (ADR-0003 5.5). A ProcessBudget is one process-wide count of the workers every real-time
// pool of the process may admit at once (the performance cores less one, in production): begin_block
// reserves up to the block's wanted workers from it, admits as many as it granted, and end_block
// returns them. A reservation is a fetch_sub and, when it took more than was there, one fetch_add to
// give the excess back: a bounded pair of atomic operations, no loop, so it never waits. The workers
// it did not grant are left out by design, which G1 allows (run() still publishes its cap). Reserving
// once the block's P is chosen never holds four for a block that uses one. The front end attaches it;
// bdsmcore, bdsmrender and the test mode run without one.
//
// The workers' workgroups (macOS; ADR-0003 5.6, and 5.2's P6 note, items (d), (e) and (h)). There the
// workers of a real-time pool join an OS workgroup, so that the system schedules them together, toward the
// block's deadline. That code, and the framework it links, is a target of its own (pools/workgroups, whose
// Membership implements the seam), so that nothing that uses the pools alone loads CoreAudio. This header
// knows only when a worker may touch its workgroup: WorkerGroups, a runtime pointer given with
// set_groups() before start(), null by default. A worker calls it on itself:
//
//   worker_started    at its start, once its class is set: a workgroup is for real-time threads
//   block_entry       at every wake that read a new block's facts, before its region opens; also in a
//                     block that did not admit it or that it rests through, where it can still change its
//                     workgroup
//   block_exit        once it has left the block's loop, its region closed, before it parks
//   worker_stopping   at stop(), its last act: a thread that exits inside a workgroup ends the process
//
// and start() calls workers_started() on its own thread, when every worker has started and before a block
// can admit one. So the workgroup's system calls, the ones ADR-0003 5.8 allows a worker besides its park,
// are never made inside a region or a job.
//
// quiesce()'s handshake. Before it enters a job a worker announces it (inside = g, seq_cst) and then
// reads the retired floor (seq_cst); quiesce() raises the floor to the last generation published
// (seq_cst) and then waits until no worker is inside. In the total order of those seq_cst operations,
// either the worker's read comes after the floor's raise (it sees the floor and passes the job over),
// or its announcement comes before quiesce's reads (quiesce waits for it). So no worker is inside fn
// once quiesce() returns, and none enters a job published before it. A job plan calls it before it
// re-zeroes its words or is destroyed (rt/job.hpp: bind, init, the destructor).
//
// Exactly the cap given (G1, the gap the P6 plan's reading of P3 found). JobPlan::run sums the
// participants' sub-block counts over the cap it passes, and participant 0 waits for the sum over the
// cap its JobCall carries; a smaller published cap would leave it waiting forever. So run() publishes
// the cap it is given, in every participant's JobCall, and a pool runs fewer workers only by leaving
// them out (not admitted, not woken, resting, stopped, dead), never by rewriting the cap.
//
// Where a participant is. Its JobCall also says on which group of fast cores the thread is as it takes the
// job (core_group.hpp). Work that comes again with the same numbers then goes to the group whose cache has
// them (rt/list_job.hpp, "Two ends"). Nothing else hangs on it, so it does no harm that the system may move a
// thread a moment later.
//
// The block's statistics. Each participant keeps a record (ParticipantRecord) that it alone writes,
// relaxed, tagged with the seq of the block it describes: whether it joined or rested, when it joined
// (the counter), and its WaitClock (timed_spin.hpp): the units it ran (UnitCount, or TimedSpin) and,
// for participant 0 under TimedSpin, its waits by site. end_block() reads every worker's record and
// keeps only those tagged with the block's seq, so a worker that writes late (descheduled after it read
// the facts) is never counted in the next block's statistics, and converts the ticks to seconds.
// last_block() returns them; participation.hpp decides from them.
//
// Still at work. In a job that goes ahead of the caller (rt::JobKind::ahead) the workers go on when the
// caller has left with what it needs, often until after the next block's start. Such a worker cannot come
// sooner, however well the system treats it. So the time it takes to join counts from when it came out of
// that job, and if it is still in there when the block ends it counts as at work, not as absent:
//
//   the caller   | block 1 |             | block 2                    |
//   a worker     | at work for block 1           |   | in block 2     |
//                                         <----->        at work: no fault of its own
//                                                 <->    join_s: how long it took to join
//
// A job of the other kind is over when the caller leaves it. A worker that is still in there has lost its
// core, and counts as late or absent as ever.
//
// A worker's start, and the pool's lifecycle. start(setup, workers) runs off the audio thread, outside
// any DenormalGuard (Linux threads inherit their creator's floating-point state). It makes the workers
// with thread_class.hpp's create_thread, in setup's class, and returns once each has, on itself: set or
// read back its class, touched its stack (setup.touch_bytes), made RealtimeSanitizer's thread state,
// written its own blocks, attached to the observer if there is one, joined its workgroup if the pool has
// groups, and reported. stop() quiesces, sets the stop flag, moves the word, fences, wakes every sleeper
// and joins. A stopped pool keeps max_participants(): its jobs run at the cap given, with the workers
// absent. Once install_fork_guard() has run (bdsmcore and the tests install it; the plugin never does), a
// pool made before a fork is dead in the child (fork_guard.hpp): begin_block opens no word and wakes
// nobody, run() runs fn on the caller alone, quiesce() returns at once, stop() and the destructor forget
// the threads (they do not exist there), and start() refuses. Without the guard the epoch never moves, so a
// pool in a forked child acts as a live one (fork_guard.hpp: a host that forks with a plug-in's pool running
// is not supported).
//
// The tests' seams. The observer (PoolObserver) is a runtime pointer, null in production, through
// which a test's probe sees each worker's start, regions and parks and the caller's wakes; each thread
// reads it once per block. The hold points are a template parameter (Holds, NoHolds by default, whose
// calls inline to nothing), so production code has none: before a worker counts itself as a sleeper,
// after it, and in begin_block between the word's store and the sleeper read; and one fault point, a
// worker's class call made to fail (class_fault), for the class tests.
//
// Reserved: a second protocol class between blocks (ADR-0003 15, requirement 6: "designed and
// reserved, not built"). The block's facts carry a kind, always BlockKind::step here, and the worker
// loop has one documented point, after a block's end and before the park, where a later step would
// serve that class's unclaimed sub-units. Nothing else is built.
//
// Not here: the job code and its protocol (rt/job.hpp); the descriptor's publication (rt::JobSlots);
// ParkWait (park_wait.hpp); the counter and the timed spin (timed_spin.hpp); the workers' classes,
// stacks and topology (thread_class.hpp, topology.hpp); the stall detector and the adaptive cap
// (participation.hpp); the workgroups themselves (pools/workgroups, macOS); which pool a front end runs
// and when (the P6 plan's P6.4-P6.6).

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <thread>

#if defined(__linux__)
#include <linux/futex.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

#include "bdsm/config.hpp"
#include "bdsm/pools/core_group.hpp"
#include "bdsm/pools/escape.hpp"
#include "bdsm/pools/fork_guard.hpp"
#include "bdsm/pools/park_wait.hpp"
#include "bdsm/pools/thread_class.hpp"
#include "bdsm/pools/timed_spin.hpp"
#include "bdsm/pools/topology.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/job.hpp"
#include "bdsm/rt/sync.hpp"

namespace bdsm::pools {

// ===========================================================================================================
// The block word's encoding
// ===========================================================================================================

/// The block word, (seq << 2) | (rejoin << 1) | open (the overview). Plain functions, shared by the pool
/// and its tests.
namespace block_word {

inline constexpr std::uint32_t kOpen = 1U;    ///< a block is under way
inline constexpr std::uint32_t kRejoin = 2U;  ///< run()'s second wake was made in this block (offline pools)
inline constexpr unsigned kSeqShift = 2U;     ///< the seq's place in the word
/// The largest seq: 2^30 - 2. After it comes 1: seq 0 is never a block's, so a record still tagged 0
/// (never written) matches no block. It is even, so that a block's facts slot (slot()) differs from the
/// next block's across the wrap too (the overview's two slots; 2^30 - 1 before P6.1's check).
inline constexpr std::uint32_t kMaxSeq = (1U << 30U) - 2U;

/// The word of block `seq`, open (begin_block).
[[nodiscard]] constexpr std::uint32_t open(std::uint32_t seq) noexcept { return (seq << kSeqShift) | kOpen; }
/// The word of block `seq`, closed (end_block, stop).
[[nodiscard]] constexpr std::uint32_t closed(std::uint32_t seq) noexcept { return seq << kSeqShift; }
/// A block is under way.
[[nodiscard]] constexpr bool is_open(std::uint32_t word) noexcept { return (word & kOpen) != 0; }
/// run()'s second wake was made in this block.
[[nodiscard]] constexpr bool rejoin(std::uint32_t word) noexcept { return (word & kRejoin) != 0; }
/// The block's seq.
[[nodiscard]] constexpr std::uint32_t seq(std::uint32_t word) noexcept { return word >> kSeqShift; }
/// The seq after `seq`: 1 .. kMaxSeq, then 1 again (never 0).
[[nodiscard]] constexpr std::uint32_t next_seq(std::uint32_t seq) noexcept {
  return seq >= kMaxSeq ? 1U : seq + 1U;
}
/// The slot of block `seq`'s facts (the overview's two slots): seq & 1. Two blocks in a row never share
/// one, across the wrap too, since kMaxSeq is even (the static_assert below).
[[nodiscard]] constexpr std::uint32_t slot(std::uint32_t seq) noexcept { return seq & 1U; }

static_assert(seq(open(kMaxSeq)) == kMaxSeq && seq(closed(kMaxSeq) | kRejoin) == kMaxSeq);
static_assert(next_seq(kMaxSeq) == 1U && next_seq(0U) == 1U && next_seq(1U) == 2U);
static_assert(slot(next_seq(kMaxSeq)) != slot(kMaxSeq) && slot(next_seq(1U)) != slot(1U),
              "two blocks in a row, across the wrap too, use different slots of the facts");
static_assert(is_open(open(1)) && !is_open(closed(1)) && !rejoin(open(1)) && rejoin(open(1) | kRejoin));

}  // namespace block_word

// ===========================================================================================================
// What a block is, and what it leaves: plain values
// ===========================================================================================================

/// A block's kind (ADR-0003 15, requirement 6). Only the per-sample step exists; another protocol class
/// between blocks is reserved, not built (the overview).
enum class BlockKind : std::uint8_t {
  step = 0,  ///< the job protocol's per-sample jobs: every block in P6
};

/// The stamps of the VST3 host's interval for a block (the P6 plan's steps P6.3 and P6.5), which the
/// front end reads from mach_absolute_time at processBlock's entry and hands over with set_block_timing.
/// mach_absolute_time ticks, never the duration counter's (the plan's rule on two clocks); 0: none.
struct BlockTiming {
  std::uint64_t start_abs = 0;     ///< the interval's start, mach_absolute_time ticks; 0: none
  std::uint64_t deadline_abs = 0;  ///< the interval's deadline, mach_absolute_time ticks; 0: none
};

/// A block's facts as a worker read them (a plain copy, checked against the block word): what the
/// observer's region calls receive. The caller's begin_block wrote them.
struct BlockInfo {
  std::uint64_t id = 0;              ///< begin_block's block_id
  std::uint64_t base = 0;            ///< the last generation published before the block: its jobs are newer
  std::uint32_t seq = 0;             ///< the block's seq on the block word (1 .. block_word::kMaxSeq)
  int participants = 1;              ///< begin_block's participants
  int admitted = 0;                  ///< the workers admitted: the bits set in admit_mask
  std::uint64_t admit_mask = 0;      ///< bit w set: worker w is admitted (the overview: who is admitted)
  BlockKind kind = BlockKind::step;  ///< always step (the overview: reserved)
  BlockTiming timing{};              ///< the front end's interval stamps for the block (0: none)
  std::uint64_t start = 0;           ///< the counter at begin_block's start, ticks (0 in the fallback)
};

/// Participant 0's timed waits in a block (timed_spin.hpp's WaitClock, converted to seconds by
/// end_block): its longest sample-scope wait, its largest job-scope excess, every timed wait's total, and
/// how many waits were timed (those that outlasted the lazy checks). Zero under a policy that times
/// nothing (every one but TimedSpin) and in a block at P = 1, where nothing waits.
struct WaitTimes {
  double sample_longest_s = 0.0;  ///< the longest single wait at wait_count or wait_capture
  double job_excess_s = 0.0;      ///< the largest excess at wait_subblock over participant 0's busy time
  double total_s = 0.0;           ///< every timed wait (reported, never decided on)
  std::uint32_t waits = 0;        ///< the waits timed
};

/// A block's statistics (the overview), taken by end_block() on the caller and read there with
/// last_block() until the next end_block(). Plain values. The times are seconds from the duration
/// counter (timed true), or, in the fallback, absent (timed false: no stamps) with participant 0's waits
/// counted in spins and converted at spin_rate().
struct BlockStats {
  std::uint64_t id = 0;  ///< begin_block's block_id
  std::uint32_t seq =
      0;  ///< its seq on the block word; 0 for a block that opened no word (P = 1, none admitted)
  int participants = 1;  ///< begin_block's participants
  /// The workers the block wanted: the ready ones among 1 .. P - 1 (ready: running, their class
  /// matched). A worker not ready, or numbered from P up, is not counted anywhere below.
  int wanted = 0;
  int admitted = 0;  ///< of them, the workers admitted: the budget's grant (wanted without a budget)
  int joined = 0;    ///< of them, those that joined the block (their records say so)
  int rested = 0;    ///< of them, those that sat it out to rest (the rest rule)
  /// Of them, those that were in an earlier block's job all through this one, because that job goes ahead of
  /// the caller (the overview: still at work).
  int at_work = 0;
  int absent = 0;  ///< admitted - joined - rested - at_work: late past the block's end, or gone
  /// The wakes the caller made in the block (begin_block's, and run()'s rejoin): one whenever a worker had
  /// counted itself as a sleeper. On Linux each is a system call (FUTEX_WAKE), whether or not a worker is
  /// in its wait yet; elsewhere the library makes one only if a worker is.
  int wakes = 0;
  BlockKind kind = BlockKind::step;  ///< the block's kind: always step
  /// The units each participant began in the block (UnitCount or TimedSpin; 0 under a policy without
  /// a count), by participant: 0 the caller, w worker w. A worker's count is kept only if its record
  /// carries the block's seq.
  std::array<std::uint32_t, rt::JobPlan::kMaxParticipants> units{};
  bool timed = false;       ///< the stamps below are the counter's (false: the fallback, no stamps)
  std::uint64_t start = 0;  ///< the counter at begin_block's start, ticks (0 without one)
  std::uint64_t end = 0;    ///< the counter at end_block, ticks (0 without one)
  double duration_s = 0.0;  ///< end - start, seconds (0 without stamps)
  /// How long worker w took to join, seconds: from the block's start, or, if it was still at work for an
  /// earlier block then (the overview), from when it came out of that; never below 0. -1 for a worker that
  /// did not join it (and for participant 0).
  std::array<double, rt::JobPlan::kMaxParticipants> join_s{};
  double last_join_s = -1.0;  ///< the longest join_s of any worker (-1: none joined)
  WaitTimes p0{};             ///< participant 0's timed waits (TimedSpin)
};

/// What a worker is doing, for tests and reports (its owner's relaxed stores; a read is a snapshot).
enum class WorkerPhase : std::uint8_t {
  stopped = 0,   ///< no thread: before start(), after stop()
  starting = 1,  ///< created, not yet reported
  between = 2,   ///< between blocks: counting itself, reloading the word, reading facts
  parked = 3,    ///< about to wait, or waiting, on the block word (entry into the wait is not observable)
  in_block = 4,  ///< in a block, spinning for jobs
  in_fn = 5,     ///< inside a job function
};

/// One worker's counts since its pool's last start(), as read by worker_counts() (each its owner's
/// relaxed stores: a read between blocks is exact, one during a block a snapshot).
struct WorkerCounts {
  std::uint64_t joins = 0;         ///< blocks joined (a rejoin is not counted here)
  std::uint64_t rejoins = 0;       ///< joins again of a block after an early park (offline pools)
  std::uint64_t declines = 0;      ///< blocks it was not admitted to
  std::uint64_t parks = 0;         ///< parks: times it waited on the block word after finding nothing new
  std::uint64_t slept = 0;         ///< of them, those the futex says it slept in (Linux; 0 elsewhere)
  std::uint64_t early_parks = 0;   ///< leaves of a block on the spin cap (each then parks)
  std::uint64_t rests = 0;         ///< rests that blocked (the overview's table)
  std::uint64_t rest_retries = 0;  ///< rests that did not block, tried again at the next block's end
  std::uint64_t jobs = 0;          ///< job functions entered
  std::uint64_t retired = 0;       ///< jobs passed over because quiesce() had retired them
  std::uint64_t too_late = 0;      ///< blocks left because they were far too late (the overview)
  std::uint64_t gave_up = 0;       ///< of them, those in which it gave its class up
  std::uint64_t in_vain = 0;       ///< blocks left because it had waited in vain for work (the overview)
};

// -- The pool's timing --------------------------------------------------------------------------------------

/// A spin pool's spin cap by default, the real-time pool's: 50 ms, a twentieth of the second of computing
/// without blocking after which macOS demotes a real-time thread (ADR-0003 5.3; provisional, the P6
/// plan's question 11(b): its step P6.7 measures the margin).
inline constexpr double kSpinPoolSpinCapS = 0.05;
/// An offline pool's spin between a block's jobs before an early park: 2 ms (5.2's P6 note, item (j)).
inline constexpr double kParkingSpinCapS = 0.002;
/// The rest rule's N: 100 ms (5.2's P6 note, item (i); provisional, re-tuned from measurements).
inline constexpr double kRestAfterS = 0.1;
/// How long a worker may wait for a block of its own to rest in, as a multiple of rest_after: after one and a
/// half times that long without blocking it rests beside others too (the overview, "One after the other").
/// Half of 100 ms is time enough for five workers' turns in blocks of up to 10 ms, and it leaves them far
/// from the second after which macOS takes their class away.
inline constexpr double kRestLatest = 1.5;
/// The shortest park that counts as blocking: 10 us (the same item; provisional too). libc++ polls the
/// word for 4 us before its wait sleeps in the kernel, so a park that ended within the poll never slept,
/// and one that lasted 10 us got past the poll into the kernel's wait (or was preempted while it polled);
/// one in between may have slept briefly, and counts as not blocking, the safe side. On Linux the futex
/// must also say that the worker slept (the overview's table), and the length, counted from the pool's
/// own poll, leaves out a wake too early to have found it asleep. It was 100 us until P6.1's check: in
/// back-to-back blocks shorter than that, a rest slept through the rest of its block yet counted as not
/// blocking, and the retries sat out every other block (test_block_pool.cpp's "the rest rule, back to
/// back in blocks shorter than 100 us").
inline constexpr double kRestMinS = 10e-6;
/// Linux: how long a worker checks the word for the next block before it counts itself as a sleeper and
/// parks on the futex, which sleeps at once (the overview): 4 us, the poll libc++'s wait makes (its
/// atomic_sync.h). Back-to-back blocks open the next within it, without a sleep or a wake; idle time
/// between blocks costs each worker this much spinning, once per block.
inline constexpr double kParkPollS = 4e-6;
/// How much later than due a block may get before a real-time worker leaves it, and inside a job gives its
/// class up (the overview): 100 ms. No host's buffer can still be saved then, and it is a tenth of the
/// second after which macOS steps in itself.
inline constexpr double kGiveUpS = 0.1;
/// The patience of the first real-time worker (the overview: a worker that waits in vain): half a
/// millisecond, longer than the longest unit that anybody waits for in a full piano.
inline constexpr double kPatienceS = 0.5e-3;
/// The bounds a pool's timing is clamped into (resolved_timing).
inline constexpr double kMinSpinCapS = 1e-6;    ///< the shortest spin cap: 1 us
inline constexpr double kMinRestAfterS = 1e-3;  ///< the shortest rest_after: 1 ms
inline constexpr double kMinGiveUpS = 1e-3;     ///< the shortest give_up_s: 1 ms
inline constexpr double kMaxTimingS = 60.0;     ///< the longest spin cap, rest_after or give_up_s: 60 s

/// A pool's timing (the overview), given to its constructor. Every value is in seconds. spin_cap_s,
/// rest_after_s, give_up_s and patience_s take their defaults when not positive (or NaN), rest_min_s when
/// negative (or NaN); the others are clamped (resolved_timing).
struct PoolTiming {
  /// In a block, the time without a job after which a worker leaves it and parks: 0 takes the pool's
  /// default, kSpinPoolSpinCapS for a real-time policy's pool, kParkingSpinCapS for the others.
  double spin_cap_s = 0.0;
  double rest_after_s = kRestAfterS;  ///< the rest rule's N: who has not blocked this long is due for a rest
  /// A park counts as blocking if it lasted this long (0 .. rest_after; kRestMinS says why 10 us) and,
  /// on Linux, the futex says the worker slept in it. Below the library's poll it counts, elsewhere than
  /// on Linux, parks that never slept: at 0 every park that waited counts, and back-to-back workers then
  /// never rest.
  double rest_min_s = kRestMinS;
  /// How much later than due a block may get before a real-time worker leaves it (the overview: a block that
  /// is far too late). Longer only in tests that hold a worker for longer.
  double give_up_s = kGiveUpS;
  /// How long the first worker waits for work, in a job that can spare it, before it parks until the next
  /// block (the overview: a worker that waits in vain); how long everybody else does follows from it
  /// (patience_of). 0: kPatienceS in a pool of real-time workers, and as long as it takes in any other. More,
  /// for tests: that long, whatever the workers' class.
  double patience_s = 0.0;
  /// Tests: measure in spins and steady_clock, as where no counter is usable (the overview's clock),
  /// though one is.
  bool spin_clock = false;
};

/// `t` with its defaults filled in and its values clamped: spin_cap_s into kMinSpinCapS .. kMaxTimingS
/// (0 or less, or NaN: the default for a pool that parks, `parking`, or for a spin pool); rest_after_s
/// into kMinRestAfterS .. kMaxTimingS (0 or less, or NaN: kRestAfterS); rest_min_s into 0 ..
/// rest_after_s (below 0, or NaN: kRestMinS, then clamped); give_up_s into kMinGiveUpS .. kMaxTimingS (0 or
/// less, or NaN: kGiveUpS); patience_s into kMinSpinCapS .. kMaxTimingS (0 or less, or NaN: 0, which start()
/// fills in when it knows the workers' class). Pure.
[[nodiscard]] constexpr PoolTiming resolved_timing(PoolTiming t, bool parking) noexcept {
  // Each test is written so that NaN fails it ("> 0.0" is false for NaN) and takes the default.
  t.spin_cap_s = t.spin_cap_s > 0.0 ? std::clamp(t.spin_cap_s, kMinSpinCapS, kMaxTimingS)
                                    : (parking ? kParkingSpinCapS : kSpinPoolSpinCapS);
  t.rest_after_s =
      t.rest_after_s > 0.0 ? std::clamp(t.rest_after_s, kMinRestAfterS, kMaxTimingS) : kRestAfterS;
  t.rest_min_s = std::min(t.rest_min_s >= 0.0 ? t.rest_min_s : kRestMinS, t.rest_after_s);
  t.give_up_s = t.give_up_s > 0.0 ? std::clamp(t.give_up_s, kMinGiveUpS, kMaxTimingS) : kGiveUpS;
  t.patience_s = t.patience_s > 0.0 ? std::clamp(t.patience_s, kMinSpinCapS, kMaxTimingS) : 0.0;
  return t;
}

/// How long participant p waits in vain where worker 1 does so for `first_s` seconds (the overview: a worker
/// that waits in vain): each further worker twice as long as the one before it, kMaxTimingS at most, and the
/// caller, participant 0, a fifth of `first_s`. In seconds; 0 (as long as it takes) for 0. Pure.
[[nodiscard]] constexpr double patience_of(int p, double first_s) noexcept {
  if (p == 0) return 0.2 * first_s;
  double s = first_s;
  for (int w = 1; w < p && s < kMaxTimingS; ++w) s *= 2.0;
  return std::min(s, kMaxTimingS);
}

// ===========================================================================================================
// A participant's record, what wait_ctx points to, and UnitCount
// ===========================================================================================================

/// What a participant did in the block its record describes.
enum class RecordRole : std::uint8_t {
  none = 0,    ///< nothing yet
  joined = 1,  ///< it joined the block
  rested = 2,  ///< it sat the block out to rest (the rest rule)
};

/// One participant's record of its latest block (the overview's statistics), on a granule of its own:
/// written by that participant alone, relaxed, and read by the caller in end_block(). Each JobCall's
/// wait_ctx points to its participant's WaitClock (clock), so a wait policy's per-participant state
/// lives here (UnitCount's units, TimedSpin's units and waits). The pool owns it; it lives as long as
/// the pool.
struct alignas(rt::kSharingGranule) ParticipantRecord {
  /// The seq of the block described (block_word::seq); 0 before the first. Stored last, with release,
  /// so a reader that acquires it sees the fields written before it.
  std::atomic<std::uint32_t> seq{0};
  std::atomic<RecordRole> role{RecordRole::none};  ///< what it did in that block
  std::atomic<std::uint64_t> join{0};  ///< a worker: the counter as it joined the block (0 in the fallback)
  /// A worker: the counter as it came out of the last job that went ahead of the caller, whenever that was
  /// (0: none yet, or the fallback).
  std::atomic<std::uint64_t> came_out{0};
  /// Its units and, for participant 0, its timed waits in that block (reset as a worker joins a block,
  /// and by begin_block for participant 0); its two flags are the pool's (timed: participant 0's record;
  /// spin_clock: the fallback), set at construction; and a real-time worker's bound, which start() gives it.
  WaitClock clock;
};
static_assert(sizeof(ParticipantRecord) == rt::kSharingGranule);

/// ParkWait's hooks for the offline pool: they count the units each participant begins, in its record's
/// WaitClock (owner-written, relaxed), for the reports; nothing else. Constructed per participant and job
/// from JobCall::wait_ctx, which a block pool points at the participant's WaitClock. A null wait_ctx
/// (another executor's, such as SerialExecutor's) counts nothing. Bind ParkWait<UnitCount> only to a
/// block pool, or to an executor that passes a null wait_ctx: any other pointer would be written to.
class UnitCount {
 public:
  /// The participant's WaitClock (null: count nothing).
  explicit UnitCount(void* wait_ctx) noexcept : clock_(static_cast<WaitClock*>(wait_ctx)) {}
  /// Always claim: no perturbation.
  [[nodiscard]] rt::ClaimAdvice before_claim(const rt::SwitchPoint& /*at*/) noexcept BDSM_NONBLOCKING {
    return rt::ClaimAdvice::claim;
  }
  /// At a unit's start, one more unit in the record. Its owner alone writes it, so a relaxed load and
  /// store suffice (no read-modify-write); the caller reads it after the job's counts, which order it.
  void unit_boundary(const rt::SwitchPoint& at) noexcept BDSM_NONBLOCKING {
    if (clock_ == nullptr || at.what != rt::Switch::unit_begin) return;
    clock_->units.store(clock_->units.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
  }
  void wait_begin(const rt::SwitchPoint& /*at*/) noexcept BDSM_NONBLOCKING {}  ///< nothing
  void wait_park(const rt::SwitchPoint& /*at*/) noexcept BDSM_NONBLOCKING {}   ///< nothing
  void wait_end(const rt::SwitchPoint& /*at*/) noexcept BDSM_NONBLOCKING {}    ///< nothing

 private:
  WaitClock* clock_;  ///< the participant's units; null: count nothing
};
static_assert(WaitHooks<UnitCount>);

// ===========================================================================================================
// Whose rest it is
// ===========================================================================================================

/// The one rest that a block has to give (the overview, "One after the other"): the seq of the latest block
/// whose rest somebody has taken. Any worker may ask; relaxed throughout, since the answer decides who sits a
/// block out and orders nothing else. A worker that asks for a block that is over already sets the word back,
/// and the block now open may then give a second rest: a matter of time, never of what is computed.
class RestTurn {
 public:
  /// Is block `seq`'s rest the caller's? Yes for the first that asks, no for everyone after it.
  [[nodiscard]] bool take(std::uint32_t seq) noexcept BDSM_NONBLOCKING {
    std::uint32_t last = last_.load(std::memory_order_relaxed);
    // Each turn of the loop means that somebody else has just taken a rest, so it ends after a few.
    while (last != seq) {
      if (last_.compare_exchange_weak(last, seq, std::memory_order_relaxed)) return true;
    }
    return false;
  }

 private:
  std::atomic<std::uint32_t> last_{0};  ///< that block's seq; 0, which no block has, before the first rest
};

// ===========================================================================================================
// The tests' seams: the observer and the hold points
// ===========================================================================================================

/// What a test's probe sees of a pool (the overview's seams): a runtime pointer, null in production, set
/// with BlockPool::set_observer before start(). attach runs at a worker's start and may make system
/// calls; the other calls are nonblocking, since a pool makes them from its blocks' paths: the region
/// calls from the in-block loop (on the worker), note_park before a worker waits (outside any region),
/// note_wake inside a wake's escape (on the caller). Each thread reads the pointer once per block.
/// The observer outlives the pool's threads; it is owned by the test.
class PoolObserver {
 public:
  /// On worker `participant` (1 ..), at its start, before it reports: the probe's attach.
  virtual void attach(int participant) noexcept = 0;
  /// On worker `participant`, as it enters block `block`'s loop: the probe's per-sample region opens.
  virtual void region_open(int participant, const BlockInfo& block) noexcept BDSM_NONBLOCKING = 0;
  /// On worker `participant`, as it leaves that loop: the region closes.
  virtual void region_close(int participant, const BlockInfo& block) noexcept BDSM_NONBLOCKING = 0;
  /// On worker `participant`, just before its first wait after it handled block `block_id` (joined,
  /// declined, rested or rejoined it), outside any region: the shim's park. Once per block it handled.
  virtual void note_park(int participant, std::uint64_t block_id) noexcept BDSM_NONBLOCKING = 0;
  /// On the caller, inside a wake's escape, just before the notify: the shim's wake.
  virtual void note_wake(std::uint64_t block_id) noexcept BDSM_NONBLOCKING = 0;

 protected:
  PoolObserver() noexcept = default;
  ~PoolObserver() = default;  // owned by the test, never deleted through this type
  PoolObserver(const PoolObserver&) = default;
  PoolObserver& operator=(const PoolObserver&) = default;
};

/// The hold points a pool calls (the overview's seams): a test's Holds holds a thread there, by spinning
/// on its own flags. The three holds are nonblocking (before_sleeper_read runs inside begin_block);
/// class_fault, read off the audio thread as a worker's class is set, says whether to make that call
/// fail (an invalid value the kernel refuses), for the class tests.
template <class H>
concept PoolHolds = requires(H& h, int worker, std::uint64_t block_id) {
  { h.before_count(worker) } noexcept;           // a worker, before it counts itself as a sleeper
  { h.after_count(worker) } noexcept;            // a worker, after it counted itself, before its fence
  { h.before_sleeper_read(block_id) } noexcept;  // the caller in begin_block, after the word's store
  { h.class_fault(worker) } noexcept -> std::same_as<bool>;  // worker's class call made to fail
};

/// The default hold points: none. Each call does nothing (class_fault: never) and inlines away.
struct NoHolds {
  void before_count(int /*worker*/) noexcept BDSM_NONBLOCKING {}                     ///< nothing
  void after_count(int /*worker*/) noexcept BDSM_NONBLOCKING {}                      ///< nothing
  void before_sleeper_read(std::uint64_t /*block_id*/) noexcept BDSM_NONBLOCKING {}  ///< nothing
  [[nodiscard]] bool class_fault(int /*worker*/) noexcept { return false; }          ///< never
};
static_assert(PoolHolds<NoHolds>);

/// A nonblocking call with nothing in it, which each worker makes as it starts. RealtimeSanitizer makes
/// a thread's state at the thread's first nonblocking call; made here, the sanitizer's own allocation
/// does not fall in the worker's first block (as the test pool's workers do: tests/cpp/test_pool.hpp).
BDSM_NOINLINE inline void touch_realtime_state() noexcept BDSM_NONBLOCKING {}

// ===========================================================================================================
// The workers' workgroups, as the pool calls them (macOS: pools/workgroups)
// ===========================================================================================================

/// The workers' workgroups, as a pool calls them (the overview's table): what each worker does at its
/// start, around each block and at its stop so that macOS schedules the workers together. A runtime
/// pointer (BlockPool::set_groups), null by default; pools/workgroups' Membership implements it. Owned by
/// the front end, declared before the pool: it outlives the pool's threads. The two calls made once per
/// block are nonblocking, so that RealtimeSanitizer polices what a worker does there (no free, no lock);
/// the others run outside every block and may make any call.
class WorkerGroups {
 public:
  /// On worker `worker` (1 ..), at its start, after its class call and the observer's attach, before it
  /// reports. `realtime`: it is a real-time worker whose class call succeeded.
  virtual void worker_started(int worker, bool realtime) noexcept = 0;
  /// On start()'s thread, once workers 1 .. `workers` have all started, before any block can admit one.
  /// Not called by a start() that fails.
  virtual void workers_started(int workers) noexcept = 0;
  /// On worker `worker`, when it has read the facts of a block it had not handled, before its region opens
  /// (`joins`) or, if the block did not admit it or it rests, before it parks (`joins` false).
  virtual void block_entry(int worker, const BlockInfo& block, bool joins) noexcept BDSM_NONBLOCKING = 0;
  /// On worker `worker`, once it has left the loop of a block it joined (the block over, the spin cap, or
  /// stop()), its region closed.
  virtual void block_exit(int worker, const BlockInfo& block) noexcept BDSM_NONBLOCKING = 0;
  /// On worker `worker`, at stop(), its last call before its thread returns.
  virtual void worker_stopping(int worker) noexcept = 0;

 protected:
  WorkerGroups() noexcept = default;
  ~WorkerGroups() = default;  // owned by the front end, never deleted through this type
  WorkerGroups(const WorkerGroups&) = default;
  WorkerGroups& operator=(const WorkerGroups&) = default;
};

// ===========================================================================================================
// The process-wide budget (ADR-0003 5.5)
// ===========================================================================================================

/// The workers every real-time pool of a process may admit at once (the overview's budget): a count
/// that begin_block reserves from and end_block returns to. One per process in production
/// (process_budget(): the performance cores less one); tests make their own. Thread-safe: any number of
/// pools on any threads reserve and release at once, each with a bounded pair of atomic operations (no
/// loop, no wait), so the calls are nonblocking. Its grants never exceed its total; while a reservation
/// gives back what it took beyond the count, another may be granted less than it could have been, never
/// more. Outlives the pools attached to it.
class ProcessBudget {
 public:
  /// A budget of `total` workers (clamped at 0).
  explicit ProcessBudget(int total) noexcept : total_(std::max(total, 0)), available_(std::max(total, 0)) {}
  ProcessBudget(const ProcessBudget&) = delete;
  ProcessBudget& operator=(const ProcessBudget&) = delete;

  /// Reserves up to `wanted` workers (0 or less: none) and returns how many it granted, 0 .. wanted. A
  /// fetch_sub of the whole want, then, if the count held fewer, one fetch_add of the excess: the
  /// overview's bounded pair.
  [[nodiscard]] int reserve(int wanted) noexcept BDSM_NONBLOCKING {
    if (wanted <= 0) return 0;
    const int before = available_.fetch_sub(wanted, std::memory_order_acq_rel);
    const int granted = std::clamp(before, 0, wanted);
    if (granted < wanted) available_.fetch_add(wanted - granted, std::memory_order_acq_rel);
    return granted;
  }
  /// Returns `granted` workers (reserve's answer; 0 or less: nothing).
  void release(int granted) noexcept BDSM_NONBLOCKING {
    if (granted > 0) available_.fetch_add(granted, std::memory_order_acq_rel);
  }
  /// Its total.
  [[nodiscard]] int total() const noexcept { return total_; }
  /// The workers not reserved now (a snapshot; below 0 only while a reservation gives back its excess).
  [[nodiscard]] int available() const noexcept { return available_.load(std::memory_order_relaxed); }

 private:
  const int total_;             ///< the workers it grants at most at once
  std::atomic<int> available_;  ///< total less the workers reserved (and, briefly, an excess taken)
};

/// The process's budget (ADR-0003 5.5): the performance cores less one (read_topology()'s level 0, at
/// least 0), made at the first call (a function-local static: a thread-safe initialization, off the
/// audio thread) and kept. A static of the binary: it counts only this image's pools (ADR-0003 risk 9).
[[nodiscard]] inline ProcessBudget& process_budget() noexcept {
  static ProcessBudget budget(read_topology().performance_cores - 1);
  return budget;
}

// ===========================================================================================================
// The block word's park and wake, per platform
// ===========================================================================================================

/// On Linux a park on the block word is the futex itself, after a poll of the pool's own, and its return
/// says whether the worker slept (the overview: why Linux parks on the futex); elsewhere it is
/// std::atomic's wait, whose length alone decides.
inline constexpr bool kParkSaysSlept =
#if defined(__linux__)
    true;
#else
    false;
#endif

#if defined(__linux__)
static_assert(sizeof(std::atomic<std::uint32_t>) == sizeof(std::uint32_t) &&
                  alignof(std::atomic<std::uint32_t>) == alignof(std::uint32_t) &&
                  std::atomic<std::uint32_t>::is_always_lock_free,
              "the futex calls take the block word's address as a 32-bit integer's");
#endif

/// Parks the calling worker on `word` while it holds `seen` (the overview's park): true if the worker
/// slept, which only Linux can tell (FUTEX_WAIT returned 0: it was queued, then woken; EAGAIN, the word
/// had moved, and EINTR, a signal, return false); elsewhere std::atomic<uint32_t>::wait, relaxed, and
/// false. It returns once the word differs from `seen` or a wake came; a spurious return is harmless,
/// since the caller reloads the word. Between blocks, off the in-block loop: not nonblocking.
[[nodiscard]] inline bool park_word(std::atomic<std::uint32_t>& word, std::uint32_t seen) noexcept {
#if defined(__linux__)
  const long r = syscall(SYS_futex, reinterpret_cast<std::uint32_t*>(&word), FUTEX_WAIT_PRIVATE, seen,
                         nullptr, nullptr, 0);
  return r == 0;
#else
  word.wait(seen, std::memory_order_relaxed);
  return false;
#endif
}

/// Wakes every worker parked on `word`: FUTEX_WAKE on Linux (the park's own call: libstdc++'s notify
/// would skip it, its waiter table empty), always a system call, waiter or not; notify_all elsewhere, a
/// system call only when someone waits. Its callers are the escapes below (on the audio thread) and
/// stop() (off it).
inline void wake_word(std::atomic<std::uint32_t>& word) noexcept {
#if defined(__linux__)
  syscall(SYS_futex, reinterpret_cast<std::uint32_t*>(&word), FUTEX_WAKE_PRIVATE, INT_MAX, nullptr, nullptr,
          0);
#else
  word.notify_all();
#endif
}

// ===========================================================================================================
// BlockPool
// ===========================================================================================================

/// The block pool (the overview). Wait is the policy its jobs run, which a job plan binds with
/// (`using Wait`); a pool whose Wait is not real time is a parking pool (kParking: an early park between
/// jobs and run()'s rejoin wake). Holds: the hold points (NoHolds in production). Up to
/// rt::JobPlan::kMaxParticipants participants. Owned by its concrete user (a front end, a test), never
/// deleted through rt::Executor; declared before the job plans bound to it, so that each plan, which
/// quiesces it when it goes, goes first. One caller (R11): begin_block, run, end_block,
/// set_block_timing and last_block on one thread at a time, handed over in order; start, stop,
/// apply_caller_class, set_budget, set_observer and quiesce off the audio thread, by the same owner,
/// never during run() (apply_caller_class and set_budget may overlap the caller's blocks).
template <rt::WaitPolicy W, PoolHolds Holds = NoHolds>
class BlockPool final : public rt::Executor {
 public:
  using Wait = W;  ///< the policy a job plan binds with
  /// A parking pool: its policy is not real time, so it may park and wake within a block (the overview).
  static constexpr bool kParking = !Wait::kRealtime;
  /// The most participants a pool takes: the job plan's sanity bound (64).
  static constexpr int kMaxParticipants = rt::JobPlan::kMaxParticipants;
  static_assert(!Wait::kSerial, "a block pool runs workers: a serial policy (SerialSync) has none");
  static_assert(kMaxParticipants <= 64, "the admitted workers are a 64-bit mask (the overview)");

  // -- Construction and lifecycle (off the audio thread) ----------------------------------------------------

  /// A pool of up to `max_participants` participants (clamped into 1 .. kMaxParticipants; fixed for its
  /// lifetime), with no threads yet: start() makes them. `timing` as resolved_timing resolves it. Reads
  /// the fork epoch, so that a pool made before a fork is dead in the child once install_fork_guard()
  /// has run, and the counter (timed_spin.hpp's counter_info(), measured once per process: about 10 ms
  /// at a first call on x86-64), whose ticks its timing is converted to. Allocates nothing: every word
  /// and block is a member.
  explicit BlockPool(int max_participants, const PoolTiming& timing = PoolTiming{}) noexcept
      : max_(std::clamp(max_participants, 1, kMaxParticipants)),
        born_(fork_epoch()),
        timing_(resolved_timing(timing, kParking)) {
    // The clock (the overview): the counter where one is usable, else spins and steady_clock.
    counter_ = timing_.spin_clock ? CounterInfo{} : counter_info();
    spin_clock_ = counter_.source == CounterSource::none;
    const double between = spin_clock_ ? 1e9 : counter_.hz;  // the workers' clock between blocks
    rest_after_ = to_ticks(timing_.rest_after_s, between);
    rest_latest_ = to_ticks(kRestLatest * timing_.rest_after_s, between);
    rest_min_ = to_ticks(timing_.rest_min_s, between);
    park_poll_ = to_ticks(kParkPollS, between);
    if (spin_clock_) {
      const double spins = spin_rate();
      spin_cap_spins_ = to_ticks(timing_.spin_cap_s, spins);
      tick_s_ = 1.0 / spins;  // the WaitClocks count spins
    } else {
      spin_cap_ticks_ = to_ticks(timing_.spin_cap_s, counter_.hz);
      tick_s_ = 1.0 / counter_.hz;
    }
    // Participant 0's record is timed (TimedSpin times its waits only); every record knows the clock.
    for (ParticipantRecord& r : records_) r.clock.spin_clock = spin_clock_;
    records_[0].clock.timed = true;
  }
  /// stop(): quiesced, stopped and joined (or, in a dead pool, its threads forgotten); then a block still
  /// open (its owner went inside one) returns its workers to the budget, as its end_block would have.
  ~BlockPool() {
    stop();
    if (open_.budget != nullptr) open_.budget->release(open_.admitted);
  }
  BlockPool(const BlockPool&) = delete;
  BlockPool& operator=(const BlockPool&) = delete;

  /// Makes `workers` workers (participants 1 .. workers) in setup's class, and returns once each has
  /// started (the overview: its class set or read back, its stack touched, reported). Off the audio
  /// thread, outside any DenormalGuard, between blocks. Refused, making nothing: a dead pool, a pool whose
  /// workers run, or a block open (not_ready); workers outside 0 .. max_participants() - 1,
  /// ThreadClass::realtime in a parking pool, on Linux more real-time workers than the usable CPUs less
  /// two (the overview: one CPU is left free), or a setup check_setup refuses (invalid_argument). If the
  /// system refuses a thread, the workers already made are stopped and joined and the refusal is returned
  /// (status_from_pthread's mapping): the pool is then stopped; Linux's EPERM for the real-time class also
  /// sets class_unmatched (the overview's real-time pool). Then each worker's class: an interactive worker
  /// whose class read back is ready at once, one whose did not stays out (class_failed); real-time workers
  /// are pending until apply_caller_class, and if none took its pending class (macOS), they are stopped,
  /// class_unmatched is set and not_ready returned. Clears an earlier start's class_unmatched.
  [[nodiscard]] Status start(const WorkerSetup& setup, int workers) noexcept {
    if (forked_since(born_) || workers_.load(std::memory_order_relaxed) > 0 || gate_.open()) {
      return Status::not_ready;
    }
    if (workers < 0 || workers > max_ - 1) return Status::invalid_argument;
    // A parking pool refuses the real-time class: its workers park, so they are never real time.
    if (kParking && setup.cls == ThreadClass::realtime) return Status::invalid_argument;
    const Status checked = check_setup(setup);
    if (checked != Status::ok) return checked;
#if defined(__linux__)
    // Spinning SCHED_FIFO participants, the caller among them, at most the usable CPUs less one (the
    // overview; PL7 in the P6 plan).
    if (setup.cls == ThreadClass::realtime && workers > std::max(read_topology().usable_cpus - 2, 0)) {
      return Status::invalid_argument;
    }
#endif
    // 1. No thread runs yet: the workers' constants and counts are set here, and create_thread's
    //    pthread_create orders these writes before each worker's first read.
    setup_ = setup;
    core_groups_ = CoreGroups(read_topology());
    realtime_class_ = setup.cls == ThreadClass::realtime;
    pending_tc_ = pending_time_constraint(setup.period_s);
    stop_.store(false, std::memory_order_relaxed);
    reported_.store(0, std::memory_order_relaxed);
    ready_mask_.store(0, std::memory_order_relaxed);
    gave_up_mask_.store(0, std::memory_order_relaxed);
    pending_.store(realtime_class_, std::memory_order_relaxed);
    unmatched_.store(false, std::memory_order_relaxed);
    // How old a block may get for a real-time worker (the overview: far too late); others have no bound.
    const std::uint64_t bound =
        realtime_class_ ? to_ticks(setup.period_s + timing_.give_up_s, 1.0 / tick_s_) : 0;
    // How long each waits in vain (the overview), the caller too. In a pool of others nobody goes, unless a
    // test asks for it.
    const double first_s = timing_.patience_s > 0.0 || !realtime_class_ ? timing_.patience_s : kPatienceS;
    const auto patience = [&](int p) {
      return Patience{first_s > 0.0 ? to_ticks(patience_of(p, first_s), 1.0 / tick_s_) : 0};
    };
    records_[0].clock.patience = patience(0);
    int made = 0;
    int error = 0;
    Status failed = Status::ok;
    for (int w = 1; w <= workers; ++w) {
      WorkerState& s = state_[static_cast<std::size_t>(w)];
      reset(s, w);
      WaitClock& clock = records_[static_cast<std::size_t>(w)].clock;
      clock.bound = ClassBound{bound, 0, &gave_up_mask_, bit_of(w)};
      clock.patience = patience(w);
      const Status c = create_thread(setup, &entry, &s, handles_[static_cast<std::size_t>(w)], &error);
      if (c != Status::ok) {
        s.phase.store(WorkerPhase::stopped, std::memory_order_relaxed);
        failed = c;
        break;
      }
      ++made;
    }
    // 2. Every worker made reports once it has started (worker_main's start); wait for all of them,
    //    so that no first touch or class call of a worker falls after start() returns.
    for (int r = reported_.load(std::memory_order_acquire); r < made;
         r = reported_.load(std::memory_order_acquire)) {
      reported_.wait(r, std::memory_order_acquire);
    }
    workers_.store(made, std::memory_order_relaxed);
    if (failed != Status::ok) {
      // Linux's real-time class refused for want of privilege: it cannot be matched at all (5.2's P6
      // note, item (f)), so the front end asks for P = 1.
      if (realtime_class_ && error == EPERM) unmatched_.store(true, std::memory_order_relaxed);
      stop();  // the workers made are stopped and joined: all or none
      return failed;
    }
    // 3. The classes the workers set or read back: interactive workers are ready at once; real-time
    //    workers wait for the caller's class, unless none took even its pending one.
    const std::uint64_t matched = class_ok_mask();
    if (realtime_class_ && made > 0 && matched == 0) {
      unmatched_.store(true, std::memory_order_relaxed);
      stop();
      return Status::not_ready;
    }
    // 4. The workgroups' own choice among the workers (the interval's driver), while none is ready yet.
    if (groups_ != nullptr && made > 0) groups_->workers_started(made);
    if (!realtime_class_) ready_mask_.store(matched, std::memory_order_release);
    return Status::ok;
  }

  /// Stops the workers: no worker ready any more, quiesce(), the stop flag, the word moved to a new
  /// closed block (so that every sleeper's wait sees a change), a fence, one wake, then each worker
  /// joined. Nothing more if no worker runs. In a dead pool it only forgets its threads (they do not
  /// exist in a child of fork()): no quiesce, no wake, no join. Off the audio thread; also inside an open
  /// block, whose later jobs then run with every worker absent. The pool keeps max_participants() and
  /// may start() again; class_unmatched() stays as it was until then.
  void stop() noexcept {
    const int running = workers_.load(std::memory_order_relaxed);
    ready_mask_.store(0, std::memory_order_relaxed);
    if (forked_since(born_)) {
      workers_.store(0, std::memory_order_relaxed);  // never joined, never touched
      gave_up_mask_.store(0, std::memory_order_relaxed);
      word_open_ = false;
      return;
    }
    if (running == 0) return;
    quiesce();
    stop_.store(true, std::memory_order_release);
    // A new closed block's word: a change every waiter sees (a wake on an unchanged word would leave
    // them asleep), and a seq that no block has used. The open block, if any, keeps its own seq
    // (open_.seq) for its statistics, and end_block no longer stores its word.
    seq_ = block_word::next_seq(seq_);
    word_open_ = false;
    block_word_.store(block_word::closed(seq_), std::memory_order_release);
    std::atomic_thread_fence(std::memory_order_seq_cst);
    wake_word(block_word_);  // off the audio thread: a plain call, not an escape
    for (int w = 1; w <= running; ++w) join_thread(handles_[static_cast<std::size_t>(w)]);
    workers_.store(0, std::memory_order_relaxed);
    gave_up_mask_.store(0, std::memory_order_relaxed);  // nobody is left who could want the class back
  }

  /// Gives every worker the caller's class (the overview's real-time pool; ADR-0003 5.2's P6 note, items
  /// (c) and (f)): on macOS the caller's time constraint, clamped (clamp_time_constraint), declared
  /// through each worker's port and read back; on Linux the caller's policy and priority, set through
  /// each worker's handle. Off the audio thread, by the pool's owner; the caller's blocks may run
  /// meanwhile, so it touches nothing of the caller's: a worker made ready joins from the next
  /// begin_block. Each worker whose call succeeded is ready, each whose call failed stays out, counted
  /// (class_failed); if every call failed, none is ready (the overview: they sleep until stop()),
  /// class_unmatched is set and not_ready returned. Refused: a dead pool or one with no workers
  /// (not_ready); workers that are not real time, or a caller that is not (invalid_argument), whose class
  /// is not the workers' to take. May be called again: for a caller whose values changed, and for workers
  /// that gave their class up in a block far too late (gave_up()). Those have it back then, but for one that
  /// is still inside a job of that block, whose turn comes at a later call. A call that matches a worker
  /// clears class_unmatched.
  [[nodiscard]] Status apply_caller_class(const CallerClass& caller) noexcept {
    if (forked_since(born_)) return Status::not_ready;
    const int running = workers_.load(std::memory_order_relaxed);
    if (running == 0) return Status::not_ready;
    if (!realtime_class_ || caller.cls != ThreadClass::realtime) return Status::invalid_argument;
#if defined(__APPLE__)
    const TimeConstraint tc = clamp_time_constraint(caller.constraint);
#endif
    std::uint64_t ok = 0;
    for (int w = 1; w <= running; ++w) {
      const auto i = static_cast<std::size_t>(w);
      if ((gave_up_mask_.load(std::memory_order_acquire) & bit_of(w)) != 0) {
        // A worker that gave its class up. Still inside a job of the lost block it would only have to give it
        // up again: it stays as it is, and its bit keeps it out of the blocks.
        if (phase(w) == WorkerPhase::in_fn) {
          ok |= bit_of(w);
          continue;
        }
        // Else no block begins with it until it has the class: it is taken out of the ready ones first, and
        // then its bit is cleared (ready_mask() reads the two the other way round). If it is giving the class
        // up just now (it does so first and then sets the bit), the bit is set again after this and stays set
        // until the next call: at worst it is left out although it has its class.
        ready_mask_.fetch_and(~bit_of(w), std::memory_order_relaxed);
        gave_up_mask_.fetch_and(~bit_of(w), std::memory_order_acq_rel);
      }
      // The tests' fault point gives worker w a value the kernel refuses: a computation of 0 (macOS),
      // a FIFO priority of 0 (Linux).
      const bool fault = holds_.class_fault(w);
#if defined(__APPLE__)
      const Status st = declare_time_constraint(handles_[i], fault ? TimeConstraint{} : tc);
#elif defined(__linux__)
      const Status st = set_fifo(handles_[i], caller.policy, fault ? 0 : caller.priority);
#else
      const Status st = Status::not_ready;
#endif
      state_[i].class_ok.store(st == Status::ok, std::memory_order_relaxed);
      if (st == Status::ok) ok |= bit_of(w);
    }
    // Never stop() here, even with no worker matched: it writes the caller's own state (the seq, the
    // word), and the caller's blocks may be running. With no worker ready each later block runs at P = 1
    // for the word and wakes nobody, so the workers sleep on.
    pending_.store(false, std::memory_order_relaxed);
    unmatched_.store(ok == 0, std::memory_order_relaxed);
    ready_mask_.store(ok, std::memory_order_release);
    return ok != 0 ? Status::ok : Status::not_ready;
  }

  /// Attaches the process-wide budget (null: none), which begin_block reserves its workers from and
  /// end_block returns them to (the overview's budget). Off the audio thread, by the owner; a block
  /// under way returns its workers to the budget it reserved from.
  void set_budget(ProcessBudget* budget) noexcept { budget_.store(budget, std::memory_order_release); }

  /// Sets the observer (tests; null: none), which each thread reads once per block. Set it before
  /// start(): a worker attaches only at its start.
  void set_observer(PoolObserver* observer) noexcept { observer_.store(observer, std::memory_order_release); }

  /// Sets the workers' workgroups (null: none), which each worker calls from its start to its stop (the
  /// overview). Off the audio thread, by the owner, while no worker runs: a worker leaves its workgroup
  /// through the object it joined it by, so with workers running it is refused (not_ready). A parking pool
  /// has no such call: its workers are not real time, and a workgroup is for threads that are.
  [[nodiscard]] Status set_groups(WorkerGroups* groups) noexcept
    requires(!kParking)
  {
    if (workers_.load(std::memory_order_relaxed) > 0) return Status::not_ready;
    groups_ = groups;
    return Status::ok;
  }

  // -- The executor: the caller's calls (nonblocking; the audio thread's in a plugin) -----------------------

  /// At least 1; fixed for the pool's lifetime, whether workers run or not.
  [[nodiscard]] int max_participants() const noexcept BDSM_NONBLOCKING override { return max_; }

  /// Opens a block for up to `participants` participants (the overview's table). Refused as
  /// rt::Executor::begin_block documents (BlockGate): participants outside 1 .. max_participants()
  /// (invalid_argument), a block already open (not_ready). It stamps the block's start (the counter),
  /// then chooses the workers it admits: the ready ones among 1 .. participants - 1, the lowest-numbered
  /// first, as many as the budget grants if one is attached. At P = 1, in a dead pool, and when it admits
  /// none, it changes no word and wakes nobody. Otherwise it writes the block's facts into the slot of the
  /// block before last, stores the open word (release), passes the hold point, fences (seq_cst), reads the
  /// sleeper count and wakes, inside the escape, only if it is not 0: at most one wake per block id.
  [[nodiscard]] Status begin_block(std::uint64_t block_id,
                                   int participants) noexcept BDSM_NONBLOCKING override {
    const Status s = gate_.begin(participants, max_);
    if (s != Status::ok) return s;
    // 1. The block's own state, on the caller: its start, participant 0's record, the observer (read once
    //    per block) and the front end's stamps, consumed by this block whether or not a worker reads
    //    them, so a block the front end did not stamp carries none.
    const std::uint64_t start = spin_clock_ ? 0 : counter_now();
    const BlockTiming stamps = timing_next_;
    timing_next_ = BlockTiming{};
    observer_now_ = observer_.load(std::memory_order_acquire);
    records_[0].clock.reset();
    open_ = OpenBlock{};
    open_.id = block_id;
    open_.participants = participants;
    open_.start = start;
    open_.base = last_published_;
    word_open_ = false;
    rejoin_sent_ = false;
    // 2. A block of one changes no word and wakes nobody: its jobs run on the caller, every worker
    //    absent. A dead pool's workers do not exist: the same.
    if (participants == 1 || forked_since(born_)) return Status::ok;
    // 3. Who is admitted (the overview): the ready workers this block's cap has a share for, as many as
    //    the budget grants. None: the same as a block of one.
    const std::uint64_t ready = ready_mask() & workers_below(participants);
    const int wanted = std::popcount(ready);
    ProcessBudget* const budget = budget_.load(std::memory_order_acquire);
    const int admitted = budget != nullptr ? budget->reserve(wanted) : wanted;
    open_.wanted = wanted;
    open_.admitted = admitted;
    open_.budget = admitted > 0 ? budget : nullptr;  // end_block returns the grant
    if (admitted == 0) return Status::ok;
    const std::uint64_t mask = lowest_bits(ready, admitted);
    open_.admit_mask = mask;
    // 4. The facts, into the slot of the block before last (the overview: two slots). The release fence
    //    comes first: a worker whose field load sees one of these stores also sees, after its acquire
    //    fence, every store before this fence (block seq - 1's word among them), so its re-check
    //    discards the read.
    const std::uint32_t seq = block_word::next_seq(seq_);
    BlockFacts& f = facts_[block_word::slot(seq)];
    std::atomic_thread_fence(std::memory_order_release);
    f.id.store(block_id, std::memory_order_relaxed);
    f.base.store(last_published_, std::memory_order_relaxed);
    f.participants.store(participants, std::memory_order_relaxed);
    f.admitted.store(admitted, std::memory_order_relaxed);
    f.admit_mask.store(mask, std::memory_order_relaxed);
    f.kind.store(BlockKind::step, std::memory_order_relaxed);
    f.start_abs.store(stamps.start_abs, std::memory_order_relaxed);
    f.deadline_abs.store(stamps.deadline_abs, std::memory_order_relaxed);
    f.start.store(start, std::memory_order_relaxed);
    seq_ = seq;
    open_.seq = seq;
    word_open_ = true;
    // 5. The fence pairing (the overview): the word (release; a worker that acquires it sees the facts),
    //    a seq_cst fence, then the sleepers. Reading them before the store would let a worker that counts
    //    itself in between park on the old word, unwoken (D6b).
    block_word_.store(block_word::open(seq), std::memory_order_release);
    holds_.before_sleeper_read(block_id);
    std::atomic_thread_fence(std::memory_order_seq_cst);
    if (sleepers_.load(std::memory_order_relaxed) != 0) {  // only if one may sleep (D6a)
      wake_block(block_id);
      ++open_.wakes;
    }
    return Status::ok;
  }

  /// Closes the open block, returns its workers to the budget and takes its statistics (last_block()).
  /// Outside a block, or from inside a job, it does nothing. Workers may park after it.
  void end_block() noexcept BDSM_NONBLOCKING override {
    if (running_ || !gate_.open()) return;
    gate_.end();
    const std::uint64_t end = spin_clock_ ? 0 : counter_now();
    // 1. The word closed, if this block opened it (not at P = 1, with none admitted, in a dead pool, or
    //    after stop()). No wake: workers in the block see it as they spin, and a parked worker has
    //    nothing to join.
    if (word_open_) {
      block_word_.store(block_word::closed(open_.seq), std::memory_order_release);
      word_open_ = false;
    }
    if (open_.budget != nullptr) {
      open_.budget->release(open_.admitted);
      open_.budget = nullptr;
    }
    // 2. The statistics: each admitted worker's record counts only if it carries this block's seq (acquire:
    //    then its role, join stamp and units, written before the seq, are its own for this block). A record
    //    a worker writes after this read is the next reader's, under its own seq. The admitted workers, not
    //    the running ones: after a stop() inside the block none runs, but their records stand.
    BlockStats& s = last_;
    s.id = open_.id;
    s.seq = open_.seq;
    s.participants = open_.participants;
    s.wanted = open_.wanted;
    s.admitted = open_.admitted;
    s.wakes = open_.wakes;
    s.kind = BlockKind::step;
    s.joined = 0;
    s.rested = 0;
    s.at_work = 0;
    s.units.fill(0);
    s.join_s.fill(-1.0);
    s.last_join_s = -1.0;
    s.timed = !spin_clock_;
    s.start = open_.start;
    s.end = end;
    s.duration_s = s.timed ? static_cast<double>(ticks_between(open_.start, end)) * tick_s_ : 0.0;
    const WaitClock& p0 = records_[0].clock;
    s.units[0] = p0.units.load(std::memory_order_relaxed);
    s.p0.sample_longest_s = static_cast<double>(p0.sample_longest.load(std::memory_order_relaxed)) * tick_s_;
    s.p0.job_excess_s = static_cast<double>(p0.job_excess.load(std::memory_order_relaxed)) * tick_s_;
    s.p0.total_s = static_cast<double>(p0.total.load(std::memory_order_relaxed)) * tick_s_;
    s.p0.waits = p0.waits.load(std::memory_order_relaxed);
    for (std::uint64_t left = open_.admit_mask; left != 0; left &= left - 1) {
      const auto i = static_cast<std::size_t>(std::countr_zero(left));  // the lowest worker left
      const ParticipantRecord& r = records_[i];
      if (r.seq.load(std::memory_order_acquire) != open_.seq) {
        // It has not come. If it is in a job that goes ahead, and that job is from before this block, it
        // could not (the overview: still at work).
        const std::uint64_t job = state_[i].ahead.load(std::memory_order_relaxed);
        if (job != 0 && job <= open_.base) ++s.at_work;
        continue;
      }
      const RecordRole role = r.role.load(std::memory_order_relaxed);
      if (role == RecordRole::joined) {
        ++s.joined;
        s.units[i] = r.clock.units.load(std::memory_order_relaxed);
        if (s.timed) {
          // From when it could come: the block's start, or later if it was still at work then. A join
          // stamped before that can only be another core's counter a few ticks behind (a virtual
          // machine's): it counts as a join at once (ticks_between).
          const std::uint64_t at = r.join.load(std::memory_order_relaxed);
          const std::uint64_t could = std::max(open_.start, r.came_out.load(std::memory_order_relaxed));
          s.join_s[i] = static_cast<double>(ticks_between(could, at)) * tick_s_;
          s.last_join_s = std::max(s.last_join_s, s.join_s[i]);
        }
      } else if (role == RecordRole::rested) {
        ++s.rested;
      }
    }
    s.absent = s.admitted - s.joined - s.rested - s.at_work;
  }

  /// Publishes the job as the next generation with exactly the cap given (the overview: G1) and runs fn
  /// on the caller as participant 0, its wait_ctx participant 0's WaitClock. Refused, in this order, as
  /// rt::Executor::run documents: no block open (not_ready); a cap outside 1 .. max_participants(), or
  /// no fn (invalid_argument); a call from inside a job, R12 (not_ready); the generations spent
  /// (not_ready). A parking pool's run() may first wake its workers that parked early in this block,
  /// once per block (the overview: the rejoin bit); a real-time pool's never wakes.
  [[nodiscard]] Status run(const rt::Job& job, int participants) noexcept BDSM_NONBLOCKING override {
    const Status s = gate_.admit(job, participants, max_);
    if (s != Status::ok) return s;
    if (running_) return Status::not_ready;  // R12: fn called run
    // The WaitClock published is participant 0's: each worker replaces it with its own (take).
    WaitClock* const p0 = &records_[0].clock;
    const std::uint64_t g = slots_.publish(job, participants, p0);
    if (g == 0) return Status::not_ready;  // the generations are spent: nothing published
    last_published_ = g;
    if constexpr (kParking) {
      // The second wake, once per block, only for a job others may join, and only if a worker parked
      // early in this block (relaxed reads: one that parks just after it waits for the next run(), absent
      // from this job, which the job code absorbs; one still asleep in an early park from the block
      // before does not count: the overview). Then the pairing of begin_block: the word (here its rejoin
      // bit), a seq_cst fence, the sleepers, and a wake only if one sleeps.
      if (word_open_ && !rejoin_sent_ && participants > 1 && !forked_since(born_) && early_in_block()) {
        rejoin_sent_ = true;
        block_word_.store(block_word::open(open_.seq) | block_word::kRejoin, std::memory_order_release);
        std::atomic_thread_fence(std::memory_order_seq_cst);
        if (sleepers_.load(std::memory_order_relaxed) != 0) {
          wake_rejoin(open_.id);
          ++open_.wakes;
        }
      }
    }
    running_ = true;
    p0->patience.spared = job.kind == rt::JobKind::ahead;  // as take() does for a worker
    job.fn(rt::JobCall{job.ctx, p0, g, job.fp_control, 0, participants, job.kind, core_groups_.here()});
    running_ = false;
    return Status::ok;
  }

  /// The VST3 interval's stamps for the next block (the P6 plan's steps P6.3 and P6.5), which the next
  /// begin_block puts in the block's facts and then forgets. The caller's, before the block.
  void set_block_timing(const BlockTiming& next) noexcept BDSM_NONBLOCKING { timing_next_ = next; }

  /// The workers the open block admitted (the budget's grant, if one is attached); 0 outside a block. The
  /// caller's, between begin_block() and end_block().
  [[nodiscard]] int admitted() const noexcept BDSM_NONBLOCKING { return gate_.open() ? open_.admitted : 0; }

  /// The statistics of the last block end_block() closed (default values before the first). The
  /// caller's, between end_block() and the next end_block().
  [[nodiscard]] const BlockStats& last_block() const noexcept BDSM_NONBLOCKING { return last_; }

  /// Blocking, off the audio thread, never during run() (rt::Executor::quiesce): raises the retired
  /// floor to the last generation published, then waits until no worker is inside a job function (the
  /// overview's handshake). A dead pool returns at once: the thread that left a job announced does not
  /// exist in the child.
  void quiesce() noexcept override {
    if (forked_since(born_)) return;
    floor_.store(slots_.generation(), std::memory_order_seq_cst);
    const int running = workers_.load(std::memory_order_relaxed);
    for (int w = 1; w <= running; ++w) {
      while (state_[static_cast<std::size_t>(w)].inside.load(std::memory_order_seq_cst) != 0) {
        std::this_thread::yield();
      }
    }
  }

  // -- Reports and tests (any thread: relaxed reads, snapshots while workers run) ---------------------------

  /// The workers started and not stopped (0 .. max_participants() - 1).
  [[nodiscard]] int workers() const noexcept { return workers_.load(std::memory_order_relaxed); }
  /// Of them, those whose latest class call succeeded (set or read back as asked: the overview's
  /// classes), whether or not the pool still waits for the caller's.
  [[nodiscard]] int class_matched() const noexcept { return std::popcount(class_ok_mask()); }
  /// Of the running workers, those whose latest class call failed: each stays out of every block (one
  /// participant fewer, counted: 5.2's P6 note, item (f)).
  [[nodiscard]] int class_failed() const noexcept { return workers() - class_matched(); }
  /// The workers a block may admit now: running, their class matched, the caller's given (real time) and not
  /// given up since.
  [[nodiscard]] int ready_workers() const noexcept BDSM_NONBLOCKING { return std::popcount(ready_mask()); }
  /// The bits of the ready workers (bit w: worker w).
  [[nodiscard]] std::uint64_t ready_mask() const noexcept BDSM_NONBLOCKING {
    // Those that gave their class up are read first. Whoever finds such a bit cleared then finds the worker
    // not ready either, until it has its class again: apply_caller_class changes the two in the other order.
    const std::uint64_t gave_up = gave_up_mask_.load(std::memory_order_acquire);
    return ready_mask_.load(std::memory_order_relaxed) & ~gave_up;
  }
  /// The workers that gave their class up in a block far too late and have not got it back (the overview):
  /// apply_caller_class gives it to them.
  [[nodiscard]] int gave_up() const noexcept BDSM_NONBLOCKING {
    return std::popcount(gave_up_mask_.load(std::memory_order_relaxed));
  }
  /// Real-time workers run and wait for the caller's class (apply_caller_class): every block runs at
  /// P = 1 for the word meanwhile.
  [[nodiscard]] bool class_pending() const noexcept BDSM_NONBLOCKING {
    return pending_.load(std::memory_order_relaxed) && workers_.load(std::memory_order_relaxed) > 0;
  }
  /// The real-time class could not be matched at all (the overview's real-time pool): no worker is ready,
  /// and the front end should ask for P = 1. Set by start(), which has then stopped the workers, or by
  /// apply_caller_class, which leaves them asleep for the owner's stop(); cleared by the next start(), or
  /// by a call that matches a worker.
  [[nodiscard]] bool class_unmatched() const noexcept BDSM_NONBLOCKING {
    return unmatched_.load(std::memory_order_relaxed);
  }
  /// Worker w's handle (1 <= w <= workers()), for the tests' reads of its class (thread_class.hpp).
  [[nodiscard]] ThreadHandle handle(int w) const noexcept { return handles_[static_cast<std::size_t>(w)]; }
  /// Worker w's counts since the last start() (1 <= w < max_participants()).
  [[nodiscard]] WorkerCounts worker_counts(int w) const noexcept {
    const WorkerState& s = state_[static_cast<std::size_t>(w)];
    WorkerCounts c;
    c.joins = s.joins.load(std::memory_order_relaxed);
    c.rejoins = s.rejoins.load(std::memory_order_relaxed);
    c.declines = s.declines.load(std::memory_order_relaxed);
    c.parks = s.parks.load(std::memory_order_relaxed);
    c.slept = s.slept.load(std::memory_order_relaxed);
    c.early_parks = s.early_parks.load(std::memory_order_relaxed);
    c.rests = s.rests.load(std::memory_order_relaxed);
    c.rest_retries = s.rest_retries.load(std::memory_order_relaxed);
    c.jobs = s.jobs.load(std::memory_order_relaxed);
    c.retired = s.retired.load(std::memory_order_relaxed);
    c.too_late = s.too_late.load(std::memory_order_relaxed);
    c.gave_up = s.gave_up.load(std::memory_order_relaxed);
    c.in_vain = s.in_vain.load(std::memory_order_relaxed);
    return c;
  }
  /// What worker w is doing (1 <= w < max_participants()).
  [[nodiscard]] WorkerPhase phase(int w) const noexcept {
    return state_[static_cast<std::size_t>(w)].phase.load(std::memory_order_relaxed);
  }
  /// The job worker w has announced (quiesce's handshake); 0: none.
  [[nodiscard]] std::uint64_t inside(int w) const noexcept {
    return state_[static_cast<std::size_t>(w)].inside.load(std::memory_order_relaxed);
  }
  /// Participant p's record (0: the caller's): its JobCall's wait_ctx points to its WaitClock.
  [[nodiscard]] const ParticipantRecord& record(int p) const noexcept {
    return records_[static_cast<std::size_t>(p)];
  }
  /// The block word now (block_word:: decodes it).
  [[nodiscard]] std::uint32_t block_word() const noexcept {
    return block_word_.load(std::memory_order_relaxed);
  }
  /// The workers counted as sleepers now (each counts itself before it may park).
  [[nodiscard]] std::uint32_t sleepers() const noexcept { return sleepers_.load(std::memory_order_relaxed); }
  /// The workers in an early park now (parking pools).
  [[nodiscard]] std::uint32_t early_parked() const noexcept {
    return early_parked_.load(std::memory_order_relaxed);
  }
  /// The last generation published.
  [[nodiscard]] std::uint64_t published() const noexcept { return slots_.generation(); }
  /// The retired floor: quiesce() retired every generation up to it.
  [[nodiscard]] std::uint64_t retired() const noexcept { return floor_.load(std::memory_order_relaxed); }
  /// A fork has happened since the pool was made, counted by the fork guard (fork_guard.hpp: only once
  /// install_fork_guard() has run): the pool is dead here.
  [[nodiscard]] bool dead() const noexcept { return forked_since(born_); }
  /// The pool's timing, resolved (resolved_timing).
  [[nodiscard]] const PoolTiming& timing() const noexcept { return timing_; }
  /// The counter the pool measures with (source none: the fallback, spins and steady_clock).
  [[nodiscard]] const CounterInfo& counter() const noexcept { return counter_; }
  /// The pool measures in spins and steady_clock (the overview's clock): no usable counter, or
  /// PoolTiming::spin_clock.
  [[nodiscard]] bool spin_clock() const noexcept { return spin_clock_; }
  /// The hold points (tests arm and release them through it).
  [[nodiscard]] Holds& holds() noexcept { return holds_; }

 private:
  /// `seconds` in ticks of a clock of `rate` ticks per second, rounded (0 for none).
  [[nodiscard]] static std::uint64_t to_ticks(double seconds, double rate) noexcept {
    const double t = seconds * rate;
    return t > 0.0 ? static_cast<std::uint64_t>(t + 0.5) : 0;
  }
  /// Worker w's bit in the masks.
  [[nodiscard]] static constexpr std::uint64_t bit_of(int w) noexcept BDSM_NONBLOCKING {
    return std::uint64_t{1} << static_cast<unsigned>(w);
  }
  /// The bits of the workers a block of `participants` (1 .. 64) has a share for: 1 .. participants - 1.
  [[nodiscard]] static constexpr std::uint64_t workers_below(int participants) noexcept BDSM_NONBLOCKING {
    return (~std::uint64_t{0} >> (64 - participants)) & ~std::uint64_t{1};  // bit 0 is the caller's
  }
  /// The `k` lowest set bits of `mask` (all of them if it has fewer): the lowest-numbered workers.
  [[nodiscard]] static std::uint64_t lowest_bits(std::uint64_t mask, int k) noexcept BDSM_NONBLOCKING {
    std::uint64_t out = 0;
    for (int i = 0; i < k && mask != 0; ++i) {
      out |= mask & (~mask + 1);  // the lowest set bit
      mask &= mask - 1;
    }
    return out;
  }

  // -- The pool's state -------------------------------------------------------------------------------------

  /// A block's facts in their slot (the overview: two slots), every field an atomic, relaxed: the block
  /// word's release store orders them for its readers, and the read's re-check discards a torn one.
  struct alignas(rt::kSharingGranule) BlockFacts {
    std::atomic<std::uint64_t> id{0};              ///< begin_block's block_id
    std::atomic<std::uint64_t> base{0};            ///< the last generation published before the block
    std::atomic<std::uint64_t> start_abs{0};       ///< BlockTiming::start_abs
    std::atomic<std::uint64_t> deadline_abs{0};    ///< BlockTiming::deadline_abs
    std::atomic<std::uint64_t> start{0};           ///< the counter at begin_block's start
    std::atomic<std::uint64_t> admit_mask{0};      ///< bit w: worker w is admitted
    std::atomic<int> participants{0};              ///< begin_block's participants
    std::atomic<int> admitted{0};                  ///< the bits in admit_mask
    std::atomic<BlockKind> kind{BlockKind::step};  ///< always step
  };

  /// One worker's own state, on a granule of its own: written by the worker (relaxed, but for inside),
  /// read by the owner's reports, by quiesce() and (early_seq) by a parking pool's run(); class_ok also
  /// by apply_caller_class, which writes it after start() has returned.
  struct alignas(rt::kSharingGranule) WorkerState {
    /// The job it is entering or is in (0: none): quiesce()'s handshake, seq_cst on the way in.
    std::atomic<std::uint64_t> inside{0};
    /// The same if the job goes ahead of the caller, else 0: end_block()'s, for those still at work
    /// (relaxed).
    std::atomic<std::uint64_t> ahead{0};
    std::atomic<WorkerPhase> phase{WorkerPhase::stopped};  ///< what it is doing
    std::atomic<bool> class_ok{false};                     ///< its latest class call succeeded
    std::atomic<std::uint64_t> joins{0};                   ///< WorkerCounts::joins
    std::atomic<std::uint64_t> rejoins{0};                 ///< WorkerCounts::rejoins
    std::atomic<std::uint64_t> declines{0};                ///< WorkerCounts::declines
    std::atomic<std::uint64_t> parks{0};                   ///< WorkerCounts::parks
    std::atomic<std::uint64_t> slept{0};                   ///< WorkerCounts::slept
    std::atomic<std::uint64_t> early_parks{0};             ///< WorkerCounts::early_parks
    std::atomic<std::uint64_t> rests{0};                   ///< WorkerCounts::rests
    std::atomic<std::uint64_t> rest_retries{0};            ///< WorkerCounts::rest_retries
    std::atomic<std::uint64_t> jobs{0};                    ///< WorkerCounts::jobs
    std::atomic<std::uint64_t> retired{0};                 ///< WorkerCounts::retired
    std::atomic<std::uint64_t> too_late{0};                ///< WorkerCounts::too_late
    std::atomic<std::uint64_t> gave_up{0};                 ///< WorkerCounts::gave_up
    std::atomic<std::uint64_t> in_vain{0};                 ///< WorkerCounts::in_vain
    BlockPool* pool = nullptr;                             ///< the thread's argument: its pool
    int index = 0;                                         ///< and its participant index (1 ..)
    /// The seq of the block whose early park it is in now (0: none): run()'s rejoin counts only the open
    /// block's (early_in_block).
    std::atomic<std::uint32_t> early_seq{0};
  };

  /// The open block, as the caller knows it (begin_block to end_block).
  struct OpenBlock {
    std::uint64_t id = 0;             ///< begin_block's block_id
    std::uint32_t seq = 0;            ///< its seq on the word; 0 if it opened no word
    int participants = 1;             ///< begin_block's participants
    int wanted = 0;                   ///< the workers it wanted (BlockStats::wanted)
    int admitted = 0;                 ///< the workers admitted (the budget's grant)
    std::uint64_t admit_mask = 0;     ///< them, bit w: worker w (end_block reads their records)
    int wakes = 0;                    ///< the caller's wakes in it (BlockStats::wakes)
    std::uint64_t start = 0;          ///< the counter at its start (0 in the fallback)
    std::uint64_t base = 0;           ///< the last generation published before it
    ProcessBudget* budget = nullptr;  ///< the budget its grant came from (end_block returns it); null: none
  };

  /// Why a worker left a block's loop.
  enum class Leave : std::uint8_t {
    ended,     ///< the word's seq moved, or the block closed
    spin_cap,  ///< the spin cap passed without a job: it parks early
    too_late,  ///< the block is far too late, or it gave its class up in it (the overview)
    in_vain,   ///< it has waited in vain for work in a job that can spare it (the overview)
    stop,      ///< the pool stops
  };

  /// A worker's view between blocks (worker_main's locals).
  struct Cursor {
    /// The word of the block it last handled (joined, declined, rested or rejoined).
    std::uint32_t handled = 0;
    bool joined = false;  ///< it joined that block: that block's rejoin bit is news for it
    bool noted = true;    ///< its park for that block was noted (nothing to note before a first block)
    /// A rest that did not block: the next block is joined, and the rest tried again after it.
    bool retry = false;
    std::uint64_t park_id = 0;         ///< the block id its next park is noted under
    std::uint64_t done = 0;            ///< the last generation it entered or passed over
    std::uint64_t last_blocked = 0;    ///< when its last park that blocked ended (worker_now)
    std::uint64_t came_out = 0;        ///< ParticipantRecord::came_out, stored there as it joins a block
    PoolObserver* observer = nullptr;  ///< the observer, read once per block
  };

  /// One park: from a worker's first count to the news that ends it.
  struct Episode {
    std::uint32_t word = 0;  ///< the word that ended it
    bool stopped = false;    ///< the pool stops
    bool parked = false;     ///< it waited at least once
    bool slept = false;      ///< a wait in it slept, by the futex's word (Linux; elsewhere never known)
    /// From its first wait (on Linux that wait's poll) to its end, worker_now ticks; 0 if it never waited.
    std::uint64_t length = 0;
  };

  /// A block the worker has not handled is open, or (parking pools) the rejoin bit of the block it
  /// joined: news, which ends a park. A closed word is never news: there is nothing to join.
  [[nodiscard]] static bool is_news(std::uint32_t word, const Cursor& c) noexcept {
    if (!block_word::is_open(word)) return false;
    if (block_word::seq(word) != block_word::seq(c.handled)) return true;
    return kParking && c.joined && word != c.handled;
  }

  /// A worker is in an early park it began in the open block (parking pools: run()'s rejoin). An early
  /// park begun in an earlier block does not count: that worker sleeps on until the next begin_block's
  /// wake reaches it, and counting it would spend the block's one rejoin wake on it (the overview). On the
  /// caller; relaxed reads, at most one per worker, only while the block's rejoin is still to be made.
  [[nodiscard]] bool early_in_block() const noexcept BDSM_NONBLOCKING {
    if (early_parked_.load(std::memory_order_relaxed) == 0) return false;  // no early park at all
    const int running = workers_.load(std::memory_order_relaxed);
    for (int w = 1; w <= running; ++w) {
      if (state_[static_cast<std::size_t>(w)].early_seq.load(std::memory_order_relaxed) == open_.seq)
        return true;
    }
    return false;
  }

  /// The bits of the running workers whose latest class call succeeded.
  [[nodiscard]] std::uint64_t class_ok_mask() const noexcept {
    std::uint64_t mask = 0;
    const int running = workers_.load(std::memory_order_relaxed);
    for (int w = 1; w <= running; ++w) {
      if (state_[static_cast<std::size_t>(w)].class_ok.load(std::memory_order_relaxed)) mask |= bit_of(w);
    }
    return mask;
  }

  /// Worker w's state before its thread starts: its argument, its counts zeroed (no thread runs yet).
  void reset(WorkerState& s, int w) noexcept {
    s.pool = this;
    s.index = w;
    s.inside.store(0, std::memory_order_relaxed);
    s.ahead.store(0, std::memory_order_relaxed);
    s.phase.store(WorkerPhase::starting, std::memory_order_relaxed);
    s.class_ok.store(false, std::memory_order_relaxed);
    s.early_seq.store(0, std::memory_order_relaxed);
    s.joins.store(0, std::memory_order_relaxed);
    s.rejoins.store(0, std::memory_order_relaxed);
    s.declines.store(0, std::memory_order_relaxed);
    s.parks.store(0, std::memory_order_relaxed);
    s.slept.store(0, std::memory_order_relaxed);
    s.early_parks.store(0, std::memory_order_relaxed);
    s.rests.store(0, std::memory_order_relaxed);
    s.rest_retries.store(0, std::memory_order_relaxed);
    s.jobs.store(0, std::memory_order_relaxed);
    s.retired.store(0, std::memory_order_relaxed);
    s.too_late.store(0, std::memory_order_relaxed);
    s.gave_up.store(0, std::memory_order_relaxed);
    s.in_vain.store(0, std::memory_order_relaxed);
  }

  /// One more in a count its owner alone writes (a relaxed load and store: no read-modify-write).
  static void bump(std::atomic<std::uint64_t>& n) noexcept BDSM_NONBLOCKING {
    n.store(n.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
  }

  /// A participant's record for block `seq`: the role, then the seq with release (the overview's
  /// statistics), so a reader that acquires the seq reads the role, join stamp and units written before.
  static void write_record(ParticipantRecord& r, std::uint32_t seq,
                           RecordRole role) noexcept BDSM_NONBLOCKING {
    r.role.store(role, std::memory_order_relaxed);
    r.seq.store(seq, std::memory_order_release);
  }

  /// The workers' clock between blocks (the rest rule, a park's length): counter ticks, or steady_clock
  /// nanoseconds in the fallback (the overview's clock). Never called in the in-block loop: steady_clock
  /// is not nonblocking.
  [[nodiscard]] std::uint64_t worker_now() const noexcept {
    if (spin_clock_) {
      return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                            std::chrono::steady_clock::now().time_since_epoch())
                                            .count());
    }
    return counter_now();
  }

  // -- The escapes: the caller's wakes ----------------------------------------------------------------------

  BDSM_POOLS_ESCAPE_BEGIN
  /// begin_block's wake: the one escape on the real-time path (ADR-0003 5.8; 5.2's protocol note). The
  /// observer's note_wake, then one wake of the block word (wake_word: FUTEX_WAKE on Linux, notify_all
  /// elsewhere), under RealtimeSanitizer's ScopedDisabler (RealtimeOff). It may make a system call.
  void wake_block(std::uint64_t block_id) noexcept BDSM_NONBLOCKING {
    [[maybe_unused]] const RealtimeOff off{};
    if (observer_now_ != nullptr) observer_now_->note_wake(block_id);
    wake_word(block_word_);
  }
  /// run()'s rejoin wake: a named escape of the pools that are not real time only (5.2's P6 note, item
  /// (j)), never instantiated in a real-time pool. As wake_block.
  void wake_rejoin(std::uint64_t block_id) noexcept BDSM_NONBLOCKING {
    static_assert(kParking, "a real-time pool's run() never wakes");
    [[maybe_unused]] const RealtimeOff off{};
    if (observer_now_ != nullptr) observer_now_->note_wake(block_id);
    wake_word(block_word_);
  }
  BDSM_POOLS_ESCAPE_END

  // -- The workers ------------------------------------------------------------------------------------------
  //
  // Each worker runs worker_main on its own thread from start() to stop(). Nothing here is on the
  // caller's path. The in-block loop (in_block, take) is nonblocking: it reads the duration counter for
  // its spin cap (or counts spins in the fallback), never a clock call, and RealtimeSanitizer polices it.

  /// The thread's entry: worker_main for the worker whose state `arg` is.
  static void* entry(void* arg) noexcept {
    auto* s = static_cast<WorkerState*>(arg);
    s->pool->worker_main(s->index);
    return nullptr;
  }

  /// Worker w's class as it starts (the overview's real-time pool), on itself: the real-time class on
  /// macOS declares the pending time constraint and reads it back; on Linux the real-time class was made
  /// SCHED_FIFO at creation and is read back; the interactive class is read back. Under the tests' fault
  /// point (class_fault) the call fails: an invalid time constraint (macOS) or FIFO priority 0 (Linux),
  /// which the kernel refuses; an interactive worker's read-back counts as failed. True: matched.
  [[nodiscard]] bool own_class_start(int w) noexcept {
    const bool fault = holds_.class_fault(w);
    if (realtime_class_) {
#if defined(__APPLE__)
      return declare_own_time_constraint(fault ? TimeConstraint{} : pending_tc_) == Status::ok;
#elif defined(__linux__)
      if (fault) return set_fifo(pthread_self(), SCHED_FIFO, 0) == Status::ok;
      return own_class_is(ThreadClass::realtime);
#else
      return false;
#endif
    }
    return !fault && own_class_is(setup_.cls);
  }

  /// Worker w's life: its start, then park, read the facts, join or decline or rest, run the block's
  /// jobs, and again, until stop().
  void worker_main(int w) noexcept {
    const auto i = static_cast<std::size_t>(w);
    WorkerState& me = state_[i];
    ParticipantRecord& rec = records_[i];
    // 1. The start (the overview), all before the report, so none of it falls in a block: the class set
    //    or read back on itself (another thread's QoS cannot be read); the stack touched;
    //    RealtimeSanitizer's thread state made; its own blocks written; the observer's attach; its
    //    workgroup, last, since joining one needs the class.
    me.class_ok.store(own_class_start(w), std::memory_order_relaxed);
    touch_own_stack(setup_.touch_bytes);
    touch_realtime_state();
    me.inside.store(0, std::memory_order_relaxed);
    rec.clock.reset();
    Cursor c;
    c.observer = observer_.load(std::memory_order_acquire);
    if (c.observer != nullptr) c.observer->attach(w);
    if (groups_ != nullptr)
      groups_->worker_started(w, realtime_class_ && me.class_ok.load(std::memory_order_relaxed));
    c.last_blocked = worker_now();  // the rest rule counts from the start
    me.phase.store(WorkerPhase::between, std::memory_order_relaxed);
    reported_.fetch_add(1, std::memory_order_release);
    reported_.notify_all();
    bool early = false;  // the next park follows a leave on the spin cap (an early park)
    bool rest = false;   // the next park is a rest
    for (;;) {
      // 2. Park until there is news (a block it has not handled, or a rejoin), or stop.
      const Episode e = park_until_news(w, c, early);
      early = false;
      // 3. The rest rule's clock: did the park block (the overview's table)? A park that lasted rest_min
      //    got past the library's poll into the kernel's wait; on Linux the futex must also say that the
      //    worker slept. A rest that did not block is retried at the next block's end (its block is joined
      //    first).
      const bool blocked = e.parked && e.length >= rest_min_ && (!kParkSaysSlept || e.slept);
      if (blocked) c.last_blocked = worker_now();
      if (rest) {
        rest = false;
        if (blocked) {
          bump(me.rests);
        } else {
          bump(me.rest_retries);
          c.retry = true;
        }
      }
      if (e.stopped) break;
      // 4. The block's facts, checked against its word (two slots); the observer, once per block. A read
      //    discarded means the block ended as it was read: the next park decides on what follows.
      c.observer = observer_.load(std::memory_order_acquire);
      BlockInfo info;
      if (!read_facts(e.word, info)) continue;
      if (block_word::seq(e.word) != block_word::seq(c.handled)) {
        // 5. A block it has not handled. It takes no job from before the block: quiesce may have
        //    retired those, and their words may have been re-zeroed since.
        c.handled = e.word;
        c.joined = false;
        c.noted = false;
        c.park_id = info.id;
        c.done = std::max(c.done, info.base);
        // Not admitted: its one park. The same for a worker that gave its class up just after this block had
        // been opened with it: it is in no block without its class.
        if ((info.admit_mask & bit_of(w)) == 0 ||
            (gave_up_mask_.load(std::memory_order_relaxed) & bit_of(w)) != 0) {
          bump(me.declines);
          if (groups_ != nullptr) groups_->block_entry(w, info, false);
          continue;
        }
        // 6. The rest rule (the overview): if it is due for a rest and this block has one for it, it sits the
        //    block out, parked on its word until the next begin_block, unless its last rest did not block.
        if (!c.retry && rests_in(info.seq, c)) {
          write_record(rec, info.seq, RecordRole::rested);
          rest = true;
          if (groups_ != nullptr) groups_->block_entry(w, info, false);
          continue;
        }
        // Its workgroup, before the join's stamp: a worker counts as joined once it can take a job.
        if (groups_ != nullptr) groups_->block_entry(w, info, true);
        c.retry = false;
        c.joined = true;
        rec.clock.reset();
        rec.clock.bound.start = info.start;  // what its waits measure the block's age from (the fallback: 0)
        rec.join.store(spin_clock_ ? 0 : counter_now(), std::memory_order_relaxed);
        rec.came_out.store(c.came_out, std::memory_order_relaxed);
        write_record(rec, info.seq, RecordRole::joined);
        bump(me.joins);
      } else {
        // 7. A rejoin of the block it joined and left early (the rejoin bit, parking pools): the same
        //    block, its record and its last job seen kept. Its next park is this block's second.
        c.handled = e.word;
        c.noted = false;
        bump(me.rejoins);
      }
      // 8. In the block, until it ends, the spin cap passes without a job, it is far too late, the worker
      //    has waited in vain in a job, or stop().
      const Leave why = in_block(w, e.word, info, c);
      if (groups_ != nullptr) groups_->block_exit(w, info);
      if (rec.clock.bound.out) bump(me.gave_up);
      if (why == Leave::too_late) bump(me.too_late);
      if (why == Leave::in_vain) bump(me.in_vain);
      if (why == Leave::stop) break;
      // 9. Reserved (ADR-0003 15, requirement 6; the overview): here, after a block's end and before the
      //    park (the rest rule's included), a later step would serve the second protocol class's
      //    unclaimed sub-units: bounded, and left as soon as a block opens. Every block's kind is step
      //    in P6, so nothing runs here.
      // 10. A leave on the spin cap parks early; in a parking pool that park is counted for run()'s
      //    rejoin wake.
      if (why == Leave::spin_cap) {
        bump(me.early_parks);
        early = kParking;
      }
    }
    if (groups_ != nullptr) groups_->worker_stopping(w);  // out of its workgroup before the thread exits
    me.phase.store(WorkerPhase::stopped, std::memory_order_relaxed);
  }

  /// The rest rule for a worker that comes to block `seq` (the overview): not before it has gone rest_after
  /// without blocking; then if the block's one rest is still to be had; and after kRestLatest times
  /// rest_after in any case, though it asks first, so that nobody who is only due rests beside it.
  [[nodiscard]] bool rests_in(std::uint32_t seq, const Cursor& c) noexcept {
    const std::uint64_t awake = ticks_between(c.last_blocked, worker_now());
    if (awake < rest_after_) return false;
    const bool its_own = rest_turn_.take(seq);
    return its_own || awake >= rest_latest_;
  }

  /// Linux: checks the word for news, or for stop(), for up to kParkPollS, before the worker counts itself
  /// as a sleeper (the overview: the futex alone would sleep at once). Returns when it began (worker_now),
  /// from which the park's length counts, as the library's own poll counts elsewhere. Relaxed loads: what
  /// it saw only ends the poll, and the counted reload after it decides.
  [[nodiscard]] std::uint64_t poll_for_news(const Cursor& c) const noexcept {
    const std::uint64_t began = worker_now();
    while (!is_news(block_word_.load(std::memory_order_relaxed), c) &&
           !stop_.load(std::memory_order_relaxed) && ticks_between(began, worker_now()) < park_poll_) {
      rt::cpu_relax();
    }
    return began;
  }

  /// Worker w parks until there is news (is_news) or stop(), with the fence pairing of the overview: on
  /// Linux a poll first (poll_for_news); then count itself as a sleeper, fence (seq_cst), reload the word,
  /// and wait only on the value it loaded, only if that holds nothing new (park_word: the futex on Linux,
  /// which says whether it slept). A wait that returns on a word that holds nothing new (a block closed
  /// meanwhile, without a wake) waits again, as the same park. `early`: an early park, counted in
  /// early_parked_ while it lasts and tagged with its block's seq (early_seq), so that a parking pool's
  /// run() knows to wake it, in that block only.
  Episode park_until_news(int w, Cursor& c, bool early) noexcept {
    WorkerState& me = state_[static_cast<std::size_t>(w)];
    Episode e;
    std::uint64_t first = 0;
    if (early) {
      me.early_seq.store(block_word::seq(c.handled), std::memory_order_relaxed);
      early_parked_.fetch_add(1, std::memory_order_relaxed);
    }
    for (;;) {
      std::uint64_t polled = 0;  // when this wait's poll began (Linux)
      if constexpr (kParkSaysSlept) polled = poll_for_news(c);
      holds_.before_count(w);
      sleepers_.fetch_add(1, std::memory_order_relaxed);  // counts itself,
      holds_.after_count(w);
      std::atomic_thread_fence(std::memory_order_seq_cst);                     // fences,
      const std::uint32_t word = block_word_.load(std::memory_order_acquire);  // reloads the word,
      e.stopped = stop_.load(std::memory_order_acquire);
      if (e.stopped || is_news(word, c)) {
        sleepers_.fetch_sub(1, std::memory_order_relaxed);
        e.word = word;
        break;
      }
      if (!e.parked) {
        // The park's one note, outside any region, once per block handled (not for the park before a
        // first block): the shim's count per block id.
        e.parked = true;
        first = kParkSaysSlept ? polled : worker_now();
        bump(me.parks);
        if (!c.noted) {
          c.noted = true;
          if (c.observer != nullptr) c.observer->note_park(w, c.park_id);
        }
      }
      me.phase.store(WorkerPhase::parked, std::memory_order_relaxed);
      if (park_word(block_word_, word)) e.slept = true;  // and waits only on the value it loaded
      sleepers_.fetch_sub(1, std::memory_order_relaxed);
    }
    if (early) {
      early_parked_.fetch_sub(1, std::memory_order_relaxed);
      me.early_seq.store(0, std::memory_order_relaxed);
    }
    if (e.parked) e.length = ticks_between(first, worker_now());
    if (e.slept) bump(me.slept);
    me.phase.store(WorkerPhase::between, std::memory_order_relaxed);
    return e;
  }

  /// Reads the facts of the block whose word is `word` into `out`, as rt::JobSlots reads a descriptor:
  /// the slot's fields (relaxed), an acquire fence, the word's seq again. False, leaving `out` alone, if
  /// the seq moved meanwhile (the slot may have been rewritten for a later block).
  [[nodiscard]] bool read_facts(std::uint32_t word, BlockInfo& out) const noexcept {
    const BlockFacts& f = facts_[block_word::slot(block_word::seq(word))];
    BlockInfo b;
    b.id = f.id.load(std::memory_order_relaxed);
    b.base = f.base.load(std::memory_order_relaxed);
    b.participants = f.participants.load(std::memory_order_relaxed);
    b.admitted = f.admitted.load(std::memory_order_relaxed);
    b.admit_mask = f.admit_mask.load(std::memory_order_relaxed);
    b.kind = f.kind.load(std::memory_order_relaxed);
    b.timing.start_abs = f.start_abs.load(std::memory_order_relaxed);
    b.timing.deadline_abs = f.deadline_abs.load(std::memory_order_relaxed);
    b.start = f.start.load(std::memory_order_relaxed);
    b.seq = block_word::seq(word);
    std::atomic_thread_fence(std::memory_order_acquire);
    if (block_word::seq(block_word_.load(std::memory_order_relaxed)) != b.seq) return false;
    out = b;
    return true;
  }

  /// Worker w has no more business in its block, which it looks at at `now` (the counter; 0 in the
  /// fallback): the block is older than its bound, or it gave its class up in it. Never so without a bound.
  /// In the fallback only its own waits know the block's age.
  [[nodiscard]] bool far_too_late(int w, std::uint64_t now) const noexcept BDSM_NONBLOCKING {
    const ClassBound& bound = records_[static_cast<std::size_t>(w)].clock.bound;
    if (bound.after == 0) return false;
    return bound.out || (!spin_clock_ && ticks_between(bound.start, now) > bound.after);
  }

  /// Worker w in the block whose word is `word`: every job published since c.done, while the block is
  /// open, whose cap includes it, until the block ends (its seq moves, or it closes; the rejoin bit does
  /// not end it), the spin cap passes without a job, it is far too late, it has waited in vain in a job, or
  /// stop(). The observer's region around it. Nonblocking: the counter, or a spin count, for the cap and the
  /// block's age (the overview's clock).
  Leave in_block(int w, std::uint32_t word, const BlockInfo& info, Cursor& c) noexcept BDSM_NONBLOCKING {
    WorkerState& me = state_[static_cast<std::size_t>(w)];
    const Patience& patience = records_[static_cast<std::size_t>(w)].clock.patience;
    me.phase.store(WorkerPhase::in_block, std::memory_order_relaxed);
    if (c.observer != nullptr) c.observer->region_open(w, info);
    Leave why = Leave::ended;
    std::uint64_t last = spin_clock_ ? 0 : counter_now();  // the last job's end (counter ticks)
    std::uint64_t idle = 0;                                // spins since then (the fallback's cap)
    std::uint32_t spins = 0;
    bool late = far_too_late(w, last);  // looked at as it comes, after each job, and while it idles
    rt::PublishedJob d;
    for (;;) {
      if (stop_.load(std::memory_order_relaxed)) {
        why = Leave::stop;
        break;
      }
      if (late) {  // before the next job is looked for: it takes none in such a block
        why = Leave::too_late;
        break;
      }
      const std::uint32_t current = block_word_.load(std::memory_order_relaxed);
      if (!block_word::is_open(current) || block_word::seq(current) != block_word::seq(word)) break;  // ended
      // A job newer than every one it has seen: JobSlots' sequence lock reads it whole, or not at all
      // (retry). If two were published while it was busy, it takes the latest: absent from the other.
      if (slots_.generation() > c.done && slots_.read(d) && d.generation > c.done) {
        // The job is this block's only if the block is still open after the read. The caller ends a
        // block before it publishes a later block's jobs, and the read acquired the job's generation,
        // so a job published after the block's end finds the word moved here: it is left for a block
        // the worker has not joined (a later one's base covers it), and a block at P = 1 runs its jobs
        // on the caller alone.
        const std::uint32_t after = block_word_.load(std::memory_order_relaxed);
        if (!block_word::is_open(after) || block_word::seq(after) != block_word::seq(word)) break;
        c.done = d.generation;
        take(w, d);
        if (!spin_clock_) last = counter_now();
        if (d.kind == rt::JobKind::ahead) c.came_out = last;  // the next block may have begun by now
        if (patience.over) {  // the job's wait policy has sent it home (timed_spin.hpp)
          why = Leave::in_vain;
          break;
        }
        late = far_too_late(w, last);
        idle = 0;
        spins = 0;
        continue;
      }
      rt::cpu_relax();
      // The spin cap: in the fallback a count of spins; else the counter every 1,024 spins (about
      // 10-40 us of cpu_relax), not every spin.
      if (spin_clock_) {
        if (++idle > spin_cap_spins_) {
          why = Leave::spin_cap;
          break;
        }
      } else if ((++spins & 1023U) == 0) {
        const std::uint64_t now = counter_now();
        if (ticks_between(last, now) > spin_cap_ticks_) {
          why = Leave::spin_cap;
          break;
        }
        late = far_too_late(w, now);
      }
    }
    if (c.observer != nullptr) c.observer->region_close(w, info);
    me.phase.store(WorkerPhase::between, std::memory_order_relaxed);
    return why;
  }

  /// One published job on worker w: passed over if its cap leaves w out, or if quiesce() retired it
  /// (announce, then read the floor: the overview's handshake); otherwise fn, with w's own WaitClock as
  /// its wait_ctx, which knows whether the job can spare w, and with the group of cores that w is on now.
  void take(int w, const rt::PublishedJob& d) noexcept BDSM_NONBLOCKING {
    if (w >= d.participants || d.fn == nullptr) return;  // outside the job's cap
    const auto i = static_cast<std::size_t>(w);
    WorkerState& me = state_[i];
    me.inside.store(d.generation, std::memory_order_seq_cst);      // announces the job,
    if (floor_.load(std::memory_order_seq_cst) >= d.generation) {  // then reads quiesce's floor
      me.inside.store(0, std::memory_order_release);
      bump(me.retired);
      return;
    }
    rt::JobCall call = d.call(w);
    call.wait_ctx = &records_[i].clock;  // its own: a policy's state is per participant
    records_[i].clock.patience.spared = d.kind == rt::JobKind::ahead;
    call.core_group = core_groups_.here();
    bump(me.jobs);
    me.ahead.store(d.kind == rt::JobKind::ahead ? d.generation : 0, std::memory_order_relaxed);
    me.phase.store(WorkerPhase::in_fn, std::memory_order_relaxed);
    d.fn(call);
    me.phase.store(WorkerPhase::in_block, std::memory_order_relaxed);
    me.ahead.store(0, std::memory_order_relaxed);
    // Release: quiesce()'s caller, which reads 0 here, then sees every access the worker made in fn.
    me.inside.store(0, std::memory_order_release);
  }

  // -- Data members -----------------------------------------------------------------------------------------

  // The caller's (R11), plain but for workers_: begin_block, run, end_block on one thread at a time; start
  // and stop by the owner between them. On granules of their own, apart from the words the workers poll.
  alignas(rt::kSharingGranule) rt::BlockGate gate_;  ///< the shared refusals
  const int max_;                                    ///< max_participants(), fixed
  const std::uint32_t born_;                         ///< the fork epoch at construction (fork_guard.hpp)
  /// Workers started and not stopped: written by start() and stop() only, read by begin_block,
  /// end_block, quiesce() and the reports (an atomic, relaxed, so that a report from another thread, a
  /// test's watchdog, reads it without a race).
  std::atomic<int> workers_{0};
  std::uint32_t seq_ = 0;                 ///< the last seq given to a block (or by stop())
  std::uint64_t last_published_ = 0;      ///< the last generation run() published
  bool running_ = false;                  ///< inside fn on the caller: R12's and end_block's check
  bool word_open_ = false;                ///< this block opened the word (end_block closes it)
  bool rejoin_sent_ = false;              ///< run()'s rejoin was made in this block
  OpenBlock open_{};                      ///< the open block (or the last one)
  BlockTiming timing_next_{};             ///< set_block_timing's stamps, for the next block
  PoolObserver* observer_now_ = nullptr;  ///< the observer, read once per block by the caller
  BlockStats last_{};                     ///< last_block()
  std::array<ThreadHandle, kMaxParticipants> handles_{};  ///< the workers' threads (1 .. workers_)

  // The workers' constants: written before their threads start (start(), the constructor), then only
  // read, on a granule the caller does not write per block.
  alignas(rt::kSharingGranule) PoolTiming timing_;  ///< the resolved timing (timing())
  CounterInfo counter_{};                           ///< the duration counter; source none: the fallback
  bool spin_clock_ = false;           ///< the fallback: spins in a block, steady_clock between blocks
  double tick_s_ = 0.0;               ///< seconds per tick of the stamps and the WaitClocks
  std::uint64_t spin_cap_ticks_ = 0;  ///< timing_.spin_cap_s in counter ticks
  std::uint64_t spin_cap_spins_ = 0;  ///< timing_.spin_cap_s in spins (the fallback)
  std::uint64_t rest_after_ = 0;      ///< timing_.rest_after_s in worker_now ticks
  std::uint64_t rest_latest_ = 0;     ///< kRestLatest times as long, in the same ticks
  std::uint64_t rest_min_ = 0;        ///< timing_.rest_min_s in worker_now ticks
  std::uint64_t park_poll_ = 0;       ///< kParkPollS in worker_now ticks (Linux's poll)
  WorkerSetup setup_{};               ///< the workers' class and stack (start())
  bool realtime_class_ = false;       ///< setup_'s class is real time
  TimeConstraint pending_tc_{};       ///< macOS: the pending time constraint each worker declares
  WorkerGroups* groups_ = nullptr;    ///< set_groups': the workers' workgroups; null: none
  CoreGroups core_groups_;            ///< the machine's fast cores, for JobCall::core_group (start())

  // The words, each alone on its granule (one writer each where it can be).
  alignas(rt::kSharingGranule) std::atomic<std::uint32_t> block_word_{0};    ///< the overview's block word
  alignas(rt::kSharingGranule) std::atomic<std::uint32_t> sleepers_{0};      ///< workers that may be parked
  alignas(rt::kSharingGranule) std::atomic<std::uint32_t> early_parked_{0};  ///< workers in an early park
  alignas(rt::kSharingGranule) RestTurn rest_turn_;                          ///< which block's rest is taken
  alignas(rt::kSharingGranule) std::atomic<std::uint64_t> floor_{0};         ///< quiesce()'s retired floor
  alignas(rt::kSharingGranule) std::atomic<bool> stop_{false};               ///< stop(): every worker leaves
  alignas(rt::kSharingGranule) std::atomic<int> reported_{0};                ///< workers started (start())
  alignas(rt::kSharingGranule) std::atomic<PoolObserver*> observer_{nullptr};  ///< set_observer's
  /// The workers a block may admit (bit w: worker w): written off the audio thread by start(),
  /// apply_caller_class and stop(), read by begin_block.
  alignas(rt::kSharingGranule) std::atomic<std::uint64_t> ready_mask_{0};
  std::atomic<bool> pending_{false};    ///< real-time workers wait for the caller's class
  std::atomic<bool> unmatched_{false};  ///< the real-time class could not be matched at all
  /// The workers without their class (bit w: worker w): each sets its own bit as it gives the class up, in a
  /// block far too late; apply_caller_class clears it. Read by begin_block beside ready_mask_.
  alignas(rt::kSharingGranule) std::atomic<std::uint64_t> gave_up_mask_{0};
  alignas(rt::kSharingGranule) std::atomic<ProcessBudget*> budget_{nullptr};  ///< set_budget's

  std::array<BlockFacts, 2> facts_{};                  ///< block seq's facts in facts_[block_word::slot(seq)]
  rt::JobSlots slots_;                                 ///< the jobs' descriptors (rt/executor.hpp)
  std::array<WorkerState, kMaxParticipants> state_{};  ///< worker w's in state_[w] (0 unused)
  std::array<ParticipantRecord, kMaxParticipants> records_{};  ///< participant p's record (0: the caller)
  [[no_unique_address]] Holds holds_{};                        ///< the hold points (NoHolds: none)
};

// ===========================================================================================================
// The real-time pool and the non-real-time pool
// ===========================================================================================================

namespace block_pool_detail {
/// RealtimePool's check (a struct, so that a static_assert can name what is wrong).
template <rt::WaitPolicy Wait, PoolHolds Holds>
struct RealtimeCheck {
  static_assert(
      Wait::kRealtime,
      "a real-time pool runs a real-time wait policy (TimedSpin): ParkWait parks, which the real-time "
      "path never does (ADR-0003 5.2's protocol note, question 2(a))");
  using type = BlockPool<Wait, Holds>;  ///< the pool, once the policy is real time
};
}  // namespace block_pool_detail

/// The plugin's real-time pool (the overview; ADR-0003 5.6): a BlockPool whose policy must be real time.
/// The production instance is RealtimePool<TimedSpin>, with real-time workers (or interactive ones in
/// the test mode realtime-normal). Instantiating it with a policy that parks fails to compile (the
/// mutant W7, tests/cpp/CMakeLists.txt's negative compile check).
template <rt::WaitPolicy Wait, PoolHolds Holds = NoHolds>
using RealtimePool = typename block_pool_detail::RealtimeCheck<Wait, Holds>::type;

/// The pool of the plugin's offline bounces, bdsmrender and bdsmcore (ADR-0003 5.7; the P6 plan's steps
/// P6.5 and P6.6): interactive workers (start() refuses the real-time class), ParkWait inside jobs with
/// UnitCount's per-participant units, a 2 ms spin between a block's jobs before an early park, and
/// run()'s rejoin wake once per block id. It runs at any participant count, above the cores too.
using OfflinePool = BlockPool<ParkWait<UnitCount>>;
static_assert(OfflinePool::kParking && !BlockPool<rt::SpinWait>::kParking &&
              !RealtimePool<TimedSpin>::kParking);

}  // namespace bdsm::pools
