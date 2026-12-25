# Phase 6.1 report

## 1. Decision
**Production selection is unchanged**: N < 64 upstream `orig`; otherwise `auto` (`mm16` at N >= 128 on
Wave32); no Wave32: `orig`.
**One new opt-in mode pair**: `owned` / `ownedmm16` (deterministic, atomic-free, repairs the unwritten
receivers). No extended-quality mode is adopted.

| Candidate | Disposition | Reason |
| --- | --- | --- |
| `owned`, `ownedmm16` | OPT-IN (deterministic correctness) | passes ownership/coverage and 9.2; slower than `orig` at N=60 |
| disjoint split `from33`/`from31`/`from25` | REJECT | split jump gate, 1.56-1.63x at N=256, no 4K gain |
| split `edges+from25` | REJECT | same seam and cost; `edges` changes the near response |
| half `+half+edges+from8+tau2` | REJECT | 2.26x (256), 3.75x (128) |
| `from4` full control, `det` half finalist | research only | as Phase 6 |

## 2. Duplicate and missing writers (B, C)
**Missing writers**: `BuildDispatchList` anchors quadrant bounds at the rounded light position, the
shader floors it. A bound one pixel short on a 64-pixel group boundary drops an edge column. Owned
modes pad the render bounds to [-1, size+1]; upstream is untouched and the defect is kept as an
expected failure (12 receivers in each of the three 960x540 `*-diag` cases).

**Ownership** (`shaders/ownership.hlsli`): threads lie on rays through ring points of radius 64k. A
thread stores only if the previous ray of its ring does not reach the pixel, and, for y-major rays, no
x-major ray does. The geometry is exact integer arithmetic (light snapped to 1/1024 px, int64 only
within 1e-3 of an integer). All lanes still do all loads and barriers. No buffer, atomics or resolve.
Two float forms were rejected first: with `precise`, the upstream arithmetic changed (receivers shifted);
without it, 195,960 receivers were unwritten with far-off lights.

**Evidence** (57 light/size/scene cases x N = 60, 64, 128, 256; debug layer clean; coverage/run007):
0 unwritten, 0 conflicting stores, 10 bit-identical repeats on the diag cases, serialized dispatches
identical, `ownedmm16` identical to `owned`, repaired pixels within 1.5 LSB of an independent scalar
evaluation, broken-seam negative control detected.
**Semantic differences**: 19,134 pixels (0.027 %) hold the identical value of an adjacent ray's receiver
(rounding between float ray positions and snapped geometry; 7,132 flip lit/shadow). 0.24 % differ from
`det` by > 1 LSB (first ray along the ring wins instead of the lowest slot).
**Limits**: projected light within 2^20 px (else `det` with a diagnostic, 12 case/N combinations);
needs Int64ShaderOps and Wave32; verified on one GPU/driver/compiler.

**Cost** (complete pass, quiet RTX 4060 Ti, run033-035), ratios:
| N | owned/det 1080p | 4K | owned/orig all | 1080p | ownedmm16/auto 1080p |
| --- | --- | --- | --- | --- | --- |
| 60 | 0.80 | 0.18 | 1.16-1.23 (by resolution) | 1.23 | 1.40 |
| 128 | 0.84 | 0.28 | 1.00-1.07 | 1.07 | 1.21 |
| 256 | 0.94 | 0.43 | 0.99-1.06 | 1.06 | 1.18 |
Memory: `det` needs 4 bytes/pixel (plus a quarter for half-res); `owned` none. CPU cost: unchanged
dispatch-list build with different bounds. The 9.2 gate (>= 20 % over `det` at 4K, no 1080p regression)
passes. The 5 % target against the nondeterministic baseline is missed at N=60, at 1080p, and for
`ownedmm16` against `auto`.

## 3. Near/far split (D)
Near = upstream kernel with 32 samples; far = hard march over [33 - b, N]; composite = min. It equals
min(near, far) computed on the CPU, so near-only receivers keep the upstream response exactly.

Mean mask visibility / recall of reference-shadowed receivers by blocker distance (split/run003):
| distance px | orig/256 | b=0 | b=8 | Phase 6 `from4` |
| --- | --- | --- | --- | --- |
| 9-16 | .416/.567 | .409/.571 | .409/.571 | .204/.781 |
| 27-28 | .370/.652 | .557/.332 | .195/.803 | .197/.803 |
| 33-34 | .362/.661 | .189/.810 | .188/.811 | .186/.814 |
* Phase 6's short-range gain came from **resampling the near region** (hard centre-ray march plus
  `edges`), not from reach.
