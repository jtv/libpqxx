FROM ubuntu:26.04@sha256:a8417def3fc37c2d8cf513fe69ef871d415a45a27847779fae461c5047710edd
WORKDIR /src
COPY . .
RUN ./tools/install-deps.sh ubuntu g++ >env.txt

CMD \
    mkdir /build && cd /build && . /src/env.txt && \
    /src/tools/run-test-postgres.sh ubuntu postgres && \
    /src/configure CXXFLAGS='-O0 -std=c++26' && make -j4 check
