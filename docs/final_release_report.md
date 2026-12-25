# Final release report (RESEARCH_PLAN5.md), run `final-20261226-01`

## 1. Verdict: RC ONLY

All technical gates passed on the RTX 4070 Ti SUPER. The stable 0.2.0 is **not** finalized because two
owner-only conditions are open: the copyright holder "taqu" is unconfirmed, and no release commit was
authorized (the manifest records a modified tree).

| Gate | Status |
| --- | --- |
| A environment and source | PASS, with a gap: the frozen Phase 7.1 reference is not on this machine |
| B correctness | PASS for every shipped configuration; `test.ps1` exits 1 on a research-only jitter check (section 3) |
| C performance | PASS |
| D documentation | PASS; attribution confirmation pending (owner) |
| E package | PASS as 0.2.0-rc.2 |
| Optional: finite ownership | retained, opt-in |
| Optional: parallel path and ownership | retained |

Artifacts (`outputs/final_release/release/`, git-ignored, local only):

    screen-space-shadows-0.2.0-rc.2.zip
    screen-space-shadows-0.2.0-rc.2.zip.sha256
    sha256 of the zip: bbb66b3896fafa429fa67cfb52392c6a638ccca4ce1f9d2da2077bace558bd07

**0.1.0-rc.1 is superseded and defective. Do not ship it.** Nothing was published, pushed, tagged or
committed. Whether it was ever distributed is unknown to me; if it was, tell its recipients.

## 2. Source and environment
* HEAD `bb4134979d647519cd5f88026977f09770b6f9e3`, **dirty**. Shader, host library, compile manifest,
  example, licence and third-party files are unchanged from HEAD. Changed: documentation, release tooling,
  package smoke test, test harness (`src/`, `CMakeLists.txt`), new test scripts. `CLAUDE.md` and
  `RESEARCH_PLAN5.md` were already changed by the owner.
* Package source digest `f4ce8fd39d021e85bbed2f01b593b6ece0b285523ef766d1ddad91695a6ceecf`; starting tree
  snapshot and hashes in `outputs/final_release/final-20261226-01/reference/`.
* Adapter: NVIDIA GeForce RTX 4070 Ti SUPER, 10DE:2705, LUID 70108 (valid until reboot), driver
  32.0.16.1088 (610.88), SM 6.6, WaveOps, lanes 32-32, Int64ShaderOps; fixed-Wave32 probe PSO created and
  run. Logical sharing width stays 64. Also used: Intel UHD 770 (8086:4680), driver 32.0.101.7092.
* Windows 10.0.26300, D3D12 runtime 10.0.26100.10068, MSVC 14.51.36231, Windows SDK 10.0.26100.0,
  DXC 1.8.0.4907 (Vulkan SDK 1.4.313.0) with validator `dxil.dll` 1.9.2602.17, CMake 4.2.0-rc2,
  Python 3.13.
* GPU state: idle desktop; utilisation 3-9 % around timing runs; clocks not locked.

### Missing reference
`outputs/phase7_1` is git-ignored and was produced on another machine; no rc archive was found on this one.
0.2.0-rc.1 was rebuilt from HEAD (labelled reconstructed). 0.1.0-rc.1 was replaced by controls: the
upstream kernel (its original path was DXIL-identical), the current source with the upstream `READ_COUNT`,
and the dispatch list without the w == 0 correction. Comparisons against the original rc.1 binaries
(its min/max kernel in particular) were **not** repeated.

### Toolchain finding
The Vulkan SDK's `dxc.exe` has no validator of its own and loads the first `dxil.dll` on `PATH`. Here that
is Nsight Graphics' 1.10, and every compile fails outside the VS developer shell. All shipped and tested
binaries were built with the Windows SDK validator. The rc.1 package smoke test would have failed on this
machine; it now compiles in the developer shell, and the README says so.

## 3. Correctness
Evidence is under `outputs/`; all D3D12 runs below had 0 debug-layer messages.

