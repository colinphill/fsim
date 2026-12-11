// SPDX-License-Identifier: Apache-2.0
#include "fsim/app/application.hpp"
#include "fsim/cli/driver.hpp"
#include "fsim/support/teardown.hpp"

#if defined(FSIM_USES_MIMALLOC)
#  include <mimalloc.h>

namespace {

// Purges the pages mimalloc has freed so far, then turns purging off: the
// pages the run frees stay mapped for reuse (see settle_heap_for_run).
void settle_mimalloc_heap() noexcept
{
    mi_collect(true);
    mi_option_set(mi_option_purge_delay, -1);
}

// Gives the pages freed so far back to the system now, whatever the delay
// (support::release_freed_heap).
void release_mimalloc_freed() noexcept
{
    mi_collect(true);
}

// Startup gives the pages its stages free back where they end
// (support::release_freed_heap): mimalloc's own purge delay (1 s, times its
// arena multiplier) is longer than a whole warm startup, so those pages
// stayed resident to the startup's peak (REPLAN C2).
void install_mimalloc_settings() noexcept
{
    fsim::support::set_heap_settle(&settle_mimalloc_heap);
    fsim::support::set_heap_release(&release_mimalloc_freed);
}

}  // namespace
#endif

#if defined(_WIN32)
#  if !defined(NOMINMAX)
#    define NOMINMAX
#  endif
#  include <windows.h>

#  include <string>
#  include <vector>

namespace {

[[nodiscard]] bool append_utf8_argument(
    const wchar_t* value,
    std::vector<std::string>& storage) {
  if (value == nullptr) {
    return false;
  }
  const auto required = WideCharToMultiByte(
      CP_UTF8, WC_ERR_INVALID_CHARS, value, -1,
      nullptr, 0, nullptr, nullptr);
  if (required <= 0) {
    return false;
  }
  std::string encoded(static_cast<std::size_t>(required), '\0');
  if (WideCharToMultiByte(
          CP_UTF8, WC_ERR_INVALID_CHARS, value, -1,
          encoded.data(), required, nullptr, nullptr)
      != required) {
    return false;
  }
  encoded.pop_back();
  storage.push_back(std::move(encoded));
  return true;
}

}  // namespace

int wmain(const int argc, wchar_t** wide_argv) {
#  if defined(FSIM_USES_MIMALLOC)
  // mimalloc's redirection module must initialize before the C runtime, so
  // mimalloc.dll has to head the import table: a call from this first object
  // file makes the linker import it before every other DLL.
  (void)mi_version();
#  endif
  try {
    std::vector<std::string> storage;
    storage.reserve(static_cast<std::size_t>(argc));
    for (int index = 0; index < argc; ++index) {
      if (!append_utf8_argument(wide_argv[index], storage)) {
        return 2;
      }
    }
    std::vector<const char*> argv;
    argv.reserve(storage.size());
    for (const auto& argument : storage) {
      argv.push_back(argument.c_str());
    }
    fsim::support::enable_exit_without_teardown();
#  if defined(FSIM_USES_MIMALLOC)
    install_mimalloc_settings();
#  endif
    return fsim::cli::run(
        argc, argv.data(), fsim::app::make_stdio_cli_services());
  } catch (...) {
    return 3;
  }
}
#else
int main(const int argc, char** argv) {
  fsim::support::enable_exit_without_teardown();
#  if defined(FSIM_USES_MIMALLOC)
  install_mimalloc_settings();
#  endif
  return fsim::cli::run(argc, argv, fsim::app::make_stdio_cli_services());
}
#endif
