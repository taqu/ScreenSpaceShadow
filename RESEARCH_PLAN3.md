# Screen Space Shadows — Phase 7
## Production Consolidation, Single-File HLSL and Release Preparation
### Autonomous coding-agent instructions

**Platform:** Windows x64 / Direct3D 12 / HLSL / DXC  
**Optimized target:** Wave32 using standard HLSL wave operations  
**Primary objective:** Ship a compact, maintainable shader integration package based on the validated research, not another experimental algorithm.

## 0. Mission

Resume the completed Phase 6.1 repository. End algorithm research and consolidate the usable implementations into **one self-contained production HLSL source file**.

The product must expose the following sample configurations:

- **Short / Original:** legal sample counts strictly below 64, using the original Bend Studio traversal and behavior.
- **Extended 128:** exactly 128 samples, using the accepted Wave-local 1D Min/Max acceleration (`mm16`) on compatible Wave32 hardware.
- **Extended 256:** exactly 256 samples, using the same accepted acceleration.

The desired result is one compact shader source with compile-time permutations, a small host-side integration contract, clear capability fallback and a reproducible test/release package. Do not require a renderer to integrate separate HZ, far traversal, temporal, owner-resolve or research shaders to use these three configurations.

Preserve the original algorithm and prior research evidence. Do not force further quality research into the release. A release candidate may be produced autonomously; do not publish to an external service, create a public release, or push changes without authorization.

## 1. Starting evidence and retain/reject decisions

Read the repository's real source, integration guide, runbook, licenses, reports and prior benchmark data before modifying code. In particular inspect Phase 0–5 final report, Phase 6 and Phase 6.1 reports, the pre-change shader manifest, `orig`, `mm16`, `auto`, `owned` and `ownedmm16` implementations, and CPU dispatch generation.

Phase 6.1 found:

| Item | Evidence / decision |
| --- | --- |
| Original | Short-range baseline remains appropriate; known duplicate writes and rare unwritten valid receivers must be disclosed. |
| `mm16` / `auto` | Accepted equivalent-quality acceleration at 128 and 256 on Wave32; not beneficial enough at 96 to change the threshold. |
| `owned` / `ownedmm16` | Atomic-free ownership using analytic ring geometry and corrected bounds; 57 cases x 4 sample settings passed coverage, single-store and repeatability checks. Additional capability/range limits and small semantic differences remain. |
| Deterministic performance | At 4K prior owner/resolve path ratios improved to 0.18/0.28/0.43 for 60/128/256; however `ownedmm16` was 1.21x/1.18x `auto` at 1080p for 128/256. |
| Ownership limitations | Requires Wave32 and Int64ShaderOps in the tested implementation; projected light within 2^20 pixels. Adjacent-ray issues in 0.027% of pixels, 7,132 lit/shadow flips in the reported corpus, 0.24% differing from previous deterministic result by >1 LSB. One ownership GPU/driver/compiler combination validated. |
| Global HiZ / half-res / far split | Rejected for product use: cost, split seam, 4K quality and coverage trade-offs. |
| Temporal / adaptive thickness / coherent scheduling | Rejected; research-only. |

Use actual repository values if they differ from this summary. Historical results are not Phase 7 measurements.

The validated product algorithm is the original traversal plus the accepted 16-sample Min/Max block acceleration. Ownership is a separate correctness policy, not a prerequisite for Min/Max or a reason to introduce a mandatory atomic owner/resolve pass.

## 2. Scope and non-goals

### Required

1. Freeze research and pre-consolidation reference implementations.
2. Consolidate retained shader logic into one independently compilable production HLSL file.
3. Expose only the intended Short, Extended128 and Extended256 sample family to the new product API/build manifest, with a well-defined original fallback.
4. Preserve sample semantics, depth conventions, wave/group layout, resource bindings and dispatch behavior, except explicitly documented and tested integration changes.
5. Decide whether existing atomic-free ownership can safely be retained as an optional compile-time policy inside the same file. Keep it isolated if not release-qualified.
6. Provide host-side dispatch/selection integration, standalone example, regression and native GPU benchmark, package documentation and final report.