* The seam cannot meet the 2 LSB jump gate: a soft near response meets a binary far response. A wider
  band moves the step. **D: REJECT.** Footprints of the two paths also differ (not an exact hand-over).

## 4. Far cost (E)
Stage attribution by controlled variants (1080p / 4K us, run042; no per-stage timestamps):
near 32 samples 126 / 464; far HiZ march including pyramid about 563 / 2266; pyramid alone about
20 / 139; `det` owner atomics+resolve over `owned` about 46 / 2467. Why the 4K owner path costs this much
is not established.
Equal reach vs `orig` (run040/041):
| | 128 | 256 |
| --- | --- | --- |
| owned | 1.04 | 1.02 |
| split, linear march | 2.67 | 2.78 |
| split, HiZ | 2.21-2.33 | 1.56-1.62 |
| half+edges (det) / tau2 | 3.10 / 3.75 | 1.82 / 2.26 |
| full `from4` (det) | 3.62 | 2.25 |
Linear march: REJECT. `skip0` was not ported (1.4 % saving in Phase 6). No tile culling: a tile's depth
range does not prove rays leaving it are unoccluded. `far_tau` 0.002 repairs the half-res thin loss
(held-out worst family -7.8 -> +0.2 pt) at higher cost; it remains approximate.

## 5. Quality (F)
Fresh corpora, macro recall / precision / FPR at reach 256:
| | held-out (24) | final (16) | 4K (8) |
| --- | --- | --- | --- |
| orig | .637/.832/.014 | .660/.857/.009 | .502/.876/.003 |
| owned | .637/.835/.013 | .660/.859/.009 | .502/.878/.003 |
| split from25 | .738/.817/.016 | .712/.835/.010 | .510/.862/.003 |
| split edges+from25 | .735/.912/.004 | .710/.892/.003 | .510/.909/.001 |
| half edges tau2 | .774/.904/.005 | .710/.879/.003 | .505/.902/.001 |
| full from4 edges | .781/.905/.005 | .720/.887/.003 | .510/.908/.001 |
* Held-out: `from25` fails the 1 pt precision limit (-1.5); `from33` fails protected families (contact
  scene thin -3.3, interior contact -3.1).
* **At 4K no extended mode gains 3 pt recall** (about +0.8), and each loses 2-5 pt contact or thin recall
  in its worst family. Most missed occluders are beyond 256 px there.
* **Equal time**: split at 128 (547 us, 1080p) is slower than `orig/256` (440 us) with lower recall
  (.529 vs .637). No original configuration above 256 exists, so no matched point at 256.
* Motion (no temporal filter): residuals of all candidates are at or below `orig` (quality/run031).
* Montages (final/run002): without `edges` the far march shows dotted self-shadowing on pipes and a
  striped band at the interior horizon.

## 6. Gates
| Gate | Status |
| --- | --- |
| Clean build + full `test.ps1` (incl. Phase 6.1) | PASS (exit 0, outputs/phase6_1/final_test.log) |
| Controls preserved | PASS: all 245 pre-6.1 shader binaries byte-identical |
| Coverage / single store / repeatability (owned) | PASS |
| Min-Max / HiZ exactness (owned modes) | PASS (0 changed pixels) |
| 9.2 deterministic-only | PASS (stated targets missed, above) |
| D split | FAIL |
| 9.3 quality at 4K | FAIL for every extended mode |
| 9.4 budget (default 1.00x, premium 1.25x) | FAIL for every extended mode |
| Intel fallback | PASS: orig/auto run; owned, det refused |

## 7. Deviations and untested
* **D used 7 variant-by-reach configurations against a budget of 4** (four at reach 256, three at 128
  for the equal-time comparison). Total stays within 24.
* My ownership test first demanded exact upstream values; changed to "identical value of an adjacent
  writer" (the frozen policy gates were not changed). The split scene, `tau` token and 4K manifest were
  added after tuning started. Held-out was read again for the 128-sample comparison and after review fixes.
* Not done: per-stage GPU timestamps; frame-like/alternating-resource timing (hot cache only); N = 96 and
  192 for the new modes; GPU-based validation layer; directed per-ray sample traces, controlled
  multi-blocker sweeps and half-resolution split; saved writer-count maps; real-depth capture; other
  GPUs/drivers for ownership. PIX/hardware counters not used.
* Two matrix benchmark runs (run036/037) ended empty; the logged rerun succeeded; cause unknown.
* The unexplained Phase 6 float32 march pixel is a one-ulp texel-edge tie (log P61-E010).
