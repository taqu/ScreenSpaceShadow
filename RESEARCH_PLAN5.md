# Screen Space Shadows — Final Release
## Phase 7.2: RTX 4070 Ti SUPER Qualification and Release Finalization

**Objective:** Finish the deferred hardware qualification, close remaining release gates, and prepare the first stable release package from the Phase 7.1 implementation.  
**Suggested release version:** 0.2.0 (follow existing repository version policy).  
**Execution:** End-to-end on the now-available RTX 4070 Ti SUPER; no new algorithm research.

## 1. Starting state and release decision

Read the actual repository, Phase 7 and Phase 7.1 reports, `phase7_1_runbook.md`, release documentation, source, compile manifest, previous validation and benchmark artifacts.

Phase 7.1 produced the local candidate:

```text
outputs/phase7_1/release/screen-space-shadows-0.2.0-rc.1.zip
```

The prior 0.1.0-rc.1 candidate has a known critical defect: when clip w == 0 (including directional lights under orthographic projection), shadows are cast in the wrong direction. Phase 7.1 corrected the host light-side handling and introduced a valid exact parallel-ray path. **Do not ship 0.1.0-rc.1.** Preserve it privately as historical evidence. If it has ever been distributed, flag it to the owner as superseded/defective; do not delete or withdraw an external release without authorization.

Prior results on RTX 4060 Ti and Intel UHD 770:

| Feature | Phase 7.1 decision |
| --- | --- |
| Correct light-side handling at clip w == 0 | ACCEPT |
| Exact parallel-ray path (w == 0) | ACCEPT; 21–47% faster than the compared finite-dispatch control on previously tested workloads |
| Parallel ownership | ACCEPT; unique by construction and validated |
| Finite-ray atomic-free ownership | OPT-IN; 2 scalar outliers among 53,588 comparisons, scope/capability limitations |
| Tight READ_COUNT at actual 128/256 samples | ACCEPT; prior Min/Max timings improved 3–6% |
| 127/255 samples | REJECT; no gain |
| 63 as default in place of 60 | REJECT; about 4% cost and small quality change |
| Jitter variant | REJECT for packaging; no assumed TAA |
| Other HiZ/half/temporal research | Excluded from release |

Actual sample counts in the Phase 7.1 package: **12–63, 128, 256**; verify the precise legality function and default settings in source. Retain 60 as the default short configuration. Do not relabel actual 128/256 as 127/255. Preserve the exact accepted host/shader semantics.

Do not treat historical speed ratios as measurements on the new GPU. Previous Phase 7.1 evidence is retained separately. RTX 4070 Ti SUPER was explicitly deferred, and is now the primary final qualification target.

## 2. Execution contract

- Complete tasks A–F below without routine intermediate approval. Do not restart earlier research phases.
- Freeze the Phase 7.1 source, package, configuration and evidence before any change. Record revisions, SHA-256 hashes, actual working-tree state, toolchain and test inputs.
- Use an immutable run ID and status ledger (`outputs/final_release/status.json`) for each task, exact command, adapter, shader hash, result, failure, decision and next action. Resume from completed evidence.
- No new algorithms, tuning sweep, temporal jitter, near-parallel approximation, 127/255 replacement, vendor-specific shader, Wave16/Wave64 optimization or Global HiZ revival.
- Fix only verified release-blocking defects. For every fix, minimize scope and rerun affected tests plus the release regression. If a fix changes shared code used by a previously qualified GPU/fallback path, requalify that path on the available device or retain its prior validated configuration; do not claim stale results validate a changed binary.
- A failure in optional finite ownership must not hold back otherwise valid original/Min-Max/parallel release paths: remove or disable the failing optional variant from the product manifest, preserve research source and document the decision. A failure in a mandatory default path blocks the stable version until corrected.
- Do not require AMD, other hardware, manual PIX captures, real-game assets or human preference testing. Report untested scope honestly. PIX/hardware counters optional; native GPU timestamps and actual GPU correctness are mandatory for claims.
- No destructive git operations, unrelated changes, publication, push, tag or attribution changes without owner authorization. Creating a local release archive is the requested goal.

## 3. Task A — Environment and source/package audit

### A1. Select the new GPU explicitly

