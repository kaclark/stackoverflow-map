FROM debian:bookworm-slim AS build
WORKDIR /build
RUN apt-get update && apt-get install -y --no-install-recommends gcc libc6-dev libxml2-dev libcurl4-openssl-dev clang-14 lld-14 curl ca-certificates && rm -rf /var/lib/apt/lists/*
ARG FACIL_REV=983fbecaf4ec3397c945e0125068478be4415ed4
RUN curl -fsSL --retry 3 https://raw.githubusercontent.com/facil-io/cstl/$FACIL_REV/fio-stl.h -o fio-stl.h && \
    echo '7597141fdbef6f80839d521670931d2dd38659d16f5752f09f748525e4725c46  fio-stl.h' | sha256sum -c -
COPY src/server.c src/forum.h ./
RUN gcc -O2 -c server.c -o server.o
COPY src/archive.c src/highlight.c src/highlight.h src/map_api.c ./
RUN gcc -Wall -Wextra -O2 -I/usr/include/libxml2 archive.c highlight.c map_api.c server.o -o forum -pthread -lm -lxml2 -lcurl
COPY src/app.c src/atlas.c ./
RUN clang-14 --target=wasm32 -mbulk-memory -Oz -nostdlib -Wl,--no-entry -Wl,--strip-all -Wl,--allow-undefined -o app.wasm app.c

FROM debian:bookworm-slim
RUN apt-get update && apt-get install -y --no-install-recommends libxml2 libcurl4 curl && rm -rf /var/lib/apt/lists/*
WORKDIR /app
COPY --from=build /build/forum .
COPY public/ public/
COPY --from=build /build/app.wasm public/
RUN sha256sum public/* forum | sha256sum | cut -c1-14 > build-id && \
    sed -i "s/BUILD_ID/$(cat build-id)/g" public/index.html public/sw.js public/host.js public/canvas.js
USER 65534:65534
EXPOSE 6677
HEALTHCHECK --interval=30s --timeout=6s --start-period=5s CMD curl -fsS http://127.0.0.1:6677/health >/dev/null || exit 1
CMD ["./forum"]
