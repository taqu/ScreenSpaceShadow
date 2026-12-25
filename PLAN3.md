# Screen Space Shadows — Phase 6
## Quality-Oriented Extended Screen Space Shadows
### Autonomous research, implementation, validation, Pareto selection, and integration

**Audience:** Coding agents and rendering engineers  
**Platform:** Windows x64, Direct3D 12, HLSL / Shader Model 6.6+, DXC  
**Primary GPU:** NVIDIA RTX 4070 Ti SUPER (Wave32)  
**Secondary GPU:** Intel UHD 770 (existing baseline fallback; Wave16 on the tested driver)  
**Execution:** End-to-end, unattended wherever practical.

## 0. Mission and authority

Resume the existing Screen Space Shadows repository and its completed Phases 0–5. The previous architecture-specific Phase 6 is canceled. This new Phase 6 is a quality-oriented research phase, not a vendor-specific tuning phase.

**Implement and evaluate the following product policy:**

- For requested sample count N < 64, use the original Bend Studio algorithm and preserve its established contact-shadow behavior and cost.
- For N >= 64, investigate a quality-oriented extended path. Spend the measured savings from conservative traversal acceleration on better shadow quality, not on unnecessary complexity.
- Aim to improve occluder detection, depth-edge behavior, thin-feature preservation and long-range shadow appearance at the same complete GPU processing budget as the original algorithm at equivalent reach.
- Preserve a fast equivalent-quality option and the existing upstream/reference option. An expensive higher-quality mode may be exposed separately only if its trade-off is demonstrated.
- Never force an experimental candidate into production selection merely because its sample count is >= 64. If no quality improvement passes the gates, retain the best validated equivalent-quality path for that regime.

The number 64 is the **product quality-policy boundary**, not a proven Min-Max break-even threshold, not a hardware wave size, and not necessarily 64 projected pixels.

Execute all work packages, from repository audit through final report, without requesting intermediate approval. Do not wait for PIX, hardware counters, manual image preference scoring, AMD access, or a second Wave32 GPU. Respect existing repository and operating-system permissions. Finish all independent work before reporting an unavoidable blocker.

## 1. Starting evidence (verify against the repository)

The previous final report records:

| Method | Prior decision / evidence |
| --- | --- |
| `orig` | Official Bend baseline; 1080p 79 us at 60 samples, 290 us at 256 samples. |
| `auto` / `mm16` | Accepted speed path: Wave32 and samples >= 128; otherwise upstream. Geomean GPU time -7.9% across 136 cases; about -15% at 128, -25% at 256. |
| `co8/16/32` | Rejected; no gain relative to `mm16`. |
| `orig/32+hiz/256` | Optional long-range Global Min/Max hierarchy; held-out recall 0.81 vs 0.69, but 1.43x time vs `orig/256` and 1.89x vs `auto/256`. |
| Adaptive receiver bias / thickness | Rejected; limited improvement. |
| `orig/60+edges` | Existing upstream IgnoreEdgePixels option; opt-in; held-out false positives -97%, reported recall -1.1%, no measurable additional cost. |
| Temporal reprojection | Rejected; flicker -45–85% but lag 5–17 frames versus limit 2 and 1.55x time. |

The reported full-matrix 4K medians for `orig` at 16/60/128/256 samples were 254/309/612/1149 us. These are historical measurements from hot-cache runs, not mandatory target times or per-scene predictions. Derive current budgets from fresh, paired measurements.

Known limitations:

- The accepted `auto` result was labeled inconclusive by the automated gate because a few cases exceeded the noise criterion, although identical shaders were used in those cases. The threshold was selected on the same matrix family; there were only four independent held-out cases.
- Upstream dispatches can write the same pixel more than once with different results; the projected light's own pixel may not be written. Previous validation compared individual writer records and accepted any actual writer value for each written pixel. That does not establish deterministic final output.
- The previous hierarchical path is hard-edged and unfiltered; its 0.01 thickness / 0.002 bias settings were not tuned.
- The interaction between IgnoreEdgePixels and `auto` / `hiz` has not been validated.
- The Intel UHD 770 could not create Wave32 pipelines. Retain the existing supported baseline fallback and diagnostic. Do not port the optimized algorithm to Wave16.
- PIX / hardware-counter measurements were unavailable. Do not infer cache, occupancy, or ALU utilization as measured facts.
- Prior scenes are mostly procedural boxes, planes, and slopes.

Start by reading the repository's previous phase reports, final report, integration guide, runbook, manifests, research policy, source code and raw outputs. Verify method names, command syntax, driver, shader hashes, valid sample configurations and prior evidence. If actual repository findings differ from this summary, use the verified repository facts, document differences, and proceed.

