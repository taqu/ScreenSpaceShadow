# Screen Space Shadows — Phase 6.1
## Deterministic Output and Hybrid Traversal Efficiency
### Autonomous engineering and bounded research instructions

**Audience:** Coding agents and rendering engineers  
**Platform:** Windows x64, D3D12, HLSL, DXC, Shader Model 6.6+  
**Optimized path:** Wave32, standard HLSL operations, NVIDIA primary; existing fallback on unsupported hardware  
**Execution:** Perform all work packages, including real-GPU validation, decisions and documentation, without routine human approval.

## 0. Mission

Resume the existing project after Phase 6. Do not repeat Phases 0–6 from scratch.

Phase 6 demonstrated meaningful visibility-quality improvements, but no new production quality mode met the processing budget. The remaining obstacles are concrete engineering problems:

1. Deterministic output currently uses an atomic owner buffer and a resolve pass, with substantial measured overhead at high resolution.
2. A known upstream off-screen-light dispatch case leaves valid receivers unwritten. The current correctness command reports but does not fail on these receivers.
3. The best quality candidate overlaps near and far traversal almost entirely. This wastes work and may replace the original soft near-shadow response with hard occlusion.
4. Far traversal remains too expensive, even when reduced to half resolution.

**Primary objective:** eliminate avoidable work while retaining the useful quality improvements and the original contact-shadow appearance. Do not invent more quality algorithms until these problems have been isolated and addressed.

**Product policy is unchanged until evidence supports a change:**
- Requested sample count N < 64: untouched Bend Studio path by default (no new passes or requirements).
- N >= 64: quality-oriented research is eligible; existing equivalent-quality `auto` remains the default until a candidate passes all applicable gates.
- Existing `auto`: `mm16` at N >= 128 on supported Wave32, otherwise original. Keep this threshold; Phase 6 already confirmed it. A threshold is not a projected distance.
- NVIDIA Wave32 is the performance target. Intel UHD 770 was Wave16 and continues to use the supported original fallback. Do not add vendor-specific kernels or a Wave16/64 port.
- The original upstream code, previous accepted implementations, and Phase 6 research controls must remain selectable and auditable.

Do not force adoption of any experiment. A measured REJECT is a valid result. If the quality mode cannot meet the budget, deliver validated infrastructure/fixes, negative results and unchanged production selection.

## 1. Starting evidence

Read the actual repository reports, source, test scripts, raw outputs, frozen manifests and policy before acting. In particular use `docs/phase6_report.md`, Phase 6 runbook/integration documentation and the previous final report. Resolve exact command names and method identifiers from the repository, not from assumptions.

Phase 6 reported (RTX 4060 Ti; previous Phases 0–5 used RTX 4070 Ti SUPER):

| Item | Prior evidence |
| --- | --- |
| Upstream ownership | Across 66 case-runs: 1,694,511 multiply written pixels, 108,571 differing writer values, 76,040 lit/shadow disagreements; up to 10,393 pixels changed between identical runs. |
| Existing deterministic `det` | Packed `InterlockedMin(slot << 8 | value8)` + resolve; repeatable, agrees with lowest-slot writer; `detmm16` matches it in tested cases. |
| Coverage defect | At 960x540, light (0.6, 0.6, 0.5), default camera: 12 valid receivers in x=959 at rows within 105–489 are not written. The existing deterministic path inherits the hole. |
| Determinism cost | Held-out ratios to orig: 1.34x at N=128, 1.18x at N=256; 4K matrix: 3.8x and 2.5x respectively. Cause not established. Owner buffer is 4 bytes/pixel. |
| Best full quality control | `det/32+hiz/N+skip0+edges+from4`; held-out N=256 recall 0.746 vs orig 0.599, precision 0.894 vs 0.810, FPR 0.0042 vs 0.0199, contact recall 0.873 vs 0.734, thin recall 0.725 vs 0.557. Final set recall 0.685 vs 0.629. |
| Full quality cost | Complete-pass ratio to orig: 1.77x (N=256), 2.73x (N=128); matrix 2.35x / 3.65x. Research-only. |
| Half-res finalist | `+half+edges+from8`; N=256 recall 0.722, precision 0.873, FPR 0.0050; time 1.31x (256), 2.08x (128); fails protected thin-family gate (-1.3 pt). |
| Edges alone | Reduces false positives strongly, but loses recall in some contact/thin families (-7/-10 pt reported); remains opt-in. |
| Threshold | Held-out mm16/orig: 0.954 at N=96, 0.917 at N=128; 96 missed 5% target. Keep 128. |
| Timing limitations | GPU was shared with desktop apps (5–35% load); many runs violated idle/noise criteria. No Phase 6 timing is a certified speed result. |
| Key omissions | Directed split-crossing sweep, soft near-response reference, frame-like timing, higher-resolution quality, real-depth captures. R1 independent CPU march had 1 unexplained float32 pixel mismatch. |

