FROM ubuntu:26.04 AS toolchain
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        build-essential ca-certificates cmake ninja-build perl pkg-config \
        libboost-filesystem-dev libfmt-dev libmariadb-dev libsdl3-dev libsqlite3-dev zlib1g-dev \
    && rm -rf /var/lib/apt/lists/*

FROM toolchain AS tls
WORKDIR /tls
COPY docker/server/tls/CMakeLists.txt ./
COPY cmake/online_openssl.cmake cmake/
RUN cmake -G Ninja -S . -B /build && cmake --build /build --target online_openssl

FROM toolchain AS build
# The engine's Linux port uses DXVK Native's windows.h even without a renderer.
# Match .github/actions/setup-linux-build and take only the compatibility headers.
ADD --checksum=sha256:c7102bf77a00c782b2e795d968feb3ac819aeaf45dac4a037efdaf5f349e6ce7 \
    https://codeload.github.com/doitsujin/dxvk/tar.gz/88bfe4e7e18a18d97fbae2593e9db624484837a2 /tmp/dxvk.tar.gz
RUN tar -xzf /tmp/dxvk.tar.gz -C /usr/local/include --strip-components=4 \
        dxvk-88bfe4e7e18a18d97fbae2593e9db624484837a2/include/native/windows
COPY --from=tls /build/online-tls /tls
WORKDIR /src
COPY CMakeLists.txt ./
COPY cmake/ cmake/
COPY Versions/Temporary/Engine/Sources/ Versions/Temporary/Engine/Sources/
ARG BUILD_JOBS=6
RUN cmake -G Ninja -S . -B /build -DCMAKE_BUILD_TYPE=Release \
        -DBK2_SERVER_ONLY=ON -DBK2_OPENSSL_ROOT=/tls -DCMAKE_INSTALL_PREFIX=/opt/openbk2 \
    && cmake --build /build --target Server --parallel "${BUILD_JOBS}" \
    && cmake --install /build --strip

FROM ubuntu:26.04 AS runtime
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        libboost-filesystem1.90.0 libmariadb3 libsqlite3-0 libstdc++6 python3 python3-argon2 zlib1g \
    && rm -rf /var/lib/apt/lists/* \
    && install -d -o 10001 -g 10001 -m 0700 /var/lib/openbk2
COPY --from=build /opt/openbk2/bin/ /opt/openbk2/bin/
RUN ldd -r /opt/openbk2/bin/Server > /tmp/linked \
    && ! grep -E "not found|undefined symbol" /tmp/linked && rm /tmp/linked
COPY --from=tls /build/online-tls/bin/openssl /usr/local/bin/openssl
COPY OBK2_Examples/ExampleServerConfig/ /opt/openbk2/defaults/
COPY scripts/server/online.py docker/server/entrypoint.py /opt/openbk2/
USER 10001:10001
WORKDIR /var/lib/openbk2
VOLUME ["/var/lib/openbk2"]
EXPOSE 4200/udp
HEALTHCHECK --interval=30s --timeout=5s --start-period=15s --start-interval=2s --retries=3 \
    CMD ["python3", "-IB", "/opt/openbk2/entrypoint.py", "health"]
ENTRYPOINT ["python3", "-EB", "/opt/openbk2/entrypoint.py"]