### Do not implement

- New shadows, sampling or quality algorithms; global min/max pyramid, HZ/far pass, half-resolution traversal, spatial denoising, temporal history, ray tracing, adaptive thickness/bias search or coherent block scheduling.
- New Wave16/Wave64 optimization, vendor intrinsics, additional GPU hardware requirements or engine-specific plugins.
- A new application framework, renderer rewrite or a large cross-platform abstraction.
- A universal one-size-fits-all shader with runtime branches for every previous experiment.
- Hidden quality reductions, sample-count rounding, extended reach changes or performance claims without measured evidence.

The prior experimental code and results belong to the research/testing archive, not the production shader's include graph or public mode enumeration.

## 3. Public sample policy and compatibility

### 3.1 Exact configuration contract

The proposed product selection contract is:

| Requested N | Product configuration | Compatible Wave32 | Other supported devices |
| --- | --- | --- | --- |
| Legal N < 64 | Short / Original | Original | Original |
| N = 128 | Extended128 | Min/Max 16 | Original at 128, if verified |
| N = 256 | Extended256 | Min/Max 16 | Original at 256, if verified |
| N = 64 through 127 | Not a retained product configuration | Reject with supported choices | Same |
| N = 129 through 255 | Not a retained product configuration | Reject with supported choices | Same |
| N > 256, nonpositive or invalid | Unsupported | Reject | Reject |

N = 64 is not a short configuration. N = 128 and 256 are the two retained extended presets. Do not silently map 64–127 to 128, 129–255 to 256, or 256 to 60 on fallback.

This is an explicit packaging decision: the user's requirement specifies short counts below 64 and two extended presets, not a continuous extended sample-count range. If an existing legacy application requires other legal counts, retain legacy source and tests separately, or expose an explicitly documented legacy compatibility path outside the new release API. Do not introduce extra production shader permutations by default.

Inspect the upstream compile-time constraints (hard/fade sample counts, array dimensions, group sharing, unrolling, alignment). Only legal counts below 64 are supported. Preserve the upstream default (previously 60 samples). Build and document the actual supported short values, for example 16, 32 and 60 if legal; do not promise every integer from 1 to 63 without proving it. If the shader is delivered as source, allow additional legal short compile-time counts that are validated under the documented constraints. If 63 is not legal, reject it with a clear diagnostic, but test host policy on both 63 and 64.

N is a sample count, not necessarily a distance in projected pixels or world units. Keep the original sample-count-to-reach mapping and document it. Do not turn the 128/256 modes into a new near/far split.

### 3.2 Capability selection

- Preserve the existing original-path requirements. Do not force `[WaveSize(32)]`, Wave32-only code, Int64ShaderOps or a new feature check onto short or original fallback shaders.
- Optimized extended path: verify required wave-ops capability, shader model, successful fixed-Wave32 PSO creation and actual execution. Use the established `[WaveSize(32)]` or existing equivalent explicit contract. A wave-lane min/max range alone is not proof of compatible execution.
- Keep the logical sharing/group size used by the validated Bend algorithm. A 64-thread group may contain two physical Wave32s; do not replace original sharing with a single wave without proof. Retain proven group size and sample/block layout.
- Intel UHD 770 previously executed the original path with Wave16; the optimized path is not supported. Use the verified original at the requested retained sample count where available; otherwise fail explicitly. Do not compile an incompatible PSO speculatively during normal execution.
- If a requested configuration cannot be supported, return a structured diagnostic and the available alternatives. Distinguish original fallback from an optimized path in logs and benchmarks.
- Cache capability/PSO selection outside the per-pixel shader. No per-frame GPU benchmarking, vendor ID tuning, or runtime selection based on scene content.

### 3.3 Optional deterministic ownership

Consider `owned` and `ownedmm16` as an **orthogonal, explicit opt-in ownership policy** for the retained 128/256 configurations; not a third extended sample count and not a default requirement. Preserve it only if release gates in section 8 pass.