| Check | Result | Evidence |
| --- | --- | --- |
| Clean build of the frozen tree | exit 0, no warnings | `.../logs/A_clean_build.log` |
| Full regression on the frozen tree (two parts, the first interrupted by a session end) | all steps pass except jitter | `.../logs/A_baseline_test*.log` |
| Full regression on the final tree | all steps pass except jitter; **exit 1** | `.../logs/F_final_test.log` |
| 21 packaged binaries, GPU-based validation (280 jobs) and debug layer (1,960 jobs, 30 motion sequences) | 0 failures | `final_release/validation/shipping/run002` |
| Packaged parallel/owned binaries equal the ones the suites test | byte identical (14) | same |
| Short counts 12..63 (finite; 12, 13, 16, 32, 60, 63) and 128/256, flags, sizes | 708 cases, 0 failures | `phase7/correctness/run002` |
| Parallel rays vs double-precision reference (60/128/256) | 330 cases, max 0.094 LSB, 1 writer, min/max bit exact, 10 repeats identical | `phase7_1/parallel/run003` |
| Parallel 12/16/32/63 and owned 12/16/32/63 | 600 + 240 cases, 0 failures | `final_release/validation/short/run002` |
| Orthographic light direction, analytic plane and blocker | 4,500 cases, 0 wrong side, 0 missed | `final_release/validation/ortho/run003` |
| Same scenes with the uncorrected host | wrong side in 90 of 90 (the test detects the defect) | same |
| Perspective sweep through w = 0 against the geometric ray cast | 216 steps, no outlier step (MAE 0.0002-0.017) | same |
| Tight `READ_COUNT` vs upstream count | 288 bit-exact and 288 writer checks; index bounds for every count; a one-block-short control changes 14,701 pixels | `final_release/validation/readcount/run002` |
| Owned: writers, receivers, repeats | 117 cases, 1 writer; negative control sees 64,739 double writes | `phase7_1/ownership/run002` |
| Owned: +-2^20 boundary (below, at, above; both signs of w) | 64 cases 1 writer and no hole; 16 above refused | `final_release/validation/range/run001` |
| Unsupported compile configurations | 17 rejected by the shader's `#error` | `final_release/validation/negative/run002` |
| Host selection, capability absence, PSO failure, fallback | `selection_test` 0 failures | build and smoke logs |

The min/max traversal is checked for zero missed contributing samples by the Phase 6 diagnostic kernels
and writer comparisons in `test.ps1`.

### Owned scalar outliers: explained
The 2 of 53,588 receivers are one pixel, (4,37) of `dense-onscreen-65x63`, at 60 and 256 samples:
observed 0.45715, upstream-position reference 0.28784. Evaluating the owned definition (samples snapped to
the stored texel) gives 0.45715 (difference 0.0003 LSB), and the receiver read is the stored pixel. It is
the intended stored-texel evaluation, not a neighbour's value or an intersection error
(`final_release/validation/outliers_explained/run001`). The threshold was not changed.

### The failing check: jitter (not shipped)
`SSS_ENABLE_JITTER` is a research define, off in every packaged binary. Its test compares one min/max run
with one original run against the noise of one repeat. It exceeded the limit by 8 pixels on the frozen
tree (`thin-onscreen-256`) and by 76 on the final tree (`dense-onscreen-256`). Twelve repeats of each
show min/max-vs-original differences equal to original-vs-original (means 2309/2254 and 4069/4060) and no
pixel with disjoint value sets (`final_release/validation/jitter_noise`). The frozen test was not edited.

### Failures of my own tooling (fixed; runs retained)
`shipping/run001` expected early-out to write background pixels; the first ortho run put the light on the
far plane for w != 0 (the self-shadow was geometrically right); `short`/`readcount` first failed on the
validator problem. An aborted `readcount/run001` directory, holding only a generated control shader, was
deleted. A Codex review found three defects in the harness's new options (none affected results); fixed
and `ortho` and the alternating timing rerun.

### Known limitations (unchanged, documented in the package)
* Default finite kernels: overlapping writers, not repeatable; an edge column unwritten for some lights.
* Owned: opt-in; light within +-2^20 pixels; 32 lanes and Int64; values evaluated at the stored texel.
* Parallel path: w == 0 exactly; no near-parallel approximation.
* Reversed-Z only. Owned writer counts were not repeated with the edge option flags (ownership depends on
  geometry only; those binaries ran them under GPU-based validation).

