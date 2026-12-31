#pragma once
// -- Tests / DenseBoard: a board of few modes that closes the loop of a block by plain sums -----------------
// OBJECT:    a soundboard with a row for every string's end, in the words of the loop's contract
//            (junctions/loop_contract.hpp): the engine's own bank of modes, and a block solved in it sample
//            by sample under what the strings say. For tests of whatever plays on a board in blocks.
// INVARIANT: its moves and forces are those of the engine's step, to rounding, as long as what the strings
//            say is true: nothing is cut off, no mode, no pattern, no digit. So a piano in blocks on this
//            board can be held against the same piano stepped by the engine, down to rounding.
// ENFORCED:  test: test_loop_contract.cpp (the two laws of the contract, with the board's answers measured
//            one by one; asking; the local answers).
// SEE:       junctions/loop_contract.hpp (the letters and the order of the calls); junctions/cluster.hpp,
//            "The host elimination" (the same solution, one sample at a time).
//
// The board that is played (block_board.hpp) finds its answers in tables that leave a little out, some -50 dB
// for the whole. Whoever plays on it could hide a mistake of that size. This one has no tables. For a block
// it takes the bank through 32 samples as the engine does, and in each it solves
//
//   d = a + Y0 e,   e = -(z(0) d + R),   R = r(m) + dr(m) + sum_{l = 1..m} z(l) d(m - l)
//
// for all rows at once: (1 + Y0 z(0)) d = a - Y0 R. Here a is by how much the rows' speeds change in this
// sample if nothing pulls any more, after all forces of the samples before; the contract's a, of a block in
// which nothing pulls but the references, is had from a run of its own. This board could do without
// references. It has them, the means that the played board takes, so that whoever reads a and forgets what it
// takes for granted is found out here.
//
// That costs rows^2 a sample, so it is for some dozen rows and modes. Every closing of a block starts from
// the state that the block began with, so the loop can be closed as often as one likes; the last closing's
// end is where the next block begins.

#include <array>
#include <cstddef>
#include <vector>

#include "bdsm/junctions/loop_contract.hpp"
#include "bdsm/la/dense.hpp"
#include "bdsm/resonators/modal_bank.hpp"

namespace bdsmtest {

/// The overview at the top of this file. Plan time, tests only: it allocates.
class DenseBoard {
 public:
  /// Its lists: each has one unit.
  enum class Step : int {
    far,      ///< the block is over: the next one's a
    closing,  ///< d and e of all rows
    nothing   ///< for the first part of a closing in two parts
  };
  static constexpr std::array kFar{Step::far};
  static constexpr std::array kClosing{Step::closing};
  static constexpr std::array kBegin{Step::nothing};
  static constexpr std::array kPeek{Step::closing};
  static constexpr std::array kAgain{Step::closing};
  static constexpr std::array kFinish{Step::closing};
  static constexpr Step kLong = Step::far;

  /// `host` is a prepared bank whose port r is row r, without one-port elements and never asleep; it stays
  /// the caller's and must outlive the board. The first block begins with the state that it has now, so
  /// kFar has to run once before it, as after clear().
  DenseBoard(bdsm::ModalBank<double>& host, bdsm::LoopRows rows)
      : host_(host), rows_(rows), n_(rows.count()), r_(static_cast<std::size_t>(n_)) {
    for (auto* x : {&a_, &d_, &e_, &more_}) x->assign(rows_.numbers(), 0.0);
    for (auto* x : {&force_, &pull_, &next_, &steady_, &swinging_}) x->assign(r_, 0.0);
    place_.resize(static_cast<std::size_t>(host.modes()));
    speed_.resize(place_.size());
    for (Loop& loop : loop_) loop.z.assign(rows_.numbers(), 0.0);
    keep();
  }

  // -- Plan time ------------------------------------------------------------------------------------

