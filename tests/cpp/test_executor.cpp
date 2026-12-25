// The executor interface and the protocol's words (core/include/bdsm/rt/{executor,sync}.hpp; ADR-0003
// 5.2 with its protocol note of 2026-12-19; the P3 plan, P3.2): claim tickets and their limits,
// try_claim (only over an older ticket), the executors' refusals (BlockGate, SerialExecutor, which
// runs fn on the caller as participant 0 of 1), and JobSlots' sequence lock:
// - a deterministic positive control: a reader held between its field loads while the slot it reads
//   is published over (two publishes later) reads a torn tuple every time, and rejects every one
//   (a build without the re-check accepts them: the mutant, run through a patch, not here);
// - [slots][tsan]: a publisher at full rate and readers validating every tuple they accept: no torn
//   tuple is accepted, and ThreadSanitizer, in CI's tsan job, reports nothing (every field is an
//   atomic; the fences guard no other data).
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/config.hpp"
#include "bdsm/rt/executor.hpp"
#include "bdsm/rt/sync.hpp"

namespace {

using bdsm::Status;
using bdsm::rt::BlockGate;
using bdsm::rt::Job;
using bdsm::rt::JobCall;
using bdsm::rt::JobKind;
using bdsm::rt::JobSlots;
using bdsm::rt::PublishedJob;
using bdsm::rt::SerialExecutor;
using bdsm::rt::Ticket;
using bdsm::rt::TicketWord;

// What the serial executor's fn saw.
struct Calls {
  int count = 0;
  JobCall last{};
  SerialExecutor* nest = nullptr;  // when set, fn calls run on it (R12)
  Status nested = Status::ok;
};

void record(const JobCall& call) noexcept BDSM_NONBLOCKING {
  auto& c = *static_cast<Calls*>(call.ctx);
  ++c.count;
  c.last = call;
  if (c.nest != nullptr) {
    c.nested = c.nest->run(Job{&record, call.ctx, JobKind::step, 0}, 1);
    c.nest->end_block();  // from inside a job: does nothing
  }
}

void other(const JobCall& /*call*/) noexcept BDSM_NONBLOCKING {}

// The audio thread's calls through the interface, checked by -Werror=function-effects: every one
// is nonblocking.
Status audio_block(bdsm::rt::Executor& e, const Job& job) noexcept BDSM_NONBLOCKING {
  const int p = e.max_participants();
  const Status b = e.begin_block(7, p);
  if (b != Status::ok) return b;
  const Status r = e.run(job, p);
  e.end_block();
  return r;
}

// A job whose fields all derive from k (the stress test's validation).
Job job_for(std::uint64_t k) noexcept {
  Job j;
  j.fn = (k & 1) != 0 ? &record : &other;
  j.ctx = reinterpret_cast<void*>(static_cast<std::uintptr_t>(k << 4));
  j.kind = JobKind::step;
  j.fp_control = k * 0x9E3779B97F4A7C15ull;
  return j;
}
int participants_for(std::uint64_t k) noexcept { return static_cast<int>(k % 1000) + 1; }
void* wait_ctx_for(std::uint64_t k) noexcept {
  return reinterpret_cast<void*>(static_cast<std::uintptr_t>((k << 4) | 8));
}
bool consistent(const PublishedJob& d) noexcept {
  const std::uint64_t k = d.generation;
  const Job j = job_for(k);
  return d.fn == j.fn && d.ctx == j.ctx && d.kind == j.kind && d.fp_control == j.fp_control &&
         d.participants == participants_for(k) && d.wait_ctx == wait_ctx_for(k);
}

}  // namespace