Do not reproduce the entire Phase 0–5 program. Reuse validated infrastructure and repeat only the controls and regressions needed for a trustworthy Phase 6.

## 2. Non-goals and hard constraints

- No vendor-specific shaders, Wave64 / Wave16 optimization, console integration, MSAA expansion, production engine migration or new light types.
- Keep directional lights, full-resolution final mask, existing depth conventions and shader interface unless an explicitly documented experimental path requires an additional input.
- No temporal history, motion-vector pipeline, deep learning, denoiser framework, or speculative reimplementation of rejected coherent traversal. Revisit these only in a future task.
- No unrelated global adaptive thickness/bias search. A limited, justified edge/leaf predicate adjustment may be tested within a quality candidate; all conservative bounds must remain valid.
- Do not assume additional geometry, G-buffer normals, shadow maps, a pre-existing HZ pyramid or motion vectors are present in a renderer. Label optional inputs and count their preparation cost if required for the candidate.
- Do not claim recovery of hidden/off-screen occluders unavailable from the single-layer depth buffer. A geometry ray reference is a quality oracle, not information available to the runtime shader.
- Do not convert sample count to world distance or projected-pixel reach without deriving the actual mapping.
- Do not substitute reduced reach, dropped near contacts, output blur, increased false shadows, or changed fade semantics for measured quality improvement.

## 3. Autonomous execution, experiment ledger and stopping rules

1. Audit and freeze the pre-Phase-6 implementations and evidence. Add separate Phase 6 variants. Never delete the original upstream source or silently modify an earlier benchmark result.
2. Implement, validate, benchmark and decide each work package below. Prefer small changes and reuse existing build, test and benchmark scripts.
3. Maintain `docs/phase6_status.md` and `outputs/phase6/research_status.json`, with work package, reproducible command, variant, git/source/shader hashes, input/configuration IDs, results, errors, decision and next action.
4. Save intermediate evidence under unique run IDs. Resume after interruption by checking source and configuration identities, not by blindly rerunning the whole matrix.
5. Complete independent tasks even when a dependent candidate is rejected or blocked. An experimental result of REJECT is a successful research outcome if the experiment was valid. Do not optimize for a desired conclusion.
6. Use native D3D12 timestamp queries. PIX and vendor hardware counters are optional. If they cannot be used automatically, mark those metrics unavailable and continue.
7. Do not request human approval for each work package. Only request operator input for essential missing access, hardware, permissions or data that cannot be handled independently. Provide exact commands, inputs and expected artifacts. Continue any remaining independent work first.
8. Use finite experiment budgets. Where a work package specifies a maximum, do not exhaustively cross-product all parameters. Include the baseline in screening; stop immediately for failed correctness. Promote at most two non-dominated finalists per package for expensive full tests. Use no more than 36 distinct new screening configurations across the quality candidates in packages D–F; if additional work is indispensable, explain why and cap it at six extra configurations before running them. Repeats for noise/correctness are not new parameter configurations.
9. Never treat compilation, simulated GPU timings or CPU-only tests as real-GPU validation. Never fabricate evidence.
10. Finish with a report and selectable validated modes, including an explicit no-change outcome if nothing improves the existing policy. Stop after Phase 6; do not begin another phase.

Distinguish the work status (COMPLETE, PARTIAL, BLOCKED, NOT APPLICABLE) from candidate disposition (ACCEPT, OPT-IN, REJECT, INCONCLUSIVE). If a candidate fails a gate, do not loosen thresholds after inspecting held-out results. Any methodology change requires a new declared version and clean confirmation set.

## 4. Work package A — Reproduce the controls and freeze the quality policy

### A1. Audit and baseline refresh

- Verify the official upstream source provenance and preserve its license/notices.
- Record current adapter, driver, OS, shader compiler, shader model, Wave32 PSO creation/actual lane width, logical sharing width, group size and supported configurations.
- Confirm `orig`, `mm16`, `auto`, existing edges option and existing hierarchical opt-in build and run. Repeat the prior regression tests on the primary GPU.
- Reproduce representative `orig` and `auto` timings at 60, 128 and 256 samples, plus the original hierarchical quality comparison. Explain differences from prior results; do not reinterpret historical medians as current exact per-case budgets.
- Preserve current fallback: Intel must not execute an incompatible Wave32 PSO. Run original/auto fallback correctness and representative timings if accessible. Report Intel separately.

### A2. Sample-policy separation

Introduce a clearly named selection policy with separate notions:

1. Requested sample count and actual shadow reach.
2. Algorithm/mode (original, accepted equal-quality auto, experimental extended quality, optional high quality).
3. Measured acceleration threshold, initially 128 on the previously tested Wave32 GPU.
4. Effective near/far split in actual projected-ray units, if applicable.

