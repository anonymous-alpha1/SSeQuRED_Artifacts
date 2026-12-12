#!/usr/bin/env python3
"""Combine the two benchmark binaries' CSVs into the table, the figure and a workbook.

main_mitra writes results/mitra_*.csv (Psi and MoRSE, both over MITRA) and main_rs2 writes
results/rs2_*.csv. They run in separate processes because (RS)^2 and MITRA define the same crypto
symbols, but they read the same parameters and generate the same workload from the same seeds, so
the rows are directly comparable.
"""

import os
import pandas as pd
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

R = "results"

LABEL = {"Psi": r"$\Psi$ (this work)", "MoRSE": "MoRSE", "RS2": r"(RS)$^2$"}
COLOUR = {"Psi": "#1b6ca8", "MoRSE": "#c1440e", "RS2": "#3f7d20"}
MARKER = {"Psi": "o", "MoRSE": "s", "RS2": "^"}
ORDER = ["MoRSE", "RS2", "Psi"]

storage = pd.concat([pd.read_csv(f"{R}/mitra_storage.csv"), pd.read_csv(f"{R}/rs2_storage.csv")])
search = pd.concat([pd.read_csv(f"{R}/mitra_search.csv"), pd.read_csv(f"{R}/rs2_search.csv")])
scale = pd.concat([pd.read_csv(f"{R}/mitra_scale.csv"), pd.read_csv(f"{R}/rs2_scale.csv")])

storage = storage.set_index("scheme").loc[ORDER].reset_index()

# ----------------------------------------------------------------- summary table

storage_updates = 10000                 # the size the storage and search rows were measured at
widest = search["width"].max()
wide = search[search["width"] == widest].set_index("scheme")

# The update time is taken from the scale sweep's checkpoint at the same database size, not from the
# single build in the storage run. A one-off build is at the mercy of one RocksDB compaction -- the
# same MoRSE build measured 881, 1460 and 1717 us across three runs -- whereas the sweep times the
# same work cumulatively and its four checkpoints agree to within 6%.
at_size = scale[scale["updates"] == storage_updates].set_index("scheme")

rows = []
for s in ORDER:
    st = storage[storage["scheme"] == s].iloc[0]
    w = wide.loc[s]
    rows.append({
        "scheme": s,
        "update_us": at_size.loc[s, "update_us"],
        "entries_per_update": st["entries_per_update"],
        "index_MB": st["index_KB"] / 1024.0,
        "client_KB": st["client_KB"],
        "tokens": w["tokens"],
        "up_B": w["token_bytes"],
        "down_B": w["response_bytes"],
        "search_ms": w["search_ms"],
    })

summary = pd.DataFrame(rows)
summary.to_csv(f"{R}/table_headtohead.csv", index=False)


def fmt(x, places):
    return f"{x:,.{places}f}"


# Only the columns that are properties of the range construction are marked. The upstream traffic is
# not one of them: MITRA's search token is one address per stored entry where FAST's and (RS)^2's is
# a compact tuple the server unrolls, so MoRSE's figure is inflated by its backend rather than by its
# design. Bolding a winner there would present a MITRA artifact as a MoRSE weakness.
best = {c: summary[c].min() for c in
        ["update_us", "entries_per_update", "index_MB", "client_KB", "down_B", "search_ms"]}


def cell(scheme_row, col, places):
    v = scheme_row[col]
    s = fmt(v, places)
    return r"$\mathbf{" + s + "}$" if col in best and v == best[col] else f"${s}$"


NAME = {
    "MoRSE": r"${\sf MoRSE}$~\cite{RQ-DSSE_Wang22}",
    "RS2": r"${\sf (RS)}^2$~\cite{RQ-DSSE_Wang22}",
    "Psi": r"$\Psi$ (this work)",
}