- Enumerate adapters; verify the actual selected device is RTX 4070 Ti SUPER by name, vendor/device ID and adapter LUID or repository-equivalent identity. Do not use default-adapter assumptions.
- Record Windows version, driver, D3D12 runtime, shader model, DXC path/version, MSVC/SDK, WaveOps, min/max lane count, Int64ShaderOps, and actual successful fixed-Wave32 PSO creation/execution. A diagnostic lane-count result is preferable to inference from a capability range.
- Keep the validated logical sharing/threadgroup width separate from the hardware wave size.
- Record current GPU load, available telemetry, thermal/clock conditions where practical, and other potentially interfering activity. Do not terminate user applications or change driver/system settings.
- Inspect prior 4060 Ti and Intel manifests and verify which comparisons apply to the current source revision.

### A2. Clean build and frozen control

Run the actual Phase 7.1 runbook commands, adapting only paths/adapter selection as necessary. Use an empty build directory. Compile all product permutations and run a representative package smoke test before modifying any files.

Preserve a reference copy of the prior candidate source/manifest. Ensure `ScreenSpaceShadows.hlsl` is the only production HLSL file and requires no external .hlsli dependency. Independently compile it in a fresh directory with only the documented toolchain and source.

If the repository is dirty, do not silently discard changes, label the revision clean, or overwrite the old candidate. Distinguish user changes, previous phase changes and new release changes. Record exact source-tree digest, or use the existing reproducible manifest mechanism.

Gate A: actual 4070 Ti SUPER, required capabilities, clean build, compile isolation and auditable reference verified.

## 4. Task B — Final correctness qualification on RTX 4070 Ti SUPER

Use the existing full regression script (e.g. `test.ps1`), Phase 7.1 validation harness and independent references. Verify that tests actually use the requested adapter and candidate shader binaries. Save exact commands, exit codes, raw logs, run IDs, input manifests and relevant output maps.

### B1. Product configurations

Test every shipping compile permutation; GPU tests cover each supported family and representative short values:
- Short original: legal values 12–63, including minimum, representative 16/32, default 60 and maximum 63. Min-Max disabled.
- Extended: actual 128 and 256, Min-Max enabled on compatible Wave32.
- Extended original fallback: actual 128 and 256 with Min-Max disabled; do not alter reach.
- Exact parallel-ray path and finite-ray path where supported; test each retained traversal family.
- Parallel ownership and optional finite ownership where supported; independent of sample count, including original short where the existing candidate supports it.
- All actually exposed settings/combinations, including edge flags if present. Reject invalid or untested combinations rather than advertise them.

Unit-test unsupported counts (including 0, 11, 64, 127, 129, 255, 257), negative values, invalid configuration/feature combinations, shader model/WaveOps/Wave32/Int64 absence, extreme light projection, fallback and PSO failure. Follow actual legality rules; do not expand the released sample-count set.

The shipping jitter path must remain absent/disabled. No frame-index/TAA dependency or hidden research permutation.

### B2. Critical orthographic light-direction regression

The wrong-side shadow defect is a release blocker. Reproduce the old issue using the frozen 0.1.0-rc.1 reference where available. Confirm the fixed host maps the light direction correctly independently of GPU.

Use an analytic plane with a known blocker and light direction; determine the expected shadow side from an independent geometric reference, not merely a shader-to-shader comparison. Include:
- Orthographic directional lights with clip w == 0, both signs along X/Y and diagonal directions.
- Exact w == 0 under perspective where the host can represent it.
- Finite converging/diverging projected rays, near-zero nonzero w on both sides, and camera/light sweeps through the boundary.
- Odd and small dimensions, off-screen light, viewport edges, reverse-Z and projection conventions supported by the product.

Require no wrong-side shadows, finite/infinite classification errors, unexpected missing valid pixels in the new parallel path, invalid division/NaN/OOB access, or new finite-path regressions. Do not use an arbitrary coordinate-based near-parallel approximation. Keep the exact selection contract and document the host projection conversion.

### B3. Min-Max correctness and tight READ_COUNT

Re-run original-equivalent traversal tests at actual 128 and 256 for both finite and parallel supported modes. Audit/verify maximum depth-array index, READ_COUNT, hard/fade sample ranges, trailing block/reduction bounds, sharing width and barrier participation.

