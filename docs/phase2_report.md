# Phase 2 - Wave-coherent block traversal (COMPLETE: REJECT)

## Implementation
`COHERENT=1` (`co8`, `co16`, `co32`): the chunk index is common to the wave, so
`WaveActiveAnyTrue(!reject)` makes one uniform branch per chunk. Lanes that could reject still
evaluate (neutral by proof). No cross-wave operation; early-returned lanes are inactive.
32 or 128 threads per group were not evaluated: they would change the logical sample-sharing
(ray) layout and could not be compared at equal mask.

## Correctness (122 cases, exhaustive check of the coherent decision)
0 violations, 0 writer-record differences, 0 mask mismatches; GPU-based validation passed.

| Variant | Chunks skipped by the whole wave | Samples evaluated per writer-pixel |
| --- | --- | --- |
| co8 | 55.1% | 29.5 |
| co16 | 47.1% | 34.9 |

## Performance (RTX 4070 Ti SUPER, A/A geomean deviation <= 0.07%, no unstable cases)
Screening (16 cases, complete pass, ratio to original): co8 1.03, co16 0.875-0.878, co32 0.864.
Full matrix (136 cases): co16 0.9452 geomean, worst 1.103, against mm16 0.9445, worst 1.103.

## Decision: REJECT
Coherent scheduling gives no measurable gain over the Phase 1 per-lane branch: a 32-lane `[branch]`
is already taken per wave, and the explicit collective adds nothing. Phase 1 (`mm16`) is kept.
Evidence: `outputs/screen/bench-quick/`, `outputs/phase2/bench-full/run001/`.
