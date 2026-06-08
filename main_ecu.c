/*
 * Protótipo de ECU em FreeRTOS (porte POSIX/Linux).
 * Implementa as seis tarefas do modelo do TCC (Tabela 7) e instrumenta
 * latência, jitter e deadline miss por ciclo, gravando um CSV por tarefa.
 *
 * Variáveis de ambiente:
 *   SCENARIO     rótulo do cenário (ex.: nominal | moderado | alto). Default: nominal
 *   RUN_SECONDS  duração da coleta em segundos. Default: 60
 *   OUTDIR       diretório de saída dos CSVs. Default: ./resultados
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <math.h>
#include <sys/stat.h>

#include "FreeRTOS.h"
#include "task.h"

/* ---------------- parâmetros do experimento ---------------- */
static int64_t  RUN_NS   = 60LL * 1000000000LL;
static char     SCENARIO[32] = "nominal";
static char     OUTDIR[256]  = "resultados";
#define WARMUP_DISCARD 50          /* descartado depois, na análise; aqui só registramos */

/* deadlines (ns) — Tabela 7 */
#define DL_CKP_NS    (   300LL * 1000 )
#define DL_INJ_NS    (  2000LL * 1000 )
#define DL_IGN_NS    (  1500LL * 1000 )
#define DL_SENS_NS   (  8000LL * 1000 )
#define DL_CAN_NS    (  9000LL * 1000 )
#define DL_DIAG_NS   ( 90000LL * 1000 )

/* ---------------- utilidades de tempo ---------------- */
static inline int64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

/* ---------------- buffer de métricas por tarefa ---------------- */
typedef struct {
    int64_t *start_ns;  /* instante real de início do ciclo */
    int64_t *end_ns;    /* instante real de conclusão do ciclo */
    uint32_t cap;
    uint32_t n;
    const char *name;
    int64_t deadline_ns;
} Metrics_t;

static Metrics_t* metrics_new(const char *name, int64_t deadline_ns, uint32_t cap) {
    Metrics_t *m = (Metrics_t*)calloc(1, sizeof(Metrics_t));
    m->start_ns = (int64_t*)malloc(sizeof(int64_t)*cap);
    m->end_ns   = (int64_t*)malloc(sizeof(int64_t)*cap);
    m->cap = cap; m->n = 0; m->name = name; m->deadline_ns = deadline_ns;
    return m;
}
static inline void metrics_push(Metrics_t *m, int64_t start, int64_t end) {
    if (m->n >= m->cap) return;
    m->start_ns[m->n] = start;
    m->end_ns[m->n]   = end;
    m->n++;
}
static void metrics_dump(Metrics_t *m) {
    char path[400];
    snprintf(path, sizeof(path), "%s/metrics_%s_%s.csv", OUTDIR, m->name, SCENARIO);
    FILE *f = fopen(path, "w");
    if (!f) { perror("fopen"); return; }
    fprintf(f, "ciclo,start_ns,end_ns\n");
    for (uint32_t i = 0; i < m->n; i++)
        fprintf(f, "%u,%lld,%lld\n", i, (long long)m->start_ns[i], (long long)m->end_ns[i]);
    fclose(f);
    fprintf(stderr, "[%s] %u ciclos -> %s\n", m->name, m->n, path);
}

/* ---------------- carga de trabalho simulada ---------------- */
static float fuel_map[16][16];
static float spark_map[16][16];

static void maps_init(void) {
    for (int i = 0; i < 16; i++)
        for (int j = 0; j < 16; j++) {
            fuel_map[i][j]  = 2.0f + 0.05f*i*j;          /* ms de pulso */
            spark_map[i][j] = 10.0f + 0.3f*i - 0.1f*j;   /* graus de avanço */
        }
}
static float bilinear(float t[16][16], float x, float y) {
    if (x < 0) x = 0; if (x > 15) x = 15;
    if (y < 0) y = 0; if (y > 15) y = 15;
    int x0 = (int)x, y0 = (int)y;
    int x1 = (x0 < 15) ? x0+1 : x0;
    int y1 = (y0 < 15) ? y0+1 : y0;
    float fx = x - x0, fy = y - y0;
    float a = t[x0][y0]*(1-fx) + t[x1][y0]*fx;
    float b = t[x0][y1]*(1-fx) + t[x1][y1]*fx;
    return a*(1-fy) + b*fy;
}
static volatile float g_sink;   /* impede otimização da carga */

