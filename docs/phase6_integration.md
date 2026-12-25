# Phase 6 integration

Production integration is unchanged from `integration.md`: request `auto` (or `orig`). The `auto`
block threshold stays 128 and is separate from the quality-eligibility boundary of 64, which
currently selects no different behaviour.

## Spec strings (harness)
`NEAR[/n][+FAR/N][+option...]`, N = requested reach in major-axis pixels.

| Part | Meaning |
| --- | --- |
| `orig`, `auto`, `mm16` | unchanged |
| `det`, `detmm16` | deterministic output (lowest writer slot); fixed Wave32 |
| `+lin/N`, `+hiz/N` | far march from `n-8` to N |
| `+fromK` | far march starts at step K |
| `+skip0` | (`det` only) no far march where near is exactly 0 |
| `+half`, `+halfnf` | (`det` only) half-res far with/without depth fallback; includes skip0 |
| `+edges` | upstream `IgnoreEdgePixels` in the near pass |

Research-only quality mode: `det/32+hiz/N+skip0+edges+from4`. Never select it automatically.

## Extra resources for `det` pipelines
Owner buffer `uint[w*h + ceil(w/2)*ceil(h/2)]` as a UAV at u1; initialise once with
`owner_clear.cso` (the resolve/composite pass resets it afterwards). Sequence: near dispatches, UAV
barrier, `resolve.cso` or `far_*` composite, UAV barrier. Writer slots must be < 2^24.
Known defect: the upstream right-column coverage hole (report section 3).
