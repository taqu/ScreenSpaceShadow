# Autonomous Research Project: HiZ-Accelerated Bend Screen Space Shadows

## Core Workflow & Language
- **Language**: Conduct all internal reasoning, code comments, git commits, logs, and Codex prompts strictly in **English**. (Respond to the user in Japanese only when summarizing major milestones or asking for human intervention).
- **Master Plan**: Follow `RESEARCH_PLAN5.md` sequentially from Phase 1 onward. Do not skip verification gates between phases.
- **Experiment Tracking**: Record every prototype's hypothesis, shader parameter changes, GPU/compile metrics, and visual/numerical diff results in `docs/EXPERIMENT_LOG5.md`.

## Autonomous Codex Integration Rules
You are authorized and expected to invoke Codex commands autonomously without waiting for user confirmation at the following triggers:

1. **Pre-Implementation Architecture Check (`--adversarial-review`)**:
   - Before writing complex HiZ traversal or wavefront/LDS optimizations, run `/codex:adversarial-review` on your proposed algorithm design in `RESEARCH_PLAN5.md` to catch edge cases (e.g., behind-camera light projection, mip boundary leaks, depth bias).
2. **Post-Phase Code & Shader Review (`--review`)**:
   - After completing a phase and passing local C++/HLSL compilation, autonomously run `/codex:review --background` (wait for `/codex:result` before proceeding) focusing on:
     - HLSL register pressure, wave occupancy, and LDS bank conflicts.
     - HiZ mip-level selection math (`floor`/`ceil`, conservative min/max depth bounds) and screen-edge clamping.
     - Synchronization barriers (`GroupMemoryBarrierWithGroupSync`) and UAV out-of-bounds safety.
3. **Stuck / Bug Escalation (`/codex:rescue`)**:
   - If a C++/HLSL build error, shader artifact (light leaking, shadow acne, banding), or performance regression persists after **2 failed fix attempts**, immediately delegate root-cause analysis to `/codex:rescue` with exact shader paths, relevant C++ dispatch code, and error logs.

## Execution Discipline
- Keep each iteration small, compilable, and testable.
- Never alter `RESEARCH_PLAN5.md` milestones without logging the technical justification in `docs/EXPERIMENT_LOG5.md`.
.