/* estado compartilhado mínimo (CKP -> demais) */
static volatile float g_rpm = 8000.0f;

/* ---------------- tarefas ---------------- */
static Metrics_t *mCKP,*mINJ,*mIGN,*mSENS,*mCAN,*mDIAG;

#define TASK_BODY(MET, PERIOD_TICKS, PERIOD_NS, ...)                       \
    TickType_t xLastWakeTime = xTaskGetTickCount();                        \
    const TickType_t xPeriod = (PERIOD_TICKS);                             \
    int64_t t0 = now_ns();                                                 \
    uint32_t cyc = 0;                                                      \
    for (;;) {                                                             \
        int64_t start = now_ns();                                         \
        { __VA_ARGS__ }                                                   \
        int64_t end = now_ns();                                           \
        metrics_push((MET), start, end);                                  \
        cyc++;                                                            \
        if (start - t0 > RUN_NS) break;                                   \
        vTaskDelayUntil(&xLastWakeTime, xPeriod);                         \
    }                                                                      \
    metrics_dump((MET));                                                   \
    vTaskDelete(NULL);

static void vTaskCKP(void *p){(void)p;
    TASK_BODY(mCKP, pdMS_TO_TICKS(1), 1000000LL, {
        float ang = fmodf((float)cyc * 36.0f, 720.0f);  /* decodifica posição angular */
        g_rpm = 8000.0f + 50.0f*sinf((float)cyc*0.01f);
        g_sink = ang + g_rpm;
    })
}
static void vTaskInjection(void *p){(void)p;
    TASK_BODY(mINJ, pdMS_TO_TICKS(7), 7000000LL, {
        float map = 95.0f, tps = 60.0f;
        float pw = bilinear(fuel_map, map*15.0f/250.0f, tps*15.0f/100.0f);
        g_sink = pw;
    })
}
static void vTaskIgnition(void *p){(void)p;
    TASK_BODY(mIGN, pdMS_TO_TICKS(7), 7000000LL, {
        float rpm = g_rpm, map = 95.0f;
        float adv = bilinear(spark_map, rpm*15.0f/9000.0f, map*15.0f/250.0f);
        adv += 2.0f;                                  /* correção de temperatura */
        g_sink = adv;
    })
}
static void vTaskSensors(void *p){(void)p;
    TASK_BODY(mSENS, pdMS_TO_TICKS(10), 10000000LL, {
        float acc = 0; for (int i=0;i<64;i++) acc += sqrtf((float)(i+cyc%7));
        g_sink = acc;                                 /* leitura/filtragem ADC */
    })
}
static void vTaskCANComm(void *p){(void)p;
    TASK_BODY(mCAN, pdMS_TO_TICKS(10), 10000000LL, {
        uint8_t frame[8]; uint32_t crc=0;
        for (int i=0;i<8;i++){ frame[i]=(uint8_t)(cyc+i); crc=(crc<<1)^frame[i]; }
        g_sink = (float)crc;                          /* monta frame CAN */
    })
}
static void vTaskDiagnostics(void *p){(void)p;
    TASK_BODY(mDIAG, pdMS_TO_TICKS(100), 100000000LL, {
        float acc=0; for (int i=0;i<256;i++) acc += logf((float)(i+2));
        g_sink = acc;                                 /* logging/diagnóstico */
    })
}

/* supervisor: garante término do processo após a janela de coleta */
static void vTaskSupervisor(void *p){(void)p;
    int64_t budget_ms = (RUN_NS/1000000LL) + 5000;
    vTaskDelay(pdMS_TO_TICKS(budget_ms));
    fflush(NULL);
    exit(0);
}

/* calibração: mede o tick EFETIVO do host e avisa se fugir do configurado.
   Rode com CALIBRATE=1 ./ecu antes de confiar num ambiente. */
