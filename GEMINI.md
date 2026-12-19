@./AGENTS.md

# Working here as Gemini

The maintainer splits work between two agents: you do a task on a branch, and another agent reviews it (diff, checks,
a game run) before anything reaches `main`. So:

- **Never commit to `main`, never push, never open a pull request.** Work on the branch the task names
  (`gemini/<task>`, created from `main`). Commits on that branch are fine, Conventional Commits in English.
- **One task per session**, only what it asks. A finding outside it goes in your report, not in the code.
- **Write your report** where the task says (`build/handoff/report-<n>.md`, ignored by git): what you changed and why,
  every command you ran with its result (pass/fail, the numbers), what you could not check, and your doubts. Say
  plainly when something failed; a report that hides a failure costs more than the failure.
- Read `.claude/skills/<name>/SKILL.md` when the task points to a skill: they are the step-by-step procedures.
- Prefer reading mkw-recomp (`~/Proyectos/mkw-recomp`) to inventing; cite what you take (file, commit).

## Checks (all of them before you call a code change done)

The toolchain lives in the `mkw-dev` distrobox:

```sh
uv run pytest -q
uv run ruff check
python3 tools/check_content.py --staged      # after git add
distrobox enter mkw-dev -- bash -lc 'cd ~/Proyectos/mtf-recomp && uv run tools/build/build.py --werror --exefs build/modules-327680'
```

And a game run for any change under `runtime/` (about 7 minutes; three matches of the input script):

```sh
P=build/handoff/profile; rm -rf $P; mkdir -p $P
distrobox enter mkw-dev -- bash -lc "cd ~/Proyectos/mtf-recomp && MTF_INPUT_SCRIPT=tools/run/scripts/matches.txt \
  timeout 520 build/mtf --exefs build/modules-327680 --romfs \"\$(python3 -c 'import json;print(json.load(open(\"build/game.json\"))[\"romfs\"])')\" \
  --profile $P --seconds 380 --shot build/handoff/end.png > build/handoff/run.log 2>&1"
grep -E 'frametime: 60 s|FATAL' build/handoff/run.log
```

Good: every `frametime: 60 s` line near 60 fps, no `FATAL`, and `build/handoff/end.png` shows a match. A clean build
is not enough: a refactor that built and passed every probe once ran the game at 1 fps.