For N < 64, the default remains the upstream path with the same default parameter semantics and no extra pass, pyramid, mask copy, dispatch, or feature requirement. Do not automatically enable the edges option at short reach. If a separate deterministic original-compatible wrapper is accepted in package B, keep the untouched upstream selectable and explicitly report the difference.

For N >= 64, set the research/quality eligibility regime. Test thresholds 64, 96, 128 and, where supported and useful, intermediate counts. Use the original auto only where accelerated traversal is validated and useful. At 64–127 samples the original may still be the fastest traversal; quality improvement can be tested independently of Min-Max.

On hardware without the required Wave32 capability, use the validated original path for all counts by default. Refuse quality variants that require unsupported capabilities with an actionable diagnostic; no new Wave16 implementation.

### A3. Freeze datasets and thresholds

Before candidate tuning, generate versioned manifests for separate development/tuning, held-out confirmation, and final integration regression data. The held-out and final corpora must use distinct scene parameters, geometry configurations, seeds, lights, projections and camera trajectories, rather than the same image at another resolution only.

Use the previous corpus as regression coverage, not as the sole independent confirmation set. Expand to game-like procedural environments (see package C). Confirm sufficient evidence for quality and performance decisions; a minimum proposed held-out target is 24 independently generated cases, covering at least six scene families. Ensure representative sparse, dense, thin, edge-heavy and near-contact cases.

Save `configs/phase6/policy.json` and frozen manifests before evaluating candidates. Use the default gates in section 10 or document any necessary adjustment **before** observing candidate results. Freeze scene weighting, valid regions and reference thresholds. Keep held-out results out of parameter selection. Finalists are evaluated once on held-out and then on the final untouched integration regression corpus; a subsequent tuning cycle needs a new held-out set.

## 5. Work package B — Deterministic output and dispatch coverage

The quality study requires reliable final masks. Do not confuse equality of writer records with unique final pixel output.

### B1. Characterize the original

Instrument coverage using a separate diagnostic path. For every output pixel record writer count, valid writer identity or dispatch region, contribution values and whether they differ. Identify the projected-light singularity, edge clipping and dispatch-boundary ownership rules. Distinguish invalid receiver pixels (intentional neutral output) from genuinely uncovered valid pixels.

Run repeated identical inputs and compare final masks separately from writer-level equality. Retain maps of zero writers, multiple writers, unequal writers, and non-repeatable output. Verify resource state, UAV ordering and initialization. Do not assume a barrier between dispatches alone fixes multiple writers within a dispatch.

### B2. Resolve or isolate deterministically

- Prefer a mathematically justified, unique ownership rule in dispatch mapping or output store eligibility with minimal overhead. The canonical contribution must represent the same receiver and intended sampling semantics; do not choose based on the darkest result or scheduling order.
- If necessary, implement a separate deterministic reference resolve (e.g. gather contributions or select a stable writer identity with properly synchronized explicit storage) for quality research and diagnosis. Include its cost if it is used in the actual shipping candidate; a diagnostic-only reference is excluded from production timing and labeled as such.
- Explicitly define the neutral/valid policy for singularities and invalid pixels. Initialize output appropriately; do not silently mask genuine coverage defects.
- Keep `orig` reference unmodified. A deterministic implementation must have a new method ID and be compared at writer level, unique-writer pixels and ambiguous pixels separately. Prove it does not create new missing valid receivers.
- If a production ownership fix changes output or materially increases short-range cost, do not silently replace the N < 64 mode. Keep upstream default for short reach, record known ambiguity, and use a canonical reference for the extended quality study. If unique ownership cannot be certified for a proposed extended mode, do not adopt that mode as default; preserve the best earlier supported method.
- If unresolved ambiguity prevents fair quality certification, report conclusions on verified unambiguous regions and treat affected modes as conditional/inconclusive; continue independent work. Do not exclude ambiguous pixels from overall quality scores without reporting their population and a separate comparison.

### B3. Acceptance

Diagnostic coverage has no unexpected unwritten valid pixels in the new deterministic path, no overlapping conflicting writes in its final production mask, bitwise repeatability across repeated identical runs on the same GPU, and no new correctness errors. Validate 59/60/63/64 and other legal counts, odd dimensions, light direction quadrants, edges, rays at singularities and repeated frames. Record before/after ownership maps, values, timing and integration decision.

## 6. Work package C — Quality references and more representative scenes

### C1. Two independent references

Build or reuse two complementary oracles:

