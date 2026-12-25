# Experiment log 5 - final release qualification (plan: RESEARCH_PLAN5.md)

Run ID `final-20261226-01`. Ledger: `outputs/final_release/status.json`.

## F-E000 starting state (Task A)
* HEAD `bb41349`; `CLAUDE.md` modified and `RESEARCH_PLAN5.md` untracked before this work (owner changes).
* `outputs/phase7_1` (rc zips, frozen reference, Phase 7.1 logs) is not on this machine: it is
  git-ignored and was produced elsewhere. No `screen-space-shadows*` archive or reference folder was found
  on D:, Downloads, Desktop or Documents (depth 7).
  - 0.2.0-rc.1 was rebuilt from HEAD with `tools/release/make_release.py` (a reconstruction, sha256
    `7e809f82...`; not the original archive).
  - 0.1.0-rc.1 cannot be rebuilt as an archive. Its two roles are covered by controls: the upstream
    kernel `orig` (rc.1's original path was DXIL-identical to it), the current source with the upstream
    `READ_COUNT`, and the host without the w == 0 correction (raw upstream CPU dispatch list).
* Adapter: NVIDIA GeForce RTX 4070 Ti SUPER (10DE:2705), driver 32.0.16.1088, SM 6.6, wave 32-32.
  Also present: Intel UHD 770, driver 32.0.101.7092.
* Toolchain: DXC 1.9 (1.8.0.4907), Vulkan SDK 1.4.313.0, CMake 4.2.0-rc2, VS 18.11.
* Clean build of the unmodified tree from an empty `build/`: exit 0, no warnings.

## F-E001 baseline regression (Task A/B)
All steps pass on the frozen tree except one jitter comparison (research define). `test.ps1` was
interrupted by a session end; its last three steps were run separately on the same binaries.

## F-E002 harness additions (test code only)
Adapter LUID, `host=1` (shipping host library), `depth_in`, `alternate=1`. No shader, host or manifest change.

## F-E003 shader validator
Vulkan SDK `dxc.exe` loads the first `dxil.dll` on PATH (here Nsight's 1.10): `DXIL container mismatch`.
The developer shell's Windows SDK 1.9.2602.17 works. Test script and package smoke test pin it.

## F-E004 correctness (Task B): PASS
shipping, ortho, short, readcount, range, outliers, negative: 0 failures (report section 3). The owned
scalar outliers are the stored-texel definition (0.0003 LSB). Own tooling errors: early-out expectation,
w != 0 test input, validator; `readcount/run001` (generated control only) was deleted.

## F-E005 performance (Task C): PASS
All groups stable; min/max 0.835 (128) and 0.744 (256) of the original; retained paths 0.97-0.98 of upstream.

## F-E006 Codex review: 3 harness findings, fixed
Alternating mode without auxiliary resources (now rejected), depth cache key without size, alternation
reset per batch. No result was affected; ortho and the alternating timing were rerun.

## F-E007 final regression, package, smoke (Tasks D-F)
`test.ps1` exit 1 on the jitter check only; twelve repeats show run-to-run noise. 0.2.0-rc.2 built;
smoke PASS on the 4070 Ti SUPER and Intel UHD 770 from fresh extractions (first attempt failed on
`Get-FileHash` under Windows PowerShell started from PowerShell 7; replaced by .NET, archive rebuilt).
Verdict RC ONLY: attribution and release commit are the owner's.
