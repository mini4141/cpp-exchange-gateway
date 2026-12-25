#!/usr/bin/env bash
# Runs a command in the C++ toolchain container with the repo mounted and the build tree kept in a
# project volume. Extra docker options go in CXX_DOCKER_ARGS.
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT="$(pwd)"
command -v cygpath >/dev/null && ROOT="$(cygpath -m "$ROOT")"
docker image inspect ceg-deps:dev >/dev/null 2>&1 ||
  docker build --target deps -t ceg-deps:dev -f gateway/Dockerfile .
# shellcheck disable=SC2086
MSYS_NO_PATHCONV=1 docker run --rm --label project=cpp-exchange-gateway \
  -v "$ROOT:/src" -v ceg_build:/src/.build ${CXX_DOCKER_ARGS:-} ceg-deps:dev bash -c "$*"