**R1: Exhaustive screen-space reference.** A high-precision independent full-resolution traversal of the documented sample/leaf predicate and ray interval with no acceleration. Use it to verify that Min-Max and HZ skipping do not miss contributing samples. Preserve an original-equivalent oracle separately from any new quality predicate. For an intentionally different sample pattern or predicate, compare accelerated and exhaustive implementations of that exact new method.

**R2: Geometry visibility reference.** Use procedural scene geometry and a deterministic CPU ray/triangle or other verified geometry intersection reference (or a reliable existing ray-traced reference) for the same visible receiver, directional light, ray extent and scene. For thresholded hard visibility, establish physically meaningful occlusion and classify it by whether the relevant occluder is available in the current depth representation. Use consistent self-intersection epsilon, coordinate transforms and ray units; validate with analytic cases.

Separate:
- Representable occlusion (quality target).
- Occlusion absent from current single-layer depth, including hidden/off-screen blockers (limitation).
- Uncertain/ambiguous reference regions (report separately, with counts).

R2 is an independent validation oracle, not a runtime shader input. Report overall and representable-subset metrics; do not hide failure by changing masks per candidate. If the old 0.81 vs 0.69 result is based on a different reference definition, reproduce it separately; do not mix incomparable recall metrics.

### C2. Scene families

Generate deterministic depth from original procedural geometry. Include:
- Existing plane, box, wall, slope, sparse/dense and high-frequency controls.
- Stairs, stacked geometry, thick and thin vertical blockers, fences/slats, pipes or thin cylindrical occluders, foliage-like procedural cutout geometry if faithfully represented by depth.
- Uneven terrain, cluttered interior/exterior analogues, repeated small details, oblique/grazing receivers, strong depth discontinuities, close occluders adjacent to distant surfaces.
- Blocker distances straddling proposed near/far split and requested endpoint, lights near axes and diagonals, off-screen projection, extreme perspective, camera near/far changes, odd/non-aligned sizes.
- Cases with hidden and off-screen blockers to verify proper limitations rather than false reconstruction.
- A deterministic moving camera/light sequence to inspect spatial instability and split flicker without temporal filtering.

Use synthetic textures only as appropriate for display; depth geometry is the relevant input. Do not depend on proprietary game assets. Optionally include an available authorized application capture as a real-content smoke test, not as a prerequisite or geometry truth source.

### C3. Quality measurements

Use `visibility=1` for unoccluded in comparisons, converting all mask conventions consistently. Freeze valid receivers, reference occlusion threshold(s), region masks and scene weights before tuning.

Primary indicators for representable visible-depth occluders:
- Recall (TP/(TP+FN)), precision (TP/(TP+FP)), false-positive rate (FP/(FP+TN)), false-negative rate and F1, with raw counts. Handle zero denominators explicitly; do not assign perfect scores to undefined cases.
- Report per-scene distributions and macro averages over defined cases, plus micro counts. Protect against an aggregate dominated by one dense scene.
- Contact-region and thin-object recall, depth-edge false-positive rate, flat/unoccluded false-shadow rate, far-interval recall, and near/far transition continuity.
- Continuous mask MAE/RMSE, max error and error percentiles where reference semantics are comparable. Do not equate intentional soft filtering to incorrect hard visibility. Analyze thresholded and continuous results separately.
- Shadow leakage, disconnected features, sampling discontinuities, haloing and contact losses. Save standardized error maps, masks and composited images (identical display mapping), plus frame sequences where useful.

Define the near region by the documented projected interval, using original near traversal behavior as a protected reference; define contact/edge/feature masks by geometry or frozen depth labels, independent of the candidate output. Test long-range recall at equal requested reach. Report actual clipped reach and sample/evaluation counts. A longer actual ray is not a substitute for improved recall at the same reach.

## 7. Work package D — Baseline-quality and Min-Max improvements (low-risk first)

### D1. Validate crossover threshold

Measure `orig`, `mm16` and existing `auto` at equal reach and parameters, focusing on legal configurations around 60/63/64, 80/96, 112/128 and 192/256. If an exact count is unsupported by upstream compilation constraints, report it and test the nearest legal counts on both sides.

Do not change sample layout or shadow semantics to manufacture a speed win. Check conservative predicates against R1 and writer-level outputs. Reuse the previous 4M-trial adversarial oracle and negative control (a deliberately invalid threshold must fail). Increase independent confirmation coverage.

Select the accelerator threshold only after development timing and confirm it on held-out cases. Consider a single static threshold; avoid complex per-scene runtime tuning without evidence. A/A controls and same-shader comparisons must be explained precisely. A noisy candidate is not a validated speedup.

If the old threshold 128 remains best, keep it. Do not force Min-Max at 64 simply because quality mode eligibility begins there.

