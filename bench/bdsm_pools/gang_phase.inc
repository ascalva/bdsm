    // -- Added by bench/bdsm_pools (its CMakeLists.txt), for its static gang: not the engine's -----------------
    // The participant's preferred units, each once a phase, without a claim and without a look at the others'.
    // The driver counts the units as ever, so a phase ends when everyone has run theirs; and never, if a worker
    // is not in the block (bdsm_pools_claims.cpp waits for all of them before the first job).
    if constexpr (requires { wait_.first_look(r); }) {
      if (!wait_.first_look(r)) return false;
      const MapView own = plan_.map(tb, cap_);
      const auto me = static_cast<std::size_t>(p_);
      const std::uint32_t last = own.starts[me + 1].load(std::memory_order_relaxed);
      for (std::uint32_t i = own.starts[me].load(std::memory_order_relaxed); i < last; ++i) {
        enter_fp();
        run_unit(c, ph, own.order[i].load(std::memory_order_relaxed), sample, r);
      }
      return true;
    }