Short-path production behavior remains original; do not enable ownership by default below 64.

If ownership is release-qualified:
- Define a separate compile permutation from the same production source, using the verified analytic ownership predicate and associated corrected CPU dispatch bounds.
- Require Int64ShaderOps, fixed Wave32 and the actual validated projected-light range. Validate the range in the host with identical units and rounding.
- Do not silently fall back from deterministic output to a known nondeterministic or coverage-defective path. For an unsupported ownership request (including extreme light projection), fail with a diagnostic or allow an explicit caller-selected original/fast fallback that is labeled non-deterministic. No hidden `det` owner-buffer/resolve path in the product.
- Characterize semantic differences (first ring-ray owner vs prior lowest-slot winner; adjacent-receiver rounding and lit/shadow flips), not just repeatability. Document the contract and limitations.
- Keep original fallback behavior untouched when ownership is not explicitly selected.

If ownership is not release-qualified, archive its implementation and test harness unchanged or as an experimental branch/module outside the production shader. Do not ship a broken define or advertise deterministic guarantees. Continue release preparation for original and validated performance configurations.

## 4. Work package A — Freeze research and audit integration

- Read repository instructions and source tree. Identify the exact retained CPU dispatch implementation, HLSL entry points, upstream includes, helper functions, resource layouts, defines, settings and compilation commands.
- Record current revision, source hashes, shader binary hashes, compiler and flags. Preserve the original licensed source and the validated pre-Phase-7 `orig`, `mm16`, `owned`, `ownedmm16` controls. Retain prior reports/manifests and raw evidence.
- Run existing build and test script (e.g. `test.ps1`) before refactoring. Save exit codes and actual results. Reproduce representative native timing/quality controls on available NVIDIA; verify Intel fallback if accessible.
- Identify which files are production dependencies vs research, diagnostics, reference or benchmark code. Create a retain/archive matrix for all prior method identifiers and their status. Do not delete uncommitted or unrelated user files, or rewrite git history.
- Define a small product API and compile manifest first. Reuse the existing renderer/benchmark harness for integration. Do not create an unnecessary graphics framework.

Gate A: reference source and executable control configurations preserved; existing baseline behavior recorded; retained vs archived methods clearly defined. Missing essential reference/GPU access is an explicit blocker, not approval to rewrite from memory.

## 5. Work package B — Single-file production HLSL

### 5.1 Mandatory deliverable

Create one canonical production file, suggested name:

```text
shaders/ScreenSpaceShadows.hlsl
```

The exact casing/path may follow repository conventions. It must be independently compilable without external shader includes, generated code assembled from multiple files, research headers or engine-specific includes. Use no separately distributed .hlsli files for production shader dependencies. This means **one HLSL source file**, not necessarily one binary or one compute PSO.

Keep the required CPU dispatch generation on the host. One HLSL file does not eliminate Bend's CPU dispatch list or the need for resources/constants. The standalone package must provide an integration example and the necessary host-side implementation or well-defined reusable host API.

### 5.2 Layout

Use a maintainable ordering:

1. Original copyright/license notices and upstream attribution; notices for modified sections.
2. Public compile-time configuration and compile-time validation.
3. Common resource bindings and parameter structures.
4. Shared math and coordinate/depth utilities.
5. Original depth sampling and shared-memory layout.
6. Optional proven block Min/Max construction/query, compiled only for Extended128/256 accelerated permutations.
7. Original-equivalent intersection, attenuation, fade and accumulation.
8. Optional direct-store ownership predicate, only if release-qualified.
9. Compute entry point(s) and final store.

Reuse common logic where it is proven equivalent. Prefer a small common traversal with compile-time switches over duplicated 128 and 256 copies; preserve original code ordering and floating-point behavior. If sharing/refactoring one function would change arithmetic or compiled resource use, keep a narrow separate original function inside the same file rather than forcing deduplication.