TEST_CASE("claim tickets: layout, order and limits", "[executor][tickets]") {
  using namespace bdsm::rt;
  STATIC_REQUIRE(kTicketGenerationBits == 44);
  STATIC_REQUIRE(kTicketInstanceBits == 14);
  STATIC_REQUIRE(kTicketKindBits == 6);
  STATIC_REQUIRE(kMaxGeneration == 17592186044415ull);  // 2^44 - 1: 11.6 years of 1-sample jobs at 48 kHz
  STATIC_REQUIRE(kMaxInstance == 16383);
  STATIC_REQUIRE(kKindSubBlock == 62);
  STATIC_REQUIRE(kKindEnd == 63);
  STATIC_REQUIRE(kMaxPhaseKinds == 62);
  // 11.6 years: 2^44 one-sample jobs at 48 kHz.
  CHECK(static_cast<double>(kMaxGeneration) / 48000.0 / (365.25 * 86400.0) > 11.6);

  const std::uint64_t gens[] = {1, 2, 12345, kMaxGeneration - 1, kMaxGeneration};
  const std::uint32_t insts[] = {0, 1, 77, kMaxInstance - 1, kMaxInstance};
  const std::uint32_t kinds[] = {0, 1, 61, kKindSubBlock, kKindEnd};
  for (const std::uint64_t g : gens) {
    for (const std::uint32_t i : insts) {
      for (const std::uint32_t k : kinds) {
        const Ticket t = make_ticket(g, i, k);
        CHECK(ticket_generation(t) == g);
        CHECK(ticket_instance(t) == i);
        CHECK(ticket_kind(t) == k);
        // The release word's thresholds: every ticket of g lies in [first(g), end(g)], and the
        // sub-block scope's and every phase ticket below end(g).
        CHECK(t >= first_ticket(g));
        CHECK(t <= end_ticket(g));
        if (g < kMaxGeneration) CHECK(end_ticket(g) < first_ticket(g + 1));  // g + 1 must be a generation
      }
    }
  }
  // The order: the generation dominates the instance, which dominates the kind.
  CHECK(make_ticket(5, 3, 7) < make_ticket(5, 3, 8));
  CHECK(make_ticket(5, 3, 63) < make_ticket(5, 4, 0));
  CHECK(make_ticket(5, kMaxInstance, 63) < make_ticket(6, 0, 0));
  CHECK(make_ticket(kMaxGeneration, kMaxInstance, kMaxTicketKind) == ~std::uint64_t{0});
  // A phase ticket of g (instance >= 1) is above the sub-block scope's, which is above first(g);
  // end(g) is above every phase ticket.
  CHECK(subblock_ticket(9) > first_ticket(9));
  CHECK(make_ticket(9, 1, 0) > subblock_ticket(9));
  CHECK(end_ticket(9) > make_ticket(9, kMaxInstance, kMaxPhaseKinds - 1));
}

TEST_CASE("try_claim succeeds only over an older ticket; words fill their granule", "[executor][claims]") {
  using namespace bdsm::rt;
  STATIC_REQUIRE(sizeof(TicketWord) == bdsm::rt::kSharingGranule);
  STATIC_REQUIRE(alignof(TicketWord) == bdsm::rt::kSharingGranule);
  STATIC_REQUIRE(sizeof(CountWord) == bdsm::rt::kSharingGranule);
  STATIC_REQUIRE(alignof(CountWord) == bdsm::rt::kSharingGranule);
  STATIC_REQUIRE(alignof(Progress) == bdsm::rt::kSharingGranule);
  STATIC_REQUIRE(sizeof(Progress) == 2 * bdsm::rt::kSharingGranule);

  TicketWord w;
  const Ticket t = make_ticket(3, 2, 1);
  CHECK(try_claim(w, t));  // a zeroed word is older than every ticket
  CHECK(w.ticket.load() == t);
  CHECK_FALSE(try_claim(w, t));                        // taken in this phase
  CHECK_FALSE(try_claim(w, make_ticket(3, 2, 0)));     // older: a straggler's
  CHECK_FALSE(try_claim(w, make_ticket(2, 9000, 5)));  // an older generation's
  CHECK(w.ticket.load() == t);                         // refusals write nothing
  CHECK(try_claim(w, make_ticket(3, 3, 0)));           // the next phase instance
  CHECK(try_claim(w, make_ticket(4, 1, 0)));           // the next job

  // The 32-bit generation's failure the 64-bit ticket removes (5.2's protocol note, 1(a)): a unit
  // left unclaimed while 2^31 jobs pass is still claimable.
  TicketWord idle;
  CHECK(try_claim(idle, make_ticket(1, 1, 0)));
  CHECK(try_claim(idle, make_ticket((std::uint64_t{1} << 31) + 5, 1, 0)));
  CHECK(try_claim(idle, make_ticket((std::uint64_t{1} << 40) + 5, 1, 0)));

  CountWord c;
  for (int i = 0; i < 5; ++i) advance(c);
  CHECK(c.count.load() == 5);
  c.count.store(0xFFFFFFFFu);
  advance(c);  // counts compare modulo 2^32
  CHECK(c.count.load() == 0);
}

TEST_CASE("BlockGate refuses as Executor documents", "[executor][gate]") {
  BlockGate gate;
  const Job none{};
  const Job some{&other, nullptr, JobKind::step, 0};
  CHECK(gate.admit(some, 1, 4) == Status::not_ready);  // no block open
  CHECK(gate.begin(0, 4) == Status::invalid_argument);
  CHECK(gate.begin(-1, 4) == Status::invalid_argument);
  CHECK(gate.begin(5, 4) == Status::invalid_argument);
  CHECK_FALSE(gate.open());
  CHECK(gate.begin(3, 4) == Status::ok);
  CHECK(gate.participants() == 3);
  CHECK(gate.begin(2, 4) == Status::not_ready);  // a block already open; unchanged
  CHECK(gate.participants() == 3);
  CHECK(gate.admit(some, 4, 4) == Status::ok);  // a job's cap may exceed its block's
  CHECK(gate.admit(some, 0, 4) == Status::invalid_argument);
  CHECK(gate.admit(some, 5, 4) == Status::invalid_argument);
  CHECK(gate.admit(none, 1, 4) == Status::invalid_argument);  // no fn
  gate.end();
  CHECK_FALSE(gate.open());
  gate.end();  // outside a block: nothing
  CHECK(gate.admit(some, 1, 4) == Status::not_ready);
}

