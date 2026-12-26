# libkvic [![C++ standard][c++-standard-shield]][c++-standard-link] [![License][license-shield]][license-link]
---
[![CI][ci-shield]][ci-link]

[c++-standard-shield]: https://img.shields.io/badge/c%2B%2B-23-blue.svg
[c++-standard-link]: https://en.wikipedia.org/wiki/C%2B%2B#Standardization
[ci-shield]: https://github.com/abbyssoul/libkvic/actions/workflows/ci.yml/badge.svg
[ci-link]: https://github.com/abbyssoul/libkvic/actions/workflows/ci.yml
[license-shield]: https://img.shields.io/badge/License-Apache%202.0-blue.svg
[license-link]: https://opensource.org/licenses/Apache-2.0

libkvic validates small, read-only key-value configurations in place. It uses C++23 and allocates no
heap memory. A `Config` borrows the input. Each `Entry` contains two views into those same bytes.
[libsolace](https://github.com/abbyssoul/libsolace) supplies the views and result types.
KVIC and [libclime](https://github.com/abbyssoul/libclime) share
[libtextparse](https://github.com/abbyssoul/libtextparse) for conversions. KVIC has no dependency on Clime.

## Read a setting

Save this as `example.cpp`. It prints `4` and exits successfully.

```cpp
#include <kvic/kvic.hpp>

#include <cstdlib>
#include <iostream>

int
main() {
    auto const parsed = kvic::parseConfig("; service\nthreads: 2\nthreads: 4 ; per worker\n");
    if (!parsed) {
        return EXIT_FAILURE;
    }

    auto const threads = (*parsed).getAs<Solace::uint32>("threads");
    if (!threads) {
        return EXIT_FAILURE;
    }
    std::cout << *threads << '\n';
    return EXIT_SUCCESS;
}
```

`get(key)` returns an optional text view. `getAs<T>(key)` returns a result and distinguishes
`ConfigError::NoSuchKey` from conversion failures. Numbers and booleans must consume the entire value.

## Grammar and diagnostics

- The first `:` separates a key from its value. Newlines separate records. Surrounding whitespace is
  trimmed and empty values are valid. A nonblank record without a separator fails validation.
- The first `;` anywhere in a record starts a comment, even inside a value. There is no quoting,
  escaping, nesting or expression evaluation. Use `kvic::Syntax{"=", "\n", ""}` for equals signs
  and literal semicolons. Separators may contain multiple bytes.
- By default, blank records, comments and empty keys are skipped. Keys are case-sensitive. Repeated
  keys remain visible during iteration and the last value wins on lookup.
- Use `kvic::Syntax{":", "\n", ";", kvic::Validation::Strict}` to reject empty and duplicate keys.
  Strict validation checks earlier records for duplicates and can take quadratic time. It needs no scratch space.
- `parseConfigDetailed`, `parseConfigFileDetailed` and `readConfigDetailed` return the original error in
  `cause`. For syntax errors, `position` holds the zero-based physical `recordIndex`, including blanks and
  comments, and the zero-based `byteOffset` of that record's start. I/O and size errors have no record position.

## Lookup cost and lifetimes

Validation counts records, so `size()` and `empty()` are constant time. Normal lookups scan the text.
For many lookups, declare `kvic::Entry slots[64]{};` and call `auto const index = config.index(slots);`.
After checking the result, use `(*index).get("threads")`, `has("threads")` or `getAs<T>("threads")`. Building the table traverses the config once.
Lookup probes consecutive slots on collisions. Leave spare slots for faster misses. Each distinct key
needs one slot and later occurrences update it. Insufficient space returns `ConfigError::IndexFull`.
Treat the slots as scratch space on failure and keep them unchanged while using a successful index.

A forward iterator returns an `Entry` by value (`Config` models `std::ranges::forward_range`). Advancing the iterator leaves previously returned entries intact.
The arrow proxy lasts through the expression. Keep the underlying text readable and unchanged while using any
config, iterator, index, entry or value. Copy values explicitly to keep them longer.

Custom separator bytes are also borrowed by the config and its iterators. String literals are safe.
For temporary separators, first call `syntax.copyTo(Solace::wrapMemory(storage))` with disjoint caller-owned
storage large enough for the combined separator lengths. Check the result and use the returned syntax.
Keep that storage unchanged as long as the config and iterators use it.

## Files and streams

Each input is limited to **65,535 bytes** by `Solace::StringView`. Pass a C string or counted
`Solace::MemoryView` directly to `parseConfig` to check the length before narrowing.

On POSIX, `kvic::parseConfigFile("service.cfg")` maps an immutable regular file. A counted path may omit its
terminator and must be nonempty and free of NUL bytes. Keep the returned `ConfigFile` alive. Moving it transfers
the mapping and leaves an empty source. The file descriptor overload leaves ownership of the descriptor with
the caller. A zero-length file yields an empty config.

Replace mapped files by renaming a new file over the old path. Modifying or truncating a mapped file can
invalidate views or fault the process. For mutable files, pipes or virtual files reporting size zero, supply
a buffer such as `char buffer[4096];` and call `kvic::readConfig(fd, Solace::wrapMemory(buffer))`.
This reads from the current offset to EOF. At the smaller of buffer capacity and 65,535 bytes the reader
probes for EOF. An exact fit succeeds. On overflow, `BufferTooSmall` means one extra byte was consumed and
discarded. Rewind or reopen a seekable input before retrying.

## Build and test

Use Git, CMake, Ninja, Make, a C++23 or newer compiler and Conan 2. Run `conan profile detect` once
if you have no default profile.

```sh
bash ci/export-deps.sh
./configure
make test examples
build/Release/bin/example_parser -f example.cfg this
# this: 321
conan create . --build=missing
conan inspect . --format=json
```

The dependency script pins libsolace and a libtextparse revision. For sibling working trees use
`DEPS_SOURCE=.. bash ci/export-deps.sh` after each change. Make refreshes the Conan graph before building.
`make codecheck` uses cpplint 1.6.1 and Cppcheck 2.23.0. `make doc` uses Doxygen.

The portable parser can be built with `-DKVIC_WITH_POSIX=OFF`. On Windows only the portable parser
is enabled and support is experimental. Check `KVIC_HAS_POSIX` before using the mapping and stream APIs.

## Use the installed library

In a Conan recipe require `libkvic/<version>` with the version printed by `conan inspect` above,
including any prerelease suffix. Use the CMakeDeps and CMakeToolchain generators. For a local installation
run `./configure --enable-pkgconfig --prefix="$HOME/.local"` and `make install`. Provide installed
packages for both dependencies on the CMake or pkg-config search path.

```cmake
cmake_minimum_required(VERSION 3.15)
project(config_example LANGUAGES CXX)
find_package(libkvic CONFIG REQUIRED)
add_executable(settings example.cpp)
target_link_libraries(settings PRIVATE libkvic::libkvic)
```

For pkg-config use `pkg-config --cflags --libs --static libkvic`. CI compiles this example both ways
after moving the installation directory.

See [CONTRIBUTING.md](CONTRIBUTING.md), [AUTHORS](AUTHORS) and [LICENSE](LICENSE).
