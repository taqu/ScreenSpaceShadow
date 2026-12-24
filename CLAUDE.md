# Autonomous Research Project: HiZ-Accelerated Screen Space Shadows (Bend Studio Variant)

## Core Directives
- **Language**: Conduct all internal reasoning, code comments, git commits, and Codex prompts strictly in **English** to maximize token efficiency and technical precision.
- **Master Plan**: Follow the step-by-step instructions in `PLAN.md` sequentially. Mark each phase `[x]` upon completion and verification before advancing.

## Build & Verification Rules
- Before invoking any Codex command, verify that C++ and HLSL changes compile cleanly without warnings or errors (e.g., via your `dxc` / MSBuild / CMake command).
- Never pass uncompiled or syntactically broken shader code to Codex.

## Autonomous Codex Integration Rules
You are authorized and expected to invoke Codex plugins autonomously at the following checkpoints:

1. **Algorithmic & Shader Review (`/codex:adversarial-review`)**
   - **When**: Immediately after implementing or modifying HLSL compute shaders (especially HiZ mip-level traversal, depth-buffer UV projection, thickness/bias handling, or wave-level optimizations) and confirming compilation.
   - **Focus**: Instruct Codex to scrutinize floating-point precision issues, out-of-bounds UAV/SRV access, false self-shadowing, light leaking across depth discontinuities, and wave divergence.

2. **Root-Cause Debugging (`/codex:rescue`)**
   - **When**: If a shader compilation error, GPU hang/TDR, visual artifact (e.g., banding, missing shadows at screen edges), or regression persists after **2 local fix attempts**.
   - **Format**: Provide exact file paths, relevant shader registers/constants, expected vs. actual behavior, and recent diff context.

3. **Loop Safeguards (Token Efficiency)**
   - Limit autonomous Codex invocations to a **maximum of 2 cycles per phase** in `PLAN.md`.
   - If critical issues remain after 2 Codex review cycles, halt autonomous progression, summarize the blocker in English, and ask the user for intervention.
