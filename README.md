# Protótipo ECU em FreeRTOS (porte POSIX) — execução real e coleta de métricas

Este pacote roda, **de verdade**, o protótipo de ECU descrito no TCC: seis tarefas
em FreeRTOS (porte POSIX/Linux), instrumentadas para medir latência, jitter e
deadline miss por ciclo, em três cenários de carga. Ao final, gera a tabela-resumo
e as Figuras 2 e 3 a partir dos **dados medidos na sua máquina**.

> Os números das Tabelas 8–11 e das Figuras 2–3 do documento atual eram ilustrativos.
> Depois de rodar isto, **substitua-os** pelos valores reais de `resultados/resumo.csv`.

## ⚠️ Pré-requisito: o host precisa sustentar o tick de 1 ms

O experimento mede tempo em escala de microssegundos, então depende de o host entregar
o tick do FreeRTOS na taxa configurada (1000 Hz). **Ambientes muito virtualizados (ex.:
contêiner Docker dentro da VM do macOS) podem NÃO sustentar 1 kHz** — o tick "escorrega"
para ~500 Hz e todas as tarefas passam a rodar com o dobro do período, gerando ~100% de
deadline miss mesmo sem carga. Isso é um artefato do temporizador do host, não do FreeRTOS.

Por isso, **sempre rode a calibração antes**:
```bash
CALIBRATE=1 ./ecu
```
Se aparecer "ATENÇÃO: host NÃO sustenta o tick", os resultados de latência/deadline serão
inválidos nesse host — troque de ambiente (ver "Onde rodar" abaixo). Só confie nos números
se a calibração disser "OK" (desvio < 10%).

### Onde rodar (do mais confiável ao menos)
1. **Host Linux real (recomendado):** uma VM de nuvem de verdade (Oracle Cloud Free Tier
   ARM, AWS, GCP, DigitalOcean), um Raspberry Pi, ou um PC/notebook com Linux (até via USB
   live). Hipervisores de nuvem entregam timers estáveis e sustentam 1 kHz com folga.
2. **VM Linux completa no Mac (UTM/Lima):** pode sustentar melhor que o contêiner Docker —
   teste com a calibração; sem garantia.
3. **Docker/OrbStack no macOS:** prático, mas no seu caso o tick caiu para ~508 Hz. Só use
   se a calibração passar.

## Arquivos
- `main_ecu.c` — as seis tarefas (CKP, injeção, ignição, sensores, CAN, diagnóstico) + instrumentação
- `FreeRTOSConfig.h` — configuração do kernel (coerente com o §4.3.2 do TCC)
- `Makefile`, `setup.sh` — compilação
- `run_experiment.sh` — roda os 3 cenários (nominal / moderado / alto) e analisa
- `analyze.py` — estatística (média, σ, P95, P99) + IC 95% de Clopper-Pearson + figuras
- `Dockerfile` — ambiente Linux ARM64 reprodutível (recomendado no M2/M3)

---

## Caminho recomendado no MacBook Pro M2: contêiner Linux ARM64

O porte POSIX do FreeRTOS e o `stress-ng` são feitos para Linux. No macOS, o jeito
limpo, reprodutível e **citável** é rodar dentro de um contêiner Linux ARM64 — que
roda nativamente no chip Apple Silicon, sem emulação.

### 1. Instale o Docker
- **OrbStack** (leve, recomendado no Mac): https://orbstack.dev — ou
- **Docker Desktop**: https://www.docker.com/products/docker-desktop

### 2. Coloque todos os arquivos deste pacote em uma pasta e abra o Terminal nela
```bash
cd /caminho/para/esta/pasta
mkdir -p resultados
```

### 3. Construa a imagem e rode o experimento
```bash
docker build --platform=linux/arm64 -t ecu-rt .
docker run --rm -it --platform=linux/arm64 -v "$PWD/resultados:/work/resultados" ecu-rt
```
Isso roda os três cenários (60 s cada ≈ 3–4 min no total) e grava tudo em `resultados/`.

### 4. Veja os resultados (na pasta `resultados/` do seu Mac)
- `resumo.md` — tabela legível
- `resumo.csv` — dados para montar as Tabelas 8–11
- `fig2_latencia.png`, `fig3_jitter.png` — Figuras 2 e 3

---

## Rodar manualmente (passo a passo, dentro do contêiner ou em qualquer Linux ARM64)
```bash
./setup.sh                       # clona o kernel e compila -> ./ecu
RUN_SECONDS=60 ./run_experiment.sh
# ou um cenário isolado:
SCENARIO=nominal RUN_SECONDS=60 OUTDIR=resultados ./ecu
python3 analyze.py --outdir resultados --scenarios nominal moderado alto --warmup 50
```

---

## Pontos importantes para a banca

1. **Especificação do host (preencher no §4.1).** Anote e cite no TCC:
   - Mac: modelo, chip (Apple M2), nº de núcleos, versão do macOS.
   - Contêiner: `cat /etc/os-release` (Ubuntu 24.04) e `uname -r` (versão do kernel).
   - Exemplo de redação:
     > "Os experimentos foram executados em um MacBook Pro (Apple M2, N núcleos),
     > macOS X.Y, em contêiner Linux ARM64 (Ubuntu 24.04, kernel 6.x) via Docker,
     > sem isolamento de núcleos dedicados ao processo do protótipo."

2. **Carga de CPU real.** O `run_experiment.sh` usa `stress-ng --cpu 4/8 --cpu-load 50/80`,
   mas a carga efetiva depende do nº de núcleos do contêiner. Abra outro terminal e
   meça (`top`, ou `mpstat 5` via `sysstat`) e **use o valor real** no texto, em vez de
   assumir 50%/80%. Ajuste o nº de workers se necessário.

3. **Limitação a declarar (e que reforça seu argumento).** Rodar em contêiner/VM
   adiciona ruído de escalonamento da virtualização. Isso é uma limitação honesta —
   e, ao mesmo tempo, **reforça** a tese de que o não-determinismo vem do host, e não
   do FreeRTOS. Para resultados ainda mais limpos, o ideal continua sendo hardware
   dedicado (Cortex-M7 bare-metal), citado como trabalho futuro.

4. **Definição das métricas (atualizar §4.2.3).** Para evitar acúmulo de erro quando o
   host não sustenta o tick, a latência é medida como atraso de liberação por ciclo
   (período real − período nominal, ≥ 0), o jitter como o desvio-padrão do período real
   medido, e o deadline miss como (latência de liberação + tempo de execução) > deadline.
   Ajuste o texto do TCC para refletir essa definição.

5. **n por tarefa.** A análise usa todos os ciclos pós-aquecimento (n indicado na coluna
   `n` do resumo), e calcula o IC 95% de Clopper-Pearson com esse n real — em vez do
   n = 500 fixo. Atualize §4.4 e §7.2 para "n por tarefa, conforme Tabela".

---

## Alternativa nativa em macOS (não recomendada)
É possível adaptar o porte POSIX para rodar direto no macOS, mas ele é voltado para
Linux (sinais/temporizadores POSIX), exige correções e **não** é um ambiente limpo
de citar. Para um TCC, o contêiner Linux acima é bem mais defensável.