with open(f"{R}/table_headtohead.tex", "w") as f:
    f.write(
        "% Psi against MoRSE and (RS)^2. Requires \\usepackage{colortbl} for \\rowcolor.\n"
        "\\begin{table}[t]\n\t\\centering\n"
        "\t\\caption{$\\Psi$ against ${\\sf MoRSE}$ and ${\\sf (RS)}^2$~\\cite{RQ-DSSE_Wang22} over the\n"
        "\tsame collection, the same keyword space and the same queries. ${\\sf MoRSE}$ is instantiated\n"
        "\tover the same response-hiding static SSE as $\\Psi$, so the comparison is between the range\n"
        "\tconstructions and not their backends. Configuration: $|\\calW| = 2^{12}$, $10^4$ updates,\n"
        "\tbuffer $B = |\\calW|$. Search figures are for a query spanning the whole keyword space and\n"
        "\tare medians over $300$ queries; the update time is the mean over the whole build.\n"
        "\tComm.~$\\uparrow$ and $\\downarrow$ are the bytes sent by the\n"
        "\tclient and returned by the server. Three caveats, all in favour of the other schemes:\n"
        "\t${\\sf (RS)}^2$ is response-revealing, so its server assembles the result set and its search\n"
        "\tis served from its result archive; its update time is the unoptimised ${\\sf histUptCnt}$ of\n"
        "\t\\cite{RQ-DSSE_Wang22}~Fig.~4 rather than the $\\calO(1)$ variant of its Section~5.3; and\n"
        "\t${\\sf MoRSE}$'s upstream traffic reflects its backend, whose search token is one address per\n"
        "\tstored entry, not its own design. The downstream traffic and the entry counts are properties\n"
        "\tof the constructions.}\n"
        "\t\\label{tab:psi-vs-morse-rs2}\n"
        "\t\\resizebox{\\columnwidth}{!}{%\n"
        "\t\\renewcommand{\\arraystretch}{1.2}\n"
        "\t\\begin{tabular}{|l|c|c|c|c|c|c|c|}\n\t\t\\hline\n"
        "\t\t\\rowcolor{lightgray!50}\n"
        "\t\t\\textbf{Scheme} & \\textbf{Update} & \\textbf{Entries} & \\textbf{Index} & \\textbf{Client} & \\textbf{Comm.} $\\uparrow$ & \\textbf{Comm.} $\\downarrow$ & \\textbf{Search} \\\\\n"
        "\t\t\\rowcolor{lightgray!50}\n"
        "\t\t & ($\\mu$s) & /update & (MB) & (KB) & (B) & (B) & (ms) \\\\\n\t\t\\hline\n"
    )
    for _, r in summary.iterrows():
        f.write(
            f"\t\t{NAME[r['scheme']]}\n\t\t & {cell(r,'update_us',2)} & {cell(r,'entries_per_update',2)}"
            f" & {cell(r,'index_MB',2)} & {cell(r,'client_KB',1)} & {cell(r,'up_B',0)}"
            f" & {cell(r,'down_B',0)} & {cell(r,'search_ms',3)} \\\\ \\hline\n"
        )
    f.write("\t\\end{tabular}}\n\\end{table}\n")

# ----------------------------------------------------------------- figure

fig, axes = plt.subplots(1, 2, figsize=(9.2, 3.6))

for ax, col, ylabel, title in [
    (axes[0], "search_ms", "Search time, client + server (ms)", "Search time"),
    (axes[1], "response_bytes", "Response (bytes)", "Server response"),
]:
    for s in ORDER:
        d = search[search["scheme"] == s].sort_values("width")
        y = d[col].where(d[col] > 0, float("nan"))
        ax.plot(d["width"], y, marker=MARKER[s], color=COLOUR[s], label=LABEL[s],
                linewidth=1.7, markersize=5)
    ax.set_xscale("log", base=2)
    ax.set_yscale("log")
    ax.set_xlabel("Range width (keywords)")
    ax.set_ylabel(ylabel)
    ax.set_title(title, fontsize=10)
    ax.grid(True, which="major", linewidth=0.4, alpha=0.5)
    ax.grid(True, which="minor", linewidth=0.25, alpha=0.3)

axes[0].legend(frameon=False, fontsize=9, loc="upper left")
fig.tight_layout()
fig.savefig(f"{R}/fig_psi_vs_morse_rs2.pdf", bbox_inches="tight")
fig.savefig(f"{R}/fig_psi_vs_morse_rs2.png", dpi=200, bbox_inches="tight")

search.to_csv(f"{R}/figure_search_vs_width.csv", index=False)

