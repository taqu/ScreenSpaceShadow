# Phase 6.1 runbook (PowerShell, repository root)

    ./build.ps1
    ./test.ps1                                            # full regression incl. Phase 6.1
    python tools/benchmark/phase6_1.py correctness        # coverage, ownership, negative control, split composite
    python tools/benchmark/split61.py                     # response vs blocker distance
    python tools/benchmark/dispatch_model.py              # CPU reproduction of the coverage defect
    python tools/benchmark/phase6.py quality --set 61_heldout --variants 'orig/256,owned/256,owned/32+hiz/256+from25'
    #   sets: 61_tuning, 61_heldout, 61_final_regression, 61_uhd
    python tools/benchmark/phase6.py images --set 61_heldout --variants 'orig/256,owned/32+hiz/256+from25' --ids h61-pipes-7301
    python tools/benchmark/phase6.py sequence --variants 'orig/256,owned/32+hiz/256+from25'
    python tools/benchmark/phase6.py bench --set matrix --variants 'orig/256,owned/256,det/256'
    python tools/benchmark/bench_table.py outputs/phase6/benchmarks/runNNN

The first variant of a bench is the baseline. phase6.py outputs stay under outputs/phase6/.
Adapter selection is fixed to NVIDIA in these tools; the Intel check used sssbench.run_jobs(adapter="Intel").
Resume from docs/phase6_1_status.md and outputs/phase6_1/research_status.json.
