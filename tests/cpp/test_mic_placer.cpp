// -- Tests / MicPlacer: microphones that follow a hand ------------------------------------------------------
// OBJECT:    output/mic_placer.hpp, with a small piano's builder and filters behind it.
// INVARIANT: that header's: the last place counts, whoever does the work and in whatever order things come.
// ENFORCED:  ctest, from this file, under ThreadSanitizer too (the label tsan).
// SEE:       mic_files_fixture.hpp (the small piano); test_mic_builder.cpp (that a table is right);
//            test_mic_filters.cpp (that the filters play it); test_newest.cpp (the box for new places).
//
// What a table must be is known from a second builder, which makes it alone and undisturbed. Which tables the
// filters have got is seen by looking through all of them for the same numbers.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <deque>
#include <limits>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "bdsm/output/mic_builder.hpp"
#include "bdsm/output/mic_filters.hpp"
#include "bdsm/output/mic_level.hpp"
#include "bdsm/output/mic_placer.hpp"
#include "bdsm/output/mic_plan.hpp"
#include "bdsm/rt/arena.hpp"

#include "mic_files_fixture.hpp"

namespace {

using bdsm::HeapArena;
using bdsm::Status;
using bdsm::output::loudness_of;
using bdsm::output::MicBuilder;
using bdsm::output::MicFilters;
using bdsm::output::MicHeard;
using bdsm::output::MicKind;
using bdsm::output::MicPlacer;
using bdsm::output::MicPlan;
using bdsm::output::MicRequest;
using bdsm::output::MicSetting;
using bdsm::output::Vec3;
using mic_fixture::Files;
using mic_fixture::MadeFiles;
using Work = MicPlacer::Work;

/// A piano, its microphones and the placer, on a stage of their own.
struct Stage {
  Stage(const Files& files, int mics, int count) : tables(count) {
    REQUIRE(files.ok);
    MicPlan::Spec cut;
    cut.patterns = MicBuilder::patterns(files.board), cut.seconds = 0.4;
    memory.emplace_back(MicPlan::required_bytes(cut));
    REQUIRE(plan.init(memory.back(), cut) == Status::ok);
    for (MicBuilder* const b : {&builder, &alone}) {
      memory.emplace_back(MicBuilder::required_bytes(files.board, files.air, plan));
      REQUIRE(b->init(memory.back(), files.board, files.air, plan) == Status::ok);
    }
    pattern.assign(static_cast<std::size_t>(plan.patterns()), 1.0);
    MicFilters::Spec s;
    s.plan = &plan, s.inputs = 1, s.points = 1, s.pattern = pattern, s.run = run;
    s.mics = mics, s.tables = tables, s.most_block = plan.tick();
    memory.emplace_back(MicFilters::required_bytes(s));
    REQUIRE(filters.init(memory.back(), s) == Status::ok);
    room = scratch();
    REQUIRE(placer.init(builder, filters, room) == Status::ok);
  }
  /// Scratch space for one thread, full of bytes that are no numbers.
  std::byte* scratch() {
    memory.emplace_back(builder.scratch());
    std::byte* const s = memory.back().alloc<std::byte>(builder.scratch()).data();
    std::fill(s, s + builder.scratch(), std::byte{0xff});
    return s;
  }
  /// The table that a setting should give, at its natural level; alone.delay() is what belongs to it.
  std::vector<double> right(const MicSetting& s, bool best) {
    std::vector<double> table(plan.numbers());
    alone.build({s.place, s.aim, s.kind, s.pressure, !best}, table, room);
    return table;
  }
  /// Whether one of the filters' tables has these numbers.
  bool has(const std::vector<double>& table) {
    bool found = false;
    for (int t = 0; t < tables; ++t)
      found = found || std::equal(table.begin(), table.end(), filters.numbers(t));
    return found;
  }
  /// How many tables are free.
  int unused() {
    std::vector<int> all;
    for (int t = filters.borrow(); t != MicFilters::kNone; t = filters.borrow()) all.push_back(t);
    for (const int t : all) filters.give_back(t);
    return static_cast<int>(all.size());
  }
  /// Works until there is nothing more to do; how many pieces that were.
  int settle() {
    int n = 0;
    for (Work w = Work::done; w != Work::nothing; w = placer.work(room), ++n) REQUIRE(n < 1000000);
    return n;
  }
  /// Works until microphone `mic` has been given a table.
  MicHeard next(int mic) {
    MicHeard h;
    for (int n = 0; !placer.heard(mic, h); ++n) {
      REQUIRE(n < 1000000);
      placer.work(room);
    }
    return h;
  }
  /// The audio thread, for so many ticks.
  void play(int ticks) {
    std::vector<double> out(static_cast<std::size_t>(filters.mics()));
    std::array<double*, MicFilters::kMostMics> to{};
    for (std::size_t m = 0; m < out.size(); ++m) to[m] = &out[m];
    for (int n = 0; n < ticks * plan.tick(); ++n) {
      const double x = 1.0;
      filters.put(&x);
      filters.take(to.data(), 1);
      if (filters.full()) filters.begin(), filters.run();
    }
  }
  std::deque<HeapArena> memory;
  MicPlan plan;
  MicBuilder builder, alone;
  MicFilters filters;
  MicPlacer placer;
  std::vector<double> pattern;
  std::vector<int> run{0, 1};
  std::byte* room = nullptr;
  int tables;
};

/// A cardioid that points down, at its natural level.
MicSetting natural(Vec3 place) {
  MicSetting s;
  s.place = place, s.pressure = 0.5, s.even = false;
  return s;
}

/// Places in a row, a millimeter apart, and after two meters from the first one again. How long the aim is
/// does not matter to the builder, so it says which one it is.
MicSetting along(int i) {
  MicSetting s = natural({0.3 + 0.001 * (i % 2000), 0.7, 0.5});
  s.aim = {0.0, 0.0, -1.0 - i};
  return s;
}
/// Its number.
int number_of(const MicSetting& s) { return static_cast<int>(-1.0 - s.aim.z); }

}  // namespace

