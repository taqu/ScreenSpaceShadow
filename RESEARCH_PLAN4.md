# Screen Space Shadows — Phase 7.1
## Parallel Ray Path, Sample Count Refinement and Optional Jittering
### Complete available-hardware validation; defer RTX 4070 Ti SUPER

**Execution:** Autonomous continuation after Phase 7.  
**Platform:** Windows x64, D3D12, HLSL, DXC.  
**Primary available GPU:** RTX 4060 Ti (verify actual adapter and Wave32 capability).  
**Secondary available GPU:** Intel UHD 770 (existing original fallback; verify actual capability).  
**Unavailable hardware:** RTX 4070 Ti SUPER. Do not wait for this GPU, request operator intervention for it, or fabricate its results.

## 1. Goal and starting point

Phase 7 has already delivered a local, unpublished 0.1.0-rc.1 package with one standalone `ScreenSpaceShadows.hlsl`, host API, minimal example, compile and selection tests, GPU-based validation, original/Min-Max performance regression and Intel fallback. Ownership was explicitly excluded from that package. The report identifies additional hardware coverage as unavailable, not a failure of the validated configurations.

Freeze that release candidate and its reference artifacts. Do not restart Phase 7 or overwrite its evidence.

Finish the following bounded investigations on currently available hardware:

1. A dedicated mathematical parallel-ray path when the projected light is at infinity, with a correctly derived dispatch and depth predicate.
2. Whether that path helps resolve atomic-free ownership and extreme projected-light issues.
3. Whether 63/127/255 actual samples are preferable to the existing 60/128/256 settings.
4. An optional, compile-time depth-jitter variant, disabled by default and independent of TAA.
5. Consolidation of only validated changes into the same single production HLSL file, full available-hardware regression, and a new local release candidate if justified.

Keep all prior rejected Global HiZ, far/half-resolution, temporal-history, adaptive-bias and coherent-scheduling research outside the production shader. Do not begin a broad new optimization program.

## 2. Autonomous execution and hardware qualification

- Read actual Phase 6.1 / Phase 7 reports, product HLSL, CPU dispatch source, tests, integration docs and release manifest. Verify method names, legal counts and hardware using the repository, not assumed command syntax.
- Preserve Phase 7 rc.1, source references, hashes and raw timings. Use a separate Phase 7.1 status ledger, results and candidate package.
- Execute tasks A–F below in order, continue independent experiments after any rejection, and record PASS / FAIL / BLOCKED / NOT APPLICABLE plus ACCEPT / OPT-IN / REJECT / INCONCLUSIVE.
- RTX 4070 Ti SUPER verification is explicitly **DEFERRED — hardware unavailable**. It is not a prerequisite for completing the remaining Phase 7.1 engineering or creating a local candidate scoped to tested hardware. Do not infer Phase 7.1 compatibility/performance from historical Phase 0–5 results on that card.
- Use the actual available NVIDIA GPU for Wave32 correctness and native timing. Test the original fallback on Intel if accessible. Do not require other vendors or Wave16/Wave64 optimized implementations.
- PIX and hardware counters optional. Native D3D12 timestamps mandatory for speed claims. GPU-based validation for correctness when available.
- Use fixed screening configurations and stop rules rather than an open-ended sweep. For each task, compare no more than two or three justified implementations and promote at most one or two finalists. Do not force adoption.
- No routine phase-boundary approval. If a truly essential environment/data blocker arises, complete independent work and specify the minimal operator steps. Do not stop for the unavailable 4070.
- No commits, public publishing, pushing, tagging or changes to legal attribution without the owner's authorization. A local release candidate and tested runbook are sufficient.

## 3. Task A — Confirm the frozen release and reference