### 5.3 Configuration model

Example public compile definitions (adapt names to repository standards, not blindly copy):

```text
SSS_SAMPLE_COUNT = a legal short count | 128 | 256
SSS_USE_MINMAX   = 0 | 1
SSS_USE_OWNERSHIP = 0 | 1  (only if qualified)
```

Rules:
- Short: SSS_USE_MINMAX=0, SSS_USE_OWNERSHIP=0 for product default.
- Extended128/256 on compatible Wave32: SSS_USE_MINMAX=1.
- Extended128/256 original fallback/reference: SSS_USE_MINMAX=0.
- Min/Max block size fixed to the validated 16-sample method. Do not expose untested block sizes.
- Unsupported combinations fail at compile time where possible and before dispatch in the host.
- Do not introduce a dynamic sample-count uniform for configurations that depend on compile-time array sizes/unrolling. Build separate binaries/PSOs for retained permutations, all from this file.
- If a single compute entry point can be used safely with compile defines, prefer it. Separate entry points inside the same file are acceptable where necessary for capability or semantic isolation.
- Ensure original/fallback variants do not execute or carry optimized-path groupshared allocation, fixed-wave requirement, unused atomic buffers, hierarchy bindings or higher capability requirements due to unconditional declarations.
- Preserve documented upstream settings (surface thickness, bilinear threshold, hard samples, fade, edge option, precision offset or other existing controls as actually supported). Do not add unvalidated defaults; IgnoreEdgePixels remains a documented explicit upstream option only if validated in the retained configurations. It is not default.

### 5.4 Refactoring discipline

- Start by consolidating source mechanically with minimal semantic changes. Compile and regression-test after each meaningful extraction/deduplication.
- Do not alter floating-point evaluation order, FMA/contraction, precision types, signedness, casts, sample footprints, branch predicates, fade or parameter units merely for aesthetic cleanup.
- Validate includes/macros, multiple definitions, register binding conflicts, conditional resource layout, shared-memory array sizes and thread group metadata for every variant.
- Preserve correct barrier participation, wave active masks, candidate order and conservative skip semantics. Do not move a return across group synchronization.
- Check compiled DXIL metadata and disassembly where useful; record shader model, resource binding, wave size, group size, shared allocations and binary size. Binary identity may be lost by source consolidation; exact behavior and native timing must be demonstrated. If binaries differ, record why and compare.
- Run a compile isolation test in a fresh directory containing only the production HLSL source and DXC/toolchain. No repository include path should be required. Compile all shipped permutations and reject invalid ones. A clean package must not accidentally pick up a development .hlsli.

Gate B: one independently compilable production source, validated compile manifest for retained modes, and no production dependency on research shaders.

## 6. Work package C — Host API and reference integration

Prefer the existing codebase and a small C++ integration surface over a new abstraction. Provide a concise usage example including all actual required steps.

### 6.1 Required host contract

Document and implement or retain:
- Sample configuration selection and capability checks.
- Pipeline compilation/cache keys: sample count, acceleration/ownership policy, compiler flags, binding layout and supported settings.
- CPU dispatch-list generation and actual mapping from viewport/light coordinate to dispatch records. Preserve validated logical sharing width and original bounds for non-owned modes. Use corrected bounds only when the associated ownership implementation is selected.
- Required depth input, dimensions, resource format compatibility, single-sample assumption, near/far/projection depth conventions, clear value, reversed-Z if supported, coordinate transforms and projected light units.
- Exact constants/struct packing, SRV/UAV/sampler bindings, root-signature expectations and shader entry point(s). Use reflection or static assertions/checks where practical.
- Full-resolution output mask format, polarity, expected value range, valid receiver policy, initialization, overlapping-writer limitation in original modes and consumption/compositing example.
- Resource state transitions, UAV ordering, queue/fence lifetime and pass ordering. No hidden HZ, owner-resolve or history resources.
- Error handling for invalid configuration, unsupported capabilities, invalid inputs, and projected-light limits for optional ownership.

