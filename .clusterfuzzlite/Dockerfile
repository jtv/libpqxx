FROM gcr.io/oss-fuzz-base/base-builder:v1@sha256:1adb339640ec21628528c1c83cb714059762cc8e678415aa6b0e8f2129b66501

COPY . $SRC/libpqxx
WORKDIR $SRC/libpqxx
COPY .clusterfuzzlite/build.sh $SRC/

# Only what's needed to build libpq from source.  No readline/zlib/ssl/icu:
# the fuzz targets never talk to a server, and every extra library would have
# to be built with sanitizers too.
RUN apt-get update && \
    apt-get install -y \
        bison flex pkg-config ninja-build

RUN git clone --depth 1 --branch REL_18_STABLE \
        https://github.com/postgres/postgres $SRC/postgres

# In OSS-Fuzz we'd need to check out the repo like so.
# RUN git clone --depth 1 https://github.com/jtv/libpqxx $SRC/libpqxx