  /// The rows it has.
  [[nodiscard]] bdsm::LoopRows rows() const noexcept { return rows_; }
  /// The loop `which` for strings that answer by z [row][32].
  bdsm::Status close_loop(bdsm::LoopDampers which, const double* z) {
    Loop& loop = loop_[index(which)];
    loop.z.assign(z, z + rows_.numbers());
    loop.lu.assign(r_ * r_, 0.0);
    loop.pivot.assign(r_, 0);
    for (int i = 0; i < n_; ++i)
      for (int j = 0; j < n_; ++j)
        loop.lu[static_cast<std::size_t>(i) * r_ + static_cast<std::size_t>(j)] =
            (i == j ? 1.0 : 0.0) + host_.Y0(i, j) * z[at(j, 0)];
    return bdsm::la::lu_factor(loop.lu.data(), n_, loop.pivot.data()) ? bdsm::Status::ok
                                                                      : bdsm::Status::invalid_argument;
  }
  /// out[i][j][l]: d at rows[i], l samples after rows[j] pulled one newton for one sample, loop `which`
  /// closed. Between two blocks: it runs the bank and puts it back.
  void local(bdsm::LoopDampers which, const int* rows, int n, double* out) const {
    std::vector<double> pull(rows_.numbers()), nothing(rows_.numbers()), d(rows_.numbers()), e(d);
    for (int j = 0; j < n; ++j) {
      host_.set_states([](int) { return 0.0; }, [](int) { return 0.0; });
      pull[at(rows[j], 0)] = 1.0;
      solve(loop_[index(which)], pull.data(), nothing.data(), d.data(), e.data());
      pull[at(rows[j], 0)] = 0.0;
      for (int i = 0; i < n; ++i)
        for (int l = 0; l < bdsm::kLoopBlock; ++l)
          out[static_cast<std::size_t>((i * n + j) * bdsm::kLoopBlock + l)] = d[at(rows[i], l)];
    }
    put_back();
  }

  // -- A block, as the contract has it --------------------------------------------------------------

  /// The loop that is closed from now on.
  void use(bdsm::LoopDampers which) noexcept { use_ = which; }
  /// r of all rows, [row][32], the caller's.
  void set_pulls(const double* r) noexcept { pulls_ = r; }
  /// It always finds the moves of all rows.
  void ask(const int* /*rows*/, int /*n*/) noexcept {}
  /// These rows pull more[i][32] beyond all that was said before.
  void more_pull(const int* rows, int n, const double* more) noexcept {
    for (int i = 0; i < n; ++i)
      for (int m = 0; m < bdsm::kLoopBlock; ++m) more_[at(rows[i], m)] += more[i * bdsm::kLoopBlock + m];
  }
  /// One, whatever the step.
  [[nodiscard]] int units(Step /*step*/) const noexcept { return 1; }
  /// The step, all of it.
  void run(Step step, int /*unit*/) noexcept {
    if (step == Step::closing) {
      put_back();
      solve(loop_[index(use_)], pulls_, more_.data(), d_.data(), e_.data());
    } else if (step == Step::far) {
      keep();
      for (double& x : more_) x = 0.0;
      // The references: what the rows were pulled with in the block that is over, in the mean of its even
      // samples and of its odd ones.
      for (int i = 0; i < n_; ++i) {
        double even = 0.0, odd = 0.0;
        for (int m = 0; m < bdsm::kLoopBlock; m += 2) even += e_[at(i, m)], odd += e_[at(i, m + 1)];
        steady_[static_cast<std::size_t>(i)] = (even + odd) / bdsm::kLoopBlock;
        swinging_[static_cast<std::size_t>(i)] = (even - odd) / bdsm::kLoopBlock;
      }
      // The rows by themselves: a block under these alone.
      for (int m = 0; m < bdsm::kLoopBlock; ++m) {
        for (std::size_t i = 0; i < r_; ++i)
          force_[i] = steady_[i] + (m % 2 == 0 ? swinging_[i] : -swinging_[i]);
        host_.free_pass(nullptr);
        host_.apply(force_.data());
        for (int i = 0; i < n_; ++i) a_[at(i, m)] = host_.flow_end(i) - host_.flow_now(i);
      }
      put_back();
    }
  }
  /// a, [row][32].
  [[nodiscard]] const double* free_moves() const noexcept { return a_.data(); }
  /// s: its steady part [row],
  [[nodiscard]] const double* steady() const noexcept { return steady_.data(); }
  /// and the one that swings from sample to sample.
  [[nodiscard]] const double* swinging() const noexcept { return swinging_.data(); }
  /// d, [row][32].
  [[nodiscard]] const double* moves() const noexcept { return d_.data(); }
  /// e, [row][32].
  [[nodiscard]] const double* forces() const noexcept { return e_.data(); }

