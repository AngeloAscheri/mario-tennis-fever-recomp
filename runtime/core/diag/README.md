# runtime/core/diag

Diagnostics: flight recorder, counters and profiling, RenderDoc, game phases and the census of SDK calls.

| File | What it is |
|---|---|
| `flight.c`, `flight.h`, `perf.c`, `prof*`, `perfmon.*`, `rdoc.c` | Diagnostics: flight recorder, counters, profiling, RenderDoc |
| `frames.c` | `MTF_FRAMES=<file>`: one tab-separated row per present (frame, A/B clock: the world clock, or without `MTF_SEQ_UNTIL` the time since the first race; A/B side, interval, replay, render-thread waits) for `tools/runner/abstat.py`; flushed every 60 frames and at exit |
| `cpuctr.c` | `MTF_CPU_COUNTERS=1` (Linux): per-thread cycles, instructions and cache misses (`perf_event_open`, counting) with CPU time, summed for the replay thread, its chunk threads and the game's submitting threads, as extra `MTF_FRAMES` columns (`rep_cpu_us`, `rep_kcyc`, `rep_kins`, `rep_miss`, `chk_…`, `game_…`), each its own `abstat.py` metric: a slower clock, shared caches and more work read apart |
| `simtrace.c` | `MTF_SIMTRACE=<file>`: one line per event of the frame's pipeline (the game's submits, presents and waits for the GPU, the replay or the frame bound; the replay's recording of each submit and handling of each present; the simulated GPU's run of each submit) for `tools/run/framesim.py` |
| `seqwatch.c` | `MTF_SEQ_WATCH=1`: entries and exits of the game's phases (`seq: enter TitleMenuMain frame N`) through the function-entry hook of the translated code; the `seq` command of the control channel; `MTF_SEQ_HOLD` holds the button script while a phase lasts; `MTF_SEQ_UNTIL`/`MTF_SEQ_EXIT`: goes off at a phase and exits N s later (`tools/run/race.sh`); `ctl exit` ends the run the same way at the next present |
| `fncensus.c` | `MTF_FN_CENSUS=<list>`: how many times and on how many frames each listed function of `main` runs (`<list>.out`, every 600 frames and at exit), through the same entry hook; tells code that runs once per logic step from code that runs on load or on an event (fps-libres) |
| `impcensus.c` | `MTF_IMPORT_CENSUS=<file>`: which SDK functions the game code calls during the run, how many times and from which frame, through the same entry hook as `seqwatch.c`; read by `tools/analisis/runtime/sdk_gaps.py --census` |