1. Verify current source and package hashes and run the existing release tests on the available environment. Preserve actual outputs and exit codes. Inspect the released HLSL without introducing additional production include files.
2. Confirm original short (historical default 60), 128/256 Min-Max, extended original fallback and supported settings. Confirm selection/unsupported-count checks and native benchmark representative controls.
3. Identify the existing projected-light convention, host conversion, finite projected position, homogeneous coordinates if available, dispatch region/orientation, logical sharing width, group size, depth comparison, hard/soft samples and fade.
4. Generate frozen directed test scenes and tuning/confirmation manifests before evaluating changes. Use previous phase corpora for regression and new deterministic camera/light/geometry configurations for confirmation.
5. If referencing the supplied Godot GLSL, use it as an algorithmic reference, not the implementation to ship. Verify exact provenance/license and modification/attribution obligations before incorporating any third-party code. Prefer deriving the HLSL behavior from the existing project and mathematical contract. Do not copy code with unresolved license or provenance.

Gate: reference retained and runnable; missing additional GPU remains deferred, not blocking.

## 4. Task B — Parallel-ray path

### B1. Derive actual geometry

A directional light in world space does not automatically produce parallel rays in screen space under perspective projection. Distinguish converging/diverging projected rays with finite vanishing point from the mathematical case where the projected light is at infinity (or another projection that truly produces parallel screen rays).

- Derive the relevant homogeneous projected-light representation from the host's current projection convention. Determine which component denotes a finite projected position versus a direction at infinity. Do not divide by an almost-zero homogeneous denominator to generate a huge position.
- First implement the exact parallel case (e.g. valid homogeneous w=0 in an explicitly derived convention). A finite near-parallel approximation is optional and must be separately justified by a quantitative screen-space error bound and tests. Do not simply choose an arbitrary large coordinate as the threshold.
- Derive projected XY step, dominant-axis normalization, signs, perpendicular group offset, logical sharing stride, and depth component scaling. If using a normalized dominant component of +/-1, derive the corresponding light-Z/depth scaling as well; do not normalize XY and leave Z inconsistent.
- Derive depth along parallel rays and intersection/thickness/fade semantics independently. The finite-ray depth-over-distance transformation may be singular in this limit. Do not copy an empirical thickness multiplier (such as 10x) from another implementation without demonstrating compatible units and quality.
- Keep finite-ray behavior unchanged for the existing path; retain its established CPU dispatch list, shared depth layout, hard/soft sample rules and coefficient conventions.

### B2. Implement in the existing single HLSL file

Create an explicit parallel-ray path and matching host dispatch generation with documented ray type/parameters. Prefer a uniform dispatch-level choice or compile-time specialization only if needed; do not mix incompatible layouts within a workgroup. All lanes participating in shared depth loads and barriers must remain active as required.

- Derive each receiver's sample positions in integer/pixel-center coordinates; define clipping and boundary ownership. Distinguish signed integer truncation from floor, especially left/top/out-of-screen positions.
- Guard all output and depth sampling according to the documented validity policy. Group bounding boxes alone are not proof that every individual write is in range.
- Keep logical 64-thread sharing or other actual validated layout distinct from physical Wave32. Do not change group size to match Wave32.
- Min-Max compatibility: derive conservative bounds for the parallel predicate using exactly the same stored-depth representation and candidate evaluation. Re-run exhaustive oracle checks. If it cannot be proven, keep the parallel path original-only and explicitly reject unsupported acceleration combinations.

### B3. Validate

Use an independent scalar/double-precision projected-ray reference and analytic scenes. Test exactly parallel axes and diagonals in positive/negative directions, small and odd dimensions, viewport edges, thin blockers, depth discontinuities, plane/no blocker, near/far and reversed-Z as applicable, and camera/light sweeps through the finite-to-infinite boundary.

For exact parallel inputs, compare sample coordinates, per-writer outputs and mask against the independent oracle. For near-parallel finite inputs, compare both methods where defined and measure any transition discontinuity with declared tolerances. Do not claim identical masks for mathematically distinct rays. Prefer exact/justified rounding for equivalent tests; record depth predicate differences explicitly.

Instrument writer coverage, receiver identity and workgroup participation. Require no new missing valid receivers, out-of-bounds accesses or conflicting stores in any new uniquely-owned mode. Record whether ordinary parallel mode is uniquely covered; do not assume it.

Compare complete GPU time versus the appropriate reference at the same semantics. Separate the exact parallel case from finite-ray performance. A correct parallel mode may be useful for numerical stability or input support even without a speed gain, provided its costs and limitations are explicit.