### D2. IgnoreEdgePixels

Test the existing upstream option with `orig`, `mm16/auto` and existing extended HZ configurations. For short-contact mode, leave it an explicit opt-in unless the user later requests a different default.

For N >= 64:
- Verify exact upstream option and semantics; do not assume it is a universal edge rejection rule.
- Re-evaluate its false-positive reduction and recall loss on the new corpus at equal reach, accounting for ambiguous pixels and protected thin/near contacts.
- If it affects min/max bound inputs or candidate predicate, derive safety under the actual modified semantics and rerun R1 checks; compare against exhaustive *edges-enabled* reference as well as non-edges baseline.
- Examine whether it rejects true near-edge shadows. If needed, test one narrowly scoped, deterministic, confidence-aware edge policy only when failure evidence supports it. Do not start a broad bias/thickness tuning program.

Screen at most eight quality configurations in D2, including applicable controls. Deliver paired quality/time/region evidence and adopt only a validated combination.

## 8. Work package E — Improve extended visibility and far-pass efficiency

### E1. Preserve near contact range

Define disjoint near/far ray intervals, with exact attribution of boundary samples, using projected ray parameter and original footprint. Keep a near interval comparable to the established original near mask (initial hypothesis: ~32 projected pixels; test actual mapping). Never scale the protected near interval down to fit long-range work.

A long-range candidate must preserve original near contacts, avoid cracks and duplicate attenuation, and transition continuously as a blocker crosses the split. Treat the visibility/occlusion combination according to original attenuation/filter semantics; do not blindly multiply, add or double-count overlapping contributions. Test split movement, odd geometry, light projection and fade-out endpoints.

### E2. Full-resolution conservative extended path

Use the existing hierarchical min/max method as a control, not as an automatic default.

- Audit conservative pyramid construction, invalid/clear depth treatment, footprint bounds, perspective conversions, branch termination and exact leaf sampling from Phase 3. Reuse existing R1 and pyramid tests.
- Derive and implement any new conservative skip/cull against the exact chosen extended predicate. Never use a min-only or max-only pyramid as a full interval without mathematical proof.
- Compare a Wave-local extended path (if supported with the desired reach) and existing full-resolution HZ against equal-reach exhaustive controls.
- Investigate low-cost improvements to representative/evaluated leaf samples only where R2 shows a specific miss mechanism. Examples: targeted finer sampling at uncertain depth edges, conservative footprint refinement or an exact full-resolution fallback for unresolved cells. Separate changes in sampling/predicate from changes in traversal; report evaluated sample counts and actual reach.
- A new sample pattern must be deterministic; accelerated results must match its own exhaustive evaluation. Do not claim an exact original-equivalent mask for an intentionally changed quality predicate.

### E3. Reduce far-pass work

Study one variable at a time in the following priority order. Skip a variant family only with evidence that it cannot apply.

1. Reuse an existing compatible min/max hierarchy where a genuine renderer scenario supplies it. Report both incremental reuse cost and standalone pyramid construction cost. Do not claim a pyramid is free merely because it is cached in the benchmark.
2. Tile/region culling or near-result-based work elimination. Prove that a skipped tile/pixel has no required far contribution under the actual output semantics. An already-shadowed near result is sufficient only if the final combining rule makes the far contribution provably neutral (e.g. exact saturation in the defined output); otherwise continue evaluation. Count active tiles, dispatch work and construction/compaction overhead.
3. Half-resolution far evaluation only (full-resolution near and final mask remain). Use depth-aware representative selection/reconstruction or explicit full-resolution fallback around uncertain discontinuities and thin geometry. Record sample-coordinate mapping, full-resolution depth footprint, invalid pixels, odd dimensions and reconstruction cost. If coarse samples cannot prove a conservative skip, mark the mode approximate; measure the resulting recall/precision loss rather than claiming exactness. Thin occluders, holes, subpixel camera changes and near/far boundaries are mandatory tests.
4. If a promising far mode is hard-edged, test a minimal edge-aware spatial reconstruction or distance fade that improves appearance without weakening protected near contacts. Compare against its unsmoothed mode. Do not use blur to conceal false/missed occlusion; report raw visibility before filtering and final mask metrics separately.

Use at most 16 new configurations in package E (across split, culling, resolution and refinement variants); promote at most two. Reuse previously tested settings where possible. Count all new dispatches, metadata, pyramid/root generation, compaction, reconstruction, barriers, clears and extra resource memory.

### E4. Acceptance