These are historical observations, not targets or certified new measurements. If repository evidence differs, record the actual evidence. Do not combine timings across GPU models as a single performance result.

## 2. Scope, independence, and execution discipline

### 2.1 In scope

- Analytic dispatch ownership and coverage.
- Removal of global output-owner atomics and full-screen resolve where possible.
- Correction of missing valid receivers as a new method ID.
- Explicit near/far ray partition and correct composition of shadow responses.
- Proven far work elimination, low-cost traversal and bounded half-resolution refinement.
- Reproducible quality, performance, memory and integration tests.

### 2.2 Out of scope

No temporal history, new adaptive thickness search, ML, spatial denoiser framework, unrelated sampling redesign, point/spot lights, MSAA, console support, AMD hardware requirement, GPU-vendor-specific tuning or engine migration. Do not revive rejected coherent traversal or change the established Min-Max threshold without a correctness-related necessity. No requirement for additional hardware or proprietary game assets.

PIX and hardware counters remain optional. Native D3D12 timestamps are mandatory for performance claims. Use the existing inspection workflow as appropriate. Do not stall waiting for a manual capture.

### 2.3 Autonomous continuation

Execute A -> B -> C -> D -> E -> F -> G. Preserve checkpoints and immutable runs. A failed dependent candidate must not block independent experiments. For example, evaluate far traversal and split semantics using the existing deterministic reference if the cheaper ownership experiment fails; do not present that as a production candidate unless coverage and all other gates pass.

Maintain `docs/phase6_1_status.md` and `outputs/phase6_1/research_status.json`. For every experiment record hypothesis, variant, source/shader hashes, exact command, manifest, settings, run ID, evidence, failures, decision and next action. Resume rather than discard completed work.

Use COMPLETE / PARTIAL / BLOCKED / NOT APPLICABLE for work package state and ACCEPT / OPT-IN / REJECT / INCONCLUSIVE for candidate disposition. A persistent external blocker is not a pass. Complete independent work before asking for operator assistance, and provide minimal exact commands and expected artifacts.

Use bounded exploration: maximum 24 new candidate configurations (variant-by-reach combinations, not repeats of the same case or required correctness/benchmark matrix). Allocate at most 6 to B, 4 to C, 4 to D, 8 to E and 2 to F integration combinations. Declare actual counting definitions and planned variants in the ledger before screening. Repeated measurements and mandatory regression of controls are not additional variants. No extra sweep after held-out failure without a new declared confirmation corpus. If budget is exhausted, finish with the best evidence, not an open-ended search.

## 3. Work package A — Freeze controls and diagnose cost

### A1. Reproduce and preserve

- Audit source provenance/license, current methods, depth coordinate and projection conventions, mask format/polarity, dispatch mapping, legal sample configurations, near and far parameters, edge handling, wave lane counts, group size and shader compilation.
- Save pre-change source and shader hashes. Verify original, `mm16/auto`, `det/detmm16`, Phase 6 full and half research controls, plus the old Phase 3 HZ opt-in. Preserve old artifacts; never overwrite earlier runs.
- Re-run existing tests and representative benchmark/quality controls at 60, 128 and 256 samples, on the available primary NVIDIA GPU. Verify the Intel fallback and capability diagnostics if accessible. Record actual GPU, driver, compiler, OS and adapter; do not require both NVIDIA cards.
- Reproduce the exact 960x540 off-screen-light coverage failure and at least three repeatable overlapping-writer cases. Save writer count/value maps, dispatch regions, sample and camera/light metadata.
- If the historical issue does not reproduce, test the exact historical configuration and shader hash where possible. Do not fabricate a failure.

### A2. Isolate complete-pass cost

Use native GPU timestamps around individual required stages on the same inputs:
1. Output/owner initialization and transitions.
2. Near traversal, including atomic owner writes when applicable.
3. Owner resolve.
4. Depth pyramid construction and synchronization.
5. Far traversal.
6. Tile classification/compaction, reconstruction, final composition and barriers where applicable.

Report the sum and independently measured complete-pass time. Explain discrepancies due to timer placement, overlap, or barriers. Measure split scopes in separate diagnostic runs if extra timestamps perturb the full timing. No GPU execution is validly timed via CPU wall clock or replay-only measurements.

Compare `orig`, `auto`, `det`, `detmm16`, `det+far`, far-only, and existing half/full controls where supported. Hold reach, depth/mask format, scene and settings fixed within each relevant comparison. Report extra bytes/pixel, buffers, dispatch counts, and GPU time by resolution. Include 1080p and 4K, N=128 and 256, sparse/dense/edge cases. Do not attribute the measured overhead specifically to atomic contention, occupancy, bandwidth or cache without supporting evidence; diagnose by controlled variants and mark unavailable counters.