TEST_CASE("SerialExecutor runs fn on the caller and refuses misuse as documented", "[executor][serial]") {
  SerialExecutor ex;
  Calls calls;
  const Job job{&record, &calls, JobKind::step, 0x1234};
  CHECK(ex.max_participants() == 1);
  ex.quiesce();  // nothing to wait for

  SECTION("refusals run nothing and use no generation") {
    CHECK(ex.run(job, 1) == Status::not_ready);  // outside a block
    CHECK(ex.begin_block(1, 0) == Status::invalid_argument);
    CHECK(ex.begin_block(1, -3) == Status::invalid_argument);
    CHECK(ex.begin_block(1, 2) == Status::invalid_argument);  // above the maximum
    CHECK_FALSE(ex.in_block());
    REQUIRE(ex.begin_block(1, 1) == Status::ok);
    CHECK(ex.begin_block(2, 1) == Status::not_ready);  // a block already open
    CHECK(ex.run(job, 0) == Status::invalid_argument);
    CHECK(ex.run(job, -1) == Status::invalid_argument);
    CHECK(ex.run(job, 2) == Status::invalid_argument);
    CHECK(ex.run(Job{}, 1) == Status::invalid_argument);  // no fn
    CHECK(calls.count == 0);
    CHECK(ex.generation() == 0);
    ex.end_block();
    ex.end_block();  // outside a block: nothing
    CHECK(ex.run(job, 1) == Status::not_ready);
    CHECK(calls.count == 0);
  }

  SECTION("a job: participant 0 of 1, the next generation, the caller's state passed") {
    REQUIRE(ex.begin_block(1, 1) == Status::ok);
    for (std::uint64_t g = 1; g <= 3; ++g) {
      REQUIRE(ex.run(job, 1) == Status::ok);
      CHECK(calls.count == static_cast<int>(g));
      CHECK(calls.last.generation == g);
      CHECK(calls.last.participant == 0);
      CHECK(calls.last.participants == 1);
      CHECK(calls.last.ctx == &calls);
      CHECK(calls.last.wait_ctx == nullptr);
      CHECK(calls.last.fp_control == 0x1234);
      CHECK(calls.last.kind == JobKind::step);
    }
    ex.end_block();
    CHECK(audio_block(ex, job) == Status::ok);
    CHECK(calls.count == 4);
  }

  SECTION("R12: fn calling run is refused, and end_block from inside a job does nothing") {
    calls.nest = &ex;
    REQUIRE(ex.begin_block(1, 1) == Status::ok);
    REQUIRE(ex.run(job, 1) == Status::ok);
    CHECK(calls.count == 1);  // the nested call ran nothing
    CHECK(calls.nested == Status::not_ready);
    CHECK(ex.in_block());  // the nested end_block closed nothing
    CHECK(ex.generation() == 1);
    ex.end_block();
  }

  SECTION("the generation limit: kMaxGeneration is the last job; then refused") {
    SerialExecutor late(bdsm::rt::kMaxGeneration - 2);
    REQUIRE(late.begin_block(1, 1) == Status::ok);
    CHECK(late.run(job, 1) == Status::ok);
    CHECK(calls.last.generation == bdsm::rt::kMaxGeneration - 1);
    CHECK(late.run(job, 1) == Status::ok);
    CHECK(calls.last.generation == bdsm::rt::kMaxGeneration);
    CHECK(late.run(job, 1) == Status::not_ready);
    CHECK(late.generation() == bdsm::rt::kMaxGeneration);
    CHECK(calls.count == 2);
  }
}

TEST_CASE("JobSlots: publish and read, slots alternating, the generation limit", "[executor][slots]") {
  JobSlots slots;
  PublishedJob d;
  CHECK_FALSE(slots.read(d));  // nothing published
  CHECK(slots.generation() == 0);
  for (std::uint64_t k = 1; k <= 5; ++k) {
    REQUIRE(slots.publish(job_for(k), participants_for(k), wait_ctx_for(k)) == k);
    REQUIRE(slots.read(d));
    CHECK(d.generation == k);
    CHECK(consistent(d));
    const JobCall call = d.call(3);
    CHECK(call.participant == 3);
    CHECK(call.generation == k);
    CHECK(call.participants == participants_for(k));
    CHECK(call.ctx == job_for(k).ctx);
  }

  JobSlots late(bdsm::rt::kMaxGeneration - 1);
  CHECK_FALSE(late.read(d));  // nothing published since construction
  CHECK(late.publish(job_for(1), 1, nullptr) == bdsm::rt::kMaxGeneration);
  CHECK(late.publish(job_for(2), 1, nullptr) == 0);  // spent: nothing published
  CHECK(late.generation() == bdsm::rt::kMaxGeneration);
  REQUIRE(late.read(d));
  CHECK(d.generation == bdsm::rt::kMaxGeneration);
  CHECK(d.ctx == job_for(1).ctx);
}

