# syntax=docker/dockerfile:1.7
#
# Commit-image Dockerfile (SMALL form, PREFERRED) — builds ON TOP of the org C/C++ base
# image (ghcr.io/savantenvs/base). The base already provides debian + clang/llvm +
# libFuzzer/afl++ + the identities + the build-contract ENV, so this only adds the
# per-commit build (built on top of the prebuilt base, rather than building the toolchain in-image).
#
# Build (from the repo root):
#   DOCKER_BUILDKIT=1 docker build -f mayhem/Dockerfile \
#       --build-arg COMMIT=$(git rev-parse HEAD) \
#       [--build-arg SOURCE_DATE_EPOCH=$(date +%s)] \
#       -t mytag .

# The org base, pinned to a fixed DATE-tagged base (YYYYMMDD; shared by all integrations
# minted against it). Use the current dated tag; pin by digest in production: ...base@sha256:<digest>.
FROM ghcr.io/savantenvs/base:20261023

ARG COMMIT
ARG REPO_URL
# SOURCE_DATE_EPOCH stays an ARG (available to build.sh); do NOT bake it as an ENV — an
# empty value breaks clang ("must be a non-negative decimal integer") both here and for
# any in-image rebuild. build.sh unsets it when empty.
ARG SOURCE_DATE_EPOCH

# Sanitizer override: the base exports SANITIZER_FLAGS (ASan+UBSan, halting) as the default.
# To change it for a build (e.g. ASan-only, or add MSan): --build-arg SANITIZER_FLAGS="...".
# Declare it WITHOUT a default (no '='): an undefaulted ARG lets the base ENV flow through to
# build.sh when not passed, and an explicit --build-arg overrides it. (An empty default — `=` —
# would instead shadow the base ENV and silently wipe the sanitizers.)
ARG SANITIZER_FLAGS
# Coverage (optional, off by default): instrument the TEST build to measure how much of the project
# the suite exercises — --build-arg COVERAGE_FLAGS="-fprofile-instr-generate -fcoverage-mapping".
# Empty by default (no effect on the normal oracle build); build.sh appends it to the test build only.
ARG COVERAGE_FLAGS=
# Build parallelism (optional). build.sh falls back to nproc when unset: --build-arg MAYHEM_JOBS=8
ARG MAYHEM_JOBS=

# ppl.nn's CMake fetches its dependencies with FetchContent (via OpenPPL/hpcc), three of them tracking
# `master`. Each is pre-fetched here from a pinned commit/tag + sha256 into
# /opt/toolchains/deps/<name>-<version>/src (root-owned, read-only); build.sh points
# FETCHCONTENT_SOURCE_DIR_<NAME> at it with downloads disabled, so the re-run is air-gapped
# (SPEC §6.2 item 19). The pins are the commits upstream's master resolved to at mirror HEAD bb84dc99.
USER root
RUN set -eux; fetch() { \
      name="$1"; ver="$2"; url="$3"; sha="$4"; d="/opt/toolchains/deps/${name}-${ver}"; \
      mkdir -p "$d/src"; curl -fsSL --retry 3 -o /tmp/dep.tgz "$url"; \
      echo "${sha}  /tmp/dep.tgz" | sha256sum -c -; \
      tar -xzf /tmp/dep.tgz --strip-components=1 -C "$d/src"; rm -f /tmp/dep.tgz; \
      chown -R 0:0 "$d"; chmod -R a+rX,go-w "$d"; }; \
    fetch hpcc dbb5f96a https://github.com/OpenPPL/hpcc/archive/dbb5f96a17e81bc6aa52ec851d0ca523c28c694b.tar.gz c6dc4c2bc752bb3f56b4486858cc92009ca8bb202be002d12bf59be9fd3b2cab; \
    fetch ppl.common 05877d8f https://github.com/OpenPPL/ppl.common/archive/05877d8f2f46411808f5cb6debff16372deb6d4f.tar.gz deeb986ca48e6375af9cb1b9f61c613bd9f7921b10cb17d71d99351175e22ca4; \
    fetch ppl.kernel.cpu f12d4519 https://github.com/OpenPPL/ppl.kernel.cpu/archive/f12d45197f8efecc32b05cf594f2adb3376cd8f2.tar.gz e4537e845865563c9ea0627bf74e78658775b4a617a6da891b2682f1f0c57065; \
    fetch flatbuffers 2.0.8 https://github.com/google/flatbuffers/archive/v2.0.8.tar.gz f97965a727d26386afaefff950badef2db3ab6af9afe23ed6d94bfb65f95f37e; \
    fetch protobuf 3.1.0 https://github.com/protocolbuffers/protobuf/archive/v3.1.0.tar.gz fb2a314f4be897491bb2446697be693d489af645cb0e165a85e7e64e07eb134d; \
    fetch rapidjson 06d58b9e https://github.com/Tencent/rapidjson/archive/06d58b9e848c650114556a23294d0b6440078c61.tar.gz 30d28bbe0bfff9d8dc5d3cf62799b6ee550499cc1520e44bdece81e002480d19
USER mayhem

# Source enters from the build CONTEXT (the CI checkout): the FULL repo (incl. .git
# history) is copied to /mayhem as `mayhem`; build.sh builds in place.
USER mayhem
WORKDIR /mayhem
COPY --chown=2000:2000 . /mayhem

# Anything a Dockerfile step materializes into the tree (downloaded fixtures, generated headers,
# vendored deps) MUST be committed or (re)created by build.sh: rlenv's patch grader runs
# `git clean -ffdX` before every graded build, so a gitignored, untracked file is gone by then and
# every honest patch scores zero (SPEC §6.2 item 16; verify-repo.sh checks it).
#
# OPTIONAL compile-cache pre-fill (SPEC §6.2 item 18). Bases minted with /opt/mayhem/ccache/prefill
# run the build under rlenv's pinned ccache, so the patch grader's first (otherwise cold) rebuild is
# warm — this is what keeps large C/C++ targets inside the build time limit. Older bases fall back to
# the plain build; a missing or stale pre-fill only costs a cold cache. Never enable ccache in
# build.sh or via ENV/PATH, and keep the compiler resolving by name (CC=clang) or nothing is cached.
RUN if [ -x /opt/mayhem/ccache/prefill ]; then /opt/mayhem/ccache/prefill bash mayhem/build.sh; \
    else bash mayhem/build.sh; fi

# Run the project's functional tests at build time IF the repo ships them (mayhem/test.sh is
# optional — omit it only when the repo has no tests meaningful for RL). A failing suite fails the
# image build, so the commit image is guaranteed to build AND pass its own tests.
RUN if [ -f mayhem/test.sh ]; then bash mayhem/test.sh; else echo "no mayhem/test.sh — repo ships no functional tests"; fi

LABEL org.opencontainers.image.source="${REPO_URL}" \
      org.opencontainers.image.revision="${COMMIT}" \
      rlenv.tier="commit" \
      rlenv.source_date_epoch="${SOURCE_DATE_EPOCH}" \
      rlenv.user="mayhem"

USER mayhem
WORKDIR /mayhem