Resource names/registers may follow current repository conventions. If ABI changes are necessary, version and document them; do not silently break existing integration.

### 6.2 Minimal public examples

Provide one working standalone Windows/D3D12 example, preferably by simplifying the existing harness rather than creating a new renderer:
1. Original short configuration at upstream default (historically 60 samples).
2. Extended128.
3. Extended256.
4. Explicit original fallback for the extended counts.
5. Optional deterministic ownership only if qualified.

Include a reproducible procedural depth/geometry scene, output shadow mask and a simple visualization. The example must build/run from the package without research-only files. Include copy-paste-ready host integration steps or sample code. The user should be able to copy one HLSL file into a renderer and adapt the host dispatch/resource contract.

### 6.3 Tests of selection

Unit-test N = invalid, 0, 1, legal short values, 63, 64, 96, 127, 128, 129, 192, 255, 256, 257 and a large value. Test optional policy requests, no WaveOps, unsupported shader model, Wave16, no Int64 capability, extreme light projection, PSO failure and fallback unavailable. Test actual supported adapters separately. Do not infer exact supported short counts from the sample list; assert the documented legality function.

Check that each original configuration selects original traversal; no hidden long-mode branch below 64. Extended auto selection must preserve N on fallback. Unsupported sample counts must produce a clear, testable error. Legacy support, if any, remains outside the new public contract.

## 7. Work package D — Research archive and release surface

Separate product and research code according to repository conventions. Suggested layout:

```text
shaders/
  ScreenSpaceShadows.hlsl      # sole product shader source
src/                          # host integration / dispatch generation
examples/                     # minimal standalone integration
tests/                        # production regression and archived reference comparisons
research/                     # or retained existing research paths, excluded from release
third_party/                  # unmodified licensed upstream reference and notices
docs/
  integration.md
  shader_configuration.md
  benchmarks.md
  release_notes.md
  phase7_report.md
  phase7_runbook.md
LICENSE
NOTICE                        # as required by actual licenses
README.md
```

The exact repository structure may differ. Do not physically move large raw data or rewrite prior reproducibility paths unnecessarily. Archive through explicit build-target separation and a release allowlist if that is simpler. Preserve git history, earlier reference binaries/manifests, phase reports and scripts needed to reproduce prior comparisons.

Exclude Global HiZ, far/half passes, temporal, adaptive bias, coherent traversal, atomic owner-resolve and discarded experiments from the product shader, default executable, public mode enumeration and release package. Keep diagnostic/test code separate. Do not delete useful research or user data.

If optional ownership passes release gates, include its analytic helper only in the single product file and compile it only when selected. Otherwise keep it available as research code outside the product.

Audit the actual upstream license distribution and repository license. Preserve copyright, attribution, license texts, modification notices and any required notices in the consolidated shader and package. Do not assume the project's license can replace third-party license obligations. If redistribution permission is unresolved, stop external packaging claims, preserve private work and report the exact issue.

Do not distribute protected game assets, capture data, private paths, credentials, machine-specific binaries or unrelated third-party tools. Procedural examples and reproducibility scripts are preferred. Do not add a mandatory runtime shader compiler dependency if the existing integration supports precompiled blobs; document source/bytecode delivery and build requirements.

Gate D: release surface small and explicit, archive reproducible, licenses preserved, no experimental shaders in the product manifest.

## 8. Work package E — Correctness and release gates

### 8.1 Pre-consolidation references

Use the frozen original and previously accepted mm16 implementations as controls on the same device, input, settings, sample counts, compile flags, depth format and geometry. Use writer-level records for ambiguous legacy output and stable canonical reference where available; do not treat old multiple-writer nondeterminism as a refactor regression or excuse new errors.