static void vTaskCalib(void *p){(void)p;
    int64_t t0 = now_ns();
    TickType_t k0 = xTaskGetTickCount();
    vTaskDelay(pdMS_TO_TICKS(3000));
    int64_t t1 = now_ns();
    TickType_t k1 = xTaskGetTickCount();
    double real_s = (t1 - t0) / 1e9;
    double eff_hz = (double)(k1 - k0) / real_s;
    double cfg_hz = (double)configTICK_RATE_HZ;
    double err = 100.0 * (eff_hz - cfg_hz) / cfg_hz;
    fprintf(stderr, "\n=== CALIBRAÇÃO DO TICK ===\n");
    fprintf(stderr, "configTICK_RATE_HZ = %.0f Hz (período-alvo %.3f ms)\n", cfg_hz, 1000.0/cfg_hz);
    fprintf(stderr, "tick EFETIVO       = %.1f Hz (período real %.3f ms)\n", eff_hz, 1000.0/eff_hz);
    fprintf(stderr, "desvio             = %+.1f%%\n", err);
    if (err < -10.0 || err > 10.0)
        fprintf(stderr, ">> ATENÇÃO: host NÃO sustenta o tick. Resultados de latência/deadline\n"
                        ">> serão inválidos aqui. Use um host Linux real (ver README).\n");
    else
        fprintf(stderr, ">> OK: host sustenta o tick. Pode rodar o experimento.\n");
    fprintf(stderr, "==========================\n\n");
    exit(0);
}

int main(void) {
    const char *e;
    if ((e = getenv("SCENARIO")))    { strncpy(SCENARIO, e, sizeof(SCENARIO)-1); }
    if ((e = getenv("OUTDIR")))      { strncpy(OUTDIR, e, sizeof(OUTDIR)-1); }
    if ((e = getenv("RUN_SECONDS"))) { RUN_NS = atoll(e) * 1000000000LL; }
    mkdir(OUTDIR, 0775);
    maps_init();

    if (getenv("CALIBRATE")) {
        xTaskCreate(vTaskCalib, "CAL", configMINIMAL_STACK_SIZE, NULL, 6, NULL);
        vTaskStartScheduler();
        return 0;
    }

    uint32_t sec = (uint32_t)(RUN_NS/1000000000LL);
    mCKP  = metrics_new("ckp",  DL_CKP_NS,  sec*1000 + 2000);
    mINJ  = metrics_new("inj",  DL_INJ_NS,  sec*1000/7 + 2000);
    mIGN  = metrics_new("ign",  DL_IGN_NS,  sec*1000/7 + 2000);
    mSENS = metrics_new("sens", DL_SENS_NS, sec*1000/10 + 2000);
    mCAN  = metrics_new("can",  DL_CAN_NS,  sec*1000/10 + 2000);
    mDIAG = metrics_new("diag", DL_DIAG_NS, sec*1000/100 + 2000);

    fprintf(stderr, "ECU/FreeRTOS POSIX | cenario=%s | %u s\n", SCENARIO, sec);

    xTaskCreate(vTaskCKP,         "CKP",  configMINIMAL_STACK_SIZE, NULL, 5, NULL);
    xTaskCreate(vTaskInjection,   "INJ",  configMINIMAL_STACK_SIZE, NULL, 4, NULL);
    xTaskCreate(vTaskIgnition,    "IGN",  configMINIMAL_STACK_SIZE, NULL, 4, NULL);
    xTaskCreate(vTaskSensors,     "SENS", configMINIMAL_STACK_SIZE, NULL, 3, NULL);
    xTaskCreate(vTaskCANComm,     "CAN",  configMINIMAL_STACK_SIZE, NULL, 2, NULL);
    xTaskCreate(vTaskDiagnostics, "DIAG", configMINIMAL_STACK_SIZE, NULL, 1, NULL);
    xTaskCreate(vTaskSupervisor,  "SUP",  configMINIMAL_STACK_SIZE, NULL, 6, NULL);

    vTaskStartScheduler();
    return 0;
}