## 5. Task C — Atomic-free ownership completion, independently of sample count

Phase 6.1 ownership fixed the known 960x540 right-edge hole and eliminated owner-buffer atomics/resolve, but it had adjacent-receiver rounding differences, a projected-coordinate limit, Wave32/Int64 requirements and validation on one GPU configuration. Phase 7 excluded it.

Ownership is not the same optimization as Min-Max. If completed, it may be valuable for all retained sample regimes, including short original traversal. Evaluate this explicitly without making it mandatory before proof.

### C1. Parallel-ray ownership

Derive a unique pixel-to-ray owner from the new parallel grid/dispatch. Prove coverage and non-overlap for each direction, tie and clipped boundary. Explore whether the parallel path can avoid Int64 using bounded integer geometry; do not claim this for finite rays without a separate proof. Verify compiled feature requirements per permutation.

A parallel-ray solution does not automatically solve finite-ray ownership. Keep the capabilities and correctness status separate.

### C2. Finite-ray ownership follow-up (bounded)

Revisit Phase 6.1's analytic ownership only to address documented remaining defects:
- Correct receiver attribution for adjacent-ray rounding; compare receiver identity and values to independent scalar/canonical reference. Do not accept unintended neighboring receiver values just because the final mask is repeatable.
- Reproduce known edge holes, including 960x540 off-screen light (0.6,0.6,0.5), and validate repairs.
- Derive safe projected-light range, overflow bounds, rounding/tie rules, exact host/shader compatibility and behavior near the limit. Use parallel mode only when mathematically valid (or separately proven approximation). Do not use it as an arbitrary substitute for extreme finite lights.
- For unsupported ownership requests, return explicit diagnostic. No hidden fallback to the atomic owner/resolve path or nondeterministic original. A caller may explicitly choose the labeled original fallback; it does not inherit ownership guarantees.

Use no global owner buffer, global output atomics or full-screen resolve in the production ownership path. Diagnostic counting atomics are test-only. All required lanes must still load shared depth and participate in synchronization.

### C3. Qualification

Require independent owner/receiver identity checks, zero unexpected missing valid receivers, zero conflicting final stores, bitwise repeatability for identical inputs (at least 10 repeats on directed cases), no new quality artifacts, and scalar/exhaustive reference agreement within justified predeclared rounding. Re-run negative controls and GPU-based validation. Test original/Min-Max with and without ownership as applicable; no missed contributors in exact Min-Max paths.

Measure overhead on currently available NVIDIA at short, 128/256 and any qualified 127/255 candidate counts. Report complete pass absolute us/ms as well as relative ratios, especially 1080p and 4K. Prior Phase 6.1 showed short ownership cost 16–23% versus original; evaluate actual absolute cost rather than assume it is negligible. Keep performance and correctness decisions separate.

If ownership passes on available hardware, it may be offered as an explicit opt-in for eligible short and extended variants, with the actual tested capability/range scope. Consider enabling by default only if every selected configuration is valid, the documented performance budget is met and the owner has approved changing the existing short default. Otherwise keep the original no-ownership default. A second NVIDIA GPU is deferred; do not advertise broad conformance.

If any unresolved adjacent-receiver, coverage or capability issue remains for a path, keep it research-only or restrict it to its independently certified path. Do not make ownership a blocker for the established original/Min-Max release.

## 6. Task D — Sample count refinement

Existing user policy is short original below 64 and extended presets 128/256. Evaluate **actual** counts 63/127/255 as alternatives; do not assume that one fewer sample is faster, necessary for bounds, or equivalent quality. Preserve Phase 7 settings and public API unless the comparison supports a deliberate change.