  // -- Between two blocks ---------------------------------------------------------------------------

  /// What its modes hold [J].
  [[nodiscard]] double energy() const { return host_.energy(); }
  /// At rest.
  void clear() noexcept {
    host_.clear();
    for (double& x : e_) x = 0.0;
    keep();
  }

 private:
  /// One of the two loops: the strings' answers, and 1 + Y0 z(0) taken apart (la/dense.hpp).
  struct Loop {
    std::vector<double> z, lu;
    std::vector<int> pivot;
  };

  static std::size_t index(bdsm::LoopDampers which) noexcept { return static_cast<std::size_t>(which); }
  static std::size_t at(int row, int m) noexcept {
    return static_cast<std::size_t>(row) * static_cast<std::size_t>(bdsm::kLoopBlock) +
           static_cast<std::size_t>(m);
  }

  /// The bank's state is the one that the block begins with.
  void keep() noexcept {
    for (int n = 0; n < host_.modes(); ++n) {
      place_[static_cast<std::size_t>(n)] = host_.position(n);
      speed_[static_cast<std::size_t>(n)] = host_.velocity(n);
    }
  }
  /// And back to it.
  void put_back() const noexcept {
    host_.set_states([&](int n) { return place_[static_cast<std::size_t>(n)]; },
                     [&](int n) { return speed_[static_cast<std::size_t>(n)]; });
  }
  /// 32 samples of the bank under strings that pull r + more + z * d (the overview): d and e, [row][32].
  void solve(const Loop& loop, const double* r, const double* more, double* d, double* e) const noexcept {
    for (int m = 0; m < bdsm::kLoopBlock; ++m) {
      // 1. R, what the strings pull whatever the rows do in this sample.
      for (int i = 0; i < n_; ++i) {
        double sum = r[at(i, m)] + more[at(i, m)];
        for (int l = 1; l <= m; ++l) sum += loop.z[at(i, l)] * d[at(i, m - l)];
        pull_[static_cast<std::size_t>(i)] = sum;
      }
      // 2. The rows' moves.
      host_.free_pass(nullptr);
      for (int i = 0; i < n_; ++i) {
        double sum = host_.flow_free(i) - host_.flow_now(i);
        for (int j = 0; j < n_; ++j) sum -= host_.Y0(i, j) * pull_[static_cast<std::size_t>(j)];
        next_[static_cast<std::size_t>(i)] = sum;
      }
      bdsm::la::lu_solve(loop.lu.data(), loop.pivot.data(), n_, next_.data());
      // 3. The forces, and the bank under them. Its own differences of speed are what the strings are told.
      for (int i = 0; i < n_; ++i)
        force_[static_cast<std::size_t>(i)] =
            -(loop.z[at(i, 0)] * next_[static_cast<std::size_t>(i)] + pull_[static_cast<std::size_t>(i)]);
      host_.apply(force_.data());
      for (int i = 0; i < n_; ++i) {
        d[at(i, m)] = host_.flow_end(i) - host_.flow_now(i);
        e[at(i, m)] = force_[static_cast<std::size_t>(i)];
      }
    }
  }

  bdsm::ModalBank<double>& host_;                    ///< the modes
  bdsm::LoopRows rows_;                              ///< the rows,
  int n_ = 0;                                        ///< and how many they are,
  std::size_t r_ = 0;                                ///< twice
  std::array<Loop, bdsm::kLoopKinds> loop_;          ///< the two loops
  bdsm::LoopDampers use_ = bdsm::LoopDampers::down;  ///< the one in use
  const double* pulls_ = nullptr;                    ///< r
  std::vector<double> a_, d_, e_, more_;             ///< [row][32]: the letters, and dr
  std::vector<double> steady_, swinging_;            ///< [row]: s
  std::vector<double> place_, speed_;                ///< [mode]: the state that the block began with
  mutable std::vector<double> force_, pull_, next_;  ///< [row]: of one sample
};

static_assert(bdsm::BoardInLoop<DenseBoard>);

}  // namespace bdsmtest