## 4. Performance (RTX 4070 Ti SUPER)
Tables: `release/docs/benchmarks.md` (with the historical 4060 Ti tables, kept separate). Method: native
timestamps, complete pass, 100 warmups, 200 x 5, interleaved, five scenes at four resolutions. All nine
groups STABLE (run-median spread at most 4.8 %, A/A 0.998-1.000). Short 16 needed three attempts and short
60 two, for 1-2 cases over the 5 % spread. Raw samples: `final_release/benchmarks/matrix/run001`;
alternating-resource control: `.../alternating/run002` (same ratios).

| Comparison (geomean of 20 cases) | Ratio | Worst case |
| --- | --- | --- |
| default vs upstream, 16/32/60/63 | 0.976-0.984 | 1.00 |
| original 128/256 vs upstream | 0.971 / 0.978 | 0.985 |
| min/max vs original, same reach, 128 / 256 | 0.835 / 0.744 | 0.928 / 0.823 |
| tight vs upstream `READ_COUNT`, min/max 128 / 256 | 0.940 / 0.969 | |
| parallel vs finite dispatch at w == 0 (cost only), 60/128/256 | 0.79 / 0.73 / 0.72 | 0.83 / 0.77 / 0.76 |
| owned vs default, 16/32/60 | 1.12 / 1.19 / 1.21 | 1.29 |
| owned vs default, 128/256 min/max | 1.16 / 1.10 | 1.25 |

Retained-path gates (geomean <= 1.02, worst <= 1.05) and the min/max gain (>= 5 %) hold. Owned mode costs
time and is kept for correctness only. Memory: mask only, no extra resource; group-shared 512 / 768 / 1280
B (+96 / 160 B min/max). Thread group 64, wave 32 forced for min/max. Binary sizes 7.5-30.9 KB. CPU
dispatch list under 1 us (upstream builder only; the host wrapper and parallel list were not timed). Not measured inside a game frame; no hardware
counters.

## 5. Configuration matrix

| Configuration | Status | 4070 Ti SUPER | Intel UHD 770 | 4060 Ti |
| --- | --- | --- | --- | --- |
| Original 12..63 (default 60) | retained | tested | smoke (16, 32, 60) | rc.1 |
| Min/max 128/256 | retained | tested | falls back | rc.1 |
| Original 128/256 fallback | retained | tested | smoke | rc.1 |
| Parallel, all counts | retained | tested | smoke | rc.1 |
| Owned finite | opt-in | tested | refused (no Int64) | rc.1 |
| Jitter, 127/255, 63 as default, HiZ/half/temporal | excluded | | | |
| Other counts | rejected | tested | tested | |
| AMD, other hardware | untested | | | |

4060 Ti results are Phase 7.1's, for the same shader and host source; they were not rerun.

## 6. Package
23 files (allowlist plus `MANIFEST.json`), one `.hlsl`, no `.hlsli`, no bytecode, no local paths. Extracted
into new directories and run with `tests/package_smoke.ps1`: PASS on the 4070 Ti SUPER and on the Intel
adapter (`-NoOwned`); logs in `outputs/final_release/package_smoke/`. The bytecode built from the
extraction is identical to the validated 21 binaries.

Notices: `bend_sss_cpu.h` matches the recorded upstream hash; the Apache-2.0 text, NOTICE and the
modification statement in the shader are included. `third_party/bend_sss/PROVENANCE.md` still mentions the
GPU header and `src/`, which the package does not contain (cosmetic, left as is).

## 7. Remaining, owner only
1. Confirm (or correct) the copyright holder "taqu" in `LICENSE` and `NOTICE`.
2. Authorize the release commit; then set `VERSION = "0.2.0"` and rebuild (runbook, last section).
3. Decide on tag and publication, and whether anything must be said about 0.1.0-rc.1.

No research work is open. The jitter test's sensitivity is a test-design issue outside the product.