TEST_CASE("the last place counts", "[mic_placer]") {
  const Files files{MadeFiles()};
  Stage s(files, 2, 6);
  MicHeard h;
  CHECK(s.placer.work(s.room) == Work::nothing);
  CHECK_FALSE(s.placer.heard(0, h));
  const MicSetting first = natural({0.5, 0.7, 0.4}), second = natural({2.0, 2.5, 0.9}),
                   other = natural({1.5, 0.3, 0.8});
  s.placer.ask(0, first);
  s.placer.ask(1, other);
  s.placer.ask(0, second);
  // Both get a rough table before either gets a better one.
  CHECK(s.next(1).setting == other);
  CHECK_FALSE(s.placer.heard(0, h));
  h = s.next(0);
  CHECK(h.setting == second);
  CHECK_FALSE(h.best);
  s.settle();
  for (const int m : {0, 1}) {
    REQUIRE(s.placer.heard(m, h));
    CHECK(h.setting == (m == 0 ? second : other));
    CHECK(h.best);
    CHECK(h.gain == 1.0);
  }
  for (const bool best : {false, true}) {
    CHECK(s.has(s.right(second, best)));
    CHECK(s.has(s.right(other, best)));
    CHECK_FALSE(s.has(s.right(first, best)));  // nobody has worked on this one
  }
  CHECK(s.unused() == 2);
  // The filters delay the sound by what the builder says.
  s.play(1);
  s.right(second, true);
  CHECK(s.filters.way(0) == s.alone.delay());
  s.right(other, true);
  CHECK(s.filters.way(1) == s.alone.delay());

  // The same again is no work, however it comes.
  s.placer.ask(0, second);
  CHECK(s.placer.work(s.room) == Work::nothing);
  s.placer.ask(0, first);
  s.placer.ask(0, second);
  CHECK(s.placer.work(s.room) == Work::nothing);
  CHECK_FALSE(s.placer.heard(0, h));
}

// The hand moves on when so many pieces of the better table are done: right after the first, somewhere in the
// middle, or shortly before the end. The pieces that are left are counted and not worked on: they touch no
// scratch space, and the table never comes to the filters.
TEST_CASE("a microphone at rest gets a better table, and gives way to the hand", "[mic_placer]") {
  const Files files{MadeFiles()};
  Stage s(files, 1, 8);
  s.placer.ask(0, along(0));
  CHECK_FALSE(s.next(0).best);
  const int pieces = s.settle();  // of a better table
  MicHeard h;
  REQUIRE(s.placer.heard(0, h));
  CHECK(h.best);
  CHECK(pieces > 50);
  int i = 0;
  for (const int done : {1, 2, pieces / 3, pieces - 3}) {
    CAPTURE(done);
    s.placer.ask(0, along(++i));
    CHECK_FALSE(s.next(0).best);
    for (int n = 0; n < done; ++n) REQUIRE(s.placer.work(s.room) == Work::done);
    s.placer.ask(0, along(++i));
    std::fill(s.room, s.room + s.builder.scratch(), std::byte{0xff});
    CHECK(s.placer.work(s.room) == Work::done);
    CHECK(
        std::all_of(s.room, s.room + s.builder.scratch(), [](std::byte b) { return b == std::byte{0xff}; }));
    h = s.next(0);
    CHECK(h.setting == along(i));
    CHECK_FALSE(h.best);
    CHECK_FALSE(s.has(s.right(along(i - 1), true)));
    s.play(1);  // the filters take the newest one, and the others are free again
  }
  h = s.next(0);
  CHECK(h.setting == along(i));
  CHECK(h.best);
  CHECK(s.has(s.right(along(i), true)));
  CHECK(s.placer.work(s.room) == Work::nothing);
}