### A3. Freeze evaluation policy

Create `configs/phase6_1/policy.json`. Preserve the Phase 6 tuning/held-out/final sets as regression evidence; they are no longer new independent confirmation data because Phase 6 results have been seen. Generate fresh tuning and fresh held-out manifests before tuning, with at least 24 independently generated held-out cases over six scene families and at least 12 final untouched integration cases. Include new geometry/seed/light/camera combinations, not mere resolutions of the same scene.

Declare all validity masks, quality axes, timing/comparison scopes, scene weights, thresholds and finite candidate budget before running candidates. No per-candidate masks or post-hoc relaxed gates. Reuse existing Phase 6 evaluation tools where sound. New directed ownership/split tests may use deterministic constructed cases in addition to independent scene sets.

## 4. Work package B — Atomic-free deterministic ownership

### B1. Derive ownership geometry

Inspect the exact Bend CPU dispatch list generation and GPU pixel mapping. Identify every dispatch origin, orientation/region, logical group and lane mapping, integer rounding, clipping, overlap at region boundaries and coverage singularities. Derive a mapping from candidate thread to integer output pixel, and a canonical owner function mapping that pixel to one valid candidate writer. Define all half-open boundaries and tie-breaking explicitly.

The goal is a unique writer for each intended valid receiver without global per-pixel atomics or a full-screen owner resolve.

Preferred approach, in priority order:
1. Remove overlap by a deterministic half-open dispatch partition using host dispatch generation and exact GPU predicates.
2. Keep original dispatch geometry and shared-depth reads, but apply an analytic output-eligibility predicate; only the canonical owner stores its result.
3. If those fail, test one bounded alternative: a compact boundary-only correction/ownership mechanism or an independently derived inverse mapping. Do not fall back to a full-screen per-pixel CPU lookup upload without counting CPU, memory and transfer costs; do not silently promote the existing owner-buffer path as atomic-free.

These are hypotheses, not assumptions about the actual upstream implementation. Derive the solution from source and instrumented writer records. Do not alter shared-depth loading, sample count, traversal order, fade, or valid per-writer computation to fix store ownership.

Canonical reference:
- Where possible, match the verified lowest-slot winner from `det` on pixels that have at least one original writer.
- Verify the exact slot identity and ordering, including packing range, tie handling and any stage-specific precedence; do not assume slot corresponds to a unique writer.
- Where original writer values disagree and a different canonical rule is mathematically necessary (e.g. corrected partition), document the reason, derive a stable receiver-based rule, compare to the prior canonical reference and expose changed-pixel/region statistics. Do not choose the darkest, brightest or fastest value to game visibility metrics.
- A receiver with no original writer has no previous canonical value; validate newly covered receivers against an independently evaluated reference using the intended geometry/sample convention.

Wave collectives and workgroup barriers must stay valid. Do not early-return non-owner lanes before shared loads or collective/barrier operations needed by owner lanes. Mask stores after required shared work unless safe to eliminate entire independent groups. Do not mix physical Wave32, logical sharing width and group size.

### B2. Implement separately

Create new method IDs (e.g. `owned`, `ownedmm16`; use repository conventions). Keep upstream, `auto`, `det` and `detmm16` unchanged. Ensure shared resource bindings and capability checks remain explicit.

Begin with output-store gating or dispatch correction with no extra full-resolution resource. If a correction needs a small buffer/list, record its size and cost. Do not require an output owner buffer for the preferred path; verify actual pipeline binding/allocation and compiled implementation.

### B3. Validate

Use diagnostic writer maps and independent exhaustive CPU mapping/oracles. Diagnostic atomics for counting are allowed but excluded from production timing. Require:
- Exactly one intended final writer per valid receiver once C's coverage fix is integrated; no conflicting concurrent stores.
- For invalid receivers a documented neutral initialization or no-store policy.
- Exact canonical owner identity and per-writer output on unambiguous and formerly ambiguous written pixels, except explicitly justified semantic changes reported separately.
- Bitwise repeatability of the production output on repeated identical inputs on the same GPU (at least 10 repeats for directed failure cases, including different command submission/dispatch schedules if those are semantically equivalent).
- Coverage and ownership for odd/non-aligned dimensions, very small sizes, light quadrants, near-axis and exact-boundary lights, projected light on pixel centers and between pixels, far/off-screen projections, reversed-Z if supported, and legal sample configurations around 64/128/256.
- Standard D3D12 checks, no out-of-bounds stores, no invalid synchronization, no dependence on write execution order.
- `ownedmm16` vs `owned` at equal reach: zero missed contributing samples and exact output (only predeclared rounding tolerances allowed).
- Add a negative control that intentionally breaks a boundary/ownership predicate and is detected by the new tests.

