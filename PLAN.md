# Screen Space Shadows — Autonomous End-to-End Implementation and Research Instructions
## Phases 0–5 | Wave32 | Windows / D3D12 / HLSL

**Audience:** Coding agent with access to the project repository and the established GPU inspection environment.
**Progress:** (evidence in `docs/`)
- [x] Phase 0 — baseline and profiling (hardware counters unavailable, per PLAN2.md)
- [x] Phase 1 — wave-local min/max (ACCEPT via `auto` selector)
- [x] Phase 2 — coherent traversal (REJECT)
- [x] Phase 3 — global 2D hierarchy hybrid (REJECT as default, opt-in mode)
- [x] Phase 4 — adaptive thickness and bias (bias REJECT, upstream edge option opt-in)
- [x] Phase 5 — temporal stability (REJECT) and final integration

**Mission:** Execute the entire research and implementation program, from the original baseline to a validated, selectable screen-space shadow implementation and final evidence-based recommendation.
**Authority:** This is the master execution brief. It supersedes older instructions to stop after an individual phase or wait for approval at phase boundaries. The original Phase 0 technical requirements are included below.

## 1. Project objective and constraints

Build on the publicly released Bend Studio screen-space shadow technique (SIGGRAPH 2023). Preserve its near-field detail and original depth-sharing approach where useful. Investigate whether conservative wave-local 1D min/max bounds, coherent traversal, and optional global 2D hierarchical depth can improve performance or extend reach. Adaptive thickness/bias and temporal stabilization are separate quality interventions, not substitutes for traversal correctness.

- Primary target: Windows x64; D3D12 / HLSL, DXC, Shader Model 6.6 or later for the optimized compute path.
- Target optimized hardware wave width: exactly 32 lanes. Use standard HLSL operations, not vendor-specific intrinsics or vendor-specific shader code.
- NVIDIA discrete GPU (RTX 4070 Ti Super when available): primary correctness and performance target. Intel iGPU: secondary correctness and performance characterization if available and compatible. Do not require AMD, Wave64, other console hardware, or a dedicated cross-vendor optimization phase.
- Test the Intel adapter explicitly, not just the default adapter. Capability incompatibility or access restrictions must be reported, not worked around by an untested wave mode. Do not claim universal compatibility or that untested AMD hardware works.
- Preserve official reference source and semantics, including its logical workgroup/sample-sharing width. The original baseline is exempt from the optimized path's Wave32 requirement when the reference does not require a hardware wave width. A 64-thread logical group must not be treated as one hardware wave on Wave32.
- Separate logical sharing width, physical wave width, group size, and projected reach. Select group size (32, 64, 128 where valid) via local experiments rather than changing the ray layout silently.
- Start with directional lights, single-sample depth, full-resolution shadow mask; do not add unrelated light types, a complete engine, or API ports.
- Near/mid/far nominal projected regions (~16–32, ~32–64, ~64–256 pixels) are hypotheses, not hard-coded boundaries or sample counts. Use measured results and explicitly define distance in projected screen pixels (and clipping), not arbitrary iteration count.
- No screen-space technique can recover occluders absent from the current depth representation. Do not claim full ray-traced shadow equivalence.
- Keep original baseline selectable. Keep accepted optimization stages individually switchable. No irreversible changes to user files, no expansion of system permissions for profiling, and no unrelated changes to GPU drivers or project configuration.

## 2. Autonomous execution contract

1. Read repository instructions and audit existing implementation, build/runtime tools, source licenses, adapters and installed inspection tools. Reuse existing work; if a previous phase already exists, verify its evidence and rerun only necessary validations rather than rewriting it.
2. Execute phases 0 → 1 → 2 → 3 → 4 → 5 in sequence. Do not stop after producing a plan, code, a build, or an intermediate report. Do not request routine approval at a phase boundary. Use available GPU inspection and profiling workflows as appropriate.
3. Maintain `docs/research_status.md` and a machine-readable `outputs/research_status.json` with phase, experiment IDs, source/shader hashes, data manifests, commands, outcomes, accepted predecessor, blockers and next action. Update at each completed experiment and phase. Support resuming after interruption without overwriting validated results.
4. At every phase, implement, build, validate, measure, analyze, decide, and record findings. Freeze the accepted predecessor. Never overwrite a baseline output with candidate output.
5. A candidate is optional; a defensible experiment and decision are mandatory. A correctly rejected optimization is a valid research outcome. If it is slower, less robust, or inconclusive, preserve the last accepted implementation and proceed to the next phase using that implementation, adapting dependent experiments. Do not force adoption to meet a roadmap.
6. If a later phase requires a rejected prerequisite, use the nearest valid predecessor and perform a bounded non-dependent experiment where meaningful; otherwise report that experiment as dependency-blocked or not applicable with evidence. Continue independent work.
7. If correctness, GPU access, official source, or another essential gate is blocked, complete all independent coding, tests, automation, and documentation first. Do not move an invalid or unmeasured candidate into the accepted chain. Only request human input for a genuine blocker that cannot be solved with existing tools/permissions; give exact minimal steps, commands and expected artifacts. After receiving them, resume automatically. Do not fabricate results or mark an unexecuted phase as successful.
8. Do not start an open-ended search: use the staged experiment budgets below, early reject invalid variants, and record untested combinations. Finish all phases, consolidate outputs and stop at the final report, not at a preliminary recommendation.

### 2.1 Phase state and candidate decision

Keep these independent:

| Phase execution status | Meaning |
| --- | --- |
| COMPLETE | Required experiment, correctness/performance evidence and decision available, even when all candidates were rejected. |
| PARTIAL | Independent work completed; specified noncritical evidence missing. |
| BLOCKED | Essential evidence or prerequisite missing; cannot certify completion. |
| NOT APPLICABLE | Evidence shows a dependent experiment has no meaningful valid input; explain why. |

| Candidate adoption status | Meaning |
| --- | --- |
| ACCEPT | All applicable correctness/quality gates pass and measured value justifies overhead. |
| REJECT | Evidence shows a failed gate or no useful trade-off. Keep prior accepted method. |
| INCONCLUSIVE | Measurement uncertainty or missing evidence prevents adoption. Keep prior accepted method. |