Require zero missed contributing samples against the exact independent/exhaustive predicate and equivalent per-writer output. Compare against the pre-tight-READ_COUNT configuration with otherwise identical settings where available. Do not count a change in reach as a performance improvement.

Use original writer-level comparisons and unambiguous output pixels where legacy finite output is inherently non-deterministic. Do not assume pixel-exact final legacy masks in multiple-writer regions. Characterize any unexpected new coverage or conflicting writes separately.

### B4. Ownership qualification

For the parallel path, verify analytic unique receiver coverage and no conflicting stores across supported directions, signs, sizes, boundaries and sample settings. Confirm actual capability requirements; do not imply Intel or non-Wave32 support for combinations not tested.

For finite atomic-free ownership:
- Reproduce the known prior 960x540, light (0.6,0.6,0.5), default camera coverage case. Run the full directed ownership corpus, including formerly missed edge receivers, and confirm zero unexpected missing valid receivers / conflicting final stores within supported scope.
- Check independent receiver identity and scalar/canonical value. Review the two Phase 7.1 scalar outliers among 53,588 comparisons, including exact inputs, expected/observed values and error cause. Distinguish intended evaluation at the stored texel from an unintended adjacent receiver or a real intersection error. Do not loosen reference thresholds after observing new results.
- Require bitwise repeatability for identical inputs (at least 10 repeats of directed failure cases) and schedule-independence where semantically equivalent; test original and Min-Max combinations at same actual sample count. Verify negative tests detect broken coverage/ownership.
- Enforce the declared projected-light range (historically +/-2^20 pixels) in the host and identical shader semantics, including just below/at/above boundary, positive and negative coordinates, and Int64 overflow bounds. Unsupported explicit ownership requests fail or require explicit opt-in non-deterministic fallback; never silently use legacy atomic resolve or claim fallback is deterministic.
- Confirm no owner buffer, global output arbitration atomics, full-screen resolve or additional required pass in the shipped atomic-free path. Diagnostic counters are tests only.

Finite ownership stays opt-in if qualified on the new device; do not promote it automatically to default, including short samples. If the outliers indicate unresolved wrong-receiver values or hard correctness failure, restrict/exclude the variant from the release manifest and document it. Correct optional behavior is more important than feature completeness.

Existing default finite paths intentionally preserve known upstream multiple-write behavior and edge-column holes; reproduce/characterize them as explicitly documented legacy limitations. No new defects are allowed. Do not advertise default finite output as uniquely owned or deterministic.

### B5. GPU validation and regression

Run D3D12 debug layer and GPU-based validation on the new GPU for retained variants. Save validation messages and full test exit codes. Fix unexpected errors and rerun. Representative matrix: 720p/1080p/1440p/4K plus odd/small sizes; sparse/dense, plane, thin geometry, discontinuities, grazing/diagonal directions and static/moving camera/light.

If another previously tested GPU is available, run a final smoke/regression on it. If not, use archived Phase 7.1 evidence only for identical source/binary/capability scope and label any new untested configuration. No invented cross-vendor result.

Gate B: all mandatory retained modes pass on RTX 4070 Ti SUPER; correct orthographic light direction, exact conservative acceleration, no unexplained new validation/coverage errors. Optional features failing qualification are excluded, not marked PASS.

## 5. Task C — Native performance qualification

Use Phase 7.1's actual native D3D12 timestamp benchmark and unchanged correctness-passing binaries. PIX and hardware counters are optional and cannot block this task.

Compare on the **same RTX 4070 Ti SUPER** with matched scene, depth format, output, actual sample count/reach, settings, compiler/flags and dispatch scope:
1. Original short vs final short, default 60, representative 16/32/63.
2. Original 128/256 vs final Min-Max 128/256 on the finite path.
3. Pre-tight READ_COUNT vs final tight READ_COUNT at same count, if the frozen control is available.
4. Exact parallel path vs a legitimately comparable validated parallel/reference control. A finite dispatch can be a cost diagnostic but is not an equal-quality speed comparison unless actual ray geometry and semantics match.
5. Finite and parallel ownership on/off at same actual settings, where qualified, with absolute overhead and memory.

Use 720p, 1080p, 1440p and 4K, representative sparse/dense/edge/thin workloads; a declared representative matrix, not a new exhaustive research sweep. Native complete GPU pass includes required mask initialization, all dispatches, resource barriers/transitions and setup passes, if any. CPU dispatch-list construction/submission is reported separately. Exclude compilation/allocation/capture/readback/diagnostics.

