FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential \
    cmake \
    git ca-certificates \
    freeglut3-dev libfreetype-dev libfontconfig1-dev libxinerama-dev libxcursor-dev libasound2-dev libxrandr-dev libcurl4-openssl-dev \
 && rm -rf /var/lib/apt/lists/*

RUN git clone --depth 1 -b v1.1.0 https://github.com/open-ephys/plugin-GUI.git

WORKDIR /plugin-GUI/Build

RUN cmake -DCMAKE_BUILD_TYPE=Release .. \
  && make -j$(nproc)

WORKDIR /