B may proceed to C before the exact coverage gate closes. Do not declare production-ready until B+C pass. Measure the complete cost relative to `det`, `orig`, and `auto`, especially 4K. Do not claim global atomics or resolve are the sole bottleneck unless isolated evidence supports it.

## 5. Work package C — Fix uncovered valid receivers

### C1. Root cause, not a mask workaround

Reproduce the known right-edge failure with the exact Phase 6 case:
- Resolution 960x540.
- Light (0.6, 0.6, 0.5), default camera.
- Reported 12 valid unwritten receivers in column x=959, with rows within 105–489.

Determine whether the failure arises from dispatch bounds, integer rounding, clipping, region enumeration, sample mapping or another factor. Identify every affected receiver and reason for exclusion. Sweep both signs of light direction, all viewport edges/corners, off-screen and near-axis cases, multiple aspect ratios and resolutions. Include light singularities and invalid/background receivers.

A neutral mask clear value does not constitute coverage for a valid receiver. Use a documented reference calculation when a receiver should have a shadow sample sequence. Define the intended behavior at the projected light's own pixel independently (it may be intentionally neutral only when justified).

### C2. Fix and test

Prefer a mathematically correct dispatch bounds/partition fix integrated with B. If necessary use a bounded boundary-only repair, with ownership and cost explicit. A corrected method must have a new ID; do not silently edit the official upstream reference.

Make `writers_zero` on any unexpected valid receiver a hard failure in the candidate correctness command. Also fail on unexpected multiple final writers, unstable output, invalid values and oracle mismatches. Keep the known upstream defects as explicit expected-failure characterization, not an exception for a new candidate.

Add directed tests for the exact failure and generalized edge cases. Verify every repaired pixel against an independent high-precision or scalar calculation of the intended ray/sample semantics. If that reference cannot define the value, report the case as unresolved and do not certify coverage.

Require zero unexpected unwritten valid pixels and zero conflicting final stores on the full coverage regression for any newly accepted deterministic mode. Save maps, counts, before/after values and exact root cause. Continue with other independent experiments if the fix fails; no extended default may inherit this unresolved hole.

## 6. Work package D — Disjoint near/far intervals and soft contact semantics

The Phase 6 `from4` variant starts far traversal close to the receiver and overlaps the near pass substantially. Its hard-visibility reference cannot establish that the original soft contact/fade behavior is preserved. Fix this evaluation gap before accepting a quality mode.

### D1. Define common ray parameter and sampling contract

Derive actual ray parameterization for near Bend samples and far projected traversal. Document pixel center, projected distance, depth space, perspective-correct depth interpolation, sample footprint, clipping, actual endpoint, and mapping from user sample count N. Do not simply assume N equals pixels, or that the original sample sequence and far DDA visit identical points.

Define a protected near interval [0, s) and a far interval [s, L], with explicit endpoint convention and sample/footprint ownership. The nominal start around 32 projected pixels is a starting hypothesis; inspect the actual original configuration. Handle rays shorter than the split, viewport exits, partial cells/footprints, horizontal/vertical rays, floating-point ties and light singularities.

The near and far traversal must not evaluate the same interval redundantly. A narrow deliberate dual-evaluation band is allowed only if mathematically justified for seamless blending, explicitly bounded, measured and reported. Do not preserve the current broad `from4` overlap under a different name.

### D2. Preserve the near response

- Use the selected original-equivalent near path with exactly documented original hard samples, soft attenuation, weighting and fade/edge behavior. Keep its output separately observable in diagnostics.
- Define far contribution and final compositing semantics explicitly, with no double counting of the same evidence. Do not blindly multiply visibility or take minimum of two masks without explaining what their values represent.
- Establish an independent non-accelerated split oracle implementing the same near response, far predicate, interval boundaries and composition. Validate exact accelerated traversal against that oracle; compare original near response continuously as well as binary visibility against geometry.
- For a receiver with only near contributors and no far contributors, require the final response to equal the intended protected near-only response within justified rounding.
- For a blocker moving across s, the final response must not disappear, duplicate attenuation, or exhibit a new discontinuity beyond the frozen reference policy. A far hard-visibility hit must not globally overwrite the original near fade for the same near-only occluder.
- If a truly disjoint interval loses much of the previous quality gain, determine whether the Phase 6 improvement came from resampling the near region rather than extended visibility. Report this explicitly; do not restore full overlap merely to match aggregate recall.

### D3. Directed split-crossing evaluation (mandatory)

Generate parameterized scenes with one blocker moved in finely spaced increments across the near/far split, at distance just below, exactly at and just above it; test small/large/thin blockers, edge footprints, multiple blockers on each side, a near-only and far-only blocker, oblique projective depth, camera subpixel motion and light movement. Include full and half-resolution paths where supported.