- Audit array sizes, `thread_id + 1` start, loop bounds, maximum index, hard sample count, fade region, Min-Max 16-sample block construction, incomplete trailing blocks and workgroup depth coverage. Derive maximum valid index for each count and test off-by-one conditions.
- The observed Godot formula uses (READ_COUNT-1)*64-1; this alone does not prove the existing 128/256 implementations are unsafe or wasteful. Test the actual HLSL layout.
- Compare 60 vs 63 for short (different reach); 128 vs 127 and 256 vs 255 for extended near-neighbor reaches. For each new count compare Min-Max vs original at the **same actual count** to prove conservative acceleration. Do not compare different endpoint counts as exact equivalence.
- Keep hard/soft/fade semantics explicit; dropping the last sample may also shift fade weighting. Inspect blockers at last retained/removed sample, thin geometry, edges, motion and actual projected reach. Save mask differences and reference metrics.
- Compare DXIL size/instructions, shared memory, trailing block handling and native GPU time. Do not assume hardware counters if unavailable.
- If 63/127/255 gives a demonstrable implementation simplicity or performance benefit without unacceptable quality loss, add it as a documented qualified alternative or propose it as the new preset mapping. Actual sample count must be visible to the host/API, tests and docs. Do not silently map a request for exactly 128 to 127, or 256 to 255. Keep old exact 128/256 modes available unless the owner approves a public breaking change.
- Keep original below 64 unless explicit ownership is requested and qualified. Jitter independent. No new continuous extended count range.

Proposed gate: exact same-count algorithm correctness, no unexpected coverage/output errors, documented loss/gain caused by endpoint/fade, no systematic protected contact/thin regression. Require repeatable meaningful performance gain if speed is the adoption rationale (initial >=5% paired improvement beyond noise; a smaller measurable result may be documented, not advertised as satisfying the gate). If only implementation simplification is justified, no measurable performance regression beyond the Phase 7 budget and no material quality regression. Reject unnecessary added variants.

## 7. Task E — Optional depth jitter variant

TAA is an end-user runtime setting; it may be disabled. The shader must not assume that the renderer always applies TAA.

- Add at most one simple deterministic stateless depth-jitter experiment, inspired by the supplied GLSL's pixel-coordinate / frame-index noise, with magnitude in the documented transformed intersection/depth units. Do not jitter output pixel ownership or dispatch coordinates. Verify legal provenance if incorporating any borrowed code.
- A compile-time define such as `SSS_ENABLE_JITTER=0/1` controls the feature. Default OFF in every production mode. Disabled permutation must not require noise work, a frame index, extra passes, render history or new feature capabilities; preserve original behavior and layout compatibility (or explicitly version a required binding).
- If enabled, expose a documented strength and caller-supplied frame index for frame-varying noise; define deterministic fixed-frame behavior. A user-controlled TAA enable/disable selects the appropriate variant/parameters via the host. Do not force a TAA implementation into this library or auto-enable jitter in all engines.
- Same frame index, depth, light and settings must reproduce the same noise for a pixel. Frame variation is intentional, not a means of hiding output-write races. Ownership tests are independent and must pass with jitter disabled and enabled if that combination is offered.
- Re-derive Min-Max/early-rejection bounds for the **jittered** predicate. Compare accelerated mode against an exhaustive jitter-enabled reference using identical seed/strength. No missed contributors. If unsafe, use only original variant or reject the combination.
- Evaluate no-TAA/no-jitter, no-TAA/jitter fixed or animated, and an offline deterministic temporal-accumulation proxy where useful. Label the proxy as not actual engine TAA. If a real available renderer TAA is used, document its behavior and settings. Do not equate averaging with exact real-world TAA performance.
- Use static and moving camera/light sequences, thin/contact features, flat/depth-edge cases. Report per-frame hard/continuous mask metrics, spatial banding/noise, temporal residual, reference error, and native cost. Save comparable montages. Do not claim improvement solely because noise is different or a static image is blurred.
- No history buffers, denoiser or temporal reprojection pass. If jitter does not offer a defensible quality trade-off, exclude the permutation or document it as research-only. It must not delay other work.

## 8. Task F — Regression, available-hardware certification and packaging

### 8.1 Test matrix

Use existing Phase 7 tests, standalone shader compile and package smoke test. Add new configuration and negative tests. Freeze thresholds before candidate evaluation.

