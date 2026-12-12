Fuzz testing
============

This directory contains the tests and infrastructure for _fuzz testing:_ small
test programs that will loop countless times over randomised inputs.

A service like OSS-Fuzz will take each of these and run it again and again,
feeding it all kinds of random data.


What this tests
---------------

Functionality is not what's being tested here.  The only thing these tests
look for is libpqxx "going off the rails:" a crash, or an improper exception.
The operations they run are meant to fail; the question is whether libpqxx
handles those failures robustly and gracefully.

Sometimes the operations under test may succeed through sheer coincidence:
like a thousand monkeys on typewriters, random data will sometimes look just
right.  It's up to the unit tests to go over which inputs are sensible and
which are not.


Building
--------

These fuzz tests are set up to build only with CMake, and only on GNU/Linux
systems.

Configure the build with something like this, using clang's libFuzzer;
substitute your own `MY_BUILD_DIR` and `MY_LIBPQXX_SOURCE`.

```shell
cd -- "$MY_BUILD_DIR"
CC=clang CXX=clang++ \
    cmake "$MY_LIBPQXX_SOURCE" \
    -DBUILD_FUZZERS=ON -DBUILD_SHARED_LIBS=OFF \
    -DCMAKE_CXX_FLAGS="-fsanitize=fuzzer-no-link,address,undefined -g"
```

(To skip building the other tests and the examples, you can also add
`-DBUILD_TEST=OFF` and `-DBUILD_EXAMPLES=OFF` to taste.)

When using with OSS-Fuzz, let it set `LIB_FUZZING_ENGINE` to replace the
`-fsanitize=fuzzer` argument that the build otherwise passes to the compiler.
It will also choose the compiler, compile flags, etc.


Running
-------

Run a fuzz test like so (from the build directory):

```shell
./fuzz/fuzz_connection -dict=fuzz/fuzz_connection.dict
```

If the target has no accompanying `.dict` file, leave out the `-dict` option.