- For Short original permutations and extended original fallback, require unchanged per-writer computations, dispatch/store semantics and outputs in unambiguous pixels; preserve expected upstream limitations. Prefer bit-exact. Any deviation requires explanation, a test and explicit acceptance.
- For Extended128/256 Min/Max, rerun independent conservative predicate/exhaustive oracle tests with zero rejected contributing samples and original-equivalent output at the same reach. Keep original and Min/Max mask conventions identical.
- For all variants, detect unexpected new unwritten valid receivers, new duplicate/conflicting stores, invalid values/access, buffer layout mismatch and state errors. Known legacy upstream ambiguity/coverage defect must be explicitly characterized as expected failure in the untouched reference path, not a blanket exemption for new defects.
- Compare diagnostic and production kernels without conflating instrumented timing.
- Verify both default and any retained explicit edge option; if a combination is not validated, do not expose it as supported.

### 8.2 Regression matrix

- Short: legal representative counts (e.g. 16, 32, 60, nearest supported below 64). Test 63/64 host policy even if 63 cannot compile.
- Extended: exactly 128/256, accelerated and original fallback.
- Resolutions: 720p, 1080p, 1440p, 4K plus odd, non-aligned and small dimensions.
- Existing procedural scene corpus, sparse/dense, thin blockers, depth discontinuities, flat plane, slopes, grazing/diagonal lights, off-screen light directions, extreme tested projection, screen borders, camera motion, near/far plane and reversed-Z only if supported.
- Reproduce the Phase 6.1 known right-edge case (960x540, light (0.6,0.6,0.5), default camera). For untouched original/auto document the inherited behavior; for newly adopted owned mode require repaired coverage and independent expected value.
- Run existing full `test.ps1` or actual repository command; add tests for standalone shader compilation, PSO selection, invalid configurations, bindings and release package.
- Enable D3D12 debug layer and GPU-based validation when available, in correctness runs only. GPU-based validation unavailability must be reported, not fabricated. Fix unexplained errors before release certification.
- Compare standardized masks, difference maps and visual montages for all critical scene families. Include real-depth smoke test only if authorized capture or data already exists; no proprietary assets required. No human preference evaluation is required.

### 8.3 Optional deterministic ownership gates

If attempting to keep the existing Phase 6.1 opt-in:
- Validate both 128 and 256 on the primary NVIDIA GPU and preferably the other previously available NVIDIA GPU (RTX 4070 Ti SUPER and RTX 4060 Ti). Record GPU, driver and compiler. If the second cannot be accessed, report only tested scope; do not certify broad cross-GPU support.
- Require Int64ShaderOps and correct Wave32 PSO; validate actual host projected-light range, including values just below/at/above the limit and negative/off-screen positions.
- Require zero unexpected unwritten valid receivers, zero conflicting final stores and bitwise repeated output for supported inputs. Use 10 repeats of directed ownership cases and schedule-independent test as previously.
- Recheck independently evaluated repaired pixels and canonical owner identity. Explicitly quantify adjacent-receiver values, lit/shadow flips, and differences against previous `det`; do not loosen the reference gate after observing results. Inspect error regions and compare fresh independent scenes. For unintended assignment of a neighboring receiver's value, require resolution or a defensible predeclared error policy supported by geometry/reference evidence; if unresolved quality/correctness concerns remain, keep ownership research-only rather than claim fully deterministic correct coverage.
- No owner buffer, global atomic output arbitration, resolve pass or hidden far/temporal resource. Check pipeline resource layout and generated shader metadata; diagnostic counting atomics are test-only.
- An explicit ownership request outside its supported range must refuse or use only caller-authorized non-deterministic fallback as documented. Do not hide the previously problematic `det` fallback.
- Benchmark overhead compared with pre-consolidation `ownedmm16`, `auto` and `orig`; report cost separately. Deterministic mode is opt-in, never an automatic replacement for performance mode. If it fails any hard gate, exclude it from release configuration and preserve archive.

### 8.4 Release correctness criteria

All required product variants must pass clean build, standalone DXC compile, real supported GPU validation, prior reference comparisons, supported sample policy, binding and capability tests. No unresolved new correctness failures. Known baseline issues must be clearly stated in public documentation, including their consequences; a regression-only comparison is not proof that the upstream algorithm never has write races.