Save per-pixel raw near mask, far contribution, final mask, reference and error maps; plot the response of selected receivers versus blocker distance. Record exact candidate sample/interval traces on representative rays. Include continuous mask MAE/max error, contact-region error, hard visibility metrics, transition jump and time-series residual. Inspect automated montages from every critical family, not just one example. Human preference tests are not required.

Freeze the split-reference semantics and thresholds before tuning. Suggested gates: near-only response exact or within 1 R8 LSB attributable to documented rounding; no new missing blocker for directed split cases relative to the non-accelerated oracle; no new seam or transition jump above an initial 2 R8 LSB excess over reference (adjust only before candidate evaluation if the documented hard visibility reference itself has a legitimate step). Use float values when available. Compare spatial stability under motion without temporal filtering.

Only promote genuinely improved and validated interval/composition methods; if no method preserves near response, retain the existing full quality path as research-only and document why.

## 7. Work package E — Reduce far traversal cost

Use the disjoint split from D where valid. If D is rejected, use a documented common interval/predicate control for independent efficiency tests; do not present these as solved final composition.

### E1. Exact far work elimination

Study tile-level and receiver-level culling before approximate reconstruction.

- Use existing `skip0` as a control; rederive its correctness under D's final composition. A near-saturated receiver can skip far only if any possible far response is provably neutral under that exact compositing rule.
- Evaluate a simple fixed tile classification (initial 8x8 or 16x16) using valid receiver coverage and provable need for far work. Tile-wide skip is legal only if every relevant receiver's far contribution is neutral/unnecessary under the chosen output semantics. A tile's current min/max depth alone is not a proof that rays leaving it encounter no occluders.
- Prefer direct dispatch with an inexpensive uniform tile reject before adding compaction/indirect dispatch. If a tile list is tested, include classification, append/prefix/compaction, synchronization, indirect argument construction and dispatch overhead; count actual active tiles and coverage.
- Do not rely on inactive lane masks as a cross-wave mechanism or introduce divergent group barriers.
- Compare output bit-for-bit (or predeclared justified tolerance) against an uncullled control with the same predicate, intervals and composition. Count tiles rejected, receivers skipped, evaluations, and missed contributing work; require zero false rejects. Include dense shadows, mostly lit scenes, thin features, invalid pixels and mixed tiles. Add an intentional unsafe cull negative test.

Reject a culling mechanism if it saves evaluations but not complete-pass time. Do not spend significant effort on complex scheduling unless measured benefit justifies it.

### E2. Choose low-cost traversal for each legitimate regime

Phase 6 indicated the full linear path was expensive at N=256 but HiZ may offer little benefit at shorter reach. Compare linear far march, existing global hierarchy and a bounded hybrid/early level policy at equivalent actual intervals and leaf predicate. Do not alter sample coverage or filtering to manufacture a speed result.

- Measure the far pass and the complete pipeline, including pyramid build. Distinguish standalone HZ from genuine renderer-provided compatible HZ reuse; verify min/max semantics and footprint validity. Cached benchmark data is not free renderer HZ.
- Reuse existing exact reduction/oracle tests. If a min-only/max-only hierarchy or changed max mip is evaluated, prove conservative rejection for the actual predicate and ray intervals; fallback to leaf evaluation on uncertainty.
- Use a simple static mode selection at a measured crossover if justified. Do not revisit the prior near `mm16` threshold, add per-vendor kernels, or introduce per-frame benchmark-driven selection.

### E3. Half-resolution far path (bounded repair)

Full-resolution near and final output are mandatory. Use existing half-res finalist as a control. Investigate whether an inexpensive targeted full-resolution fallback can recover the small but unacceptable thin-family regression without consuming its time advantage.

- Document half-res sample/representative-to-full-res mapping, coverage at odd sizes, depth footprint, upsampling/reconstruction, far interval and valid/invalid receiver handling.
- Prefer depth-discontinuity/confidence-based selection of only genuinely uncertain receiver groups. Test one simple threshold or existing fallback policy; avoid a broad parameter sweep. Report percentage of full-resolution fallbacks and their spatial distribution.
- If coarse data cannot conservatively exclude a contribution, mark approximation as such or evaluate at full resolution. Do not label approximate reconstruction as exact.
- Protect Thin Geometry and Contact Recall using fresh held-out families. Inspect thin pipes, fences, gaps, a one-pixel blocker, strongly differing depths within a half-res footprint, light/camera motion and split crossing.
- Include the cost of all additional textures, fallback kernels, masks, reconstruction/composite and pyramid. No post-filtering to conceal missed occluders.

Promote at most two far-path finalists (one exact/full, one approximate/half). If half-res fails protected quality or a useful budget, reject rather than repeatedly tune.

## 8. Work package F — Combine and decide

Combine only individually justified pieces. Use the best B+C ownership method (or the deterministic control solely for research), best D split, and best E candidate(s). Maintain exact and approximate variants as separate registered modes.