Phase 0 baseline correctness and native timestamp measurement are hard prerequisites for claiming comparative GPU performance. Missing optional hardware counters alone are not a universal blocker. An invalid baseline is not a reason to declare an optimization successful.

## 3. Common technical contract

### 3.1 Host and shader integration

- Inspect D3D12 options, wave-ops support, shader model, wave lane count range and feature requirements. Validate creation and actual execution of a `[WaveSize(32)]` compute PSO; use a diagnostic shader to confirm `WaveGetLaneCount() == 32`. Do not interpret a min/max range alone as proof of support.
- If unsupported, expose a clear capability diagnostic and retain the original baseline if it is compatible. No unvalidated fallback for the optimized path.
- Use `[WaveSize(32)]` and a legal `numthreads` multiple of 32 in optimized kernels. Do not assume unrelated waves can exchange data through wave intrinsics. For workgroup-wide sharing, use appropriate shared memory and uniform barriers. Never put a group barrier on a divergent execution path.
- Use active lane masks correctly. All wave participants required by a collective must reach it under its defined semantics. Handle inactive lanes, partial coverage and sentinel pixels conservatively.
- Document a single depth contract: projection, coordinate space, sample offsets, interpolation, near/far, depth clear, device/reversed-Z, validity, infinity/NaN policy, world/view-space units, mask polarity and range. Internally choose a consistent order (e.g. increasing positive view depth) where appropriate; prove monotonicity and conservative conversions.
- Maintain a stable common interface with explicit versioned method and quality settings. Provide an executable reference variant and explicit runtime selection. Add feature flags for local hierarchy, coherent traversal, global hierarchy, adaptive thickness, temporal. Do not retune unrelated settings during an equal-quality comparison.

### 3.2 Reproducible benchmark and regression framework

Use deterministic procedural geometry and seeded depth patterns; generate a training/tuning corpus and a separately frozen held-out corpus with distinct scene configurations/seed/camera trajectories. Record manifests before parameter tuning. Do not choose tolerances after observing candidate errors. Use the Phase 0 core matrix for final validation and shorter screening runs for parameter exploration.

Benchmark each accepted predecessor against the candidate on the same GPU, input, output format, reach, light, quality settings, compiler flags, and timing scope. Interleave or randomize run order reproducibly. Distinguish isolated dispatch time, complete shadow-pass GPU time (including required setup, copies, clears, barriers, pyramid, history), and CPU cost; log raw data and clocks/thermal conditions if available. Report absolute milliseconds, speedup ratio, frame-budget cost, median and p95, and between-run variation. Do not use instrumented/capture-replay timings as native timings.

Operating modes:
- Quick: representative 1080p/1440p sparse, dense, edge, and high-frequency scenes; default and longer reach; enough repetitions to reject clearly bad variants.
- Full: Phase 0 matrix plus phase-specific cases and frozen held-out corpus; at least 100 warm-ups, 200 measured iterations, 5 independent runs per static case unless variance or frame sequence requires a documented stronger protocol.
- Temporal: fixed scripted sequences, warm-up/history-reset frames excluded only from steady-state summary and separately reported; include first-frame/cut/reset GPU cost.

### 3.3 Decision thresholds (initial project policy)

Before running candidates, freeze the exact numeric gates in `configs/research_policy.json`. The values below are proposed defaults; make any change before evaluating the affected candidate and document the technical reason. Do not loosen thresholds to pass a failed experiment.

- Phase 1/2 and Phase 3 equal-reach mode: exact same mask is preferred. Define a tolerance only for demonstrated floating-point or final format quantization differences; compare raw pre-quantization values when available. Require zero missed contributing samples/blocks in diagnostic conservative-skip checks, and no systematic edge/contact regressions. For an R8 mask, 1 LSB is an initial maximum comparison tolerance only if justified by output rounding; it is not permission to drop shadows.
- For speed-only changes: target >= 5% lower geometric mean paired median complete-pass time across the declared representative target cases, with paired repetition results consistently exceeding observed noise; no > 5% material regression in near-field/critical representative workloads (unless selection disables that path there, retested with selection cost). Include all mandatory cases, not just wins. If a meaningful smaller improvement is measurable, report it separately, not as meeting this default gate.
- For extended reach and quality phases: compare against the same-reach original/unaccelerated traversal where feasible and an independent visibility reference for suitable scenes. Do not compare a long-distance candidate with a shorter baseline as if they provide the same coverage. Use explicit speed/quality Pareto decisions; predeclare acceptable GPU time/memory budget relative to accepted predecessor and required quality benefit. Suggested initial exploration budget for quality-only stages: no more than 10% complete-pass median GPU time increase and no more than 1 additional full-resolution history mask plus required compact metadata for temporal, unless explicitly justified as an optional higher-quality mode. Report actual allocation and traffic. No quality mode is required to be default.
- Correctness tests precede timing. Treat observed numerical anomalies, races, uninitialized pixels, device removal, and out-of-bounds accesses as failures. Unstable timing is inconclusive, not speedup.
- NVIDIA results drive optimization selection. Intel iGPU must run correctness tests and a representative benchmark if compatible and accessible; report its results separately. Do not average fundamentally different GPUs or require identical improvements.

### 3.4 Evidence and independent references

Retain baseline and per-phase inputs, masks, external reference masks when applicable, difference images, raw timing samples, test and profiler manifests, and algorithms with exact parameters. For Phase 3–5, build an independent CPU geometry-ray reference for procedural scenes (or existing reliable ray-traced reference path). Match camera, light, valid receiver positions, ray length and units; classify reference visibility separately for occluders representable by the depth input and those hidden/outside the view. Do not force physically correct hard shadows to match an intentionally filtered shadow-mask response; compare binary occlusion and filtered outputs separately with declared semantics. Add a high-precision/brute-force screen-space traversal reference for isolating traversal errors. If physically correct reference is unavailable on a case, label its quality evidence as limited.

Use MAE/RMSE, max error, percent pixels above tolerance, false-positive and false-negative counts for declared visibility thresholds, region metrics (contact, depth edges, thin objects, far coverage), and visual montages. For soft masks, keep continuous error and thresholded binary metrics separate. Use masks and reference validity region definitions rather than silently comparing unknown pixels. Freeze all metrics before tuning. Report uncertainty, images, and known limitations, not physical truth inferred from PSNR alone.

