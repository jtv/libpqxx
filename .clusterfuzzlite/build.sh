#!/bin/bash -eu
#
# OSS-Fuzz build script for libpqxx.
#
# The caller sets these variables, which we should use and not override:
# * $CC
# * $CFLAGS
# * $CXX
# * $CXXFLAGS
# * $WORK (a working directory)
# * $LIB_FUZZING_ENGINE (a link option)
#
# The fuzz runner image does not have libpq installed, so we can't link to a
# system libpq.so.  Instead, build libpq from source as a static library, with
# the same sanitizer flags as everything else.

PG_PREFIX="$WORK/pg-install"

# How many parallel jobs to run.  It's tempting to say "$(nproc)" but let's
# not be greedy.
JOBS=4


# Build libpq.
#
# Add $CFLAGS into $LDFLAGS to ensure that any sanitizer libraries also get
# linked in.  This seemes to be a problem.
cd "$SRC/postgres"
./configure \
    LDFLAGS="$CFLAGS ${LDFLAGS:-}" \
    --prefix="$PG_PREFIX" \
    --without-readline --without-zlib --without-icu \
    --without-openssl --without-gssapi --without-ldap
make -C src/include -j"$JOBS" install
make -C src/common -j"$JOBS" install
make -C src/port -j"$JOBS" install
make -C src/interfaces/libpq -j"$JOBS" install

# Force static linking.  The postgres build has no --disable-shared.
rm -f "$PG_PREFIX"/lib/libpq.so*


# Build libpqxx fuzz targets.

# CMake reads $LIB_FUZZING_ENGINE itself (see fuzz/CMakeLists.txt).
# The link command for libpq.a needs libpgcommon/libpgport after it.
# CMAKE_CXX_STANDARD_LIBRARIES needs to go at the very end.
mkdir -p "$WORK/build"
cd "$WORK/build"
cmake "$SRC/libpqxx" \
    -G Ninja \
    -DCMAKE_BUILD_TYPE=None \
    -DBUILD_FUZZERS=ON \
    -DBUILD_SHARED_LIBS=OFF \
    -DBUILD_TEST=OFF \
    -DBUILD_EXAMPLES=OFF \
    -DBUILD_DOC=OFF \
    -DPostgreSQL_ROOT="$PG_PREFIX" \
    -DCMAKE_PREFIX_PATH="$PG_PREFIX" \
    -DCMAKE_CXX_STANDARD_LIBRARIES="\
        -L$PG_PREFIX/lib -lpgcommon_shlib -lpgport_shlib -lpthread"

ninja -j"$JOBS"

for target in fuzz/fuzz_*; do
    [ -f "$target" ] && [ -x "$target" ] || continue
    name=$(basename "$target")
    cp "$target" "$OUT/"
    if [ -f "$SRC/libpqxx/fuzz/$name.dict" ]; then
        cp "$SRC/libpqxx/fuzz/$name.dict" "$OUT/"
    fi
done
