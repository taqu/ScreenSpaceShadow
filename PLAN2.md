# Continuation Instructions — Remove PIX as a Blocking Dependency

Resume the existing Screen Space Shadows research program from its current state. Preserve all completed implementations, validation results, and benchmark infrastructure.

## Revised Profiling Policy

PIX profiling is optional and must not block any phase.

1. Use native D3D12 GPU timestamp queries as the primary performance measurement mechanism.
2. If PIX capture or profiling cannot be automated, mark the relevant profiling metrics as unavailable and continue.
3. Use existing GPU inspection tools and shader instrumentation where applicable.
4. Collect intersection counts, block rejection rates, traversal statistics, and other algorithm-level metrics independently of hardware performance counters.
5. Do not fabricate unavailable hardware counter values.

## Immediate Tasks

1. Determine the root cause of the blocked timing measurements independently of PIX.
2. Fix or implement native D3D12 GPU timestamp measurements if necessary.
3. Verify that the original baseline, Phase 1, and Phase 2 execute correctly on the available NVIDIA GPU.
4. Run comparative GPU benchmarks for all three implementations.
5. Evaluate Phase 1 and Phase 2 using measured execution times and existing correctness results.
6. Accept or reject each optimization according to the original research policy.
7. Continue automatically through Phases 3, 4, and 5.

## Execution Rules

- Do not wait for manual PIX captures.
- Do not request operator intervention solely to obtain hardware performance counters.
- Do not restart completed phases unnecessarily.
- If native GPU timing remains unavailable, investigate and document the actual blocker. Continue independent implementation and correctness experiments wherever possible.
- An unavailable profiler is not a valid reason to terminate the research program.
- Never claim a performance improvement without actual GPU timing evidence.

Complete the entire research program and deliver the final report.
