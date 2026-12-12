# Head-to-head benchmark: Ψ against MoRSE and (RS)²

`bash script.sh` builds both binaries, runs them one after the other, and writes the table, the
figure and a workbook into `results/`.

## Why two binaries

(RS)² carries its own `encryptAES`, `sha256`, `hashSHAKE`, `xorStrings` and
`generateRandom128BitKey` — the same symbols Mitra defines — so the three schemes cannot be linked
together. `main_mitra` holds Ψ and MoRSE, `main_rs2` holds (RS)². They read the same `params.h` and
regenerate the same workload and queries from the same seeds, so nothing has to pass between them.
`script.sh` runs them sequentially; running them at once would have them contend for the machine and
spoil each other's timings.

## What is held equal

- **The same underlying SSE.** MoRSE is measured through `MoRSE_Mitra/`, its Mitra instantiation,
  not its original FAST one. Otherwise the comparison would be between backends — different PRF
  constructions, different numbers of AES calls, different deletion handling — as much as between
  range constructions. (RS)² is not modular and cannot be re-instantiated, but it already uses the
  same primitives: `SHA-256(k‖c)` for the address and a SHAKE-128 mask, against Mitra's
  `SHA-256(t_w‖c‖0)` and `SHAKE-128(t_w‖c‖1)`.
- **The same collection, keyword space and queries**, generated once in `params.h`.
- **The same measurement protocol:** build (timed), measure storage, 100 untimed warm-up queries,
  then three interleaved rounds of 100 timed queries per width, reported as medians. The warm-up and
  the interleaving are not optional — a single pass through the widths reports a trend that is
  really measurement order.
- **All `U` updates on the server for every scheme.** Ψ is flushed before anything is measured, so
  its residual buffer is not sitting on the client while the others' updates are all at the server.
  That costs Ψ an extra epoch, hence an extra pair of tokens at every search — the conservative
  direction.

## What is not equal

- **Ψ and MoRSE hide their responses; (RS)² does not.** Mitra returns masked values that the client
  unmasks, so Ψ and MoRSE-on-Mitra pay a client-side unmasking pass and the server never sees an
  identifier. (RS)²'s server assembles the result set itself. That favours (RS)² on search cost.
- **The schemes store different things.** MoRSE and (RS)² store a 15-byte document identifier per
  entry; Ψ stores a pair of 4-byte ranks. Neither is padding the other's numbers, but the per-entry
  sizes are not like for like — the entry *counts* are.
- **(RS)²'s update time is not the scheme's designed cost.** Its `histUptCnt` is the `O(|𝒲|)`
  recursion of the paper's Fig. 4; §5.3 describes an `O(1)` variant that we have deliberately not
  implemented. Its *entries* per update is a fair figure; its update *time* is not.
- **(RS)² searches mutate the index**, moving results into the `T_c` archive and rotating keys, so a
  repeated or overlapping query is cheaper than a fresh one. Its timed searches are therefore in the
  warmed regime, which is also the regime where the paper's optimised `histUptCnt` would apply.

## Parameters

`|𝒲| = 2¹² = 4096` — a power of two because MoRSE and (RS)² need one, and no larger because (RS)²'s
unoptimised `histUptCnt` costs about 11.6 ms per update at that size, making a rebuild roughly two
minutes. `U = 10⁵` additions, no deletions. Ψ's buffer `B = |𝒲|`, its established design point:
`B = m` is where an update costs the one entry a per-update scheme pays.

Widths 1, 16, 64, 256, 1024, 4096 keywords.

## Outputs

| file | what |
|---|---|
| `table_headtohead.csv` / `.tex` | the summary table, Table 6 of the paper |
| `fig_psi_vs_morse_rs2.pdf` / `.png` | search time and response against range width (Figure 2 of the paper) |
| `figure_search_vs_width.csv` | that figure's data, for re-plotting |
| `figure_headtohead.tex` | that figure's float |
| `fig_scale.pdf` / `.png` | search time and cumulative update time against database size (Figure 3 of the paper) |
| `figure_scale.csv`, `figure_scale.tex` | that figure's data and float |
| `SSEQuRD_psi_benchmark.xlsx` | every raw row, four sheets |
| `mitra_*.csv`, `rs2_*.csv` | what each binary wrote |

