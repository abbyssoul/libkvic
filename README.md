# libkvic [![C++ standard][c++-standard-shield]][c++-standard-link] [![License][license-shield]][license-link]
---
[![CI][ci-shield]][ci-link]

[c++-standard-shield]: https://img.shields.io/badge/c%2B%2B-17/20/23-blue.svg
[c++-standard-link]: https://en.wikipedia.org/wiki/C%2B%2B#Standardization
[ci-shield]: https://github.com/abbyssoul/libkvic/actions/workflows/ci.yml/badge.svg
[ci-link]: https://github.com/abbyssoul/libkvic/actions/workflows/ci.yml
[license-shield]: https://img.shields.io/badge/License-Apache%202.0-blue.svg
[license-link]: https://opensource.org/licenses/Apache-2.0

A key-value config parser for modern C++ that never allocates memory.

libkvic extends [libclime](https://github.com/abbyssoul/libclime)'s non-allocating parsing to configuration
files. A config is a sequence of records, one `key: value` pair each, in the spirit of RFC 822 headers or Linux's
`/proc/cpuinfo`:

```
; A comment runs to the end of its record.
name: kvic
threads: 4  ; and may follow a value
```

- **Parsed in place.** `parseConfig()` validates a text and returns a `Config`: a trivially copyable view of it.
  Keys and values are `StringView`s into that text, so nothing is copied. A caller who needs a value to outlive
  the text makes an owned copy of it explicitly.
- **No index.** Lookups scan the text, so they cost time proportional to its size and no memory. When a key
  repeats, the last record wins. A `Config` is also a range of `Entry{key, value}` records, in order.
- **Typed values.** `getAs<T>(key)` converts a value with [libtextparse](https://github.com/abbyssoul/libtextparse):
  numbers, booleans (`true/false/yes/no/on/off/1/0`), and the whole value must match.
- **Files and streams.** `parseConfigFile()` maps a regular file into memory; the returned `ConfigFile` owns
  the mapping. A stream, such as a pipe, is read with `readConfig()` into a buffer the caller provides.
- **Custom syntax.** `Syntax` sets the key-value, record and comment separators, for example `=`, `\n` and `#`.
- **Errors are values.** A record without a key-value separator, a missing key or a value of the wrong type is
  reported as an `Error`.

# Usage

```cpp
#include <kvic/kvic.hpp>

auto maybeConfig = kvic::parseConfigFile(StringView{"service.cfg"});
if (!maybeConfig) {
	std::cerr << maybeConfig.getError() << '\n';
	return EXIT_FAILURE;
}

auto const& config = *maybeConfig;
auto const name = config.get("name");                        // Optional<StringView>, a view into the file
auto const threads = config.getAs<Solace::uint32>("threads");  // Result<uint32, Error>

for (auto const& entry : config) {
	std::cout << entry.key << " = " << entry.value << '\n';
}
```

To read a stream without allocating, provide the buffer:

```cpp
char buffer[16 * 1024];
auto maybeConfig = kvic::readConfig(STDIN_FILENO, Solace::wrapMemory(buffer));
```

See [examples](examples/) for a program that prints keys of a config file.


## Consuming library with conan
The library is built with [Conan 2](https://conan.io/). It is not on ConanCenter yet: export the recipe
with `conan export .` (after `bash ci/export-deps.sh` for its dependencies), then require it in your `conanfile.txt`:

```
[requires]
libkvic/0.1.0

[generators]
CMakeDeps
CMakeToolchain
```

and link the imported target in CMake:
```cmake
find_package(libkvic CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE libkvic::libkvic)
```

# Building
Project build is managed by CMake with some make-files only to automate basic operations and drive CMake.

# External dependencies
Project dependencies are managed via [Conan](https://conan.io/) package manager.

The library depends on [libsolace](https://github.com/abbyssoul/libsolace) for low level data manipulation primitives.


### Build dependancies
- GTest - for unit test.

### Tool dependencies
In order to build this project following tools must be present in the system:
* `git` (to check out project and it’s external modules, see dependencies section)
* `cmake` (version 3.15 and above)
* `conan` - [Conan](https://conan.io/) package and dependency management.
* `doxygen` (for documentation)
* `cppcheck` (static code analysis, latest version from git is used as part of the 'codecheck' step)
* `cpplint` (for static code analysis in addition to cppcheck)
* `valgrind` (for runtime code quality verification)

The code builds as C++17 through C++23. [CI](.github/workflows/ci.yml) builds and tests it on Linux (x86_64 and
arm64, GCC and Clang), macOS (arm64 and x86_64) and Windows (MSVC, experimental), like libsolace.
To install build tools on Debian based Linux distribution:
```shell
sudo apt-get update -qq
sudo apt-get install git doxygen python-pip valgrind ggcov
sudo pip install cpplint
```

The library has one external dependency: [libsolace](https://github.com/abbyssoul/libsolace)  which is managed via conan.
Please make sure [conan is installed](https://docs.conan.io/2/installation.html) on your system if you want to build this project.

The build uses [Conan 2](https://docs.conan.io/2/installation.html). libsolace are not on ConanCenter in their
current form, so export their recipes into the Conan cache once before the first build:
```shell
bash ci/export-deps.sh                 # clones the dependencies into build/deps
DEPS_SOURCE=.. bash ci/export-deps.sh  # or uses sibling checkouts
```
To build and test the Conan package itself: `conan create . --build=missing`.

## Building the library
```shell
# In the project check-out directory:
# To build debug version with sanitizer enabled (recommended for development)
./configure --enable-debug --enable-sanitizer

# To build the library it self
make

# To build and run unit tests:
make test

# To run valgrind on test suit:
# Note: `valgrind` doesn’t work with ./configure --enable-sanitize option
make verify

# To build API documentation using doxygen:
make doc
```

To install locally for testing:
```shell
make --prefix=/user/home/<username>/test/lib install
```
To install system wide (as root):
```shell
make install
```
To run code quality check before submission of a patch:
```shell
# Verify code quality before submission
make codecheck
```

## Building examples
Library also has some basic usage examples that can be found in 'examples' subdirectory.

To build all examples run from the based directory:
```shell
# Verify code quality before submission
make examples
```


## Contributing changes
This framework is work in progress and contributions are very welcomed.
Please see  [`CONTRIBUTING.md`](CONTRIBUTING.md) for details on how to contribute to this project.

Note that in order to maintain code quality a set of static code analysis tools is used as part of the build process.
Thus all contributions must be verified by this suite of tools before PR can be accepted.


## Licensing
The library available under Apache License 2.0
Please see [`LICENSE`](LICENSE) for details.

## Authors
Please see [`AUTHORS`](AUTHORS) file for the list of contributors.