Use PASS / FAIL / BLOCKED / NOT APPLICABLE with evidence for each gate. Do not declare a universal product-ready guarantee from one adapter or from compilation alone. A package may be release-candidate / validated-on-specific-hardware when broader verification is unavailable. Distinguish that from certification for untested devices.

## 9. Work package F — Native performance regression

No new optimization research. The aim is to verify that consolidation did not remove the existing Min/Max benefit or make short mode slower.

- Use existing native D3D12 GPU timestamp harness. PIX and hardware counters optional. Do not block on manual profiler captures. Separate diagnostic/capture timing from native timing.
- Compare before/after variants on the same GPU, same input, actual reach, shader settings, resource format, queue and measured scope. Do not compare timings across GPU models as speedup.
- Measure complete shadow pass: required mask initialization, all Bend dispatches, barriers/transitions and any required setup. Report CPU dispatch-list creation and submission separately. Exclude allocation, compilation, readback, presentation, diagnostic counters and capture from timed region.
- Validate no extra passes, textures, owner buffer, pyramid, history, groupshared allocation or capability requirements in Short/original fallback. Record resource sizes and compiled shader/group/wave metadata.
- Use representative scene corpus at 720p, 1080p, 1440p and 4K, legal short default, 128/256 accelerated and corresponding original; include additional short counts as useful. Test sparse/dense/edge-heavy and thin/contact scenes. Run a smaller Intel fallback matrix if accessible and compatible. Report secondary GPU separately.
- Interleave paired variants and same-shader A/A controls. Use at least 100 warmups (or stable), 200 timed iterations x 5 independent runs per confirmation case. Record per-run medians, p10/p95, min/max, spread and raw samples. Quick tests may be shorter but are not final claims.
- Phase 6 timing was disturbed by desktop GPU load. Record load/idle policy and available telemetry, do not terminate user apps/change system state. Reuse the verified idle/noise policy (5% run spread for non-tiny timings; recorded control conditions). Repeat contaminated cases in a bounded way; unresolved noisy cases are INCONCLUSIVE, not speedups.
- Where feasible run a frame-like alternating-depth-resource control in addition to hot-cache runs. Label standalone/hot-cache performance honestly.
- Confirm that Extended128/256 still have a meaningful native advantage vs same-reach original on compatible hardware. Prior Phase 0–6 reports show improvements at these counts, but those numbers are not release measurements. No need to match historical percentages exactly on another GPU.

Proposed frozen release performance policy:
- Consolidated Short/original: no additional work or substantial measurable regression versus same prior shader. Target paired geomean within 2% and no critical case >5% slower beyond observed noise. If not achieved, inspect compiled differences and undo unnecessary refactoring.
- Consolidated Extended128/256: same per-regime policy against the previous mm16, plus retain at least 5% geomean speedup over same-reach original on the primary supported GPU where measurable. Do not certify a regression as improvement due to shader compilation or different inputs.
- Optional ownership: same 2%/5% refactor regression target against prior compatible ownership implementation; disclose overhead against auto and original. No claim that ownership is faster merely because it improves results.
- Freeze these thresholds in a Phase 7 policy file before testing. Timing noise is reported, not resolved by lowering thresholds after the fact.

If measurements cannot certify a variant, keep the existing reference path and report INCONCLUSIVE or BLOCKED; do not silently reintroduce other optimizations. Do not expand this phase into another research loop.

## 10. Work package G — Documentation and package

Create a compact versioned release-candidate package (suggested 0.1.0-rc.1 if no existing version; follow repository release conventions). No external publish or push.

