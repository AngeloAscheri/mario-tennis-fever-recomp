# tests

Run with `uv run pytest -q` (seconds). None needs the game: they run in CI on every pull request.

| File | What it checks |
| --- | --- |
| `conftest.py` | Puts `recomp/`, `tools/` and `tools/cpu/` on the import path |
| `test_check_content.py` | The content guard refuses Switch files, the game's archive, the generated-code marker and key lines |
| `test_versions.py` | `recomp/versions.py` finds the known builds by build id and names an unknown one |
| `test_unpack_engine.py` | The engine unpacker on synthetic chunks from an inverse encoder (all six threads, MT19937 against the C++ reference) |
| `prepare/` | The player's setup (`tools/prepare/`), without the game ([prepare/README.md](prepare/README.md)) |
| `test_cra.py` | The archive reader on a made-up engine and archive: every variant against a slow reference, the key's cancelling stack values, front-coded names with `$` and extensions, the sums, NARC members, the instruction reader |
| `test_make_shared_fonts.py` | The stand-in fonts' BFTTF container reads back as the runtime reads it |
| `test_autoplay.py` | `tools/run/autoplay.py` finds the ball and both players in memory and stands on the ball's line |
| `test_boot_explain.py` | `tools/run/boot.py` finds the SDK call to replace in a stop's stack |
| `test_glsl_tex_dyn.py` | TEX by a handle in a uniform register and ULEA's carry out (`sm86/translate/glsl`) |
| `test_missing_overrides.py` | `tools/analysis/missing_overrides.py`: names split over literals, and `--reach` on a synthetic lifted module (service paths, replaced functions, aborts) |
| `test_lifter.py` | Plain instructions lift; the ARMv8.1-8.3 classes agree with Unicorn (`tools/cpu/lift_diff.py`) |
| `test_glsl_images.py` | Only images a shader stores into are reflected as written (`sm86/translate/glsl`) |
| `test_glsl_pred.py` | A BRA's or EXIT's own predicate holds together with its guard (`sm86/translate/glsl`) |
| `test_flow.py` | A jump out of a loop is a `break`; a flagged jump that does not land where its blocks fall through to gets a copy of its target's block; a switch's cases jump to its end (`sm86/translate/frontend/flow.py`) |
| `test_glsl_brx.py` | Each BRX/BRXU's own jump table in `c[1]`, and the structured form's jump per entry (`sm86/translate/glsl`) |
| `test_glsl_tess.py` | Tessellation programs' layouts from SET_TESSELLATION_PARAMETERS (`sm86/translate/glsl`) |
| `test_glsl_viewport.py` | Viewports past the device's limits: the last stage before the rasterizer applies the support buffer's `vp_fix` / `vs_fix`, laid out as the runtime fills it (`sm86/translate/glsl`) |
| `test_glsl_unwritten.py` | Generic attributes a vertex program leaves partly unwritten start at (0, 0, 0, 1) |
| `test_docs_check.py` | `tools/docs/check.py` finds the files a folder's README does not name |
| `test_shaders_collect.py` | `tools/shaders/collect.py` runs and translates until nothing is missing, with fake runs |