Perform the following comparisons at the same actual reach, receiver set, output format, depth and scene:
- Untouched original and accepted auto.
- Existing `det` / `detmm16`.
- Phase 6 full and half research controls.
- New deterministic-only mode.
- New disjoint full and/or half extended pipeline(s).

Provide an ablation table:
- Ownership/coverage only.
- Split/composition only.
- Far traversal/culling only.
- Final combined.
Use controlled pairs; if a component cannot be isolated without changing semantics, explicitly explain that interaction.

Also compare at a **genuinely matched GPU time budget**. The Phase 6 example `orig/256` (340 us) vs `full/128` (481 us) was not equal-time; do not use it as proof of equal-cost quality. Select legal original/auto sample/reach configurations under the measured candidate budget; compare quality, time and actual reach with appropriate uncertainty. If no measured configurations match within a predeclared tolerance (initially 5%), report an interval/bracket and Pareto frontier rather than calling it exact budget-matched. Equal-reach and equal-budget comparisons are separate.

Do not adopt a method solely on aggregate hard recall. Validate soft near response, coverage, region-specific metrics and output stability as well as hard visibility. If the disjoint mode loses the prior quality gain, identify the source (overlap, different near sampling, edge behavior) and use the existing best validated path instead.

## 9. Quality references and acceptance policy

Reuse Phase 6 R1 (independent exhaustive screen-space evaluation) and R2 (CPU geometry rays), with the new continuous split/near-response oracle from D. Before new claims, investigate the one unexplained float32 mismatch in Phase 6's independent CPU march. Report reference arithmetic, tie/threshold conventions and any demonstrably equivalent rounding; do not simply ignore it. An unresolved mismatch must remain a failing/inconclusive case for any relevant exact-traversal claim.

For R2, classify representable occlusion, hidden/off-screen occlusion and uncertain reference regions separately. Freeze valid receivers and region masks independent of outputs. Report full data including ambiguous legacy output regions; compare new unique ownership against canonical reference and newly covered pixels separately. Do not hide the right-edge hole through mask exclusion.

Use macro scene metrics and raw TP/FP/FN/TN, recall, precision, FPR, F1 as appropriate, and contact/thin/edge/flat/far region metrics. Include continuous mask comparisons, split traces, motion sequences and standardized montages. Use clustered/paired scene-level uncertainty, not an assumption that all pixels are independent.

The following are proposed initial gates. Freeze in the policy before candidate tuning; justify changes only beforehand. Keep Phase 6 quality/performance targets where applicable.

### 9.1 Hard gates (all newly adopted modes)

- Clean build and real supported GPU execution; no invalid accesses, shader synchronization errors, invalid output values or unresolved regressions.
- Original mode preserved byte-identically where practical (same source/settings and shader binary if same build chain). Short-range production default for N < 64 unchanged, with no extra feature requirements or passes.
- B+C: zero unexpected unwritten valid receivers, zero conflicting final stores, bitwise repeatability on identical inputs. A repaired receiver has an independent expected result.
- Exact Min-Max/HZ/culling paths: zero missed contributing candidates relative to the appropriate exhaustive predicate and exact ownership/mask output, with only predeclared justified rounding where applicable.
- D: no unaccounted broad overlap or missing interval; preserve protected continuous near response; pass directed split-crossing and soft-fade tests.
- Approximate paths: declare approximation and pass protected-region and quality gates. Do not claim exact equivalence.
- Capability selection: no incompatible Wave32 pipeline dispatch. Intel retains original fallback and diagnostic behavior.

### 9.2 Deterministic-only adoption

Goal: remove full-resolution global owner atomics/buffer and full-screen resolve while meeting ownership/coverage requirements.

Suggested engineering gate: reduce complete deterministic-pass GPU time relative to prior `det` by at least 20% at 4K on representative cases, with no new material regression at 1080p. Report absolute time, bytes saved, CPU cost and comparison to `orig` / `auto`. Separately aim for within 5% of the corresponding nondeterministic baseline at equal settings (a target, not a presumed guarantee).

An independently useful corrected ownership path that is deterministic but slower than orig may be retained as an explicit correctness-oriented mode, with clear measured overhead; it does not automatically replace the short-range default or qualify the extended default. If it fails correctness, it is research-only regardless of speed.

### 9.3 Extended quality adoption

