# syntax=docker/dockerfile:1.7
# deps: compiler, clang-tidy, perf and the vcpkg libraries. Rebuilt only when vcpkg.json changes.
FROM ubuntu:24.04 AS deps
RUN apt-get update && apt-get install -y --no-install-recommends \
      build-essential g++-13 clang-tidy-18 cmake ninja-build git curl zip unzip tar pkg-config \
      ca-certificates python3 perl bison flex autoconf automake libtool linux-libc-dev \
      linux-tools-generic postgresql-client-16 \
    && rm -rf /var/lib/apt/lists/*
ENV VCPKG_ROOT=/opt/vcpkg VCPKG_DISABLE_METRICS=1 VCPKG_FORCE_SYSTEM_BINARIES=0
RUN git clone --filter=blob:none https://github.com/microsoft/vcpkg.git "$VCPKG_ROOT" \
    && git -C "$VCPKG_ROOT" checkout -q 5d4a3dc90c0b3773f3bac81bf41297b54328f471 \
    && "$VCPKG_ROOT/bootstrap-vcpkg.sh" -disableMetrics
WORKDIR /deps
COPY vcpkg.json .
RUN "$VCPKG_ROOT/vcpkg" install --triplet x64-linux --x-install-root=/opt/vcpkg_installed \
      --clean-after-build \
    && rm -rf /root/.cache/vcpkg "$VCPKG_ROOT/downloads"
WORKDIR /src

FROM deps AS build
COPY CMakeLists.txt CMakePresets.json vcpkg.json ./
COPY gateway gateway
COPY bench bench
COPY tests tests
RUN cmake --preset release && cmake --build --preset release --target ceg-gateway

FROM ubuntu:24.04 AS runtime
RUN apt-get update && apt-get install -y --no-install-recommends ca-certificates curl \
    && rm -rf /var/lib/apt/lists/* && useradd --system --uid 10001 gateway
# Public CA bundle for RDS, used only when the database URL asks for sslmode=verify-full.
ADD --chmod=644 https://truststore.pki.rds.amazonaws.com/ap-southeast-2/ap-southeast-2-bundle.pem /etc/ssl/rds.pem
COPY --from=build /src/.build/release/ceg-gateway /usr/local/bin/ceg-gateway
USER gateway
EXPOSE 9100
HEALTHCHECK --interval=5s --timeout=2s --retries=10 CMD curl -fsS http://localhost:9100/healthz || exit 1
ENTRYPOINT ["ceg-gateway"]
