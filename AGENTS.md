# Project Instructions

Shared rules for all agents working in this repository.
Role-specific instructions live in `.opencode/agents/`.

# Environment and Safety Rules

- Docker Sandboxes are NOT used. Do not create, request,
  or wait for sandboxes. All work happens directly in
  this repository.
- You may only edit this repository (the working tree at
  the repo root). Never modify files outside it.
- Do not access Windows user directories, SSH keys,
  credentials, or unrelated projects.
- Do not install system packages or change environment
  configuration without asking the user first.
- If a dependency is missing:
  1. Identify the exact dependency and version.
  2. Explain why it is needed.
  3. Ask the user to approve installation.
  4. Wait for approval.

# Platform Strategy

- Windows is the first supported target.
- Linux support must remain possible.
- Use CMake and platform-independent C++ wherever possible.
- Isolate platform-specific code.
- Do not introduce Linux-only dependencies into core modules.
- Do not claim Windows builds pass unless verified
  using a native Windows toolchain.

# Git Rules

- Work on a separate feature branch.
- Never force push.
- Never rewrite existing commits without approval.
- Do not merge changes into the host branch.
