# Ambiente Linux ARM64 reprodutível para o experimento (ideal no MacBook M2/M3).
# Build:  docker build --platform=linux/arm64 -t ecu-rt .
# Uso:    docker run --rm -it --platform=linux/arm64 -v "$PWD/resultados:/work/resultados" ecu-rt
FROM --platform=linux/arm64 ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential git ca-certificates stress-ng \
        python3 python3-numpy python3-scipy python3-matplotlib \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /work
COPY FreeRTOSConfig.h main_ecu.c Makefile setup.sh run_experiment.sh analyze.py ./
RUN chmod +x setup.sh run_experiment.sh && ./setup.sh

# Ao iniciar o contêiner, roda o experimento completo (60 s por cenário).
CMD ["bash", "run_experiment.sh"]
