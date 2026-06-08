#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Analisa os CSVs gerados pelo protótipo ECU/FreeRTOS e produz:
  - tabela-resumo (latência, jitter, deadline miss + IC 95% Clopper-Pearson) em CSV e Markdown
  - Figura 2 (latência média por tarefa/cenário) e Figura 3 (jitter por cenário)
Uso:
  python3 analyze.py --outdir resultados --scenarios nominal moderado alto --warmup 50
"""
import argparse, os, sys
import numpy as np
from scipy.stats import beta
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

TASKS = ["ckp", "inj", "ign", "sens", "can", "diag"]
LABEL = {"ckp":"vTaskCKP","inj":"vTaskInjection","ign":"vTaskIgnition",
         "sens":"vTaskSensors","can":"vTaskCANComm","diag":"vTaskDiagnostics"}
DEADLINE_US = {"ckp":300,"inj":2000,"ign":1500,"sens":8000,"can":9000,"diag":90000}
NOMINAL_US  = {"ckp":1000,"inj":7000,"ign":7000,"sens":10000,"can":10000,"diag":100000}

def clopper_pearson(k, n, alpha=0.05):
    if n == 0: return (0.0, 0.0)
    lo = 0.0 if k == 0 else beta.ppf(alpha/2, k, n-k+1)
    hi = 1.0 if k == n else beta.ppf(1-alpha/2, k+1, n-k)
    return (100*lo, 100*hi)

def load(outdir, task, scen, warmup):
    path = os.path.join(outdir, f"metrics_{task}_{scen}.csv")
    if not os.path.exists(path): return None
    d = np.genfromtxt(path, delimiter=",", names=True)
    if d.size == 0: return None
    d = np.atleast_1d(d)
    if len(d) <= warmup + 2: return None
    d = d[warmup:]                                  # descarta aquecimento
    start = d["start_ns"].astype(np.int64)
    end   = d["end_ns"].astype(np.int64)
    nom   = NOMINAL_US[task]
    exec_us   = (end - start) / 1000.0              # tempo de execução do ciclo
    period_us = np.diff(start) / 1000.0             # período real medido (n-1 amostras)
    exec_us   = exec_us[1:]                          # alinha com period_us
    lat_us    = np.maximum(period_us - nom, 0.0)     # latência de liberação (vs período nominal)
    resp_us   = lat_us + exec_us                     # tempo de resposta
    miss      = (resp_us > DEADLINE_US[task]).astype(int)
    return dict(lat=lat_us, jitter=period_us, exec=exec_us, resp=resp_us,
                miss=miss, period_mean=period_us.mean(), nominal=nom)

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--outdir", default="resultados")
    ap.add_argument("--scenarios", nargs="+", default=["nominal","moderado","alto"])
    ap.add_argument("--warmup", type=int, default=50)
    a = ap.parse_args()

    rows = []
    summary = {}   # summary[scen][task] = dict
    for scen in a.scenarios:
        summary[scen] = {}
        for t in TASKS:
            r = load(a.outdir, t, scen, a.warmup)
            if r is None:
                print(f"[aviso] sem dados: {t}/{scen}", file=sys.stderr); continue
            lat, jit = r["lat"], r["jitter"]
            n = len(lat); k = int(r["miss"].sum())
            lo, hi = clopper_pearson(k, n)
            s = dict(n=n,
                     lat_med=lat.mean(), lat_max=lat.max(), lat_sigma=jit.std(),
                     lat_p95=np.percentile(lat,95), lat_p99=np.percentile(lat,99),
                     miss_pct=100*k/n, ic_lo=lo, ic_hi=hi)
            summary[scen][t] = s
            rows.append((scen, LABEL[t], n, s["lat_med"], s["lat_max"], s["lat_sigma"],
                         s["lat_p95"], s["lat_p99"], DEADLINE_US[t], s["miss_pct"], lo, hi))

    # ---- tabela-resumo CSV + Markdown ----
    hdr = ["cenario","tarefa","n","lat_media_us","lat_max_us","jitter_sigma_us",
           "lat_p95_us","lat_p99_us","deadline_us","miss_pct","ic95_lo_pct","ic95_hi_pct"]
    csv_path = os.path.join(a.outdir, "resumo.csv")
    with open(csv_path,"w") as f:
        f.write(",".join(hdr)+"\n")
        for r in rows:
            f.write("{},{},{},{:.1f},{:.1f},{:.1f},{:.1f},{:.1f},{},{:.3f},{:.3f},{:.3f}\n".format(*r))
    md_path = os.path.join(a.outdir, "resumo.md")
    with open(md_path,"w") as f:
        f.write("| cenário | tarefa | n | lat média (µs) | lat máx (µs) | jitter σ (µs) | P95 | P99 | deadline (µs) | miss % | IC 95% |\n")
        f.write("|---|---|---|---|---|---|---|---|---|---|---|\n")
        for r in rows:
            f.write("| {} | {} | {} | {:.1f} | {:.1f} | {:.1f} | {:.1f} | {:.1f} | {} | {:.3f}% | [{:.3f}%; {:.3f}%] |\n".format(*r))
    print("Resumo salvo em:", csv_path, "e", md_path)

    # ---- Figura 2: latência média das tarefas hard RT por cenário ----
    hard = ["ckp","inj","ign"]
    scens = [s for s in a.scenarios if s in summary and summary[s]]
    if scens:
        x = np.arange(len(hard)); w = 0.8/len(scens)
        plt.figure(figsize=(8,4.3), dpi=150)
        for i,scen in enumerate(scens):
            vals = [summary[scen].get(t,{}).get("lat_med",0) for t in hard]
            b = plt.bar(x + (i-(len(scens)-1)/2)*w, vals, w, label=f"{scen} (média)")
            for rect,v in zip(b,vals):
                plt.annotate(f"{v:.0f}",(rect.get_x()+rect.get_width()/2,v),
                             ha="center",va="bottom",fontsize=7.5)
        plt.axhline(200, ls="--", color="#555", lw=1.2)
        plt.text(len(hard)-0.55, 206, "Limite FT550 (200 µs)", fontsize=8, color="#555", ha="right")
        plt.ylabel("Latência (µs)"); plt.xticks(x, [LABEL[t] for t in hard])
        plt.legend(fontsize=8.5, frameon=False); plt.grid(axis="y", ls=":", alpha=0.4)
        plt.gca().spines[["top","right"]].set_visible(False)
        plt.tight_layout(); plt.savefig(os.path.join(a.outdir,"fig2_latencia.png"), bbox_inches="tight")
        plt.close()

        # ---- Figura 3: jitter σ injeção/ignição por cenário ----
        plt.figure(figsize=(8,4.3), dpi=150)
        xs = np.arange(len(scens)); w2 = 0.3
        inj = [summary[s].get("inj",{}).get("lat_sigma",0) for s in scens]
        ign = [summary[s].get("ign",{}).get("lat_sigma",0) for s in scens]
        b1 = plt.bar(xs-w2/2, inj, w2, label="vTaskInjection (σ)", color="#1f4e79")
        b2 = plt.bar(xs+w2/2, ign, w2, label="vTaskIgnition (σ)", color="#c0392b")
        for bars in (b1,b2):
            for rect in bars:
                plt.annotate(f"{rect.get_height():.0f}",(rect.get_x()+rect.get_width()/2,rect.get_height()),
                             ha="center",va="bottom",fontsize=7.5)
        for y,lab,c in [(200,"FT450 (200 µs)","#2e8b57"),(100,"FT550 (100 µs)","#c89b3c"),(50,"FT600 (50 µs)","#8e44ad")]:
            plt.axhline(y, ls="--", color=c, lw=1.1); plt.text(len(scens)-0.5, y+2, lab, fontsize=8, color=c, ha="right")
        plt.ylabel("Jitter σ (µs)"); plt.xticks(xs, scens)
        plt.legend(fontsize=8.5, frameon=False); plt.grid(axis="y", ls=":", alpha=0.4)
        plt.gca().spines[["top","right"]].set_visible(False)
        plt.tight_layout(); plt.savefig(os.path.join(a.outdir,"fig3_jitter.png"), bbox_inches="tight")
        plt.close()
        print("Figuras salvas em:", a.outdir)

if __name__ == "__main__":
    main()
