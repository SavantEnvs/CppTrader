# syntax=docker/dockerfile:1.7
#
# CppTrader commit image. Build from the repo root:
#   DOCKER_BUILDKIT=1 docker build -f mayhem/Dockerfile --build-arg COMMIT=$(git rev-parse HEAD) -t cpptrader .
FROM ghcr.io/savantenvs/base:20261023

ARG COMMIT
ARG REPO_URL
ARG SOURCE_DATE_EPOCH
ARG SANITIZER_FLAGS
ARG COVERAGE_FLAGS=
ARG MAYHEM_JOBS=

# Upstream fetches its modules (CppCommon, Catch2, ...) with the `gil` tool at unpinned branch
# heads into the gitignored modules/ dir. Those are cached here instead, pinned by commit/tag +
# sha256, built uninstrumented with -gdwarf-3 into static libraries (SPEC §6.2 item 19):
#   fmt (header-only, used by CppCommon), CppCommon (headers + libcppcommon.a), Catch2 (amalgamated).
# CppCommon is built from all of its sources; system/uuid.cpp needs libuuid (uuid-dev from apt).
USER root
ARG CPPCOMMON_REV=b6b9927fc4cb3a7bcba499d7306961e720bdf59f
ARG CPPCOMMON_SHA256=aafa277f4b00bcda09e6c1135acf269a5c1b9c77f7b30abe3ded6a00971c5208
ARG FMT_VER=12.1.0
ARG FMT_SHA256=ea7de4299689e12b6dddd392f9896f08fb0777ac7168897a244a6d6085043fea
ARG CATCH2_VER=3.16.1
ARG CATCH2_SHA256=d16bd1b8b2364918bd472cb216394acb93bde6784890df0d91bccfb3f28d777d
RUN set -eu; \
    { [ -n "${SOURCE_DATE_EPOCH:-}" ] && repro-sources-list.sh || true; }; \
    apt-get update && apt-get install -yq --no-install-recommends uuid-dev && rm -rf /var/lib/apt/lists/*; \
    fmt=/opt/toolchains/deps/fmt-${FMT_VER}; \
    cc=/opt/toolchains/deps/cppcommon-${CPPCOMMON_REV}; \
    c2=/opt/toolchains/deps/catch2-${CATCH2_VER}; \
    mkdir -p "$fmt/src" "$cc/src" "$cc/lib" "$c2/src" "$c2/lib" /tmp/dep-build; \
    curl -fsSL -o /tmp/fmt.tgz "https://github.com/fmtlib/fmt/archive/refs/tags/${FMT_VER}.tar.gz"; \
    echo "${FMT_SHA256}  /tmp/fmt.tgz" | sha256sum -c -; \
    tar -xzf /tmp/fmt.tgz --strip-components=1 -C "$fmt/src"; \
    curl -fsSL -o /tmp/cc.tgz "https://github.com/chronoxor/CppCommon/archive/${CPPCOMMON_REV}.tar.gz"; \
    echo "${CPPCOMMON_SHA256}  /tmp/cc.tgz" | sha256sum -c -; \
    tar -xzf /tmp/cc.tgz --strip-components=1 -C "$cc/src"; \
    curl -fsSL -o /tmp/c2.tgz "https://github.com/catchorg/Catch2/archive/refs/tags/v${CATCH2_VER}.tar.gz"; \
    echo "${CATCH2_SHA256}  /tmp/c2.tgz" | sha256sum -c -; \
    tar -xzf /tmp/c2.tgz --strip-components=1 -C "$c2/src"; \
    cd /tmp/dep-build; \
    find "$cc/src/source" -name '*.cpp' | sort > srcs; \
    xargs -a srcs -P"$(nproc)" -I{} sh -c 'clang++ -std=c++20 -O2 -g -gdwarf-3 -DFMT_HEADER_ONLY \
        -I'"$cc"'/src/include -I'"$cc"'/src/plugins -I'"$fmt"'/src/include -c "$1" -o "$(echo "$1" | tr / _).o"' _ {}; \
    llvm-ar rcs "$cc/lib/libcppcommon.a" ./*.o; rm -f ./*.o; \
    clang++ -std=c++20 -O2 -g -gdwarf-3 -c "$c2/src/extras/catch_amalgamated.cpp" -o catch2.o; \
    llvm-ar rcs "$c2/lib/libcatch2.a" catch2.o; \
    cd / && rm -rf /tmp/dep-build /tmp/*.tgz; \
    chmod -R a+rX,a-w /opt/toolchains/deps
USER mayhem
WORKDIR /mayhem
COPY --chown=2000:2000 . /mayhem

RUN if [ -x /opt/mayhem/ccache/prefill ]; then /opt/mayhem/ccache/prefill bash mayhem/build.sh; \
    else bash mayhem/build.sh; fi

RUN if [ -f mayhem/test.sh ]; then bash mayhem/test.sh; else echo "no mayhem/test.sh — repo ships no functional tests"; fi

LABEL org.opencontainers.image.source="${REPO_URL}" \
      org.opencontainers.image.revision="${COMMIT}" \
      rlenv.tier="commit" \
      rlenv.source_date_epoch="${SOURCE_DATE_EPOCH}" \
      rlenv.user="mayhem"

USER mayhem
WORKDIR /mayhem