At equal requested and actual reach, compared with original on fresh held-out representable receivers, require:
- >= 3 absolute percentage points recall improvement OR >= 15% relative reduction of a predeclared meaningful artifact error rate (initial minimum absolute change 0.5 pt unless rare important artifacts were justified beforehand).
- No more than 1 absolute pt adverse change in the complementary primary metric (recall loss when optimizing false positives, precision loss/FPR increase when optimizing recall).
- No more than 1 absolute pt contact/thin recall loss against the appropriate original control per protected family; pass continuous near and split gates.
- No systematic increase in flat false shadows, thin-feature loss, halos or boundary artifacts. Report visible examples and per-family tails, not macro averages alone.
- Compare to Phase 6 full/half research controls and quantify retained quality benefit. Aim to retain at least half of the Phase 6 controls' measured recall gain on the same new corpus when targeting recall, but do not preserve a gain caused by invalid near overlap as a mandatory target. Prioritize valid split semantics and report any difference. This is a diagnostic engineering target, not permission to weaken the hard quality gates.

### 9.4 Complete GPU budget

All ratios use newly measured, paired complete-pass timing on the same GPU, same input, same reach and declared settings.

New quality default: geometric mean candidate/orig <= 1.00 in each regime proposed for adoption; no critical workload >5% regression beyond noise unless a static validated fallback excludes that workload with measured cost. Report candidate/auto explicitly. Gate independently at 128 and 256 samples and at eligible shorter legal counts; prefer a limited adopted regime over a global noisy average.

New optional premium: meaningful quality gain, non-dominated trade-off and <= 1.25x orig complete-pass ratio, as in Phase 6, with explicit additional memory/cost and no automatic selection. Historical research opt-ins may remain labeled with their actual higher cost. No extension default if ownership, coverage, split or quality gates fail.

At 256 samples, an initial intermediate milestone is to bring the previous half/full candidates toward the 1.25x premium budget (the historical half ratio was 1.31x and full 1.77x, both provisional). At 128, reject early if the fixed setup cost cannot be recovered. Do not force a premium/default at every N >= 64; the product boundary only establishes eligibility.

Any speed/quality claim with unresolved timing uncertainty is INCONCLUSIVE, even if estimated savings are large. Preserve prior validated selection. Clearly slower candidates may be screened out with robust evidence; label indicative results if control conditions are noisy rather than claiming certified ratios.

## 10. Native benchmark and regression protocol

### 10.1 Performance validity

Phase 6's GPU contention prevented validated speed claims. Take this seriously without making external tooling a blocker.

- Select actual GPU explicitly. Identify competing load using available read-only tools; use a quiet execution window when available. Do not terminate user applications, change drivers, request expanded permissions or modify system-wide state.
- Preserve the Phase 6 idle-load policy (15% limit if reliably measurable with the existing harness) and A/A controls. Record sampling method, pre/during/post conditions, clocks/thermal data if available. If reliable load measurement is unavailable, declare the limitation and use repeated paired controls; do not claim a measured idle percentage.
- Interleave variants with repeatable balanced/random order, same shader hashes for A/A, same data, resource allocation and queue. Use completed GPU timestamps/fences, 100 warmups or until stable, 200 iterations x 5 independent runs for confirmation. Screening may be shorter; report it as such.
- Preserve the 5% run-median spread criterion for non-tiny timings. Repeat noisy/contended runs up to two additional independent batches if conditions improve. If still noisy, mark those cases inconclusive, retain raw data, and continue other work. Do not wait indefinitely for idle desktop state or cherry-pick favorable runs.
- Native complete pass includes mask/owner initialization, near writes, resolve, all required HZ construction, culling, partial/full far processing, fallback, upsampling/composite, resource barriers/transitions and any required extra pass. Separate CPU dispatch-list cost and CPU/GPU transfer for new mapping data. Exclude compilation, allocation, readback, diagnostics and GPU capture from timed region.
- Record absolute us/ms, paired ratios, per-run medians, p10/p95, min/max, spread, A/A deviation, environment and raw samples. Report per-scene and per-resolution results, not a pooled ratio across GPUs.
- Run a repeatable frame-like or alternating-depth-resource control if practical to characterize cache sensitivity, alongside hot-cache timings; define what differs and include required generation/transition work consistently. Do not represent it as a production engine measurement. If unavailable, explicitly label hot-cache-only limitations.

### 10.2 Required matrix

- Core performance: 720p, 1080p, 1440p, 4K; N=60, 64 or nearest legal boundary counts, 96, 128, 192, 256 as supported; sparse/dense/edge-heavy/thin/contact and representative scenes. Use focused 1080p/4K screening, then full matrix of controls and finalists; avoid exhaustive tuning cross-products.
- Ownership and coverage stress: odd and very small dimensions, arbitrary aspect ratios, exact boundaries/off-screen, both viewport ends, moving light and projected-light singularity. Test 63/64 if legal, otherwise nearest legal below/above and test host policy for 63/64 directly.
- Quality: at least 1080p plus 1440p and 4K representative cases for finalists (including thin and split), fresh held-out and final independent corpora, directed split sweep and motion. Do not certify only low-resolution quality for a default selected at 4K.
- Existing previous corpus: run full regression as repository supports; preserve phase run IDs and command exit status.
- Intel: verify original/auto fallback, no unsupported mode creation/dispatch, and representative correctness. Existing primary NVIDIA results remain valid independently of unavailable secondary hardware. Do not average GPU models.
- Optional authorized real-depth/capture smoke test, if already available; no proprietary assets or mandatory manual capture. This is not a geometry truth oracle.

