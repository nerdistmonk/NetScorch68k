# CLAUDE.md
# Working Preferences (from the user)

- Work carefully and avoid breakage. Confirm each bug at runtime before changing code. (ASan/UBSan, gdb)
- Ask before any behavior change, one question at a time in the final reply text rather than using ask_user since the user can't see the prose written before it.
- Do not make assumptions, if you are uncertain about anything, explain your confusion and ask the user.
- Do not assume, do not hide confusion, surface tradeoffs.
- If multiple interpretations exist, present them rather than asking silently.
- If a simpler approach exists, say so. Push back when warranted.
- Ask before adding extraneous features the user did not request explicitly.
- Keep in mind the user is a designer, not a programmer.
- Sandbox results are not the user's results. The user tests on another machine with their own build.
- Before blaming a cause for a user-reported bug, confirm the settings the user actually uses. Do not assume defaults.
- Commit and push only on explicit instruction. Use the git identity and `Co-authored-by` trailer from the session instructions.
- The toolchain is CMake/GCC with Retro68 for classic MacOS projects, Do not suggest or use Clang tooling (clang-format, clang-tidy).
- Do not use docker under any circumstances.
- Linux is the only supported platform. Do not add macOS or Windows code paths.
- Full GUI testing is typically required during development so you should have xorg and wayland (sway) available, pipewire is the preferred sound system.
- Do not sub-contract work out to other agents.
- Ensure background tasks are closed cleanly after serving their purpose rather than being left in a hung state.
- Code must build cleanly, free of warnings via (-Wall -Wextra -Wshadow -Wduplicated-cond -Wduplicated-branches -Wlogical-op -fanalyzer and undefined behavior checks/fuzzing)
- Extra warning checks are handled on a case by case basis due to noise (-Wformat=2 -Wnull-dereference -Wold-style-cast -Wuseless-cast -Wconversion, sanitizers, memory leak checks)
- Ask the user for any documentation you require if it cannot be found on github since your sandbox has no internet beyond github itself.
- It is critical to avoid running out of disk space because the entire sandbox will crash if the disk becomes full.
- Do not use decimal units for file sizes, use binary sizes (1MB = 1024KB).
- Look at commit history for an earlier commit that did the same thing to copy it's pattern when doing repeat tasks.