- 100 or stable warm-ups, 200 measurements x 5 independent runs per confirmation case, interleaved paired variants, same-binary A/A control. Record median, p10/p95, min/max, spread, absolute us/ms and raw samples.
- Reuse frozen timing noise criteria (historical 5% run-median spread for non-tiny data, idle-load control where measurable). Retry contaminated cases in a bounded way; unresolved cases are INCONCLUSIVE, not speedups. Do not terminate apps or wait indefinitely.
- Run a frame-like/alternating-depth-resource control if practical, labeled separately from hot-cache benchmark. No manual performance-profiler prerequisite.
- Compare the final consolidation with earlier configurations at equal scope. Preserve prior 2% geomean/5% critical-case refactor regression criteria where applicable; primary Min-Max target >=5% paired improvement over same-reach original at 128/256, measured on this device. Do not require the exact historical 4060 or 4070 percentages.
- Correctness-oriented optional modes need not be faster than original; report actual cost and do not claim a performance win without evidence. Preserve default unchanged.
- Record shader binary, groupshared size, group/wave configuration, resource/extra memory and optional mode costs.

If valid evidence cannot confirm an optional performance claim, remove that claim or optional variant. If a mandatory performance regression is demonstrated, fix the regression or retain the previous validated equivalent implementation within the corrected host; never downgrade to the defective 0.1.0-rc.1 host. Keep uncertain measurements separate from validated results.

Gate C: stable native performance measurements support the retained defaults and their documented Min-Max advantage; no fabricated claim. Explicitly label remaining uncertainty if any.

## 6. Task D — Release surface and documentation freeze

Update only the release-ready product files and documentation. Keep one self-contained production HLSL file, host dispatch/selection implementation, compile manifest and minimal D3D12 example.

Document the final sample contract: actual 12–63 (default 60), 128 and 256; original traversal for short, accepted Min-Max for extended on Wave32, original fallback where verified. Document parallel vs finite projection handling, including exact clip w == 0, corrected light-side direction, host conversion and no near-parallel approximation. Include precise output mask convention, depth/coordinate conventions, required resources/bindings, constants, synchronization, and capability diagnostics.

Clearly distinguish:
- Accepted parallel path / unique parallel ownership within its tested scope.
- Default finite original/Min-Max behavior and inherited write ambiguity/edge-column limitations.
- Qualified finite atomic-free ownership as explicit opt-in (or excluded if Task B fails), feature and range requirements, scalar comparison semantics and known limitations.
- Intel fallback and actual tested NVIDIA devices; other hardware untested.
- No jitter or TAA assumption. No experimental HZ/far/half/temporal shaders in the product.
- Historical 63-default/127/255 experiments rejected. No silent count remapping.

Update README, integration example, shader configuration, benchmark tables, changelog/release notes, and tested-support matrix. Summarize Phase 7.1 changes and the 4070-specific final results separately from historical 4060/Intel results. Include sample screenshots from generated procedural scenes if already produced.

Review all notices against the actual third-party source/license obligations and repository attribution. Phase 7.1 reported copyright holder "taqu" as pending owner confirmation. Do not invent an identity, alter attribution unilaterally, or declare permission verified when it is not. Preserve notices and mark confirmation as an owner-only release condition.

Gate D: complete, accurate product docs and allowlisted source; prior defective candidate explicitly superseded; permissions/attribution status recorded.

## 7. Task E — Create and validate the local release archive

Suggested stable version is 0.2.0 because Phase 7.1 candidate is 0.2.0-rc.1. Check actual version scheme, existing tags and package tooling; do not collide with an existing release. The intended local artifact is:

```text
screen-space-shadows-0.2.0.zip
screen-space-shadows-0.2.0.zip.sha256
```

If any mandatory gate fails, or the owner has not confirmed attribution/authorized a release commit needed by the repository's provenance policy, prepare a new clearly labeled release candidate (e.g. 0.2.0-rc.2) and record exactly why the stable release is not finalized. Do not overwrite rc.1. All technical work should still be completed.

### E1. Source provenance and package construction