Include:
1. The one self-contained `ScreenSpaceShadows.hlsl` production source.
2. Necessary host dispatch/selection interface or reference implementation and a minimal D3D12 integration example.
3. Tested compile definitions/entry points, optional precompiled DXIL only if appropriate, compile manifest and build instructions. Specify actual compiler/profile/flags and output filenames. Do not assume every permutation needs SM 6.6 if the original requires less; use verified requirements.
4. README with concise purpose, Short / Extended128 / Extended256 table, supported GPU capabilities, example commands and limitations.
5. Integration documentation: constants, bindings, resource state, mask/coordinate conventions, CPU dispatch generation, selection/fallback, memory and pass requirements.
6. Benchmark table with measured ms at key resolutions/counts, same-reach original comparisons, device/driver, and uncertainty.
7. License/notice, upstream source attribution and modifications, release notes explaining retained improvements, rejected research, original limitations, optional ownership status and tested scope.
8. Reproducible procedural example output or screenshots where generated by the harness; no proprietary assets.
9. Release manifest with file list, version, source revision and SHA-256 hashes. Create ZIP or existing release format from the explicit allowlist.

Test package in a fresh directory with no access to the source tree's incidental includes/assets/cache. Extract, build using documented commands, compile product HLSL in isolation, run example and representative tests. Verify the archive contains exactly one production HLSL source and no .hlsli dependencies or research shader binaries. Host sources/docs/tests may be included if useful; one HLSL file does not mean a one-file total package.

Add/update CI/build checks if the project uses them: standalone HLSL compile of all retained configurations, CPU/unit selection and manifest checks, package smoke test. Real GPU tests remain clearly labeled and run on actual appropriate hardware, not faked in generic CI.

## 11. Autonomous execution and deliverables

Execute A -> B -> C -> D -> E -> F -> G sequentially, adapting independent work if a dependency is blocked. Do not ask for routine intermediate approval or stop after writing the plan. Preserve existing code and prior evidence. Use small reviewable changes, status/checkpoint updates, and automated tests. No open-ended tuning.

Keep `docs/phase7_status.md` and `outputs/phase7/status.json` (or equivalent) with task, source/hash, exact command, run ID, results, blockers and next step. Resume after interruption rather than repeating all prior phases.

Required final deliverables:
- Single-file HLSL and host integration code/example.
- Compile/selection manifest and test suite; preserved reference/research archive.
- Release-candidate package and manifest.
- `docs/phase7_report.md`: retained/archived matrix, final configuration table and capability rules, correctness gates, native timing and memory, optional ownership decision, tested/unverified environments, remaining defects/limitations, release verdict.
- `docs/phase7_runbook.md`: actual tested PowerShell commands for clean build, all shader permutations, adapter/mode selection, validation, benchmark, package creation and clean package smoke test. Do not present placeholder commands as tested.
- Integration/reference docs, README, release notes, licenses and notices.
- Raw timing/quality and regression outputs with stable paths, source/shader hashes and reproducibility manifest. Keep large generated/development data outside the release package.

If GPU access or a second-device check remains unavailable, complete independent source/package/tests first, label affected gates BLOCKED or unverified, and provide one concise list of minimum operator commands/artifacts needed. Do not wait for PIX, manual screenshots or unavailable external hardware. No fabricated measurements.

## 12. Definition of done

- The production shader is one self-contained HLSL source, with the original short path and two extended configurations (128/256) selected by explicit legal compile permutations.
- Original short counts below 64 remain original. Unsupported intermediate/greater counts are documented and rejected in the new product API. Extended fallback preserves requested reach/count or fails explicitly.
- Existing accepted Min/Max behavior is preserved and native performance regression evaluated; original behavior and known limitations remain documented.
- Optional deterministic ownership is either explicitly qualified, capability-gated and documented inside the same file, or transparently excluded from the production package.
- Rejected research is isolated, not shipped as production dependencies, and remains reproducible.
- CPU dispatch/resource integration is documented and runnable, tests pass on supported available hardware, standalone source/package smoke test succeeds, licenses/notices are present.
- Final evidence is complete, and any unverified scope is explicitly identified. Deliver candidate package but do not publish it externally.
- Stop after Phase 7. No new research phase or algorithm work is automatically started.

**Execute the consolidation and release preparation now. The goal is a small, validated and easily integrated shader, not the largest possible feature set.**
