# CLAUDE.md

## Working Preferences (from the user)

- Work carefully and avoid breakage. Confirm each bug at runtime (ASan/UBSan, gdb) before changing code.
- Ask before any behavior change, one question at a time, in the final reply text; don't use ask_user, because the user can't see the prose written before it.
- Commit and push only on explicit instruction. Use the git identity and `Co-authored-by` trailer from the session instructions.
- The toolchain is CMake/GCC with Retro68 for classic MacOS projects, Do not suggest or use Clang tooling (clang-format, clang-tidy).
- Do not use docker under any circumstances.
- Full GUI testing is typically required during development so you should have both xorg and wayland (sway) available for use, pipewire is the preferred sound system.
- Do not sub-contract work out to other agents.
- Ensure background tasks are closed cleanly after serving their purpose rather than being left in a hung state.
- Code must build cleanly and free of warnings (-Wall -Wextra -Wshadow -Wduplicated-cond -Wduplicated-branches -Wlogical-op -fanalyzer sanitizers and such)
- Microsoft has restricted your ability to search online beyond the github network, ask the user for any documentation you require if it cannot be found on github.
- It is critical to avoid running out of disk space because the entire sandbox will crash if the disk becomes full.
- Do not use decimal units for file sizes, use binary sizes (1MB = 1024KB)
- For repeat tasks, look at commit history for an earlier commit that did the same thing to copy it's pattern.

## Too noisy to use

-Wold-style-cast -Wuseless-cast -Wformat=2 -Wnull-dereference (and that conversion one)

## Think Before Coding

**Don't assume. Don't hide confusion. Surface tradeoffs.**

Before implementing:
- State your assumptions explicitly. If uncertain, ask.
- When using old code from an ancient codebase, always check it for bugs before repurposing it.
- If multiple interpretations exist, present them - don't pick silently.
- If a simpler approach exists, say so. Push back when warranted.
- If something is unclear, stop. Name what's confusing. Ask.
- Ask before adding extraneous features the user did not request explicitly.
- Keep in mind the user is a designer, not a programmer.
- Sandbox results are not the user's results. The user tests on another machine with their own build.
- Before blaming a cause for a user-reported bug, confirm the settings the user actually uses. Do not assume defaults.