## 11. Work package G — Integration and final report

### G1. Production selection

Keep original, previous auto and research controls selectable. Adopt only independently validated new method(s). Default:
- N < 64: original, unchanged behavior/cost.
- N >= 64: best confirmed in-budget quality mode if all gates pass for its regime; otherwise the previous auto.
- Unsupported Wave32: existing verified original fallback; reject unsupported explicit modes with diagnostic.
- Optional deterministic correctness mode and/or premium quality mode only when their individual gates pass. Research-only candidates clearly labeled and never silently selected.

Provide validated method capabilities, legal parameter ranges, required resources, memory, near/far mapping, mask polarity, mode selection rules, fallback diagnostics and integration order. No dynamic per-frame timing selection. Preserve existing upstream source notices and old method identifiers.

### G2. Final validation

- Clean build in empty build directory using actual repository toolchain; existing tests (e.g. `test.ps1`) plus Phase 6.1 tests including zero-writer hard failure and intentional negative controls. Record exact exit codes.
- Repeat final native benchmark and quality confirmation, archive run manifests/raw files, compare against Phase 6 controls.
- Review HLSL/CPU dispatch changes for off-by-one, signed/unsigned conversion, out-of-range shift/pack, identity ties, wave/barrier participation, depth bounds, split precision, output initialization, resource barriers and stale data. Perform at least one structured code/algorithm review and rerun affected tests after fixes. Do not certify stale pre-fix evidence.
- Document what has not been tested. No unverifiable claims of PIX counters or engine compatibility.

### G3. Required artifacts

Adapt paths to repository conventions:

```
docs/
  phase6_1_status.md
  phase6_1_report.md
  phase6_1_runbook.md
  phase6_1_integration.md
configs/phase6_1/
  policy.json
  tuning_manifest.json
  heldout_manifest.json
  final_regression_manifest.json
outputs/phase6_1/
  research_status.json
  coverage/
  ownership/
  split/
  benchmarks/
  quality/
  pareto/
  final/
```

The report must contain:
1. Executive summary, actual accepted chain/default selection, and explicit no-change decision if appropriate.
2. Root cause of duplicate and missing writers, canonical mapping derivation, coverage/ownership fixes, direct-store vs atomic/resolve evidence, deterministic output and hard test gates.
3. Actual near/far interval math, composition/soft response semantics, overlap removal, directed split traces and results.
4. Cost breakdown and ablation at 1080p/4K, far culling/refinement metrics and rejected variants. Include diagnostic versus native timing scopes.
5. Equal-reach and genuinely matched-budget Pareto comparison, held-out and final quality metrics, protected family results, images and uncertainty, phase deviations and actual timing validity.
6. Required gate statuses PASS/FAIL/BLOCKED/NOT APPLICABLE, candidate disposition, memory and integration constraints, supported and untested hardware.
7. Exact commands and evidence paths, raw artifacts, reproducibility manifest, final clean build/regression results, residual operator-only tasks if any.

Runbook: actual tested PowerShell commands for build, adapter/mode selection, coverage reproduction, ownership tests, split/reference generation, quick/full benchmarking, quality aggregation, final report and resume. Do not invent unsupported CLI arguments or provide placeholders as tested commands. Preserve all evidence needed to audit accepted claims; large generated outputs may remain ignored by git but archive them or provide exact regeneration instructions.

## 12. Definition of done

- Each A–G work package has measured results or a documented unavoidable blocker, with independent work completed; failed candidates are transparently rejected.
- Old original and auto controls remain functional. No routine PIX/counter dependency.
- Known coverage defect is reproduced and investigated; a new adopted deterministic mode has zero unexpected missing/duplicate writers and stable output, otherwise no claim of resolution.
- Atomic-free or lower-cost ownership is tested and its actual full cost/memory compared to prior det. No performance claim based only on removing a shader instruction.
- Near/far overlap and soft-near quality are tested via directed independent reference and boundary sweeps; do not label hard-mask recall alone as contact-quality success.
- Exact/approximate far-cost experiments are bounded and measured; culling is proven conservative where called exact.
- Adopted quality mode meets fresh independent correctness, quality and native complete-pass budget gates in its selected regime, or existing production selection stays unchanged.
- Final source, tests, reports, runbook, raw evidence and integration configuration are delivered. No subsequent phase is started automatically.

**Execute Phase 6.1 now. Do not stop at a plan, an individual package, or an unavailable profiler. Do not claim success for an unmeasured or uncertified optimization.**