TEST_CASE(
    "JobSlots: a reader held between its field loads while its slot is published over rejects every "
    "read (the positive control)",
    "[executor][slots]") {
  // The hook holds the reader after it has loaded fn, ctx and kind of generation g until two more
  // publishes have completed, the second into the very slot it is reading. Every read is torn:
  // its first fields are g's, the rest g + 2's.
  JobSlots slots;
  std::uint64_t k = 0;
  REQUIRE(slots.publish(job_for(k + 1), participants_for(k + 1), wait_ctx_for(k + 1)) == 1);
  ++k;
  int reads = 0;
  int rejected = 0;
  int torn_accepted = 0;
  int held_on_other = 0;  // the hook runs inside read (nonblocking): it records, the test checks
  for (int i = 0; i < 1000; ++i) {
    PublishedJob d;
    const bool accepted = slots.read(d, [&](std::uint64_t g) noexcept {
      if (g != k) ++held_on_other;
      for (int p = 0; p < 2; ++p) {
        ++k;
        (void)slots.publish(job_for(k), participants_for(k), wait_ctx_for(k));
      }
    });
    ++reads;
    if (!accepted) {
      ++rejected;
    } else if (!consistent(d)) {
      ++torn_accepted;  // only a build without the re-check gets here
    }
  }
  CHECK(reads == 1000);
  CHECK(held_on_other == 0);  // every read was of the latest generation when the hook held it
  CHECK(torn_accepted == 0);
  CHECK(rejected == 1000);
  // Held across one publish only, the slot read is intact but stale: rejected too (the reader
  // retries and finds the newer job).
  PublishedJob d;
  const bool stale = slots.read(d, [&](std::uint64_t /*g*/) noexcept {
    ++k;
    (void)slots.publish(job_for(k), participants_for(k), wait_ctx_for(k));
  });
  CHECK_FALSE(stale);
  REQUIRE(slots.read(d));
  CHECK(d.generation == k);
  CHECK(consistent(d));
}

TEST_CASE("JobSlots under a publisher at full rate: no torn tuple accepted", "[executor][slots][tsan]") {
  // One publisher, three readers. Every accepted tuple must be one publish's. Under TSan the counts
  // are smaller; the readers must still accept some reads and reject some (both paths run).
#if defined(__has_feature)
#if __has_feature(thread_sanitizer)
  constexpr std::uint64_t kPublishes = 40000;
#else
  constexpr std::uint64_t kPublishes = 400000;
#endif
#else
  constexpr std::uint64_t kPublishes = 400000;
#endif
  constexpr int kReaders = 3;
  JobSlots slots;
  std::atomic<bool> done{false};
  std::atomic<int> started{0};
  struct alignas(bdsm::rt::kSharingGranule) Tally {
    std::uint64_t accepted = 0, rejected = 0, torn = 0, backwards = 0;
  };
  std::array<Tally, kReaders> tally{};
  std::vector<std::thread> readers;
  for (int r = 0; r < kReaders; ++r) {
    readers.emplace_back([&, r] {
      Tally& t = tally[static_cast<std::size_t>(r)];
      std::uint64_t last = 0;
      started.fetch_add(1);
      while (!done.load(std::memory_order_acquire)) {
        PublishedJob d;
        if (slots.read(d)) {
          ++t.accepted;
          if (!consistent(d)) ++t.torn;
          if (d.generation < last) ++t.backwards;  // a reader never sees an older job after a newer one
          last = d.generation;
        } else {
          ++t.rejected;
        }
      }
    });
  }
  while (started.load() < kReaders) std::this_thread::yield();
  for (std::uint64_t k = 1; k <= kPublishes; ++k) {
    REQUIRE(slots.publish(job_for(k), participants_for(k), wait_ctx_for(k)) == k);
  }
  done.store(true, std::memory_order_release);
  for (std::thread& t : readers) t.join();
  std::uint64_t accepted = 0;
  std::uint64_t rejected = 0;
  for (const Tally& t : tally) {
    CHECK(t.torn == 0);
    CHECK(t.backwards == 0);
    accepted += t.accepted;
    rejected += t.rejected;
  }
  CHECK(accepted > 0);
  INFO("accepted " << accepted << ", rejected " << rejected);
  CHECK(slots.generation() == kPublishes);
}
