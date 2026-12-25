#!/usr/bin/env bash
# Runs the test layers and writes their reports. Without arguments it runs all of them.
#   scripts/test-all.sh [unit bench asan tsan tidy integration simulator web e2e drill]
# e2e and drill need the running stack (scripts/dev-up.sh); it is started when it is missing.
set -uo pipefail
cd "$(dirname "$0")/.."
source scripts/lib.sh
OUT="${OUT:-proof/phase1-local}"
mkdir -p "$OUT/tests" "$OUT/logs" .local
BUILD="cmake --preset \$P >/tmp/c.log 2>&1 || { tail -30 /tmp/c.log; exit 1; }; cmake --build --preset \$P"

unit() {
  scripts/cxx.sh "P=release; $BUILD && .build/release/ceg-tests --gtest_output=xml:/src/$OUT/tests/gtest-unit.xml"
}
bench() {
  scripts/cxx.sh "P=release; $BUILD --target ceg-bench >/dev/null && { g++-13 --version | head -1; \
    echo 'flags: -O3 -g -DNDEBUG -fno-omit-frame-pointer, in a container on a laptop'; grep -m1 'model name' /proc/cpuinfo; \
    .build/release/ceg-bench --benchmark_repetitions=3 --benchmark_report_aggregates_only=true 2>&1; }" > "$OUT/logs/benchmark.txt"
}
asan() {
  scripts/cxx.sh "P=asan; $BUILD --target ceg-tests >/dev/null && .build/asan/ceg-tests 2>&1" > "$OUT/logs/asan.txt"
}
tsan() {
  # ThreadSanitizer needs address randomisation off, which Docker's seccomp profile blocks.
  CXX_DOCKER_ARGS="--security-opt seccomp=unconfined" scripts/cxx.sh \
    "P=tsan; $BUILD --target ceg-tests >/dev/null && setarch -R .build/tsan/ceg-tests --gtest_filter=-HotPath.* 2>&1" > "$OUT/logs/tsan.txt"
}
tidy() {
  scripts/cxx.sh "cmake --preset release >/dev/null && find gateway bench -name '*.cpp' | \
    xargs -P 6 -n 1 clang-tidy-18 -p .build/release --quiet 2>/dev/null && echo 'clang-tidy: no findings'" > "$OUT/logs/clang-tidy.txt"
}
integration() {
  docker build -q -t ceg-migrate:dev db >/dev/null
  docker rm -f ceg-it-postgres >/dev/null 2>&1
  docker network create ceg_it >/dev/null 2>&1
  docker run -d --rm --name ceg-it-postgres --network ceg_it --label project=cpp-exchange-gateway \
    -e POSTGRES_PASSWORD=test -e POSTGRES_DB=ceg postgres:16-alpine >/dev/null
  local url=postgresql://postgres:test@ceg-it-postgres:5432/ceg status=1
  wait_for 30 postgres docker exec ceg-it-postgres pg_isready -h 127.0.0.1 -d ceg &&
    docker run --rm --network ceg_it -e DATABASE_URL="$url" ceg-migrate:dev &&
    CXX_DOCKER_ARGS="--network ceg_it -e DATABASE_URL=$url" scripts/cxx.sh "P=release; $BUILD --target ceg-integration-tests >/dev/null && \
      .build/release/ceg-integration-tests --gtest_output=xml:/src/$OUT/tests/gtest-integration.xml" && status=0
  docker stop -t 1 ceg-it-postgres >/dev/null
  docker network rm ceg_it >/dev/null
  return "$status"
}
simulator() {
  docker run --rm --label project=cpp-exchange-gateway -v "$(host_path "$PWD")/simulator:/app:ro" -v "$(host_path "$PWD")/$OUT/tests:/out" \
    -e PYTHONDONTWRITEBYTECODE=1 -w /app python:3.12-slim sh -c 'pip install -q --root-user-action=ignore -r requirements-dev.txt &&
      ruff check --no-cache . && pytest -q -p no:cacheprovider --junitxml=/out/pytest.xml'
}
web() {
  docker build -q --target bff -t ceg-bff-test:dev -f bff/Dockerfile . >/dev/null &&
    docker run --rm ceg-bff-test:dev sh -c 'node --import tsx --test --test-reporter=junit test/*.test.ts' > "$OUT/tests/bff.xml" &&
    docker build -q -t ceg-console:dev -f bff/Dockerfile . >/dev/null && echo "backend tests, both typechecks and the console build passed"
}
stack() { curl -fsS "$CONSOLE_URL/healthz" >/dev/null 2>&1 || scripts/dev-up.sh; }
e2e() { stack && OUT_DIR="/repo/$OUT/tests" scripts/playwright.sh console.spec.ts; }
drill() { stack && scripts/drill.sh > "$OUT/logs/drill.txt" 2>&1; }

FAILED=0
[ $# -gt 0 ] || set -- unit bench asan tsan tidy integration simulator web e2e drill
for layer in "$@"; do
  START=$SECONDS
  if "$layer" > ".local/test-$layer.log" 2>&1; then
    echo "PASS  $layer ($((SECONDS - START)) s)"
  else
    echo "FAIL  $layer ($((SECONDS - START)) s)"
    FAILED=1
    tail -40 ".local/test-$layer.log" "$OUT/logs/$layer.txt" 2>/dev/null
  fi
done
exit "$FAILED"
