FROM debian:13.8-slim

RUN set -eux; \
    apt-get update; \
    apt-get install -y --no-install-recommends ca-certificates curl; \
    curl -fsSL https://apt.llvm.org/llvm-snapshot.gpg.key -o /etc/apt/keyrings/llvm.asc; \
    printf '%s\n' 'deb [signed-by=/etc/apt/keyrings/llvm.asc] https://apt.llvm.org/trixie/ llvm-toolchain-trixie-23 main' \
        > /etc/apt/sources.list.d/llvm.list; \
    apt-get update; \
    if [ "$(dpkg --print-architecture)" = arm64 ]; then \
        set -- libc6-dev; \
    else \
        set -- binutils-aarch64-linux-gnu libc6-dev-arm64-cross libgcc-14-dev-arm64-cross; \
    fi; \
    apt-get install -y --no-install-recommends \
        clang-23 lld-23 \
        libclang-rt-23-dev-wasm32 wasi-libc \
        "$@"; \
    ln -s /usr/bin/clang-23 /usr/local/bin/clang; \
    rm -rf /var/lib/apt/lists/*

ARG INSTALL_ARM64_APP_DEPS=0
RUN set -eux; \
    set -- libasound2-dev libdecor-0-dev libegl-dev libfreetype-dev libgles-dev \
        libpipewire-0.3-dev libpulse-dev libwayland-dev libx11-dev libxcursor-dev \
        libxext-dev libxfixes-dev libxi-dev libxkbcommon-dev libxrandr-dev libxss-dev libxtst-dev; \
    if [ "$INSTALL_ARM64_APP_DEPS" = 1 ] && [ "$(dpkg --print-architecture)" = amd64 ]; then \
        dpkg --add-architecture arm64; \
        for package; do set -- "$@" "$package:arm64"; done; \
    fi; \
    apt-get update; \
    apt-get install -y --no-install-recommends \
        cmake make ninja-build pkg-config wayland-protocols "$@"; \
    rm -rf /var/lib/apt/lists/*

RUN set -eux; \
    curl -fsSL https://astral.sh/uv/0.13.10/install.sh -o /tmp/uv-install.sh; \
    UV_UNMANAGED_INSTALL=/usr/local/bin sh /tmp/uv-install.sh; \
    rm /tmp/uv-install.sh

RUN useradd --create-home --shell /bin/bash dev \
    && install -d -o dev -g dev /freqsens

ENV UV_PROJECT_ENVIRONMENT=/home/dev/.venvs/freqsens-ref \
    UV_PYTHON_INSTALL_DIR=/home/dev/.local/share/uv/python

COPY --chown=dev:dev ref/.python-version ref/pyproject.toml ref/uv.lock /freqsens/ref/

USER dev
RUN uv sync --project /freqsens/ref --locked --no-install-project --no-cache
USER root

ENV PATH="/home/dev/.venvs/freqsens-ref/bin:${PATH}" \
    CC=clang

COPY --chown=dev:dev . /freqsens

WORKDIR /freqsens