Each exact acceleration passes R1 and coverage checks. Approximate quality variants must pass the R2 protected-region and total-budget gates, plus documented approximation limitations. Compare the existing HZ opt-in, `orig`, `auto`, and the candidate at equal requested and actual reach. Reject a speed claim if the candidate simply misses ray intervals. If a variant improves quality but exceeds the budget, keep it eligible only for the explicit opt-in frontier, not as default.

## 9. Work package F — Bounded quality composition and candidate selection

Combine only independently promising components from D and E.

- Test edges-enabled long-range Min-Max where valid, one best full-resolution extended path, one best economical far path, and a justified combination. Include the unmodified controls. No exhaustive cross-product; at most 8 new configurations.
- Confirm all exact skip predicates under combined inputs, depth scale, thickness, edge policy and reconstruction. Any extra local adaptive predicate must have conservative block bounds or fall back to evaluation.
- Compare near/far transitions at equivalent actual ray reach, final mask convention and resolution. If a new method uses a different sample pattern, report work and quality, not original-equivalence for that pattern.
- Include a budget-matched baseline with the original sampling adjusted only where legal and separately labeled (e.g. the best original sample count within the same time budget). Present this as an additional trade-off, not the fixed-reach primary comparison. Fixed-reach and fixed-budget experiments must both be available.
- Build Pareto frontiers per sample/actual-reach regime and resolution, separately for NVIDIA and any compatible GPU. A candidate dominates only when it is no worse in complete GPU time and predeclared protected quality axes within uncertainty, and demonstrably better on at least one axis. Do not collapse recall, false-positive rate and contact preservation into one unvalidated score.
- Choose quality-oriented default only from robust, in-budget, confirmation-tested modes. If no candidate meets the default gate, keep `auto` / upstream in that regime. Expose an opt-in quality tier only if its additional cost is explicitly justified by measured improvement.

## 10. Frozen acceptance gates

The following are suggested initial numeric research policies, not claims of prior measurements. Write them to the policy file before tuning; justify any change in advance based on metric semantics, output quantization or measured control noise. Never relax them after seeing candidate confirmation results.

### 10.1 Hard correctness requirements

- Native GPU execution on supported hardware, clean build, no unresolved validation errors, invalid resource access, non-finite outputs, nondeterministic conflicting writes in newly accepted extended modes or loss of valid pixel coverage.
- Original source remains selectable. New exact acceleration paths have zero rejected contributing samples vs their exhaustive reference and exact writer-level values or predeclared justified rounding tolerance (initially exact or at most 1 R8 LSB attributable to quantization). A mask-only coincidence is not proof of conservative rejection.
- Test short counts and 63/64 transition separately. For N < 64, the production default must be the prior upstream behavior (including settings, capability requirements and expected output distribution), without additional GPU passes. If a deterministic wrapper is proposed, it is separate, explicitly validated and not silently substituted.
- Retain original known limitations in reporting; do not claim the unchanged upstream algorithm suddenly became deterministic.

### 10.2 Quality thresholds for N >= 64

On the held-out representable-occlusion subset at equal actual reach, target at least one of:
- Recall improvement of 3 absolute percentage points or more, or
- At least 15% relative reduction in a predeclared meaningful false-positive/false-negative artifact rate (require a material absolute change; initial 0.5 percentage points unless a rare but important artifact is explicitly documented).

In addition:
- No more than 1 absolute percentage point recall loss when optimizing false positives, or 1 absolute percentage point precision/FPR deterioration (precision decrease or FPR increase, respectively) when optimizing recall; report all primary axes and uncertainty.
- Protected near-contact and thin-feature recall no more than 1 absolute percentage point worse than the applicable original near baseline per critical scene family. No new systematic contact loss, split seam, halo or dynamic popping; flat/unoccluded false shadows must not materially increase.
- Report overall metrics, difficult scene families, per-case tails and confidence intervals. A large recall increase achieved by marking everything shadowed fails.
- Preserve the same input information and requested ray extent; report off-screen/hidden limitations separately. Require visible practical benefit in saved masks/error maps on representative held-out scenes, not metric-only overfitting.

With small denominators or near-zero baseline errors, use absolute counts/rates with explicit uncertainty; do not divide by zero or claim relative gains from noise. Use paired scene-level uncertainty estimates (e.g. bootstrap clustered by scene family/seed) instead of treating millions of adjacent pixels as independent trials.

### 10.3 Performance budget and adoption

Use the newly measured `orig/N` complete-pass median on the same device, scene, output resolution, actual requested reach and settings as the primary budget. Compare to `auto/N` as a second, stricter reference and report the opportunity cost of spending acceleration savings.