The `.tex` floats are templates.

---

## Results (`U = 10⁵`)

`|𝒲| = 2¹²`, 10⁵ updates, `B = |𝒲|`, full-range query. These are the numbers in Table 6 of the paper.

| Scheme | Update (µs) | Entries/upd | Index (MB) | Client (KB) | Comm ↑ (B) | Comm ↓ (B) | Search (ms) |
|---|---:|---:|---:|---:|---:|---:|---:|
| MoRSE | 830.27 | 13.00 | 59.51 | 113.6 | 3 200 000 | 1 600 000 | 1 560.04 |
| (RS)² | 25 006.80 | 13.00 | 59.51 | 180.0 | 20 | 1 500 000 | 9.189 |
| **Ψ** | **16.35** | **1.02** | **4.00** | **80.0** | 1 600 | **450** | **0.426** |

### Search against range width — `fig_psi_vs_morse_rs2.pdf`

| width | 1 | 16 | 64 | 256 | 1 024 | 4 096 |
|---|---:|---:|---:|---:|---:|---:|
| Ψ (ms) | 0.230 | 0.444 | 0.446 | 0.442 | 0.442 | 0.426 |
| Ψ response (B) | 225 | 450 | 450 | 450 | 450 | 450 |
| matches | 28 | 360 | 1 583 | 6 293 | 25 074 | 100 000 |

Ψ is flat to within 4.6% for widths ≥ 16 while the answer grows 280×. The point query is the one
case that costs *less*: its terminals coincide, so one token per epoch suffices and both traffic and
time halve. MoRSE rises to 1 560.0 ms / 1.6 MB, (RS)² to 9.19 ms / 1.5 MB. At `U = 10⁵` and
`B = 4 096` the server holds 25 epochs, so a search sends 50 tokens and gets 450 bytes back.

### Against database size — `fig_scale.pdf`

| updates | 10 000 | 25 000 | 50 000 | 100 000 |
|---|---:|---:|---:|---:|
| Ψ search (ms) | 0.046 | 0.125 | 0.285 | 0.584 |
| MoRSE | 68.5 | 185.6 | 396.1 | 1 511.8 |
| (RS)² | 0.78 | 1.96 | 4.21 | 9.05 |
| Ψ build (ms) | 164 | 541 | 1 182 | 2 595 |
| MoRSE | 8 303 | 21 754 | 44 632 | 94 378 |
| (RS)² | 250 068 | 504 707 | 932 020 | 1 889 240 |

Ψ's search is **not** constant in database size and the paper does not claim it is: it grows with
epochs, `U/B`. Both it and MoRSE are linear in `U`; Ψ's coefficient is three orders of magnitude
smaller — a factor of 2 589 at 10⁵ updates. Every checkpoint of this sweep exceeds `B = 4 096`,
so all four have epochs at the server.

## Decisions a reader should know about

**The update column comes from the scale sweep, not the storage run.** A one-off build is at the
mercy of a single RocksDB compaction: the same MoRSE build measured 881, 1 460 and 1 717 µs across
three runs, while the sweep's four checkpoints agree to within 6%. The table takes the sweep's
checkpoint at the same database size.

**No winner is marked in the `Comm ↑` column.** Mitra's search token is one address per stored
entry, where FAST's and (RS)²'s is a compact tuple the server unrolls. MoRSE's 3.2 MB is therefore
its backend, not its design, and bolding a winner there would present a Mitra artifact as a MoRSE
weakness. The bolded columns are the ones that are properties of the constructions.

**Ψ is flushed before measurement** so all 10⁵ updates are at the server for every scheme. That
costs Ψ an extra epoch and so an extra token pair per search — the conservative direction. The scale
sweep does *not* flush, because it is about normal operation.

## Reproducing

`bash script.sh` does everything. The two phases of `main_rs2` can be run separately —
`./main_rs2 main` and `./main_rs2 scale` — which matters because each takes several minutes; they
are scoped apart because a `DSSE` holds its three RocksDB locks for its whole lifetime.