// A rough table is made to the end even if the hand has moved on: otherwise a hand that never stops would
// never be followed.
TEST_CASE("a hand that never stops is followed", "[mic_placer]") {
  const Files files{MadeFiles()};
  Stage s(files, 1, 4);
  MicHeard h;
  int asked = 0, given = 0;
  for (int before = -1; given < 5; ++asked) {
    REQUIRE(asked < 100000);
    s.placer.ask(0, along(asked));  // a new place before every single piece
    s.placer.work(s.room);
    if (!s.placer.heard(0, h)) continue;
    CHECK_FALSE(h.best);
    CHECK(number_of(h.setting) > before);  // asked for after the last one was done
    before = asked, ++given;
    s.play(1);
  }
  // A window that says the same again and again is not a hand that moves.
  for (const MicSetting same = along(asked); !h.best;) {
    s.placer.ask(0, same);
    REQUIRE(s.placer.work(s.room) == Work::done);
    s.placer.heard(0, h);
  }
  CHECK(h.setting == along(asked));
}

// Two microphones that get a new place whenever they have a table for the last one.
TEST_CASE("microphones that move take turns", "[mic_placer]") {
  const Files files{MadeFiles()};
  Stage s(files, 3, 12);
  std::array<int, 2> tables{};
  for (const int m : {0, 1}) s.placer.ask(m, along(0));
  while (tables[0] + tables[1] < 9) {
    s.placer.work(s.room);
    for (const int m : {0, 1}) {
      MicHeard h;
      if (!s.placer.heard(m, h)) continue;
      const int n = ++tables[static_cast<std::size_t>(m)];
      s.placer.ask(m, along(n));
      s.play(1);
      CHECK(std::abs(tables[0] - tables[1]) <= 1);
    }
  }
}

// Microphone 1 is given a new place as soon as it has a table for the last one. Another one stays where it
// is, and wants its better table: first microphone 0, then microphone 2.
TEST_CASE("a microphone at rest waits for a moving one, but not for ever", "[mic_placer]") {
  const Files files{MadeFiles()};
  Stage s(files, 3, 12);
  MicHeard h;
  int place = 0;
  for (const int at_rest : {0, 2}) {
    CAPTURE(at_rest);
    s.placer.ask(at_rest, along(0));
    CHECK_FALSE(s.next(at_rest).best);
    int tables = 0;
    s.placer.ask(1, along(++place));
    while (!s.placer.heard(at_rest, h)) {
      s.placer.work(s.room);
      MicHeard moving;
      if (!s.placer.heard(1, moving)) continue;
      CHECK(moving.setting == along(place));
      ++tables;
      s.placer.ask(1, along(++place));
      s.play(1);
    }
    CHECK(h.best);
    CHECK(tables == MicPlacer::kPatience);
    // Then the moving one rests too, and gets its own.
    CHECK_FALSE(s.next(1).best);
    CHECK(s.next(1).best);
    CHECK(s.placer.work(s.room) == Work::nothing);
  }
}

// Four tables and nobody who plays: when all have been handed over there is none to write in. The next round
// of the filters takes the newest and gives the others back.
TEST_CASE("every table goes back", "[mic_placer]") {
  const Files files{MadeFiles()};
  Stage s(files, 1, 4);
  int given = 0;
  MicHeard h;
  Work w = Work::done;
  for (s.placer.ask(0, along(0)); w != Work::wait; w = s.placer.work(s.room)) {
    REQUIRE(w == Work::done);
    if (s.placer.heard(0, h)) s.placer.ask(0, along(++given));
  }
  CHECK(given == 4);
  CHECK(s.unused() == 0);
  CHECK(s.placer.work(s.room) == Work::wait);
  s.play(1);
  CHECK(s.next(0).setting == along(given));
  CHECK(s.next(0).best);
  // Some fades later only the one that is heard is in use, whatever was dropped on the way.
  for (int i = 0; i < 6; ++i) {
    s.placer.ask(0, along(20 + i));
    for (int n = 0; n < 200 * i; ++n) s.placer.work(s.room);
    s.play(150);
  }
  s.settle();
  s.play(400);
  CHECK(s.unused() == 3);
}