## 4. Phase 0 — Original baseline and profiling

### P0.1 Objective

Establish a trustworthy, reproducible baseline of the original wave-coherent screen-space shadow technique presented by Graham Aldridge (Bend Studio) at SIGGRAPH 2023. Determine where its GPU cost comes from before changing the algorithm.

The project aims to retain the original near-field contact-shadow quality, reduce redundant intersection work at medium distances using wave-local 1D min/max depth, and eventually investigate longer-distance traversal using an existing global depth hierarchy. Within Phase 0, work exclusively on the original algorithm, not proving an optimization in advance.

At completion, the following question must be answerable:

> Under what workloads, if any, is the original implementation limited by depth fetches, shared-memory access, intersection arithmetic, synchronization, divergence, dispatch overhead, or another bottleneck — and is Phase 1's proposed wave-local min/max approach justified?

Do not assume an answer before profiling.

### P0.2 Reference and source preservation

Primary reference: [Inside Bend: Screen Space Shadows](https://www.bendstudio.com/blog/inside-bend-screen-space-shadows/). Obtain the official example code and presentation linked on that page. Record the exact source URL, retrieval date, archive SHA-256, included license and notices, and any version identifier.

- Use the official sample rather than an independently optimized port as the baseline.
- Retain the original CPU dispatch generation, GPU sample-sharing scheme, depth interpretation, intersection logic, filtering, edge handling, attenuation, and early-out behavior.
- Preserve the upstream source separately from application glue; keep a minimal integration patch and document every semantic deviation.
- Confirm the license from the actual source distribution before vendoring or redistributing it. Preserve required notices. If acquisition or licensing is blocked, record the blockage; do not substitute a different implementation and label it original.
- If a baseline already exists in the repository, audit it against the official reference before adding another one.

### P0.3 Non-goals

Do NOT implement the following during Phase 0:

- Wave-local min/max hierarchy or cooperative block skipping.
- Global 2D HZ traversal, DDA, or a hybrid distance-based algorithm.
- New thickness/bias heuristics, temporal reprojection, denoising, or history accumulation.
- Vendor-specific tuning, shader reordering, new sampling filters, or a redesigned dispatch schedule.
- A production renderer, game integration, or an extensive rendering framework.
- Ray-traced shadow production integration. A simple independent visibility reference is optional for understanding discrepancies; it is not a Phase 0 gate.

Do not remove original behavior purely to make a benchmark faster.

### P0.4 Repository audit and implementation approach

#### P0.4.1 Inspect first

Read repository instructions, existing build files, renderer, shader conventions, test infrastructure, and available GPU debugging/profiling workflow. Reuse them where possible. If no renderer exists, create a small Windows x64 C++/D3D12 compute harness using CMake, DXC, and the installed Windows SDK. Prefer minimal dependencies. No engine migration.

Keep hardware-specific capabilities explicit: shader model, supported wave lane counts, device/driver, and support for any required wave-size control. A thread group size is not proof of hardware wave width. Follow the upstream assumptions; do not silently run a wave-size-dependent path with incompatible execution width. Distinguish an upstream groupshared workgroup algorithm from true subgroup operations.

#### P0.4.2 Suggested artifacts

Adapt these paths to existing repository conventions:

```text
third_party/bend_sss/          # Original licensed source and notices
src/                          # Renderer/harness, dispatch integration
shaders/                     # Baseline wrapper and separate diagnostics
tests/                       # CPU/GPU validation and procedural scenes
tools/benchmark/             # Reproducible benchmark runner
configs/phase0/              # Frozen input cases and settings
outputs/phase0/              # Generated machine-local artifacts
docs/phase0_report.md
docs/phase0_runbook.md
```

Keep large captures and generated images out of source control unless explicitly requested. Commit the scripts and manifests needed to regenerate them.

### P0.5 Task A — Establish the original baseline

1. Implement or integrate the reference CPU dispatch list, coordinate conversion, depth input binding, and compute pass.
2. Render or load deterministic single-sample depth data as the input. Use a documented depth format and projection convention, including viewport dimensions, near/far plane, perspective divide, device depth range, clear value, reversed-Z handling, and UV/pixel-center convention.
3. Start with directional lights (sun-like). Test projected light direction/coordinate across supported orientations. Include cases with a light projection outside the viewport and cases around dispatch region boundaries when supported by the reference.
4. Allocate a shadow mask with documented dimensions, format, convention (visibility or occlusion), clear behavior, and valid-pixel rules. Start at full input resolution. Inspect the raw mask before compositing it with lighting.
5. Ensure correct resource states/transitions, UAV ordering, dispatch bounds, and GPU/CPU synchronization. Run the D3D12 debug layer and GPU validation when available; disable diagnostic layers for timing.
6. Preserve a default original configuration. Enumerate every upstream parameter with its original default and units; distinguish compile-time options from runtime controls.
7. Add a headless or non-interactive execution path for repeatable benchmarking and mask readback.

If changing sample counts requires shader permutations, compile separate variants once before timing. Do not silently alter unrelated parameters such as hard-shadow or fade regions. Record any upstream legal constraints on valid configurations.

### P0.6 Task B — Correctness and visual test suite

Use deterministic procedural geometry and/or synthetic depth fields. Avoid relying on third-party game screenshots or assets. Generate all settings, camera poses, lights, inputs, and images from a reproducible manifest.

| Case | Purpose |
| --- | --- |
| Flat plane / no blocker | Establish no-shadow behavior and identify self-shadow artifacts. |
| Box or vertical wall on a plane | Verify contact location, direction and a continuous projected shadow. |
| Thin geometry and small gaps | Baseline misses, discontinuities and contact detail. |
| Steps, sloped surfaces, depth edges | Thickness behavior and edge leakage/false positives. |
| Sparse and dense occluder layouts | Different intersection and early-out patterns. |
| Frustum edges and clear/background pixels | Out-of-screen termination, bounds, invalid depth. |
| Direction/quadrant sweep and near-axis light | Dispatch seams, offset sign errors, symmetry. |
| Odd and non-aligned dimensions | Coverage, duplicate writes, out-of-bounds handling. |
| High-frequency depth fields | Divergence, depth discontinuities, stress workload. |
| Fixed camera-motion sequence | Document baseline spatial/temporal artifacts without adding temporal filtering. |

For each scene, export depth, raw shadow mask, and a simple composited visualization. Include a camera/light/settings manifest and a stable case ID. Prefer lossless mask exports plus raw values for numeric comparisons.

#### P0.6.1 Numeric and structural checks

- All defined output pixels must be written as intended; valid outputs must be finite and in their documented range.
- Repeated identical inputs on the same device and binary should yield identical masks or an explicitly justified numerical tolerance with observed variation.
- Check expected shadow direction, unobstructed regions, occluder contact, screen-edge behavior, and dispatch coverage using simple analytic scenes.
- For integration changes, compare against a separately preserved upstream invocation or trusted upstream output with identical inputs where feasible. Export MAE, RMSE, max absolute error, changed-pixel percentage, and difference images. Report interior and depth-edge regions separately when useful. For exact equivalent output, prefer exact comparison; if formats or floating-point paths legitimately differ, freeze and justify the tolerance before subsequent optimization.
- If exact upstream output cannot be reproduced independently, say so. Reference source fidelity, analytic tests, and repeatability are not equivalent to an independently verified pixel-exact match.

The original algorithm is a baseline, not physical ground truth. Record false shadows, missing occlusion, thickness problems, edge artifacts, and off-screen limitations rather than correcting them here.

### P0.7 Task C — GPU benchmark harness

Measure the baseline without diagnostic counters, screenshots, readbacks, GPU capture, debug validation, shader compilation, or resource allocation inside the timed region.

Use GPU timestamp queries on the executing queue, frequency conversion, completed fences before reading results, and an appropriate query ring. Use a single queue initially. Time all compute dispatches required by the original pass; separately report mask clear and required barriers/transitions, and an end-to-end shadow-pass measurement including its required work. Report CPU dispatch-list generation and submission separately if material. Never present GPU capture/replay timing as native execution timing without clearly distinguishing them.

#### P0.7.1 Required matrix

- Resolution: 1280x720, 1920x1080, 2560x1440, 3840x2160; plus odd-size validation.
- Sample budgets: upstream default, and representative 16, 32, 64 sample configurations if valid; include additional 128 and 256 only if supported without modifying reference semantics. Sample count is not assumed to equal Euclidean pixel distance: report effective projected reach and document the mapping.
- Scenes: empty/plane, sparse, dense, high-frequency depth, and representative geometric scene.
- Lights: at least three supported projected directions, including a near-axis and diagonal orientation.
- Hardware: at least one real wave-capable discrete GPU; other vendors and architectures are desirable but not a Phase 0 requirement. Record unavailable hardware rather than inventing comparative results.

Use a manageable core matrix (all resolutions and valid core sample budgets on representative scenes and one fixed validated light); run the additional direction and diagnostic sweeps at 1080p or 1440p. Keep every required case reproducible. If the existing upstream default differs from this suggested grid, retain it as an explicit baseline entry.

For each case: warm up at least 100 iterations or until stable, gather at least 200 measured iterations per run, and perform at least five independent runs. Increase pass batching only when needed for timer precision; disclose whether successive dispatches reuse hot resources and avoid write hazards. Keep GPU clock/power behavior, active applications, background workload, thermal state, driver, resolution, compiler flags, and pass configuration documented. Run representative cases with realistic frame placement if the renderer permits it; label standalone hot-cache timings accordingly.

Report per-case median, p10/p90 or p95, min/max, repetition spread, and raw samples. Flag unstable cases and rerun rather than cherry-picking. A proposed repeatability target is <= 5% relative spread between run medians for non-tiny timings; if unmet, explain the noise floor and treat affected conclusions as uncertain.

#### P0.7.2 Output schema

Write machine-readable JSON and CSV, plus a concise Markdown summary. Include:

- Run identity, timestamp, source revision, upstream hash, shader binary hash or build configuration.
- Adapter, vendor/device ID, driver, OS, shader model, wave size/capability.
- Scene, resolution, projection/light ID, sample settings, dispatch count/group counts, mask format.
- Warmup, iterations, repetitions, timing scope, timer frequency, raw sample data and summary statistics.
- Diagnostic/counter provenance, unsupported fields, and errors.

Missing measurements must be null or explicitly unavailable, never zero unless actually measured as zero.

### P0.8 Task D — GPU profiling and bottleneck identification

Use the established GPU inspection workflow and PIX GPU captures/profiling where supported. Use vendor tooling if hardware counters require it. The timing-only benchmark is the source of performance comparisons. Profile representative low/high-cost and sparse/dense workloads at the same configuration as native benchmarks. Inspect compiled shader/disassembly and resource bindings when helpful.

| Metric | Required intent |
| --- | --- |
| GPU duration | Native pass timing and scaling with resolution and sample budget. |
| Texture loads and cache behavior | Depth-fetch instructions/transactions; hit rates or bandwidth if exposed. |
| Shared memory (LDS) | Allocation, reads/writes, bank conflicts or stalls when supported. |
| ALU | Instruction mix, arithmetic utilization or stalls where available. |
| Occupancy | Actual or vendor-reported wave occupancy, register/LDS residency limits. |
| Active lane ratio | Dynamic active-lane fraction if measurable; distinguish from occupancy and shader-level proxies. |
| Intersection tests | Number of actual candidate evaluations per valid pixel; distribution where practical. |
| Early exits and skipping | Existing early-out behavior; characterize potential min/max skip opportunities without changing decisions. |
| Dispatch overhead | Number/size of dispatches, wasted coverage, synchronization and barriers. |

Do not assume hardware counter names or availability. Save tool/version, counter definition, unit, capture scope, and raw report. Mark unsupported hardware counters as N/A with the reason; software instrumentation is a proxy and must not be called a hardware counter. Do not equate occupancy, lane activity, ALU utilization, or cache hit rate.

#### P0.8.1 Diagnostic build (separate from timing)

Only if needed, add a clearly separated diagnostic shader permutation that does not change shadow decisions:

- Count valid pixels, candidate intersection evaluations, actual depth sample fetches at shader level, and current early-outs.
- Record per-pixel or per-group test counts and summarize mean, median, tail percentiles, histograms, and normalization denominators.
- Where feasible, use wave-level aggregates or post-process diagnostic outputs to avoid an atomic for every sample. The diagnostic path is deliberately not used for timing.
- Verify its mask matches the non-instrumented baseline; report any deviations.
- Document whether each count measures instructions at source level, executed lane operations, wave operations, or actual memory transactions.

The original algorithm does not contain the proposed Phase 1 min/max blocks. Its new-method block-skip rate is therefore N/A. An optional offline or diagnostic-only experiment may estimate *potential* conservative block rejection for candidate 1D partitions (e.g. 4, 8, 16 samples), with correct depth/thickness conventions and all relevant lane intervals. Report the denominator, potential skips, unresolved blocks, and false-negative checks against the original evaluated candidates. Do not label this a measured performance gain, and do not implement a skipping execution path in Phase 0.

#### P0.8.2 Evidence-driven conclusions

For each hypothesis, record evidence, contradictory evidence, affected workload, confidence, and missing data. Separate observation from inference.

Examples:

- Intersection count grows with sample budget, but actual time/ALU may not scale proportionally.
- Low occupancy may be limited by LDS or registers, but it is not automatically the dominant bottleneck.
- Early-outs may reduce useful work in sparse scenes yet produce divergent execution in others.
- The cost of a hierarchy (reductions, synchronization, extra storage, registers, branch overhead) may exceed saved intersection operations, particularly at short distances.

Produce a ranked list of bottlenecks only when supported by measurements. Otherwise report competing hypotheses and the next discriminating experiment.

### P0.9 Phase 1 preparation (analysis only)

Provide a bounded recommendation for wave-local 1D min/max depth blocks while preserving original sample sharing and the original mask for an equivalent reach.

- Identify exact shared-depth data layout and per-lane traversal/index ranges.
- Identify depth representation and interpolation/thickness assumptions needed for conservative rejection. A simple interval overlap must not silently omit cases due to perspective depth, bilinear filtering, edge offsets, fade behavior, or sample-specific logic.
- Identify candidate block sizes, likely extra LDS/register budget, reduction/barrier costs, and how a wave-coherent skip could be safe for all participating lanes.
- Derive an estimated break-even model: saved candidate-test cost versus hierarchy construction, query, synchronization, and occupancy impact. State assumptions and uncertainty.
- Recommend an initial benchmark subset and a regression mask corpus. Phase 1/2 should preserve original mask quality at equivalent ray reach; future phases may compare against ray-traced visibility references for extended reach.

The prior design's tentative range split is near ~16–32 px (original approach), mid ~32–64 px (wave-local min/max), far ~64–256 px (global 2D hierarchy/DDA). These are exploratory nominal projected reaches, not rigid sample counts or proven thresholds. Do not implement the split or freeze it based solely on Phase 0.

### P0.10 Acceptance gates

Use PASS / FAIL / BLOCKED for every gate. Include evidence links or relative paths. Do not mark a gate PASS based on code compilation alone.

| Gate | PASS criteria |
| --- | --- |
| G0 — Reference | Official source provenance, license, original configuration, and all integration changes documented. |
| G1 — Build/run | Reproducible build and original pass executing on a real supported GPU; no unresolved validation errors on test cases. |
| G2 — Correctness | Deterministic suite executed; mask exports, expected-case checks, repeatability, integration comparison where possible, and limitations documented. |
| G3 — Benchmark | Core matrix executed on actual GPU; valid timestamp data, raw samples, statistics, environment, timing boundaries and rerun instructions present. |
| G4 — Profiling | Representative captures and available counters reviewed; diagnostic intersection/early-out counts collected or an explicit justified alternative/blocked state; unsupported counters accounted for. |
| G5 — Decision | Evidence-based bottleneck analysis, Phase 1 recommendation, risks, and frozen comparison corpus delivered. |

Unavailable mandatory GPU access, official code, or core validation/measurement is BLOCKED. Unsupported *individual* hardware counters do not automatically block the phase if enough alternative evidence exists, but may make the optimization recommendation conditional.

Phase 0 decision (apply the master continuation rules above; no approval is required at phase boundaries):

- **GO:** all gates PASS, sufficient evidence supports an actionable Phase 1 experiment.
- **CONDITIONAL GO:** core correctness/timing gates PASS, but remaining diagnostic uncertainty or lack of clear benefit requires a bounded Phase 1 experiment with explicit stop criteria. No claims of proven speedup.
- **NO-GO:** invalid or unreproducible baseline, or evidence shows the proposed path is unlikely to help under intended workloads. If required evidence is unavailable, state **BLOCKED**, not NO-GO based on speculation.

### P0.11 Deliverables

1. Buildable original baseline with source provenance, integration patch, and automated validation.
2. Reproducible procedural scenes/settings, raw shadow masks, comparison data and visual evidence.
3. Benchmark executable or script and frozen configurations, raw timing JSON/CSV, summaries.
4. Representative GPU capture/profiling manifests and counter exports, with local capture paths and reproduction instructions.
5. `docs/phase0_report.md` with:
   - Executive summary and gate status.
   - Original algorithm and integration fidelity.
   - Test environment and methodology.
   - Correctness results and known limitations.
   - Performance table/plots by resolution, scene, sample budget, and available hardware.
   - Counter analysis, intersection/early-out distributions and any potential-skip estimate.
   - Bottleneck hypotheses, confidence, and recommended Phase 1 experiment.
   - GO / CONDITIONAL GO / NO-GO / BLOCKED decision and remaining risks.
6. `docs/phase0_runbook.md` containing exact build, shader compilation, validation, benchmark, capture, and report-generation commands for Windows PowerShell; expected files and troubleshooting.



## 5. Phase 1 — Wave32-local 1D Min/Max Depth

**Hypothesis:** A conservative block bound over existing shared depth samples reduces executed intersection arithmetic at equal visibility and reach, enough to amortize construction and query costs.

### P1.1 Derive and verify bounds before optimizing

- Map every original lane's sample index sequence, effective point/bilinear depth footprints, ray depth, depth offsets, surface thickness, edge validity, hard/soft evaluation, and fade weights. Preserve the mapping and existing fetch-sharing layout unless an independently validated equivalence bridge is needed.
- Derive conservative block bounds over actual candidate samples; include all texels that can affect interpolated values and all original sample-dependent depth offsets. Do not bound a different representation than the intersection predicate. Explain how reversed-Z, perspective transformations, precision, invalid values, clear samples and edge clipping influence the bounds.
- Express the exact original candidate predicate and rejection condition as inequalities in documented coordinates. A rejection must prove that every sample in the block cannot affect the current lane's original result, including filtering/accumulation state. Avoid assumptions about monotonic ray depth unless verified. If uncertain, evaluate the original samples.
- Write a CPU oracle comparing conservative candidate rejection to exhaustive original-style candidate evaluations for synthetic and randomized cases; include adversarial boundary near-equality, discontinuities and invalid inputs. Use high precision and outward/conservative rounding where needed. Validate on GPU as well. A missed contributing sample fails the candidate even if final mask happens not to change.
- Keep semantics of original early exits, ordering, attenuation, normalization and fade. Skip work only when it is provably neutral, or update equivalent aggregate state explicitly.

### P1.2 Minimal implementation and sweep

- Implement fixed-size blocks over the existing 1D shared sample array. Start with block sizes 4, 8 and 16; include a no-hierarchy variant. Evaluate one-level bounds before a deeper hierarchy; do not build a costly multilevel structure without evidence.
- Use shared storage or wave reductions appropriate to the actual sharing layout; handle boundaries and incomplete blocks. No unguarded cross-wave operation. Synchronize correctly, report extra groupshared bytes, register allocation when known, occupancy and hierarchy construction cost.
- First query bounds per lane and traverse inconclusive blocks in the original order. This phase is not the coordinated block scheduler of Phase 2.
- Measure potential and actual skipped candidate tests, block queries, rejected blocks, tests per valid pixel, depth fetch operations, coherence, ALU and storage. Count block rejection by lane-block pair, not just wave-block events; record denominator and distinguish visited from possible blocks.
- Start with <= 8 screening configurations including no hierarchy and 4/8/16 block sizes; expand only to resolve a documented uncertainty (maximum 6 additional configurations). Promote at most 2 finalists to full and held-out benchmarking.

### P1.3 Gates and deliverables

Pass the CPU/GPU conservative predicate checks; preserve the frozen original raw masks under the comparison policy at the same reach; no dispatch coverage regression; show measured complete-pass cost including min/max build. Accept only a justified speed win or reject with measured evidence. Save math derivation, tests, variant manifests, diagnostic counts, performance data, and `docs/phase1_report.md`. Continue with the best accepted implementation (possibly baseline).

## 6. Phase 2 — Wave-coherent block traversal

**Hypothesis:** Coordinating a 32-lane wave's traversal and rejecting blocks for which all relevant lanes are safe can reduce redundant control flow and improve effective SIMD utilization while preserving Phase 0 results.

### P2.1 Implementation

- Use Phase 1's proven bounds if available. Otherwise test conservative shared block scheduling independently using the original sample data; if no useful conservative predicate exists, document the dependency and keep the baseline.
- Define participating lanes, per-lane active/done/valid masks, per-lane candidate interval, wave-level block identity, and progress invariant. Coordinate only lanes belonging to the same physical wave. A block is skippable across a wave only if every participating lane for that block can reject it conservatively.
- Compare per-lane decisions with a simple wave-level collective (e.g. wave-any of lanes needing work). If a wave shares a block index, lanes that need no tests may be masked while others traverse it. If lanes have distinct block indices, first establish a correct mapping; do not treat their predicates as one common block automatically.
- Preserve original per-pixel traversal order and tie-breaking. Do not force all lanes to terminate while any valid lane still has required work. Establish bounded progress for partial groups, edge lanes, idle waves and different per-lane finishes. Do not use a lane collective as cross-wave synchronization.
- Evaluate 32/64/128 threads per group only if compatible with logical data layout and correctness; record shared allocation, register pressure, group barriers, lane activity and occupancy. Treat actual active-lane ratio separately from a diagnostic proxy.
- Start with <= 8 candidate variants spanning scalar/per-lane reference, wave-wide reject, and one justified scheduling alternative with legal group sizes; no combinatorial tuning. Promote <= 2 finalists.

### P2.2 Gates

- Exhaustive/synthetic and randomized block safety tests; zero missed contributing samples in diagnostics; exact or justified mask equality and no race/coverage issues.
- Report lane-level and wave-level skips with denominators, actual test counts, number of collective operations, traversal length distribution, LDS/register cost and native timings.
- Compare Phase 0, accepted Phase 1 if any, and Phase 2. If coherent scheduling increases overhead or lowers occupancy without a meaningful pass-level gain, keep earlier method. Save `docs/phase2_report.md` and results. Continue.

## 7. Phase 3 — Global 2D hierarchy hybrid for extended reach

**Hypothesis:** Near-field original-quality traversal plus a conservative global 2D depth hierarchy can extend visible shadow coverage or lower cost at longer reaches without sacrificing near contacts.

### P3.1 Pyramid correctness and contract

- Reuse renderer-provided HZ only if its semantic representation is sufficient. A min-only or max-only pyramid is not automatically a valid min-max interval hierarchy; derive and demonstrate any safe one-sided rejection. Otherwise build an explicit conservative min/max depth pyramid for reference.
- Implement odd-dimension reduction covering every valid texel, with explicitly defined mip footprints and invalid/background semantics. Min/max must conservatively enclose all usable children in a common depth coordinate. Use explicit loads or conservative footprint bounds, not filtered HZ samples that break interval guarantees. Handle quantization with conservative bounds, mixed valid/invalid cells, out-of-screen, and near-plane singularities.
- Validate every parent against exhaustive children and random odd sizes; compare CPU/GPU pyramid values, check dispatch and UAV barriers. Record mip count, format, memory, construction time and whether a renderer can truly reuse it.
- Report both incremental use when an appropriate pre-existing pyramid is genuinely available and standalone full cost when it must be generated. Never claim the pyramid is free.

### P3.2 Traversal and hybrid composition

- Implement an independent full-resolution brute-force projected ray traversal at the same reach before acceleration. Document perspective-correct interpolation and the exact screen-space sample set and depth predicate. Use current camera projection, pixel-center convention, robust bounds and clip the ray to visible valid region and configured reach.
- Implement hierarchical cell traversal with conservative overlap. Start coarse only when cell bounds safely cover the projected ray segment and any filtering footprint. Descend on uncertainty, perform the exact leaf predicate, and advance past a rejected cell with conservative boundary rules. Guarantee strictly increasing ray parameter or explicit bounded fallback at ties/singularities; include max iterations and diagnostics for fallback/exhaustion. Never treat exhaustion as proof of visibility.
- Keep original/accepted near path for approximately 16–32 projected px initially. Explore transition at 16/32/64 px and far endpoints 64/128/256 px. Compare against equal-reach brute force and original where original configuration supports it. For mid distance use accepted Phase 1/2 if useful; otherwise original traversal.
- Define disjoint ray intervals or explicit overlap handling; do not double-count samples or incorrectly multiply independent visibility estimates for the same occluder. Establish how hard/soft attenuation and fade behave across split boundaries. Freeze and test no gap, no seam, no polarity mismatch when a blocker crosses the split. Preserve contact behavior; report longer-range filtering as a separate method if it differs.
- Support a pure near mode, hybrid mode, and long-range reference. Test on- and off-screen light projection, rays at tile corners, near-axis/diagonal directions, thin blockers, extreme sloped depth, sparse/dense scenes, near/far clip and screen exits.
- Use a staged search: validate pyramid and single traversal first, screen <= 12 split/reach or mip-policy combinations, promote <= 2 finalists. Do not include unstable cases in a performance claim.

### P3.3 Gates

1. Exact/conservative cell rejection checked against exhaustive leaf traversal; no missed contributing leaf sample for the same predicate and sample set; validate safe bounds for all tested depth conventions.
2. Near-only match and hybrid near-contact regression tests pass; evaluate transitions and extended range with an independent physical/reference visibility comparison where suitable.
3. Report equal-reach GPU timing and memory, absolute added long-range coverage (with false-positive/missed-occluder rates and validity region), actual skipped cells/mip visits/leaf tests, max-step fallback counts and per-pass cost.
4. Select Pareto-valid mode(s) only: faster at equivalent quality/reach, or demonstrably better coverage/quality within declared cost. If full-cost hybrid is slower but beneficial when reusing a verified existing pyramid, label and enforce that prerequisite in selection. If not worthwhile, retain former near implementation and report rejection.
5. Save `docs/phase3_report.md`, pyramid tests, traversals, quality evidence and accepted settings. Continue even if hybrid is rejected.

## 8. Phase 4 — Adaptive thickness and bias

**Hypothesis:** A bounded geometric/depth-aware model can reduce false self-shadowing, leaks and edge artifacts without sacrificing valid thin contact shadows. This phase intentionally changes the shadow decision and must therefore not use strict mask equality as its only quality metric.

### P4.1 Reference, metrics and model

- Retain all previous variants and baseline constant thickness/bias. Freeze physical/reference test conditions and distinguish actual shadow acne from off-screen limitations. Report where the ray-traced truth has occluders unavailable to screen-space inputs.
- Design and document a minimal adaptive rule in a meaningful space (e.g. linear view-depth/world-space with a projected pixel footprint). Test slope/normal if the input is available and reliable; if normals are reconstructed, avoid cross-discontinuity reconstruction and document extra cost. Use explicit min/max clamps, sign conventions and units. Avoid a distance-dependent bias that arbitrarily erases close occluders.
- Evaluate baseline, one simple footprint/depth-aware alternative, and at most 2 additional models justified by observed error patterns. Explore a limited preset grid (<= 12 total configurations, <= 2 finalists). Tune only on the tuning corpus.
- Test planar self-shadow, steep/grazing surfaces, near/far camera distances, thin bars, small gaps, contact blockers, discontinuities, camera FOV or resolution changes, and reversed-Z as applicable.
- Re-derive any Phase 1–3 conservative skip predicate under adaptive thickness/bias. If it cannot be bounded safely across a block/cell, fall back to exact evaluation for that block. Re-run all conservative checks. A faster but invalid skip is unacceptable.
- If additional buffers/normal inputs are required, include creation/use cost and expose input prerequisites. Preserve a constant-thickness mode.

### P4.2 Gates

For representable occluders, show meaningful improvement in false-positive self-shadow/acne or false-negative leaks on held-out cases, preserving contact and thin features within predeclared tolerances. Set quantitative target(s) before tuning (suggested: >= 10% relative reduction in a primary artifact error metric on affected held-out cases, with no material regression in protected contact/edge metrics; use absolute change when baseline errors are near zero). Keep full-pass overhead within the policy or designate an optional quality preset only. Include before/after masks, difference maps, regional confusion metrics, parameter sensitivity and failures. Save `docs/phase4_report.md`; adopt only evidence-backed rule, otherwise retain constant baseline and continue.

## 9. Phase 5 — Temporal stability and final integration

**Hypothesis:** Validated history reuse and rejection improve frame-to-frame stability without unacceptable ghosting or loss of contact information.

### P5.1 Temporal reference and inputs

- Run the selected spatial implementation without temporal filtering as the primary comparator. Record sequences with static camera/light, subpixel camera motion, translation/pan, moving occluder and receiver, dynamic light, disocclusion, camera cut, resolution/viewport changes and history reset.
- Use deterministic frames and timestamps. Prefer renderer-provided motion vectors, previous/current camera transforms, depth and history invalidation metadata; document motion-vector encoding, direction, resolution, jitter convention and validity. Do not claim object-motion reprojection from camera matrices alone. For absent/invalid motions, use conservative rejection or disable temporal reuse; expose required inputs.
- Define history data format, memory budget, per-pixel validity, sample reprojection convention, buffer ping-pong, state transitions, first-frame/reset behavior and lifetime. All history is invalid at startup, camera cut, incompatible resolution/projection/state reset, and when reprojection is unsupported; current spatial mask must remain available.

### P5.2 Implementation and variants

- Reproject previous shadow history into current receiver coordinates; reject out-of-bounds and invalid receivers, depth inconsistency in compatible coordinates, unreliable motion or disocclusion, and light changes beyond declared threshold. Where data allow, use stable object/normal cues only if cost and correctness are justified.
- Apply a bounded accumulation weight/confidence, with current-neighborhood clamp or other demonstrated protection from stale shadows. Do not blur away thin contacts. Reset or rapidly reduce weight on shadow-state transitions or inconsistent occluder motion. Preserve valid mask range and current-frame fallback.
- Compare no history, a minimal reprojection/reject method, and up to 2 justified variants with a bounded preset sweep (<= 10 configurations, <= 2 finalists). Tune on scripted tuning sequences only. No denoiser framework or temporal super-resolution.
- Validate history hazards, GPU synchronization, first frame, cuts, resizes, invalid vectors, screen exits, missing motion vectors, dynamic changes and changing temporal settings. A reset must produce the documented current-frame output, not stale history.

### P5.3 Gates

- Measure temporal stability in motion-compensated, valid stable regions using frame-to-frame residual with reference changes accounted for; separately measure stationary variance and dynamic error. A constant/excessively blurred mask is not an acceptable stability win.
- Measure ghosting/trailing error and disappearance/reappearance lag against per-frame reference visibility or current-frame spatial reference; assess disocclusion and edge/contact regions separately. Predeclare thresholds before tuning (suggested >= 10% relative reduction of targeted stable-region temporal residual, no material spatial error regression, reset immediately on invalid history; define defensible max lag for dynamic test sequences). Include frame sequence visualizations and difficult cases.
- Measure complete temporal overhead including history read/write, reproject, barriers and resets, memory size, and final end-to-end GPU time. Enforce quality-mode budget or retain temporal as opt-in only if explicitly justified. Reject if temporal improvement is not demonstrated or artifacts are unacceptable. Save `docs/phase5_report.md`.

## 10. Final integration, regression, and operator handoff (within Phase 5)

Execute this even if some or all candidates were rejected.

1. Provide selectable baseline, accepted spatial method(s), and optional validated quality modes. Default to fastest validated suitable equivalent-quality mode; gate optional extended-reach/quality modes explicitly. If no optimized method meets gates, keep original as default and explain. Never select rejected or unvalidated variants automatically.
2. Provide documented capability checks and error/fallback behavior for unsupported Wave32 hardware. No per-vendor optimized kernels. Include settings, resource bindings/formats, API dependencies, shader entry points, integration sequence, CPU dispatch generation and fallback instructions.
3. Clean build with repository-standard toolchain. Run unit/CPU tests, GPU validation on supported NVIDIA, Intel correctness and representative benchmark if accessible/compatible, and full final held-out matrix on primary GPU. Compare default and optional modes to baseline and immediate accepted predecessor. Include resolution, reach, representative scene families and motion. Run clean session and repeatability checks. Record skipped/inapplicable tests.
4. Recheck source/license notices, generated artifact handling, source tree hygiene and reproducibility; package only permitted code and procedural scenes/manifests/scripts. Do not distribute GPU capture data or third-party assets unnecessarily.
5. Provide a Windows PowerShell runbook with exact commands, adapter selection, shader builds, unit/GPU tests, per-phase quick/full benchmarks, captures where available, aggregate reports, and rerun/resume procedure. Where the project did not yet define a CLI, implement one or equivalent scripted entry points (no placeholder commands in final runbook). Make automated test failure return nonzero exit status.
6. Produce top-level `docs/final_report.md` and `docs/integration.md`, phase reports, machine-readable decision ledger and reproducible output manifests. Include hardware/software configuration, reference provenance, all candidate decisions and rejections, phase gates, full performance numbers with variance, end-to-end timing boundaries, memory, comparative images/metrics, known failure cases, supported capability profile and exact reasons for blocked experiments. Include a final decision table with accepted chain, defaults and optional modes, and measured changes against baseline at equivalent reach. For longer reach, identify extra coverage and separate equal-reach results.
7. Summarize residual operator actions once (if any): missing GPU/counter/access, minimal commands and artifacts. Finish independent tasks before this handoff. No external hardware procurement or new GPU-vendor phase is required.

## 11. Required final artifact structure (adapt to existing repository)

```text
docs/
  research_status.md
  phase0_report.md
  phase0_runbook.md
  phase1_report.md
  phase2_report.md
  phase3_report.md
  phase4_report.md
  phase5_report.md
  final_report.md
  integration.md
  runbook.md
configs/
  research_policy.json
  phase0/ ... phase5/
tests/
  reference_and_bounds/
  spatial_regression/
  temporal_regression/
tools/
  benchmark/                # runner, aggregation, plotting and resume
outputs/
  research_status.json
  phase0/ ... phase5/        # per-run immutable raw data and evidence
  final/                    # summaries, accepted configuration, manifest
```

The precise directory names may follow existing conventions. Preserve the relationships between accepted settings, source revisions, quality/correctness evidence and raw timings.

## 12. Definition of done

- Phase 0 official baseline is preserved, runnable, correctly validated and timed on actual hardware, or an unavoidable blocker is explicitly recorded.
- Every Phase 1–5 has a completed and measured experiment or documented dependency/availability blockage; candidates have explicit acceptance decisions. Rejected experiments are acceptable outcomes, not hidden failures.
- The selected default and optional quality modes are buildable, reproducibly tested, documented, and supported by actual measurements. No unsupported GPU or synthetic/estimated result is presented as a hardware result.
- Final regression report distinguishes pass/fail/blocked tests and reports NVIDIA and Intel separately. Missing optional Intel support or hardware counters do not invalidate correctly scoped NVIDIA results.
- Deliverables contain exact replay/benchmark commands, manifests, retained baseline, versioned accepted settings and all reports.
- Stop once the final integration and report are complete. There is no Phase 6 in this program.

**Execute now. Do not stop at a proposal or at a routine phase boundary.**