For a new default quality mode:
- Geometric mean paired ratio of complete-pass GPU time candidate/orig <= 1.00 across the declared representative cases in that eligible regime. Require repeatable evidence within measurement uncertainty. No material >5% per-case slowdown on protected critical workloads (or select the already validated fallback there and measure actual selection overhead).
- No measurable short-range performance regression. Test original and final selection at 16/32/59/60/63 or nearest supported counts.
- Quality gates above pass on confirmation data. If the candidate improves quality within measured orig budget but is slower than auto, report the trade-off explicitly: it spends the speed path's savings, not an unconditional performance gain.
- A faster equivalent-quality method may remain the speed mode; target >=5% paired geometric mean speed improvement and no material critical-case regression above noise. Do not force adoption of a new threshold that fails confirmation.

For an optional premium mode:
- Proven, meaningful quality gain and a non-dominated time/quality trade-off; proposed screening cap 1.25x orig complete-pass time for a **new** premium candidate. Clearly report memory/bandwidth and cost. The existing more expensive HZ opt-in remains available as a historical control; do not mislabel it as passing this new cap. A candidate outside the cap is research-only unless a separately predeclared business/use-case budget justifies it.
- Never enable a premium mode automatically. Preserve compatibility diagnostics and an explicit quality/cost label.

For unsupported or unavailable hardware: report BLOCKED/NOT APPLICABLE, as appropriate. A missing optional hardware counter is not a correctness or benchmark blocker. A noisy result remains INCONCLUSIVE; do not mark it accepted merely because it looks promising.

### 10.4 Memory and integration budget

Report temporary and persistent bytes, bytes/pixel, formats, mip count, estimated traffic where justified and measured pass cost. Prefer existing allocations; require explicit documentation for any pyramid, tile list, half-resolution map, auxiliary data or full-resolution extra mask. Do not assume an engine already produces required inputs. A candidate requiring extra resources must expose them in its integration contract and count all incremental setup. No history buffers or temporal passes.

## 11. Benchmarking procedure (native timing mandatory; PIX optional)

Reuse the existing harness and raw-data schema. Add only necessary options.

### Static screening
- 1080p and 1440p; sparse, dense, edge-heavy, thin/contact cases; legal sample counts around 64 and at 128/256. Include near-only and far cases. Reduce repetitions only for quick rejection with clear margin, never for final claims.
- Reject invalid variants before timing. Interleave alternatives in a deterministic randomized or balanced sequence. Include same-shader A/A controls and record shader hashes.

### Confirmation and final regression
- Resolutions 1280x720, 1920x1080, 2560x1440, 3840x2160. Include odd-size correctness. Use legal counts around 60/64, 96, 128, 192, 256; use additional longer counts only if original/reference semantics and target reach remain valid. Manage runtime by testing all principal controls on the core matrix and a declared representative held-out matrix for finalists.
- At least 100 warm-ups (or until stable), 200 measured iterations and five independent runs per static case, using native queue GPU timestamps and completed fences. Reuse the prior verified interleaving protocol where possible. Report per-run medians and p10/p95, min/max, spread, paired ratios, and raw samples.
- Verify GPU idle/load preconditions where feasible; record contention, clock/thermal data if available, and repeat obviously disturbed runs. A reference run previously invalid due to contention is never valid evidence. If run-median spread exceeds the frozen 5% target, diagnose/repeat a bounded number of times and mark unresolved cases noisy. Do not discard inconvenient cases or average away instability.
- Complete-pass timing includes mask initialization, all required dispatches, HZ generation when not legitimately reused, tile culling, reduction, far traversal, upsampling/composition, UAV barriers and necessary transitions. Separate pass breakdown and CPU dispatch cost. Exclude resource allocation, compilation, capture, readback and diagnostics from timing. Report standalone full HZ cost and genuine pre-existing HZ incremental cost distinctly.
- Back-to-back hot-cache timings are useful but not representative of all engine frame placements. Where feasible, add a repeatable frame-like or alternating depth-buffer control to characterize cache/reuse sensitivity; label it as a separate test. Do not invent cache counters or use artificial cache flushing as a universal engine workload.
- Record separate diagnostic shader metrics: actual candidate evaluations, depth loads at source-operation level, block/cell visits and rejects with denominators, fallback reasons, tiles culled, refinement/upsample statistics, output coverage. These are software metrics, not hardware counters. Verify diagnostic mask correctness.
- Intel UHD 770: verify original/auto fallback for N on both sides of 64, verify unsupported quality modes are rejected safely, record baseline-only characterisation when available. Do not average Intel results with NVIDIA or require Wave32 execution on Intel. No AMD validation is required.

## 12. Work package G — Integration and final selection

Provide an unambiguous configuration/API contract, adapting names to the repository:

| Mode | N < 64 | N >= 64, compatible Wave32 | Unsupported Wave32 |
| --- | --- | --- | --- |
| Original | Untouched upstream | Untouched upstream | Upstream if supported |
| Fast / existing auto | Original | Validated equivalent-quality acceleration if profitable, else original | Upstream fallback |
| Quality-oriented default policy | Original; no quality work | Best confirmed in-budget quality mode if one exists; otherwise Fast | Upstream fallback |
| Premium quality (optional) | No extended path | Explicitly selected, validated non-dominated mode | Refuse or documented existing safe fallback; never unsupported dispatch |

The table specifies desired behavior, not a requirement to invent a new default even when no candidate passes. Retain existing opt-ins with clearly labeled costs and restrictions. Ensure the final policy is deterministic, inexpensive and capability-aware; avoid dynamic GPU benchmarking or silent per-frame mode oscillation in production selection.

Deliver:
- Source, HLSL, CPU dispatch integration, feature flags, configuration validation, capability checks and supported parameter ranges.
- Clear definition of requested N versus actual reach, near/far split and fallback behavior, including 63/64 and the independent acceleration threshold.
- All tests, deterministic scene generators, CPU/GPU references and benchmark tools. Add exact run commands with adapter and method selection.
- A final clean-build and full regression pass. Run prior `test.ps1` or actual repository equivalent plus Phase 6 tests; report actual exit status, run IDs and any unavailable test. Check non-Wave32 fallback and input resource prerequisites.
- Preserve licensing notices. Keep generated heavy captures/images and raw data local or archive them separately with manifests; do not commit unrelated assets. Ensure the raw outputs needed to audit accepted claims are retained.

## 13. Required final reports and evidence

Use repository-conventional paths, e.g.:

```text
docs/
  phase6_status.md
  phase6_report.md
  phase6_runbook.md
  phase6_integration.md
configs/phase6/
  policy.json
  tuning_manifest.json
  heldout_manifest.json
  final_regression_manifest.json
outputs/phase6/
  research_status.json
  coverage/
  reference/
  benchmarks/
  quality/
  pareto/
  final/
```

The Phase 6 report must contain:
1. Executive summary and the recommended mode selection table, including explicit behavior for N < 64 and N >= 64.
2. Reproduced prior controls, environment, license/source provenance, scope of unsupported hardware, exact timing boundaries and deviations from earlier evaluation.
3. Upstream ownership ambiguity diagnosis, deterministic extended-path validation, and any residual issues in original mode.
4. New reference definitions, scene split/provenance, held-out metrics with raw counts, uncertainty, protected regional results, sample/reach mapping and difficult cases.
5. Crossover threshold evidence; per-candidate hypothesis, implementation, correctness, timing, quality, memory and adoption decision. Include negative results.
6. GPU time vs recall/FPR/precision and protected-contact Pareto plots/tables at representative resolutions and sample regimes; distinguish equal-reach and equal-budget experiments. Show budgets against orig and opportunities relative to auto. Report practical before/after masks and error regions.
7. Actual default/fast/optional quality choices and why, plus numeric gates PASS/FAIL/BLOCKED/NOT APPLICABLE. Explicitly state if no new quality mode is worth adoption.
8. Reproducible commands and artifact locations, final regression status, known limitations, and any remaining operator-only steps. Do not claim optional captures were obtained if unavailable.

The runbook must contain actual, tested PowerShell commands, build and shader compilation, exact adapter selection, test, quick/full/held-out benchmark, quality reference generation, aggregation/plot generation, and resume instructions. Do not provide unimplemented placeholder CLI commands as if tested.

## 14. Definition of done

- The untouched Bend reference is preserved and short-range default behavior remains unchanged.
- The 64-sample quality eligibility policy is separate from a measured traversal acceleration threshold.
- The original write-ownership issue is diagnosed; newly accepted extended modes have deterministic valid coverage. Residual baseline limitations are disclosed.
- Existing Min-Max, edges and HZ baselines are evaluated on a larger independent corpus. At least one bounded quality-improvement experiment and one far-cost experiment have actual results or explicit unavoidable blockers.
- Every accepted method has an independent correctness/quality reference, complete native GPU timing, budget and held-out evidence. No method is accepted solely on estimated saved work or a favorable training scene.
- Validated fallback, existing fast mode and any genuinely improved quality tier are integrated and selectable; unsuccessful experiments are rejected transparently.
- Final report, runbook, source/tests/configs, raw evidence and decision ledger are complete. If no new candidate passes, the final recommendation is the existing validated path, with the research findings delivered.
- No routine manual approval or PIX capture is required. No subsequent phase is started.

**Execute Phase 6 now, from audit to final report. Do not stop after writing a plan or after an individual work package.**