- All retained default and optional permutations, including original/fallback at legal short counts, 128/256 and qualified count alternatives; parallel/finite, ownership off/on only where supported, jitter off/on only where supported.
- GPU correctness on available NVIDIA; Intel fallback/parallel where actually compatible. Test invalid configurations, wave/Int64 requirements, projected-light bounds, missing frame index or invalid option, TAA-off selection and explicit fallback behavior.
- 720p/1080p/1440p/4K representative cases plus odd/small dimensions, off-screen and near-infinite lights, exact parallel axes/diagonals, boundary transitions, motion and thin features.
- Existing full regression, clean build and debug layer/GPU-based validation, no new resource/state/synchronization defects.
- Native complete-pass timing paired against frozen Phase 7 same-count/same-semantics controls on the same available GPU. Include required CPU dispatch setup, GPU mask clear, all dispatches/barriers; report CPU separately, exclude diagnostic/capture/readback/compilation.
- Use >=100 warmups, 200 measured iterations x5 independent runs for confirmation, interleaved A/A controls, raw medians/p10/p95/spread, device/driver/compiler and load conditions. Reuse previous stable/noise gates; noisy cases INCONCLUSIVE. No manual profiler dependency.
- Preserve previous short and extended performance (proposed within 2% paired geomean against same-count prior modes, no critical >5% regression beyond noise); extend only where correctness and cost are justified. No mixing different GPU performance ratios.
- Preserve the single self-contained HLSL source and independently compile all shipping variants in a fresh directory. No added production research .hlsli, extra owner/HZ/temporal passes or new required external dependencies.

### 8.2 Release decision

A valid outcome is an unchanged Phase 7 package plus documented rejected experiments. If new modes pass, build a separate local release candidate from the existing allowlist, preserve rc.1 and verify clean extraction, standalone shader compile, example and manifest hashes.

Default short stays original, 128/256 retain validated Min-Max selection, jitter OFF. Any new parallel path must be selected only for its tested mathematical/capability regime. Optional ownership only for certified scope; do not claim a property for unsupported fallback. Any new sample presets must be explicit and backward-compatible with the already published/local API unless owner approves a deliberate change.

Update README/integration/shader configuration/release notes, provenance/license notices and known limitations. The Phase 7 report's uncommitted changes and copyright holder confirmation remain operator release items; do not invent or change attribution, commit, tag, push or publish. Record revised source tree hash and clean/dirty state.

### 8.3 Deferred NVIDIA verification

Create a separate, concise runbook section for RTX 4070 Ti SUPER:
- Exact tested command sequence for adapter selection, clean build, capability/PSO tests, full correctness matrix, native performance controls and package smoke.
- Expected output paths, pass gates, and how to append evidence without rerunning or modifying already-completed experiments.
- Mark all 4070-specific results DEFERRED — NOT RUN. Historical results are not a substitute.

Do not request the operator to run this now. Completion of available-hardware work is not conditional on it.

## 9. Artifacts and definition of done

Deliver (paths may follow repository conventions):

```text
docs/
  phase7_1_status.md
  phase7_1_report.md
  phase7_1_runbook.md
  phase7_1_integration.md
configs/phase7_1/
  policy.json
  tuning_manifest.json
  confirmation_manifest.json
outputs/phase7_1/
  research_status.json
  parallel/
  ownership/
  samples/
  jitter/
  benchmarks/
  final/
  release/                # local only, if qualified
```

Report:
- Phase 7 frozen reference and actual available devices.
- Each proposed change, derivation, correctness, measured quality/performance, uncertainty and adoption status. Include all failures.
- Exact parallel/finite selection, receiver ownership and actual sample-count policy; no implicit TAA assumption.
- Final one-file shader configuration table, actual tests and evidence, package status.
- Remaining items only: deferred hardware validation, genuine unresolved defects, and owner-only attribution/publication decisions. Do not present loss of access to 4070 as a blocker for independent work.

The runbook must use actual tested PowerShell commands, not invented flags or placeholder commands, plus an explicitly unexecuted 4070. Preserve raw data, source/shader hashes, exact run IDs and prior package. Stop after all available tasks, regression and final report; no new research phase automatically starts.

**Execute Phase 7.1 now on the available hardware. Complete every independent validation and leave only the unavailable RTX 4070 Ti SUPER confirmation for later.**