# ----------------------------------------------------------------- figure 2: against database size

fig2, ax2 = plt.subplots(1, 2, figsize=(9.2, 3.6))

for ax, col, ylabel, title in [
    (ax2[0], "search_ms", "Search time, client + server (ms)", "Search, full range"),
    (ax2[1], "build_ms", "Cumulative update time, client + server (ms)", "Building the index"),
]:
    for s_ in ORDER:
        d = scale[scale["scheme"] == s_].sort_values("updates")
        y = d[col].where(d[col] > 0, float("nan"))
        ax.plot(d["updates"], y, marker=MARKER[s_], color=COLOUR[s_], label=LABEL[s_],
                linewidth=1.7, markersize=5)
    ax.set_xscale("log", base=10)
    ax.set_yscale("log")
    # Ticks only at the checkpoints; the default decade minor ticks collide at this span.
    ticks = sorted(scale["updates"].unique())
    ax.set_xticks(ticks)
    ax.set_xticks([], minor=True)
    ax.set_xticklabels([f"{t:,}" for t in ticks])
    ax.set_xlabel("Updates applied")
    ax.set_ylabel(ylabel)
    ax.set_title(title, fontsize=10)
    ax.grid(True, which="major", linewidth=0.4, alpha=0.5)
    ax.grid(True, which="minor", linewidth=0.25, alpha=0.3)

ax2[0].legend(frameon=False, fontsize=9, loc="upper left")
fig2.tight_layout()
fig2.savefig(f"{R}/fig_scale.pdf", bbox_inches="tight")
fig2.savefig(f"{R}/fig_scale.png", dpi=200, bbox_inches="tight")

scale.to_csv(f"{R}/figure_scale.csv", index=False)

with open(f"{R}/figure_scale.tex", "w") as f:
    f.write(
        "% Copy fig_scale.pdf into ../../Images/.\n"
        "\\begin{figure}[t]\n\t\\centering\n"
        "\t\\includegraphics[width=\\columnwidth]{../Images/fig_scale.pdf}\n"
        "\t\\caption{Cost against the size of the database, $|\\calW| = 2^{12}$, buffer\n"
        "\t$B = |\\calW|$, both axes logarithmic; every time is client and server together. Left, a\n"
        "\tquery over the whole keyword space: ${\\sf MoRSE}$ and ${\\sf (RS)}^2$ grow with the number\n"
        "\tof matching documents, while $\\Psi$ grows only with the number of epochs, that is with the\n"
        "\tupdates divided by the buffer. Right, the cumulative cost of building the index.}\n"
        "\t\\label{fig:psi-scale}\n\\end{figure}\n"
    )


with open(f"{R}/figure_headtohead.tex", "w") as f:
    f.write(
        "% Copy fig_psi_vs_morse_rs2.pdf into ../../Images/.\n"
        "\\begin{figure}[t]\n\t\\centering\n"
        "\t\\includegraphics[width=\\columnwidth]{../Images/fig_psi_vs_morse_rs2.pdf}\n"
        "\t\\caption{Search time and communication against the width of the range,\n"
        "\t$|\\calW| = 2^{12}$, $10^4$ updates, both axes logarithmic. ${\\sf MoRSE}$ and\n"
        "\t${\\sf (RS)}^2$~\\cite{RQ-DSSE_Wang22} return every matching identifier, so both grow with\n"
        "\tthe number of matches; $\\Psi$ answers with two entries per epoch whatever the range covers,\n"
        "\tand is flat.}\n"
        "\t\\label{fig:psi-vs-morse-rs2}\n\\end{figure}\n"
    )

# ----------------------------------------------------------------- workbook

with pd.ExcelWriter(f"{R}/SSEQuRD_psi_benchmark.xlsx", engine="openpyxl") as xl:
    summary.to_excel(xl, sheet_name="summary", index=False)
    storage.to_excel(xl, sheet_name="storage_and_update", index=False)
    search.to_excel(xl, sheet_name="search_vs_width", index=False)
    scale.to_excel(xl, sheet_name="scale_vs_updates", index=False)

print(summary.to_string(index=False))
print()
print(scale.to_string(index=False))
print()
print("wrote:", ", ".join(sorted(os.listdir(R))))
