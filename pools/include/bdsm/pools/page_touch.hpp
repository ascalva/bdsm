#pragma once
// -- Pools / Page touch: a binary's code and constants, read once before the first block needs them ---------
// OBJECT:    each_constant_range, which finds the code and the constant data of the binary (the plug-in, or
//            the program) that holds a given address; touch_image_pages, which reads one byte of every page
//            of them; touch_range, the reading; TouchedPages, what was read.
// INVARIANT: it reads only, and only pages the binary's own segments cover; it changes no page and maps
//            none for writing.
// ENFORCED:  test: test_worker_pool.cpp's "page touch" cases (a range that begins inside a page; the pages of
//            the test binary, by their number and size; nothing for an address outside every image).
// SEE:       ADR-0003 5.8 (no page fault in a block, from the first one on); docs/PROGRESS.md, open question
//            30, its Q7 (the decision to read them at prepare); thread_class.hpp's touch_stack (the same for
//            a worker's stack); page_rounds.hpp (who reads them again while a host plays live);
//            worker_pool.hpp (the caller of both).
//
// Why. The system loads a binary's pages when they are first used. A plug-in's audio code is first used in
// its first block, on the audio thread, and each page of it that is not in memory yet costs that block a
// fault: microseconds if the file is cached, milliseconds if it must be read. So the front end reads one byte
// of each page at prepare, off the audio thread, and the first block finds them mapped.
//
// Which pages. The segments the loader maps for reading and never for writing:
//
//   macOS   __TEXT (the code and its constants) and __DATA_CONST (constants with addresses in them, which
//           the loader fixes and then protects), from the image's own Mach-O header
//   Linux   every loaded segment without the write flag, from the program headers dl_iterate_phdr gives
//
// The rest is left alone: writable data belongs to who writes it, and the symbol tables (__LINKEDIT) are the
// loader's.
//
// Not here: the memory the engine renders in (its arenas are touched as they are made, and page_rounds.hpp
// comes by); the stacks.

#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <unistd.h>

#if defined(__APPLE__)
#include <cstring>
#include <dlfcn.h>
#include <mach-o/loader.h>
#elif defined(__linux__)
#include <link.h>
#endif

namespace bdsm::pools {

/// The size of the system's pages [bytes]: 16 KB on Apple silicon, 4 KB on most others.
[[nodiscard]] inline std::size_t page_size_bytes() noexcept {
  const long bytes = sysconf(_SC_PAGESIZE);
  return bytes > 0 ? static_cast<std::size_t>(bytes) : 4096;
}

/// What touch_range has read.
struct TouchedPages {
  std::size_t pages = 0;  ///< pages read, one byte each
  std::size_t bytes = 0;  ///< the ranges' sizes, added up
};

/// Reads one byte of each page that [begin, begin + size) reaches into, and adds them to `t`: the first byte,
/// then the start of every later page, since a segment may begin in the middle of one (Linux). The read is
/// volatile, so the compiler may not leave it out. Two sanitizers are off in here. AddressSanitizer: a page
/// may well begin in the padding it puts between a binary's constants, which nobody else may read.
/// ThreadSanitizer: somebody may be writing that byte, and what is read of it is thrown away.
[[gnu::no_sanitize_address, gnu::no_sanitize_thread]] inline void touch_range(const std::uint8_t* begin,
                                                                              std::size_t size,
                                                                              std::size_t page,
                                                                              TouchedPages& t) noexcept {
  const std::size_t into = reinterpret_cast<std::uintptr_t>(begin) % page;  // where in its page it begins
  for (std::size_t at = 0; at < size; at += page - (into + at) % page) {
    (void)*static_cast<const volatile std::uint8_t*>(begin + at);
    ++t.pages;
  }
  t.bytes += size;
}

/// Calls `take(begin, bytes)` for each stretch of code or of constants of the binary that holds `address`,
/// such as a function of its own (the overview); never, if no loaded binary holds it. Off the audio thread:
/// it asks the loader, which takes a lock.
template <class Take>
void each_constant_range(const void* address, Take&& take) noexcept {
#if defined(__APPLE__)
  Dl_info info{};
  if (dladdr(address, &info) == 0 || info.dli_fbase == nullptr) return;
  const auto* const header = static_cast<const mach_header_64*>(info.dli_fbase);
  if (header->magic != MH_MAGIC_64) return;
  const auto* const base = static_cast<const std::uint8_t*>(info.dli_fbase);
  // The load commands follow the header. __TEXT starts at the header itself, so its address in the file
  // gives the distance every segment was moved by when it was loaded.
  const std::uint8_t* const commands = base + sizeof(mach_header_64);
  const auto each_segment = [&](auto&& f) {
    const std::uint8_t* at = commands;
    for (std::uint32_t i = 0; i < header->ncmds; ++i) {
      load_command command{};
      std::memcpy(&command, at, sizeof(command));
      if (command.cmd == LC_SEGMENT_64) {
        segment_command_64 segment{};
        std::memcpy(&segment, at, sizeof(segment));
        f(segment);
      }
      at += command.cmdsize;
    }
  };
  std::uint64_t text = 0;
  bool found = false;
  each_segment([&](const segment_command_64& s) {
    if (std::strncmp(s.segname, SEG_TEXT, sizeof(s.segname)) == 0) {
      text = s.vmaddr;
      found = true;
    }
  });
  if (!found) return;
  each_segment([&](const segment_command_64& s) {
    const bool constant = std::strncmp(s.segname, SEG_TEXT, sizeof(s.segname)) == 0 ||
                          std::strncmp(s.segname, "__DATA_CONST", sizeof(s.segname)) == 0;
    if (constant) take(base + (s.vmaddr - text), static_cast<std::size_t>(s.vmsize));
  });
#elif defined(__linux__)
  struct Search {
    std::uintptr_t address;
    std::remove_reference_t<Take>* take;
  } search{reinterpret_cast<std::uintptr_t>(address), &take};
  dl_iterate_phdr(
      [](dl_phdr_info* image, std::size_t /*size*/, void* context) -> int {
        auto& s = *static_cast<Search*>(context);
        bool holds = false;
        for (int i = 0; i < image->dlpi_phnum; ++i) {
          const auto& p = image->dlpi_phdr[i];
          const std::uintptr_t begin = image->dlpi_addr + p.p_vaddr;
          if (p.p_type == PT_LOAD && s.address >= begin && s.address < begin + p.p_memsz) holds = true;
        }
        if (!holds) return 0;
        for (int i = 0; i < image->dlpi_phnum; ++i) {
          const auto& p = image->dlpi_phdr[i];
          if (p.p_type != PT_LOAD || (p.p_flags & PF_R) == 0 || (p.p_flags & PF_W) != 0) continue;
          (*s.take)(reinterpret_cast<const std::uint8_t*>(image->dlpi_addr + p.p_vaddr),
                    static_cast<std::size_t>(p.p_filesz));
        }
        return 1;  // found: stop
      },
      &search);
#else
  (void)address;
  (void)take;
#endif
}

/// Reads one byte of every page of the code and the constants of the binary that holds `address`. Zero pages
/// if no loaded binary holds it. Off the audio thread: it faults the pages in, and asks the loader.
[[nodiscard]] inline TouchedPages touch_image_pages(const void* address) noexcept {
  TouchedPages t;
  each_constant_range(address, [&t, page = page_size_bytes()](const std::uint8_t* begin, std::size_t bytes) {
    touch_range(begin, bytes, page, t);
  });
  return t;
}

}  // namespace bdsm::pools
