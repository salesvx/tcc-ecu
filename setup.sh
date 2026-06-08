#!/usr/bin/env bash
# Prepara o ambiente: instala dependências, clona o kernel do FreeRTOS e compila.
set -e
cd "$(dirname "$0")"

# 1) Dependências (ambientes Ubuntu/Debian, ex.: GitHub Codespaces)
if command -v apt-get >/dev/null 2>&1; then
  SUDO=""; command -v sudo >/dev/null 2>&1 && SUDO="sudo"
  echo ">> Instalando dependências (pode pedir alguns minutos na 1a vez)..."
  $SUDO apt-get update -qq || true
  $SUDO apt-get install -y -qq build-essential git stress-ng \
        python3 python3-numpy python3-scipy python3-matplotlib || true
fi

# 2) Kernel do FreeRTOS
if [ ! -d FreeRTOS-Kernel ]; then
  echo ">> Clonando FreeRTOS-Kernel..."
  git clone --depth 1 https://github.com/FreeRTOS/FreeRTOS-Kernel.git
fi

# 3) Compilação
echo ">> Compilando..."
make KERNEL=./FreeRTOS-Kernel
echo ""
echo ">> OK! Binário ./ecu pronto."
echo ">> AGORA rode a calibração antes de tudo:   CALIBRATE=1 ./ecu"