TEST_CASE("as loud as the usual one", "[mic_placer]") {
  MadeFiles made;
  std::size_t all = 0;
  for (const auto& band : made.bands) all += static_cast<std::size_t>(band.frequencies);
  for (const auto& grid : made.grids) all += static_cast<std::size_t>(grid.frequencies);
  made.air.numbers("kind.ribbon", all, 4, std::vector<double>(4 * all, 1e-3));  // one that hardly hears
  const Files files(made);
  Stage s(files, 1, 4);
  const double usual = loudness_of(s.plan, s.right(s.placer.usual(), true));
  CHECK(s.placer.usual().pressure == 1.0);
  CHECK(s.placer.usual().place == Vec3{0.5 * mic_fixture::kBoardLong, mic_fixture::kBoardWide + 1.0, 0.6});

  MicSetting close = natural({1.0, 0.7, 0.2});
  std::vector<double> table = s.right(close, true);
  const double gain = usual / loudness_of(s.plan, table);
  CHECK(std::abs(std::log(gain)) > 0.1);
  close.even = true;
  s.placer.ask(0, close);
  CHECK_FALSE(s.next(0).best);
  MicHeard h = s.next(0);
  CHECK(h.best);
  CHECK(h.gain == gain);
  bdsm::output::scale(table, gain);
  CHECK(s.has(table));
  CHECK(std::abs(loudness_of(s.plan, table) / usual - 1.0) < 1e-12);

  // A microphone that hears next to nothing stays soft.
  close.kind = MicKind::ribbon;
  s.placer.ask(0, close);
  CHECK(s.next(0).gain == MicPlacer::kMostGain);
  // And `even` alone is a new setting.
  close.kind = MicKind::ideal, close.even = false;
  s.placer.ask(0, close);
  CHECK(s.next(0).gain == 1.0);
}

TEST_CASE("a place inside the piano is heard where it is allowed", "[mic_placer]") {
  const Files files{MadeFiles()};
  Stage s(files, 1, 4);
  const Vec3 inside{1.0, 0.7, 0.0};
  s.placer.ask(0, natural(inside));
  const MicHeard h = s.next(0);
  CHECK(h.setting.place == s.placer.allowed(inside));
  CHECK_FALSE(h.setting.place == inside);
}

TEST_CASE("a render gets its tables from a known sample on", "[mic_placer]") {
  const Files files{MadeFiles()};
  Stage s(files, 2, 4);
  const int tick = s.plan.tick();
  CHECK(s.placer.make(1, along(3), 5 * tick, s.room));
  CHECK(s.has(s.right(along(3), true)));
  MicHeard h;
  CHECK(s.placer.heard(1, h));
  CHECK(h.best);
  s.play(4);
  CHECK_FALSE(s.filters.has_table(1));
  s.play(1);
  CHECK(s.filters.has_table(1));
  CHECK_FALSE(s.filters.has_table(0));
  // Nothing is left to do for it, and with no table free there is none.
  s.placer.ask(1, along(3));
  CHECK(s.placer.work(s.room) == Work::nothing);
  for (int i = 0; i < 3; ++i) CHECK(s.placer.make(0, along(i), 0, s.room));
  CHECK_FALSE(s.placer.make(0, along(4), 0, s.room));
  s.play(1);
  CHECK_FALSE(s.placer.make(2, along(4), 0, s.room));  // there is no such microphone
  CHECK(s.unused() == 2);
}

// Helpers may leave in the middle of a table, wherever they are, and a render make one meanwhile, for the
// same microphone or another. The render's table is right and stays right when the helpers go on, theirs is
// made in the end, and no table is lost.
TEST_CASE("a render takes over from helpers that have left", "[mic_placer]") {
  const Files files{MadeFiles()};
  // How many pieces the helpers have done, from the first table's first ones into the better one that
  // follows, and whose table the render makes: 0 the microphone that they work for, 1 the other.
  struct Left {
    int done, other;
  };
  MicSetting moved = along(3), still = along(8);
  moved.even = still.even = false;
  std::vector<double> of_moved, of_still;  // the right tables; making one is most of the work here
  for (const auto [done, other] : {Left{1, 1}, Left{5, 0}, Left{40, 1}, Left{400, 0}}) {
    CAPTURE(done, other);
    Stage s(files, 2, 6);
    if (of_still.empty()) of_moved = s.right(moved, true), of_still = s.right(still, true);
    s.placer.ask(0, moved);
    for (int n = 0; n < done; ++n) REQUIRE(s.placer.work(s.room) == Work::done);
    REQUIRE(s.placer.make(other, still, 0, s.room));
    CHECK(s.has(of_still));
    s.settle();
    CHECK(s.has(of_still));
    if (other == 1) CHECK(s.has(of_moved));
    s.play(2);  // both microphones have taken their newest tables, and freed the others
    CHECK(s.unused() == 6 - 1 - other);
  }
}

