import pandas as pd, matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

tab = pd.read_csv("results/table_summary.csv")
fig = pd.read_csv("results/figure_search_vs_range.csv")

CONFIG = dict(documents=1000000, keyword_space=65536, bitmap_length_L=6264,
              queries_per_point=200, statistic="median",
              machine="Intel Core Ultra-7, 32 GB RAM, Ubuntu 25.04",
              build="C++17 -O2, Crypto++ and RocksDB",
              note="L = 6264 is the default stated in Liu et al., IEEE TDSC 21(4) 2024, Section VII")

# ---------------- Excel workbook ----------------
with pd.ExcelWriter("results/SSEQuRD_benchmark.xlsx", engine="openpyxl") as xl:
    pd.DataFrame(list(CONFIG.items()), columns=["parameter", "value"]).to_excel(
        xl, sheet_name="Config", index=False)

    t = tab.copy()
    t["index_MB"] = t["index_KB"] / 1024.0
    t["client_KB"] = t["client_bytes"] / 1024.0
    t[["scheme", "build_ms", "entries", "index_MB", "bytes_per_keyword", "client_KB",
       "tokens_per_query", "comm_bytes_per_query", "search_ms"]].to_excel(
        xl, sheet_name="Table", index=False)

    fig.to_excel(xl, sheet_name="Figure", index=False)

    r = pd.DataFrame({
        "metric": ["index size", "bytes per keyword", "communication per query",
                   "search time (random ranges)", "search time (range 60000)"],
        "VH-RSSE": [tab.loc[0, "index_KB"] / 1024.0, tab.loc[0, "bytes_per_keyword"],
                    tab.loc[0, "comm_bytes_per_query"], tab.loc[0, "search_ms"],
                    fig.iloc[-1]["vh_search_ms"]],
        "Pi": [tab.loc[1, "index_KB"] / 1024.0, tab.loc[1, "bytes_per_keyword"],
               tab.loc[1, "comm_bytes_per_query"], tab.loc[1, "search_ms"],
               fig.iloc[-1]["pi_search_ms"]]})
    r["VH / Pi"] = r["VH-RSSE"] / r["Pi"]
    r.to_excel(xl, sheet_name="Ratios", index=False)

# ---------------- Figure ----------------
plt.rcParams.update({"font.family": "serif", "font.size": 8, "axes.labelsize": 8,
                     "legend.fontsize": 8, "xtick.labelsize": 7, "ytick.labelsize": 7})

f, ax = plt.subplots(figsize=(3.5, 2.5))
ax.plot(fig.range_size, fig.vh_search_ms, marker="s", ms=4, lw=1.2,
        color="#B03A2E", label="VH-RSSE")
ax.plot(fig.range_size, fig.pi_search_ms, marker="o", ms=4, lw=1.2,
        color="#1F618D", label=r"$\Pi$ (this work)")
ax.set_yscale("log")
ax.set_xlabel("Range size (number of keywords)")
ax.set_ylabel("Search time (ms)")
ax.grid(True, which="both", ls=":", lw=0.5, alpha=0.6)
ax.legend(frameon=False, loc="center right")
ax.set_xlim(0, 65000)
f.tight_layout(pad=0.3)
f.savefig("results/fig_search_vs_range.pdf")
f.savefig("results/fig_search_vs_range.png", dpi=200)

print("wrote results/SSEQuRD_benchmark.xlsx, fig_search_vs_range.pdf, fig_search_vs_range.png")
print()
print("Ratios:")
print(r.to_string(index=False, float_format=lambda v: f"{v:,.2f}"))
