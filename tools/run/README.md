# tools/run

| Script | What it does |
| --- | --- |
| `boot.py` | Builds `build/mtf` (in a container with `--box`), runs the game to its current stop and explains it: the SDK call to replace, or the crash's stack, demangled. `--explain LOG` reads an old log; `--spirv-dump DIR` saves the programs without SPIR-V (`tools/shaders/collect.py`) |
| `autoplay.py` | Plays matches in a running game (`MTF_CTL`): finds the ball and the players in its memory, rallies, serves and presses A between matches; `--speed 2` runs the game twice as fast (`MTF_TURBO`), `--win` keeps the score at 40-0, to reach the screens after a win (tournaments, towers, the story). Linux, update 327680 |
| `scripts/tutorial.txt` | `MTF_INPUT_SCRIPT`: A every second, from the intro into the tutorial's court (a steady scene for frame dumps near frame 4500) |
| `scripts/match.txt` | `MTF_INPUT_SCRIPT`: ends the tutorial, then Libre: Mario against Donkey Kong on the stadium's grass court; the match starts near frame 3100 |
| `scripts/historia.txt` | `MTF_INPUT_SCRIPT`: ends the tutorial, then Historia from the main menu (whose tiles play movies) and the story's first cutscene, a movie too; the menu's transition near frame 1700 |
| `scripts/matches.txt` | `MTF_INPUT_SCRIPT`: `match.txt`, then serves until frame 60000: each match plays to its end and the next one starts (about 16 minutes); the run before a push of the runtime |
| `scripts/match-base.txt`, `scripts/matches-base.txt` | The same for the base game, which has no GameShare screen and no version 1.1.0 news after the tutorial (390 ticks earlier from the main menu on; its CPU grid differs, so the rival is not Donkey Kong). The base game needs SPIR-V from its own RomFS (`MTF_SPIRV`, docs/research.md) |

They all start from a new save, which the first run then writes: run them with an empty profile (`boot.py` uses `build/run/profile`; keep a copy of a fresh one and restore it before each run). `MTF_SHOTS=lo-hi:step` saves small screenshots along the way (`MTF_SHOTS_DIR`).