TEST_CASE("the placer refuses what it cannot use", "[mic_placer]") {
  const Files files{MadeFiles()};
  Stage s(files, 2, 4);
  MicHeard h;
  const double none = std::numeric_limits<double>::quiet_NaN(), far = std::numeric_limits<double>::infinity();
  MicSetting bad[3] = {along(0), along(0), along(0)};
  bad[0].place.y = none, bad[1].aim.z = far, bad[2].pressure = none;
  for (const MicSetting& b : bad) {
    s.placer.ask(0, b);
    CHECK_FALSE(s.placer.make(0, b, 0, s.room));
  }
  s.placer.ask(2, along(0));
  s.placer.ask(-1, along(0));
  CHECK(s.placer.work(s.room) == Work::nothing);
  CHECK_FALSE(s.placer.heard(2, h));
  CHECK_FALSE(s.placer.heard(-1, h));
  CHECK(s.unused() == 4);

  MicPlacer other;
  CHECK_FALSE(other.ready());
  CHECK(other.work(s.room) == Work::nothing);
  other.ask(0, along(0));
  Stage second(files, 1, 4);
  CHECK(other.init(second.builder, s.filters, s.room) == Status::invalid_argument);  // two plans
  MicBuilder empty;
  CHECK(other.init(empty, s.filters, s.room) == Status::invalid_argument);
  for (int i = 0; i < 4; ++i) CHECK(s.filters.borrow() != MicFilters::kNone);
  CHECK(other.init(s.builder, s.filters, s.room) == Status::invalid_argument);  // no table free
  CHECK_FALSE(other.ready());
  // A placer that is made ready anew has forgotten everything.
  second.placer.ask(0, along(0));
  CHECK(second.placer.init(second.builder, second.filters, second.room) == Status::ok);
  CHECK(second.placer.work(second.room) == Work::nothing);
  second.placer.ask(0, along(0));
  CHECK(second.placer.work(second.room) == Work::done);
}

// Three helpers, a hand that sends places for two microphones faster than anybody can follow, and the audio
// thread, all at once. Each place has its number in it. What a microphone is given must be places that it was
// sent, in their order, and in the end the last one, with the table that one thread alone makes of it.
TEST_CASE("helpers, a hand and the audio thread at once", "[mic_placer][tsan]") {
  constexpr int kHelpers = 3, kMics = 2, kTables = 6;
  const Files files{MadeFiles()};
  Stage s(files, kMics, 8);
  std::atomic<bool> over{false};
  std::vector<std::thread> threads;
  std::vector<std::byte*> room;
  for (int i = 0; i < kHelpers; ++i) room.push_back(s.scratch());
  for (int i = 0; i < kHelpers; ++i)
    threads.emplace_back([&, i] {
      while (!over.load())
        if (s.placer.work(room[static_cast<std::size_t>(i)]) != Work::done) std::this_thread::yield();
    });
  threads.emplace_back([&] {
    while (!over.load()) s.play(1);
  });

  std::array<int, kMics> last{-1, -1}, got{};
  std::array<bool, kMics> best{};
  bool in_order = true;
  const auto listen = [&] {
    for (int m = 0; m < kMics; ++m) {
      const auto i = static_cast<std::size_t>(m);
      MicHeard h;
      if (!s.placer.heard(m, h)) continue;
      const int place = number_of(h.setting);
      // The same place comes twice, rough and then better.
      in_order = in_order && h.setting == along(place) && (place > last[i] || (place == last[i] && h.best));
      last[i] = place, best[i] = h.best, ++got[i];
    }
  };
  int places = 0;
  for (; got[0] < kTables || got[1] < kTables; ++places) {
    for (int m = 0; m < kMics; ++m) s.placer.ask(m, along(places));
    std::this_thread::sleep_for(std::chrono::microseconds(places % 7 == 0 ? 2000 : 50));
    listen();
  }
  while (!best[0] || !best[1] || last[0] != places - 1 || last[1] != places - 1) {
    std::this_thread::yield();
    listen();
  }
  over.store(true);
  for (std::thread& t : threads) t.join();
  CHECK(in_order);
  CHECK(places > kTables);
  CHECK(s.has(s.right(along(places - 1), true)));
  CHECK(s.placer.work(s.room) == Work::nothing);
}