- Inspect git status and version metadata. Preserve existing user changes. If the owner separately authorizes committing/tagging, use the project's documented release process and build from the exact validated committed revision; otherwise do not commit/tag/push. Prepare the release-ready tree and tell the owner the minimum remaining command sequence. Never mark a dirty source as clean.
- Version strings in code/build/docs/package must be consistent. Keep explicit source revision + source tree digest, build/toolchain/validation metadata and dirty flag where appropriate.
- Use the existing explicit package allowlist instead of including the entire working tree. Include one single-file production HLSL source, necessary host code/API, minimal example, docs, compile manifest, license/notice and permitted test resources. Include bytecode only if the existing package contract supports it and all included binaries correspond to the validated source.
- Exclude research shader sources/binaries, .hlsli dependencies, private captures, credentials, absolute machine-local paths, temporary outputs and unrelated files. Preserve historical research outside the release archive.
- Create package manifest with sorted file list, file SHA-256, version, source revision, source-tree state, supported scope, and artifact provenance. Generate archive SHA-256 file. Do not fabricate a signature.

### E2. Fresh extraction smoke test

Extract archive into a fresh directory without source-tree include paths, generated cache or incidental dependencies. Compile the single HLSL source in isolation, build the minimal host example, run supported representative variants on actual hardware, validate unsupported configuration diagnostics, and verify output masks and expected resource contract.

Verify:
- Exactly one production .hlsl file and no required .hlsli.
- All files match manifest/checksums.
- Release version and documentation match actual contents.
- No defective old host path, excluded research kernels or hidden TAA/ownership dependencies in default configurations.
- Exact commands in docs work from extracted package.
- Package smoke test and full final regression have real exit codes and retained logs.

Gate E: valid, reproducible local archive and verified checksum; if stable release prerequisites are unresolved, clearly labeled RC instead.

## 8. Task F — Final report and handoff

Deliver the following, adapting actual repository paths:

```text
docs/
  final_release_report.md
  final_release_runbook.md
  release_notes.md
outputs/final_release/
  status.json
  validation/
  benchmarks/
  package_smoke/
  release/
```

The final report must include:
1. Release verdict: RELEASE READY / RC ONLY / BLOCKED; mandatory and optional gate statuses and actual package filenames/checksums.
2. Source revision, dirty/clean status, exact environment and actual selected 4070 adapter, toolchain and GPU features.
3. Full correctness/test summary and evidence paths, including orthographic wrong-direction regression, exact parallel path, 128/256 Min-Max, tight READ_COUNT, ownership and its residual limitations, default legacy behavior, fallback.
4. Native timing tables by actual resolution/sample/variant on 4070, separate historical 4060/Intel tables, memory/extra-resource requirements, noise and test scope. No performance claim based on cross-GPU comparison.
5. Exact final configuration matrix: retained, opt-in, excluded, unsupported; test status per actual device.
6. Archive contents/manifest verification, version, build/test output, package smoke, notices and owner-only conditions.
7. Minimal unresolved work: attribution confirmation, release commit/tag if authorized, publication decision or genuine test defect. Do not reopen completed research. Other untested GPU models are documented limitations, not arbitrary release blockers.

The runbook contains actual tested PowerShell commands for clean build, explicit 4070 selection, shader permutations, regression/GPU validation, native benchmark, package build/hash and fresh smoke test. Use real repository commands, not fabricated flags. Include optional owner-only commit/tag/publication commands as clearly unexecuted procedures; never perform them without appropriate authorization.

## 9. Definition of done

- Deferred RTX 4070 Ti SUPER qualification is actually executed and documented.
- Mandatory default product modes pass correctness, GPU validation and native performance review; orthographic wrong-side defect remains fixed.
- Finite ownership qualified as explicit opt-in or excluded; parallel path/ownership and actual sample count contract documented accurately.
- Final production shader stays one file; original, 128/256 Min-Max and compatible fallback remain supported. No new research features included.
- Stable 0.2.0 archive only if mandatory technical and owner/provenance gates are satisfied; otherwise a verified new RC with explicit remaining owner decision(s). Package hashes, clean extraction and smoke test verified.
- No public publishing or release deletion without owner authorization.
- All evidence, reports and reproducible commands delivered. Stop after release finalization; no new phase or optimization research.

**Execute the final qualification now. Complete all independent technical work on the available RTX 4070 Ti SUPER, then create the validated local release package and report the exact remaining owner-only decisions.**
