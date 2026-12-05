# ==============================================================
# WEB STAGE (UI web)
# ==============================================================
FROM node:22-slim AS web

WORKDIR /src/web
COPY web/package.json web/package-lock.json ./
RUN npm ci
COPY web ./
# style.css uses fonts from ../../fonts
COPY fonts /src/fonts
RUN npm run build


# ==============================================================
# BUILD STAGE
# ==============================================================
FROM deviot442/opendds:22.04-3.29.1-69 AS builder

ARG DEBIAN_FRONTEND=noninteractive

RUN apt-get update && \
    apt-get install -y --no-install-recommends build-essential ca-certificates python3 && \
    rm -rf /var/lib/apt/lists/*

# CMake 3.31 (CMakeLists.txt requires >= 3.31)
ADD https://github.com/Kitware/CMake/releases/download/v3.31.3/cmake-3.31.3-linux-x86_64.tar.gz /tmp/cmake.tar.gz
RUN tar -xzf /tmp/cmake.tar.gz -C /opt && \
    ln -sf /opt/cmake-3.31.3-linux-x86_64/bin/* /usr/local/bin/ && \
    rm /tmp/cmake.tar.gz

ENV DDS_ROOT=/opt/OpenDDS \
    ACE_ROOT=/opt/OpenDDS/ACE_wrappers \
    PATH=/opt/OpenDDS/ACE_wrappers/bin:/opt/OpenDDS/bin:${PATH} \
    LD_LIBRARY_PATH=/opt/OpenDDS/ACE_wrappers/lib:/opt/OpenDDS/lib

WORKDIR /src
COPY . .

RUN cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && \
    cmake --build build -j"$(nproc)"

# Collect only what the runtime needs into /out:
#   /out/app/bin  -> wodds-server (stripped)
#   /out/app/lib  -> the OpenDDS/ACE/TAO libraries it actually loads
# OpenDDS loads discovery/transports by name (dlopen "libOpenDDS_Rtps.so", ...), so those
# also need an unversioned name. Files in $DDS_ROOT/lib are relative symlinks into the
# OpenDDS source tree, so copy the real file (-L) and recreate the symlink locally.
RUN set -e; \
    mkdir -p /out/app/bin /out/app/lib; \
    cp build/wodds-server /out/app/bin/; \
    strip --strip-unneeded /out/app/bin/*; \
    for t in Rtps_Udp Rtps Udp Tcp Multicast InfoRepoDiscovery; do \
        for f in ${DDS_ROOT}/lib/libOpenDDS_${t}.so.*; do \
            cp -L "$f" /out/app/lib/; \
            ln -sf "$(basename "$f")" /out/app/lib/libOpenDDS_${t}.so; \
        done; \
    done; \
    ldd /out/app/bin/* /out/app/lib/*.so.* \
        | awk '$3 ~ "^/opt/OpenDDS/" { print $3 }' | sort -u \
        | xargs -r cp -L -t /out/app/lib/; \
    strip --strip-unneeded /out/app/lib/*.so.* || true; \
    cp topics.yaml rtps.ini /out/app/


# ==============================================================
# RUNTIME STAGE
# ==============================================================
FROM ubuntu:22.04

COPY --from=builder /out/app /app
COPY --from=web /src/web/dist /app/web/dist

ENV LD_LIBRARY_PATH=/app/lib \
    HOME=/tmp

# Fail the image build if any shared library is missing or a symlink is broken
RUN for f in /app/bin/* /app/lib/*; do [ -e "$f" ] || { echo "broken: $f"; exit 1; }; done && \
    ! ldd /app/bin/* /app/lib/*.so.* | grep "not found"

# wodds-server reads ../rtps.ini, ../topics.yaml and ../web/dist, so it runs from /app/bin
WORKDIR /app/bin
EXPOSE 6968
ENTRYPOINT ["/app/bin/wodds-server"]
