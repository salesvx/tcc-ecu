#!/usr/bin/env bash
# Executa os três cenários de carga e analisa os resultados.
#
# Ajuste RUN_SECONDS e o nº de workers do stress-ng à sua máquina.
# IMPORTANTE: confira a carga de CPU efetivamente atingida (ex.: com `top`
# ou `mpstat 5` em outro terminal) e use esse valor real no texto do TCC,
# em vez de assumir 50%/80%.
set -e
cd "$(dirname "$0")"

RUN_SECONDS=${RUN_SECONDS:-60}
OUTDIR=${OUTDIR:-resultados}
mkdir -p "$OUTDIR"

if [ ! -x ./ecu ]; then echo "Binário ./ecu não encontrado. Rode ./setup.sh"; exit 1; fi

echo "================ CALIBRAÇÃO DO HOST ============================="
echo "(verifica se a máquina sustenta o tick de 1 ms antes de coletar)"
CALIBRATE=1 ./ecu
echo "Se apareceu ATENÇÃO acima, os resultados NÃO serão válidos neste host."
echo "Pressione ENTER para continuar mesmo assim, ou Ctrl+C para abortar."
read -r _

{ echo "=== HOST INFO (para o §4.1) ==="; uname -a; echo "nproc=$(nproc)"; sed -n "1,3p" /etc/os-release 2>/dev/null; } > "$OUTDIR/hostinfo.txt"

CORES=$(nproc)
MOD_WORKERS=${MOD_WORKERS:-$CORES}    # ~50% da máquina  (nº de workers = nº de núcleos, a 50% cada)
HIGH_WORKERS=${HIGH_WORKERS:-$CORES}  # ~80% da máquina

echo "================ CENÁRIO 1/3: NOMINAL (sem carga) ================"
SCENARIO=nominal RUN_SECONDS=$RUN_SECONDS OUTDIR=$OUTDIR ./ecu

echo "================ CENÁRIO 2/3: MODERADO (~50%) ==================="
stress-ng --cpu "$MOD_WORKERS" --cpu-load 50 --timeout $((RUN_SECONDS+5))s &
SPID=$!
sleep 1
SCENARIO=moderado RUN_SECONDS=$RUN_SECONDS OUTDIR=$OUTDIR ./ecu
kill $SPID 2>/dev/null || true; wait $SPID 2>/dev/null || true

echo "================ CENÁRIO 3/3: ALTO (~80%) ======================="
stress-ng --cpu "$HIGH_WORKERS" --cpu-load 80 --timeout $((RUN_SECONDS+5))s &
SPID=$!
sleep 1
SCENARIO=alto RUN_SECONDS=$RUN_SECONDS OUTDIR=$OUTDIR ./ecu
kill $SPID 2>/dev/null || true; wait $SPID 2>/dev/null || true

echo "================ ANÁLISE ========================================"
python3 analyze.py --outdir "$OUTDIR" --scenarios nominal moderado alto --warmup 50

echo
echo ">> Pronto. Veja:"
echo "   $OUTDIR/resumo.md      (tabela-resumo)"
echo "   $OUTDIR/resumo.csv     (dados para as Tabelas 8-11)"
echo "   $OUTDIR/fig2_latencia.png  /  $OUTDIR/fig3_jitter.png"
