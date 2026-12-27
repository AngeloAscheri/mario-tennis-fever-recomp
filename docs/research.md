# Research notes

What we know about *Mario Tennis Fever*'s executable and data, how we found it, and what is still open. Add to it in
the same pull request as the code that relies on a finding. Facts only, with how they were measured; never bytes of
the game.

## The dump

| | Base game | Update 327680 |
| --- | --- | --- |
| `main` build id | `aaf8a6ef6b7e3c78` | `104bce6874603701` |
| `sdk` build id | `32a9ac1480a6f0e9` | same file |
| NintendoSDK | 20.5.17 | 20.5.17 |
| ExeFS modules | `main`, `sdk`, `rtld`, `main.npdm` | same |
| RomFS | one file, `42`, 7.84 GB | one file, `42`, 8.17 GB |

For comparison: Donkey Kong Bananza 1.0.0 is built on NintendoSDK 19.3.2 and Mario Kart World 1.8.0 on 21.4.0. Tennis
sits between the two, so mkw-recomp's SDK replacements (by function name) should mostly apply. Measured with
`tools/inspect_dump.py` on 23/11/2026.

## `main` is a bootstrap, not the game

`tools/inspect_dump.py` on update 327680:

| Segment | Size | LZ4 in the NSO | Entropy |
| --- | --- | --- | --- |
| `.text` | 0.60 MiB | yes | 6.97 bits/byte |
| `.rodata` | 0.19 MiB | yes | 6.49 |
| `.data` | 12.89 MiB | **no** | **8.00** |

- A whole game in 0.6 MiB of code is impossible: Mario Kart World's `main` is tens of MiB of `.text`.
- From about `main+0xd0000` to the end of `.data`, every 256 KiB window has an entropy of 8.00 bits/byte: the
  payload is compressed or encrypted. The tool that built the NSO compressed `.text` and `.rodata` with LZ4 but left
  `.data` raw (flags `0x1b`, bit 2 clear), which is what it does with incompressible data.
- No `NSO0`, `NRO0`, `MOD0`, ELF or zstd frame magic appears in `.data`.
- The dynamic section's `DT_NEEDED` lists `nnSdk.nss` and **`C:/Subverted/nxe/nxapp/Ounce64/LibMASTER/basic.nrs`**,
  and `.rodata` names the module itself `nxapp/nxboot/MASTER/nxboot.nss`. So `main` is `nxboot`, and the game engine
  (`nxe`, "basic") is a separate module that `nxboot` makes at run time from its payload.
- `main` **exports** (not imports) `ZSTD_decompress`, `LZ4_decompress_safe`, Enlighten (global illumination), the
  `movie` decoders and Geo helpers: nxboot carries middleware the engine links against.
- The RomFS has a `.nrr` (the registration of modules `nn::ro` may load), one 4 KiB file.

## The engine payload (solved, 24/11/2026)

`nxboot`'s boot function (`main+0x660`, the same address in both builds) rebuilds the engine and loads it:

1. Six threads, one per core (`nn::os::CreateThread` with cores 0 to 5), each decoding one chunk of the payload. Their
   entry points are `main+0xdd8`, `+0x10e8`, `+0x13e8`, `+0x16e8`, `+0x1a08` and `+0x1d64`.
2. Each thread reads its chunk's output size, waits on a barrier, thread 0 sums the six sizes and allocates one
   buffer (4 KiB aligned), a second barrier, then each thread unpacks into its place (after the chunks before it).
3. `nn::fs::MountRom`, then the file at an obfuscated path (each character XOR `(int)(sinf(2i) * 255)`, built at
   run time, so no path shows in `strings`) is read whole and given to `nn::ro::RegisterModuleInfo`: the `.nrr`.
4. `nn::ro::GetBufferSize` and `nn::ro::LoadModule` on the unpacked buffer: the engine is an ordinary NRO.

The chunk format, read from the six decoders (all the details and constants are in `tools/unpack_engine.py`):

- A chunk is read **backwards** from its end; the six end addresses sit in `main`'s `.data` (`main+0xcd6e0` ..
  `+0xcd708`).
- Each byte is unscrambled as `ror8(raw byte above it) ^ key ^ raw`; thread `k` starts its key at `0x68 + 8k` and adds
  `0xd + k` per byte. The last chunk also XORs every byte with the low 8 bits of a `std::mt19937` seeded `0x76`
  (first four outputs discarded; a first seeding with `0x1571` is overwritten before use).
- The output size is the 4 bytes below the last 4, chained the same way without the key, XOR a per-thread constant.
- Then LZ77: negated flag bytes (top bit first; 0 a literal, 1 a match), 12-bit distances (0 ends the chunk), 4-bit
  lengths with one- and two-byte extensions.

This is obfuscation, not a console key: everything needed is in the game's own code. The result is checked against the
game itself: **the SHA-256 of the rebuilt NRO is the one the game's `.nrr` registers** (at `.nrr+0x4d0`), for both the
base game and update 327680. `tools/unpack_engine.py` does it in about 1.5 s; `tests/test_unpack_engine.py` checks the
format on synthetic chunks.

## The engine module, `basic`

| | Base game | Update 327680 |
| --- | --- | --- |
| NRO size | 24,211,456 bytes | 24,764,416 bytes |
| NRO build id | `74f247340419ccde` | `250a510a934129cb` |
| `.text` | 18.3 MiB | 18.9 MiB |
| `.rodata` / `.data` / `.bss` | 3.6 / 1.0 / 45.4 MiB | 3.7 / 1.0 / 45.4 MiB |

Lifted with `recomp/gen.py` (update 327680, 8 s on 24 jobs for all three modules):

| Module | Functions | C | Unsupported |
| --- | --- | --- | --- |
| `main` | 1,589 | 11 MB | 0 |
| `basic` | 60,966 | 338 MB | 1, a false one: `basic+0x48` is inside the NRO header (the build id), not code |

The base game's `basic`: 59,286 functions, 329 MB of C, 3 false ones at `basic+0x44..0x4c`, the same header.
| `sdk` | 47,907 | 139 MB | 0 |

`tools/cpu/lift_game_diff.py` runs every instruction shape of the three modules through the lifter's C and Unicorn:
1,541 of 1,542 shapes agree (11,667 words, 8 random states each). The one left is `stg` (an MTE tag store) that
Unicorn does not run; mkw-recomp sees the same on Mario Kart World.

### What the engine links against

`basic`'s 1,203 imports: 1,101 come from `sdk`, 88 from `main` (the middleware above), 14 from neither. Those 14 are
all **weak** and never called directly: the `glslc*` runtime shader compiler (8), gRPC thread-local wrappers (2) and
`nn::pia` zstd trace hooks (4). They resolve to null, as on the console.

Of the `nn::*` imports from `sdk`, mkw-recomp's runtime already replaces 124 by name (most of `nn::ldn`, `nn::socket`,
`nn::oe`, `nn::time`, `nn::account`). The rest run as lifted SDK code over the Horizon host, as in mkw-recomp. The
biggest namespaces: `nn::audio` 151, `nn::os` 93, `nn::hid` 55, `nn::util` 45, `nn::async` 44, `nn::movie` 34.

### Which imports reach a service (18/12/2026)

`tools/analysis/missing_overrides.py --reach` follows each import without a replacement through the lifted SDK: its
direct calls and the SDK's calls through its own PLT stubs (the SDK calls many of its own exports so), stopping at the
functions the runtime replaces and at the aborts, and says whether an IPC SVC (SendSyncRequest and kin,
ConnectToNamedPort) is reached. Two traps of the lifted C: a name split over two string literals in a `HOST_OVERRIDE`
was not seen as replaced (`GetVibrationDeviceHandles`, `GetSixAxisSensorHandles`), and after a call to `AbortImpl`
the lifter carries on into the next function's code, which read as a call (`StartSixAxisSensor` then "called"
`StopSixAxisSensor`, `IsSixAxisSensorFusionEnabled` and a hid server proxy).

Of the 984 imports without a replacement: 53 reach a service, 632 are library code, 299 have indirect calls the walk
does not follow (virtual calls, function pointers). All 26 of `nn::hid` are library code: the `Vibration*` family
mixes and plays rumble files in memory and hands values to `detail::SendVibrationValue(s)`, and the public six-axis and
vibration calls end in the `detail::` functions `ov_input.c` replaces (issue #8). Of the 53, the AV1, VP8 and H.264
decoders' are never reached (the runtime refuses their Initialize), and `nn::streamplay`, `nn::socket`, `nn::ssl`,
`nn::friends` belong to online play and GameShare. The game's code calls these, which an offline run can meet:
`nn::fs::GetDirectoryEntryCount` (3 sites in the engine), `nn::fs::MountRom`'s other overload, an
`InitializeVp9Decoder` overload without a work buffer (1 in `main`), `nn::ngc::ProfanityFilter::Initialize` (2),
`nn::time::AsyncEnsureNetworkClockAvailabilityTask` (the engine) and the C library's `fopen`, `stat`, `open`,
`opendir` (the engine, 12 sites).

The runtime answers those now, but for the C library: `GetDirectoryEntryCount` counts the open directory's entries of
the kinds asked for, `MountRom(const char *)` is the same mount as the overload with a cache, the one-size
`InitializeVp9Decoder` the same decoder (and its AV1, VP8 and H.264 siblings stop with the runtime's "only VP9" error
rather than at the codec service), `ProfanityFilter::Initialize` succeeds without the ngc service (the engine imports
none of the filter's checks), and the clock correction task is the runtime's whole: the SDK's `Initialize` builds the
ntc client in the object, so the runtime keeps a finish event at its start, signals it on StartTask and gives it back
in the destructor. The C library's file calls reach the service through `nn::fs::GetEntryNameLengthMax` and the fs
error log; no run has called them yet, and they are left until one does. What is left that reaches a service is
online play, GameShare (`nn::streamplay`) and those.

### The engine's cache of recorded commands (26/11/2026)

The engine records draw commands once per material and replays them each frame (`basic+0x11a5fe0`): each material has
a pair of 16-byte entries `{recorder, handle}`, the main pass and a variant. Its own `CallCommands` (`basic+0x1257338`)
reads the handle at `entry+8` and falls back to `nvnCommandBufferCallCommands`. When a recording ends
(`basic+0x1257224`), it adds how much `nvnCommandBufferGetCommandMemoryUsed` and `GetControlMemoryUsed` grew since its
start; under 9 bytes it takes the recording as empty and stores a null handle. The variant's call path checks the
recorder, not the handle. The recorders start with 256 bytes of control memory and their memory callback
(`basic+0x231c0`) doubles it each time it runs out (256, 512, 1024, 2048).

### Geometry programs (27/11/2026)

143 programs the game registers by the tutorial's court (nvnProgramSetShaders) have a geometry stage (NVN stage 2).
128 of them also have tessellation stages (VS, TCS, TES, GS, FS), but none of those is drawn there: in a 60 s run to
the court (10 764 frames) no draw's program had a tessellation stage and no draw was skipped (corrected 27/11/2026;
this said 141 programs that draw patches). Of the 15 without tessellation, two are drawn, both passthrough programs
(SPH word 0 bit 24):
they set per-primitive outputs and pass the vertices on, ending with NVIDIA's exit handler (`LEPC`, `BMOV` into a
barrier register, `EXIT`, `OUT.FINAL`, `EXIT`):

- the fog volume's: `layer = int(c4[0x20])`, one slice of an 8x8x64 `r11g11b10f` volume per draw (64 draws into a
  64-layer target). The fog pass reads it by distance, `(d - 50) / 1950`; with every slice in layer 0 the whole court
  read the horizon's haze.
- the shadow casters': a viewport mask (`a[0x3a0]`, NV_viewport_array2) read from c10 at an index in c5. The shadow
  map is a 1024x1024 depth array of 4 layers; a first pass binds all 4 with four viewports (one transform per cascade)
  and draws the shared casters once, the next three bind one layer each. The program writes no layer, yet each cascade
  must land in its own layer: viewport-relative layer, read here from SPH byte 0x4f bit 0, which only this program sets
  (eden's header calls the byte OmapReserved). The cascade viewports exceed Vulkan's `maxViewportDimensions` (54391
  wide); RADV draws them right, validation reports it. Since 18/12/2026 they are drawn through legal ones
  ([below](#viewports-past-the-devices-limits-18122026)).

### Viewports past the device's limits (18/12/2026)

The shadow cascades' viewports are much larger than the 1024x1024 map they draw into, a zoom of which only a piece
lands on the map: in a free match the first cascade is 15582x20353 in most frames and 54391x61604 at x -25511 in some,
a third 16525x14445 at y -6292. RADV's limits are 16384 a side and positions within +-32768 (NVIDIA's 32768 and
+-65536); Vulkan leaves a viewport past them undefined, so another driver could clamp it and move the shadows. Three
kinds of draws use them: shadow casters through the passthrough geometry program that picks the cascade (a viewport
mask), casters with a vertex program alone (the first cascade only), and the court's grass blades (vertex,
tessellation and a geometry program that emits its own vertices).

The runtime now binds, for such a viewport, the part of it on the render target, and puts the transform between the
two in the support buffer (`vk_exec_cb.c` `vp_legal`): x' = sx x + bx w on the clip position, with sx = W / W' and
bx = 2 (ox - ox') / W' (ox the viewport's centre), the same for y. Both viewports map a position to the same pixel,
and what the legal one clips is off the target or outside the game's viewport. The last stage before the rasterizer
applies it: a passthrough geometry program to the viewport it sends the primitive to, one that emits its own vertices
before each `EmitVertex` (with `gl_ViewportIndex` written again there, as Vulkan leaves outputs undefined after it), and
a vertex program with neither after it through `vs_fix`, which is the identity in every other pipeline. A pipeline
whose last stage applies nothing (a tessellation evaluation program last, a mesh program) keeps the game's viewport,
said once in the log. In a free match with validation on, no viewport is reported any more; the shadows look as
before on RADV, and the frame rate is the same.

SPH output map, VTG layout (byte offsets): 0x35 bit 1 marks a layer output, bits 4-7 the position.

### EXIT's predicate operand (27/11/2026)

The court's grass came out with black specks, 46 % of its pixels at albedo (0, 0, 0) and normal (0, 0, 0), with no
gradient at their edges. The court is one draw (program 4624 on this run, 2048x2048 BC1/BC5/BC4 textures) whose
fragment program tests the albedo texel against a threshold: `FSETP.GEU P0` on it, `FSETP.GT P1` on an attribute
(`> 0`, with `!P0`), `@P1 KILL`, then `@!P0 EXIT` with `P1` as EXIT's own predicate operand. As BRA's (01/11/2026),
that operand must hold together with the guard: the EXIT ends only the lanes the KILL removed. The translator took
the guard alone, so every lane under the threshold exited early with its output registers still 0. Six of the 440
programs met so far carry such an EXIT; none of RET, CALL or BRX does. mkw-recomp's translator has the same gap.

### The text's glyph cache (27/11/2026)

The text is drawn from an 8192x2048 `r8` glyph cache (a block-linear texture in a GPU-only pool, NVN pool flags 0x21).
nn::font rasterises each new glyph with nn::fontll on the CPU into a pitch-linear 8192x2048 `r8` staging texture of
the same size (texture flags IMAGE and LINEAR, a CPU-cached pool), and a compute program loads from that staging image
to fill the cache. The translator reflected every storage image as written by the shader (flag 4), as it once did
every storage buffer: the replay took the staging texture as GPU-written and copied its image (still the first glyphs
it was uploaded with, the `?` of the button icons) back over the CPU's new glyphs after each submission. The text was
laid out (the button icons moved with each language's string widths) but every glyph drew blank. With flag 4 only on
images a SUST, SURED or SUATOM writes, the staging texture is uploaded again each time the CPU writes it, and the
tutorial's messages and the title screen's text draw. Three of the six images in the 440 programs met are load-only.
mkw-recomp's translator marks every image the same way.

nn::fontll answered every lookup the text made; the only misses were the Nintendo extension font's private-use codes
(0xE0xx, the button icons), which the stand-in fonts lacked (see "The button icons").

### Past the tutorial: a free match (27/11/2026)

`tools/run/scripts/match.txt` ends the tutorial with PLUS and goes through the main menu to Libre, Mario against
Donkey Kong (the CPU picked in the grid: "Al azar" changes the opponent, and so the programs, each run) on the
stadium's grass court. Three stops on the way, now answered: `nn::fs::CommitSaveData` when the tutorial ends; an
abort in `nn::os::CreateThread` (the engine gives a thread a static stack in its .bss, and the kernel's MapMemory only
took heap or alias memory as source, so the SDK's 64 random tries all failed); `nn::nfp::Initialize` (amiibo).

The stadium first drew as white fog and sky only: 701 of 1701 draws a frame had no prepared SPIR-V. With the match's
programs dumped and translated (845 programs, 843 valid), 1840 of 1841 draws run. The one left is the first draw met
with tessellation: an indirect draw of patches into the G-buffer, VS, TCS (quad patches of 4 control points, 7
per-patch attributes, two texture samples), TES, a full geometry program (528 instructions, 11 texture samples, a
4-vertex triangle strip out) and FS: a quad per tessellated point, most likely the grass's blades. The two programs
that do not translate are that geometry program and a compute program whose texture handle comes from a uniform
register (`tex_scr_urc_`; translated now, see "The crowd in the stands").

### Tessellation (27/11/2026)

The free match's grass draws, once a frame, an indirect draw of 4-point patches through VS, TCS, TES, a geometry
program and FS into the G-buffer: tufts of grass blades around the players' feet (with it the grass rises over
Mario's soles; without it it is flat). The TCS reads vertices 0 and 2, samples two array textures for a level and
writes it to all six tessellation levels and to per-patch word 0x18; the TES interpolates the four corners with
gl_TessCoord and passes 0x18 on; the geometry program turns each triangle into a 4-vertex strip.

What the translation rests on (sm86/translate/glsl mem.py vtg_attr, head.py vtg_head):

- ISBERD gives the input vertex's ISBE offset, which ALD's Rb then indexes gl_in[] and in_attr<L>[] by; with the
  primitive index taken as 0 (SR_INVOCATION_INFO's low byte) that is the vertex index (Ryujinx, MIT). The info word's
  bits 16-23 are the vertices of a patch (TCS, TES) or input primitive (GS).
- ALD/AST.P reach the per-patch words: 0x00-0x0c outer levels, 0x10-0x14 inner, 0x18 up the user's vec4s. They take
  Locations from 31 down, since per-patch and per-vertex variables may not share one in Vulkan and the translator sees
  one program at a time. A TCS writes gl_out[gl_InvocationID] and reads outputs back with ALD.O.
- A TES's domain, spacing and winding are not in its code: the driver loads SET_TESSELLATION_PARAMETERS from the
  control section's +0x5c (0x202 here: quads, integer spacing, triangles CW, per NVIDIA's clb197.h, MIT). Vulkan's
  `cw` with the default upper-left domain origin is the hardware's TRIANGLES_CW (Mesa NVK, MIT).
- A 128-bit ALD may name its vertex register among its destinations (`ALD.128 R4, a[0x70], R4`): every word is read
  before any is written, as LDG already did.

The runtime (vk_pipeline.c create_graphics) builds such pipelines whole, one descriptor set, bindings in pipeline
order; NVN's patch size is recorded (OP_PATCH_SIZE). Each stage's gl_in block is fitted to the stage before's output
block (vk_spirv_patch.c spirv_gs_adapt, inputs only): the vertex stage's ClipDistance and CullDistance for the TCS, none
for the TES and the geometry stage, whose blocks the translator writes without them. Vulkan validation passes on the
match (2044 of 2044 draws).

### The crowd in the stands (27/11/2026)

The match's upper stands were empty: only the low stand beside the court, a mesh, had spectators. The rest are
billboards, 35 instanced draws of quads a frame (vertex program reading a 16-byte record per instance and a camera
block at c13). Two faults hid them, one after the other.

**The rectangles.** Each billboard's quad is the visible rectangle of its impostor (u,v min and max), which a compute
program writes before the draws: one workgroup per impostor samples the impostor's texture at mip 1 and reduces the
texels with alpha to a rectangle. Its texture handle is not at a fixed c-bank offset but in a uniform register
(`TEX.URC`), read by a ULDC from c0 at a dynamic address: the program's packed table of bound handles (runtime
gfx_shader_refl.c cs_res), slot gl_WorkGroupID.x. The translator now keeps where such a word came from (mem.py uldc,
`uaddr<n>`) and turns the TEX into an element of an array of the table's textures, reflected as one binding of that
many (tex.py tex_dyn). The same program needed ULEA with a carry out (alu.py ulea), the low word of the record's
64-bit address. Without them the records stayed zero and every quad collapsed to a point.

**The camera.** With sane rectangles (0.30, 0.05 to 0.70, 0.70) the billboards still drew a few hundred pixels in one
corner: their c13 block held a 512x512 orthographic matrix and an identity view, and its contents changed between
submissions and within one (2D at 1280x720, 64x64 icons, the impostors' atlas). Every pass bound the same address for
c13. The engine binds that block from a view of a 1 MiB uniform ring (basic f_70020562d0 asks nvnBufferGetAddress for
it), and it makes the views without the API: it copies the ring's NVNbuffer and adds the view's offset to the field at
+0x18. The NVN2 driver's own procs (the sdk shared by the base game and update 327680, build id 32a9ac14:
BufferBuilderSetStorage sdk+0x5c2c90, BufferInitialize sdk+0x5c2ce0, BufferGetAddress sdk+0x5c2da0; found through its
proc table, the name pool at sdk+0xb9a5aa and the pointers at sdk+0xe056e0) keep the device at +0x8, the pool at +0x10,
the offset at +0x18 and the size at +0x20. The runtime had pool, offset and size at +0x8, +0x10 and +0x18, so the copies
grew in size and kept the ring's base address. With the driver's layout (runtime nvn_api.h buf_t, buf_builder_t) every
view has its own block and the stands fill. mkw-recomp shares the old layout; whether MKW makes views the same way is
not checked.

### A match to its end (27/11/2026)

`tools/run/scripts/matches.txt` goes on from match.txt: Mario serves (A tosses the ball under the prompt "Lanzar", A
again within about 12 to 84 ticks hits it, "Golpear") and, as he never moves, Donkey Kong wins every rally; the 7-point
match ends 0-7, shows "Juego, set y partido", unlocks Kamek ("Disputa 1 partido de tenis") and saves, and the post-match
menu's first entry plays the next one. Three matches in a 6-minute run, about 60 fps, no stop. The serve is a pair of
presses every 150 ticks (the input script's new `every <period> until <frame>`, and `include` to start from match.txt),
which serves whenever Mario serves and falls back into step after a miss. `tools/run/boot.py --timeout` now defaults to
the run's length plus two minutes: its fixed 180 s had cut longer runs short without a word.

### The button icons (27/11/2026)

Up to the free match the game's text asks nn::fontll (`ScalableFontEngine::CheckGlyphExist`, watched with a host
observer) for thirteen private-use code points: U+E0A4, E0A5, E0AB, E0AD, E0AE, E0B5, E0B6, E0E4, E0E5, E0EF, E0F0,
E0F1, E0F2. A diagnostic font that drew each code as its hex digits showed where: U+E0F0/U+E0EF before "Terminar" in the
tutorial (which PLUS ends) and before "Omitir" in the match's introduction, U+E0E5 in "Pulsa _ para añadir más jugadores
humanos", U+E0AB before "Confirmar". The bottom bars' minus, plus and stick icons are the game's own images, not text.
libtesla's key table (GPL-2.0, facts only) gives A, B, X, Y, L, R, ZL, ZR, SL, SR at U+E0A0-E0A9 and plus/minus at
U+E0B5/E0B6, outlined, and its "U+E0E1 Back  U+E0E0 OK" the filled set from U+E0E0, which the game's own uses agree with
(U+E0E5 is R, U+E0EF/E0F0 plus/minus).

**The engine's own table (22/12/2026).** The texts hold no code points: a button is the pair of u16 `F0A2`, id, and
basic+0x11ca0e0 (327680) turns an id (0x80-0xca) and a style (0-3) into a code point. It names every one of them: L, R
0x83, 0x84 (U+E0A4/E0E4, E0A5/E0E5), ZL, ZR 0xc9, 0xca (E0A6/E0E6, E0A7/E0E7), SL, SR 0xa7, 0xa8 (E0A8/E0E8, E0A9/E0E9),
the sticks 0x8d, 0x8e (E0C1/E101, E0C2/E102), plus 0x8f (E0B5, E0F1, E0B3, E0EF for styles 0 to 3), minus 0x90 (E0B6,
E0F2, E0B4, E0F0), and 0x95-0x98 the four face buttons, U+E0AB-E0AE in every style. Which is which the texts and the
game's own pictures say: 0x95 confirms and serves (A, the right one in the Controls guide's picture of the topspin), 0x96
is the slice (B, bottom), 0x97 the Fever Shot (X, top), 0x98 the flat shot (Y, left). U+E0AC was missing: the classic
mode's settings showed "?" for the B of "A + B".

`tools/make_shared_fonts.py` now adds icons of its own to the stand-in fonts at the known code points (circles and
shoulder shapes around Noto Sans Bold's letters, outlined or filled with the letter cut out) and a blank button at the
unknown ones (since 22/12/2026 none: the face buttons by place are a diamond with one marked), so no "?" is left;
`--ext` serves the console's own Nintendo extension font, dumped by the player, for exact icons.

**Redrawn for the controller in use (27/12/2026).** The game names a face button by its place (the diamond with one
filled), so on an Xbox pad its A, "the right one", is the button marked B. The default layout now keeps every button in
its place on any controller, and the icons take the controller's labels (`runtime/ui/glyphs/`):

- *Pictures.* Most icons are textures of the layouts, `layout/sys_padicon.narc` above all: `icon_*` (a letter), `nx_*`
  (the diamond), `red_icon_*`, the sticks with arrows, "L + R", "- / +", and the controller of the Controls guide. An
  upload has no name, so `tools/analysis/button_icons.py` lists the 100 of them by the hash of their texels; both
  versions of the game have the same ones. They are drawn again at the upload, and uploaded again when the device or the
  bindings change.
- *Texts.* The function above runs when a text is laid out, not each frame (16 calls in a 40 s run), from two places:
  basic+0x11c8754 and +0x11cc8b8 in 327680, +0x11541d4 and +0x1158338 in the base game, where it is basic+0x1155b60. The
  glyph cache keeps a bitmap by its code point, so each set of icons gets code points of its own (U+E200 on) and
  `ScalableFontEngine`'s answers for them are the original icon's, with the bitmap drawn over. A text already on screen
  when the device changes keeps its icons until the game writes it again.

### Colour textures in shadow slots (15/12/2026)

The match's lighting program (four variants of one fragment program) filters two shadow arrays with four-tap PCF. On
the frames of the court's introduction, before the match, its second shadow slot holds a 1024x1024 `R16G16_UNORM`
render target instead of a depth texture: a binding left from the scene before, a different texture each run. Maxwell
compares against the first channel of any float or normalized format; Vulkan compares only on depth formats
(VUID-vkCmdDrawIndexed-None-06479). RADV compares it anyway, so nothing showed on AMD; other drivers may return
anything. mkw-recomp's depth twin covered only an `R32_SFLOAT` texture the CPU fills (MKW's minimap). Longshot (GPL,
idea only) binds nothing when a stale handle names a colour texture for a compare; drawing the twin keeps the
console's result.

The runtime now gives any float or normalized 2D, 2D array or cube texture in a shadow slot a D32_SFLOAT twin drawn
from its first channel (gfx/vk/tex/vk_tex_twin.c, runtime/shaders/texture/depth_twin.frag), before the draw or
dispatch that samples it and outside a render pass (gfx/vk/exec/vk_exec_view.c vk_exec_depth_twins). A twin is drawn
again on its first use in each command buffer and after each write to its colour image recorded since: the chunks of
MTF_REPLAY_PAR record one submission on several threads in any order, so whether a twin is current is only known for
the command buffer a thread records. Shadow slots that hold a depth texture are remembered per thread without the
texture lock. The drawing goes through the recorder thread's calls only (`vkCmdSetViewportWithCount`, not
`vkCmdSetViewport`: a call without a packet ran at once on the replay thread, out of order, VUID 08608 and a threading
error in the first try). Result (match.txt with validation, dc-twin3): no 06479; two twins drawn per run; the full
match plays at ~60 fps as before (twin-matches against quiver).

### HDR output and an SDR game (15/12/2026)

On an HDR desktop the picture was saturated and clipped, while MTF_SHOTS pictures (read before the present) were
right. mkw-recomp makes an HDR10 swapchain whenever the display is in HDR, because Mario Kart World asks nn::vi for the
display's HDR status and then draws its own PQ picture. Tennis imports no nn::vi HDR call (main and basic) and always
presents 8-bit sRGB: the HDR10 swapchain took those bytes as PQ codes. The swapchain is now HDR10 only once the game
has asked (gfx/nvn/host/gfx_hdr.c gfx_hdr_asked, from sdk/ov/ov_gfx.c); until then it is SDR and the system maps the
picture onto the HDR screen as for any SDR window. Checked on KDE Wayland with HDR on: "SDR output: the game has not
asked", swapchain format 44, the window's capture (ctl screen) in normal colours.

### The intro movie's lost packets (18/12/2026)

The intro movie stood still for up to two seconds at a time and showed blocks of an older picture (the name cards'
lettering came out as a smear). libvpx said why: "Corrupt frame detected", then "Keyframe / intra-only frame required
to reset decoder state" for every frame up to the next keyframe. With every call of the decoder's API logged
(`MTF_TRACE=movie`), each first corrupt frame followed a `SubmitVp9DecoderInputBuffer` the runtime had answered busy
(more than 3 frames ahead of the player), and the engine's next Submit carried the next packet: the busy one was never
sent again, so the frames after it referred to a picture libvpx never had. Writing 0 to the consumed size did not make
the engine resend it.

The engine submits once per signal of the submission-ready event it sees (an input credit, as found when the movie
first played), and main's wrapper `main+0x8ad50` turns the busy result `0x1c266f` into `0x79` for its caller, which
drops the packet. The runtime signals the event only with room below 3 frames, but from several places (Start, each
Submit, each Acquire, the decoder thread), so now and then a credit arrived with 3 frames already pending: 8 drops in
40 s, and every run log since November has them. Submit now takes every packet and answers busy only past 32 frames
ahead, against a player that ignores the event. Measured: no corrupt frame and no busy answer in 40 s, at most 3
frames ahead of the player, and of 80 screen captures 0.4 s apart only 1 is the same as the one before it (38 of 79
before).

The menus and Historia play movies too: the main menu's tiles (960x540 and smaller) and the story's cutscenes
(2560x1440). A run of 27/11/2026 that went into Historia, where one frame of the transition was solid blue and a
cutscene stood half-way through a cross-fade for 20 s, has corrupt frames in a tile's movie during the transition and
over 512 busy answers on the cutscene's decoder (its log only kept the first 8 decode errors). With the fix, a run
through the same screens (`tools/run/scripts/historia.txt`) has no busy answer and no corrupt frame on its 4 decoders,
and every frame of the transition is as expected: the pressed tile fades through black into Historia's background,
which is the game's own animation.

### The intro movie's silent left channel (18/12/2026)

The intro movie's sound came out of the right speaker only: in the runtime's raw output (`MTF_AUDIO_RAW`) the left
channel held zeros for the whole movie, while the title screen's music after it was stereo. The movie plays its sound
as two mono voices into the same mix, and each voice's channel resource gives its volume per output channel: resource
0, 0.707 to the left, for voice 0, and resource 1, 0.707 to the right, for voice 1. The game sends all 96 resources in
every update, the unused ones with id 0 and no volumes, and the runtime stored each at the index its id names, so the
unused entries after the first overwrote resource 0 with zeros in the same update: voice 0 played into nothing. Ryujinx
stores the resources by their position in the section (`StateUpdater.UpdateVoiceChannelResources`), and so does the
runtime now (`audren.c`). In a free match no used resource had an id other than its position. Measured on the movie:
the two channels within 0.1 dB of each other, the overall level 3 dB up. Any other voice that got resource 0 was
silent the same way.

One of the runs played only the first 19 s of the movie, then the title screen, with no script and nothing in the log;
the next two played it whole. The runtime does not log key presses, and a key or click in the game's window skips the
movie, so that may have been the "movie skipped" item of the roadmap or a stray key.



1. Where does the engine keep its shaders? `nvnProgramSetShaders` is imported; the `sysCustomShader*` names suggest a
   shader library in the RomFS archive.
2. The engine imports `nn::pia` and gRPC: what does it use them for offline, and what must answer for a local match?

## The RomFS archive `42`

The RomFS holds one file, `42`, of 7.84 GB (base) or 8.17 GB (update). It starts with the magic `CRA.`, then a
version-like `u16 2, u16 1` and what look like `(offset, size)` entries.

### What a run reads, and who decodes it (15/12/2026)

Measured on update 327680 with a temporary trace of `nn::fs::ReadFile` (offset, size, buffer, the guest call chain
through `x29`) and a page-protection watch on one read's buffer (its first access names the host function, which is
the lifted `f_<address>`). Neither is in git; the patch is kept in `build/`.

- `main` (nxboot) reads the first 0x1000 bytes. Every other read of `42` goes through one read wrapper of `basic`
  (`0x7001f9d400`) on an I/O thread, so the call chain ends at a job runner, not at the reader.
- After the header, the first read is the last 0x2f840 bytes of the file (it ends exactly at the file's end): an
  index block. Its entropy is 7.99 bits per byte: compressed or encrypted. A 30 s run made ~6,450 reads, from 90 KB
  to 0.8 MB.
- The header's table: 16-byte records `(u32, u32 size, u64 offset)`, the first `u32` of the first record being the
  record count (672), each offset the previous offset plus its size. The offsets run past the file's end, so they
  are not file offsets (an unpacked space?). After the table, a block of names stored with every byte inverted
  (bitwise NOT): single lowercase words (asset kinds and scene names), likely the parts paths are built from.
- No `BNSH`, `BNTX` or frame magic of Zstandard or LZ4 appears in plain anywhere in the file, and the reads do not
  decompress as magicless Zstandard: the contents are encrypted.
- The first access to the index block is from `f_7001f96620`, and it reads the block's last 0x40 bytes first (a
  footer). That function derives a 32-bit key with the CPU's CRC32 instructions over three 8-byte ASCII constants built
  in its code, the block's sizes and a fixed XOR; the key's low 3 bits pick one of eight nearly identical variants
  (each XORs the key with a different repeated-nibble constant and uses CRC32 or CRC32C), which then process the data
  in 16-byte steps through `f_70020e4170`. It reads in pieces of at most 1 GiB and calls a routine with the read
  wrapper as a callback (`f_70020e27f0`), which may be the decompressor.
- The engine's strings name the shader files `ArchiveShader-%s.bnsh` (and `__ArchiveShader.bnsh`), so the programs
  are BNSH as in Mario Kart World: once decoded, mkw-recomp's `tools/shaders/extract.py` `bnsh_stages` reads them.

The footer guess was wrong: the block at the end is simply the last file (`vibs.narc`), read first.

### The format (solved, 15/12/2026)

Measured by instrumenting the lifted decoder in `build/` (the key, the variant, the inputs and the output of each
decryption of a 15 s run: 6,453 keys, 400 decrypted pieces) and confirmed by reading every file of both versions'
archives with `tools/cra.py`, whose docstring has the full layout. In short:

- **The table of contents is in the engine**, not in the archive: `basic`'s read-only data holds one record per file
  (8,547 in the base game, 8,672 in 327680), with the offset and size masked by XOR and the path front-coded (a
  shared prefix taken from an earlier record, then the record's own characters and an extension from a table in
  `.data`), each character offset by its record's index. The files tile the archive from 0 to its end, 16-aligned.
  The 672-record table and the inverted words at the start of `42` are not needed to read it (main reads them).
- **Each file is encrypted on its own**, in 16-byte blocks, with a 32-bit key from its size and up to four characters
  of its name. The reader adds stack values and a counter to both halves of the key; the CRC being linear, they
  cancel. Eight variants (by the key's low bits, through a table of the engine) differ in the CRC (CRC32 or CRC32C),
  the word put through it and the order the pair is stored in. The engine keeps a 32-bit sum of every file; all
  8,671 non-empty files of 327680 decrypt whole and match it, streamed audio and movies included (`FSTM`, WebM),
  though the game reads those in pieces (each piece's key from the piece's size: how both hold is not understood).
- **Inside**: 2,530 files are NARC packages (models, effects `.nptl`, layouts), the rest audio streams, movies,
  textures (`.ntex`), texts. NARC members come in four wrappers (`tools/cra.py` `unwrap`): `Z` (u32 0x5a, u32 unpacked
  size, one Zstandard frame; 21,264 members); 0x30 (u8 0x30, u32 unpacked size big end first, zeros to 16 bytes, raw
  Deflate; 2,286 members, models' FRES, FSHA and BNTX); 0x94 (u32 0x94, u32 unpacked size, one LZ4 block; 963
  members, among them the packages of `shader/`); and `MMMM` (u32 unpacked size, u32 count n, n u32 piece sizes, then
  the pieces from the next 16-byte boundary, each a `Z` or 0x94 wrapper starting 16-aligned; 505 members, the effects'
  `VFXB` and the layouts' `SARC`). Each model's package holds its own shader archive (`FSHA` with one BNSH, as in Mario
  Kart World): 1,089 archives, 866 of them in `Z` and 223 in Deflate.
- **Shaders**: `tools/shaders/extract.py` on the archive gives 35,045 distinct stages (ps 27,944, vs 6,915, cs 78,
  gs 104, tcs 2, tes 2); the base game's, 33,050. Tennis's BNSH records give control sections of 0xe0 bytes; the
  runtime keys programs by the first 0xd8.

### Shader programs the archive does not hold (15/12/2026; solved 21/12/2026: it holds them all)

Of the 847 programs our runs dumped (`MTF_SPIRV_DUMP`), 567 were among the extracted stages. Of the other 280, 252
had code found nowhere in the archive nor in `main`, `basic` or `sdk`, and 28 had the code of an extracted stage with
a different control section (bytes 0x20-0x27, a hash, differ). The engine seemed to make programs at run time. A
player's setup translates only what extraction finds, so their draws were skipped: in a free match, half of the crowd,
the TV cameras, the score badges and the racket's effects were missing (21/12/2026).

They were stored all along, in the three wrappers `unwrap` did not open (it knew `Z` only, and passed the others on
as they were, so no BNSH or code could be found in them): 0x94 holds `shader/grass` (the grass blades' tessellation and
geometry programs), `shader/audience`, `shader/blendshape` and the other compute packages; `MMMM` the effects' and the
layouts' programs; 0x30 the FSHA of 223 model packages, among them the twins with another hash. Found by a run with
the runtime's MTF_SPIRV_DUMP tracing (`nvn2.c`: every program created without prepared SPIR-V, once, with its key, a
backtrace and the BNSH its control lies in, saved from guest memory): those BNSH were plain resource files, relocated
by `nn::util::BinaryFileHeader`, of sizes no extracted BNSH had; the package `shader/blendshape/blendshape_compute.narc`
is 4,400 bytes for a 33,664-byte BNSH, its member starting `94 00 00 00`, then the BNSH's own magic as the literals of
an LZ4 sequence. With the three wrappers all 847 programs are in the census and the free match draws everything with
the setup's SPIR-V alone, at 60 fps.

**A program that was prepared and not found (22/12/2026).** Losing the first tower's match logged a compute program of
`effect/nxt/chr/common.nptl` as having no SPIR-V, though the census has it: the runtime had hashed 0x1780 of its 0x1800
bytes. It remembered a program's length (where its padding is cut) by address, size and first 64 bytes, and that package
holds two compute programs of one size that start alike and are cut 0x80 apart. Over the census, 35,045 programs have
8,690 such fingerprints, 1,263 of them with more than one length. So a program loaded where another had been could take
its length, get a key no file has, and lose its draws for the rest of the run, depending on what had been loaded before.
The length is no longer remembered: only the key needs it, which hashes the whole program anyway. mkw-recomp has the
same code. `--probe-gfx-abi` checks it.

Still open: the second TES in the archive (`shader/sea_of_clouds`) has 0x8e7c where the grass's has its tessellation
parameters (control +0x5c, 0x202): the translator refuses it until that word is understood. No run has drawn it yet:
not the courts of Libre, Torneo, the first tower or Popurrí (Wonder court included), nor Historia up to the academy's
hall (21/12/2026); the runtime would log its program as having no prepared SPIR-V. What the controls show: all four
tessellation programs have 0x202 at +0x5c except this TES, and 0x901 at +0x64 except this TES, which has 0x900. A
guess to check against a run that draws it: +0x64 bit 0 says the stage carries the parameters, and this pair has them
in its TCS (as an HLSL hull shader declares domain, partitioning and output topology). The NVN2 driver reads the
control through small per-stage getters (sdk+0x5e65xx), so its use of these words is not found yet.
Also open: why the pieces of a streamed file decrypt with their own keys.

### The switch form, and the prewarm's memory (17/12/2026)

The setup's prewarm of every program pair (#16) ran out of memory on a 32 GB machine. Measured on an RX 6700 XT
(RADV, Mesa 26.2.7) with `mtf --prewarm` on subsets of `pipeline-pairs.bin` and the driver's cache empty: loading the
28,924 programs takes ~1.4 GB, and a median fragment program (48 KB of SPIR-V) compiles in 5 ms with no visible
memory. But when memory ran out, the 28 threads were each compiling one of the largest programs (320-490 KB of
SPIR-V), and one of them alone took 7 s and 3.3 GB. 268 of the archive's 270 largest programs were in the translator's
fallback form, a `for` loop around a `switch` on the pc, which drivers compile slowly (`sm86/translate/frontend/flow.py`).

Why they kept the switch (a census of the 633 programs in that form): 600 stopped at a jump from inside a loop to the
instruction after it, a `break`, which `flow.py` did not express. It does now. Of those 28 programs: 71 ms on average
(was 3,172 ms), and the 28 at once on 28 threads peak at 2.6 GB (was over 17 GB, stopped). In a full prewarm 32,469 of
32,473 libraries are built in ~13 s.

On the way, `tools/shaders/flow_check.py` found that one program, VS c928a689…, was structured wrong: a jump from a
then-part into the else-part of an if / else around it, which the guard flag cannot express (the target never ran).
`flow_sim`'s 4 seeds passed it because the difference needs four branches to go one way. A rule now refuses such a
jump (the target must be where the blocks around the jump fall through to); the program keeps the switch.

That left 34 programs in the switch form, three of them the heaviest of the archive: two fragment programs of 1.1 MB
of SPIR-V (6a16b02e…, b373d8cb…) and a vertex program with `BRX` (6f98ea89…). Alone, one of the two fragment
programs took RADV over 109 s and 16 GB without finishing. Our runs have not drawn any of the three yet.

- **Jumps into a sibling's else-part** (27 programs, the two fragment ones among them): ptxas shares the tail of an
  if / else chain, branches included, between its branches. Such a jump now gets its own copy of the code from its
  target to the end of the block it lands in, and the program is structured again, a few rounds at most and up to
  twice its size (`flow._structure_regions`). The two fragment programs come out at 2.2 MB of SPIR-V and compile in
  0.7 s each.
- **`BRX`** (5 vertex programs): each `BRX`/`BRXU` reads its target from its own jump table in `c[1]`
  (`LDC`/`ULDC c[0x1][R + table]`). The translator read the whole bank as one table and did not follow `BRXU`'s
  uniform register, so in 6f98ea89 (28 jumps) every one of its 2,304 instructions was a case of the switch. Each table
  now runs to the next one's start (132 targets), and the structured form turns a `BRX` into a jump per entry. A
  switch's cases then jump to its end over the next cases, which other jumps land in: such a jump is flagged now.

Left in the switch form: 2 fragment programs of 36 KB (a jump out of a loop to somewhere other than its end). Every
result above runs the instructions of its branch graph on 64 sets of outcomes (`flow_sim`), and all 28,923 programs
translate to valid SPIR-V. The full prewarm, every pair with the driver's cache empty: 32,473 libraries in 7 s, at
most 3.7 GB, 632 MB once the prewarm's SPIR-V is released. The libraries themselves were never the problem; the
setup prewarms again.

The programs a run dumps (`MTF_SPIRV_DUMP`) kept the switch in 9 cases of 847, all vertex programs with one `BRX`:
`extract.py` writes an archive program's constants apart (`<sha1>.c1`), and a dump has no such file, so the jump table
was unknown and every instruction became a case. A dump's code is the whole blob, constants included; `translate.py`
now reads them from it. All 9 are structured; the 3 that are in the archive too come out byte for byte as there, and 3
of them are drawn in a free match's frame, which looks as before.

The last 2 (18/12/2026), PS e99b4c30… and b48451ee… of `ssg_system/primitive`, leave a loop past the instruction
after it: the loop's normal end runs a few instructions and jumps on to a join, and the jump out of the loop lands
past them, on code that then jumps over that join. The jump is now a `break` with a flag set, and the flag guards the
code from the loop's end to the target, as for the other flagged jumps (flags are cleared at each pass of a loop, so no
loop may lie between the loop's end and the target). The join is in the else-part of the if around the loop, which
the copies of `_structure_regions` already handle. Both run the instructions of their graph on 1,024 sets of outcomes,
compile to valid SPIR-V, and RADV builds their fragment libraries in 5 ms instead of 9 ms. No program of the archive
keeps the switch form now (`flow_check.py` prints that count on its last line).

## Sources

Projects we read or take code from. Code only from MIT-compatible ones (CONTRIBUTING.md, "Licenses").

| Project | License | Good for |
| --- | --- | --- |
| [mkw-recomp](https://github.com/adriadam10/mkw-recomp) | MIT | Everything Switch 2: lifter, Horizon host, SDK by name, NVN2 over Vulkan, SM86 shaders. Our base. |
| [TotK Recomp](https://github.com/valentderah/totk-pc-recomp) | MIT | Where mkw-recomp's lifter and runtime come from. |
| [LAS Recomp](https://github.com/peiikai/LASRecomp) | MIT | The original lifter. |
| [DKB Recomp](https://github.com/Lucas-blip-png/dkb-pc-recomp) | GPL-3.0 (as a whole) | Switch 2 research and notes. Ideas only. |
| [Switchbrew](https://switchbrew.org) | wiki | NSO/NRO/NRR formats, SVCs, services. |

### The game's frame (18/12/2026)

Tennis does not pick its present interval frame by frame as Mario Kart World does: it sets it once when it makes its
window and never calls nvnWindowSetPresentInterval in a match. Every present comes from one thread whose entry
(update 327680: basic+0x11fa810) starts the game with basic+0x1233e00(2) and then loops on `mov w0, #2; bl
basic+0xb6c240; b` (base game: basic+0xb2d840, called at basic+0x1186b84). That call is not one frame: counted, it
ran once in 150 s (its first entry at game tick 363) and presents from inside its own loop. Since the same thread runs
the game and presents, the runtime starts a frame for NVIDIA Reflex and AMD Anti-Lag 2 when the present returns
(game.c frame_update_presented). What the argument 2 means is not known, nor whether the game steps its logic once per
present (what a frame rate setting would need to know).

### The base game (19/12/2026)

The base game did not boot before e029bd2f: its version row had no nvn_ret. Its first nvnBootstrapLoader is the same
bl at basic+0x28958 as 327680's. With SPIR-V translated from 327680's RomFS (`build/spirv`) it then drew the tutorial
court, the story mode's world and every match black: in the tutorial's frame the scene is complete up to the HDR
buffer, but the pass that tone-maps it into the 8-bit picture has no draw, because one stage of its program (and
about ten others) has no prepared SPIR-V. The base game ships some programs that differ from 327680's. With its
own (`tools/shaders/extract.py --romfs <base romfs> --modules build/modules-base --out build/shaders-base`, then
`translate.py --shaders build/shaders-base --out build/spirv-base --base build/spirv --dumped build/shader-dump`;
27,925 programs, all valid) and `MTF_SPIRV=build/spirv-base`, the tutorial and the matches draw, and
`tools/run/scripts/matches-base.txt` plays matches to their end at ~60 fps. A player's setup translates the RomFS
it is given, so it builds the base game's own. The programs that seemed generated at run time are in the archive
(previous section, 21/12/2026): the base game's extraction gives 33,050 stages.

### Reflection probes (22/12/2026)

At a scene's load the game draws its surroundings into reflection cubes: two R11G11B10F textures of 256x256 with 7
levels in the academy's courtyard, the six faces into level 0, then levels 1 to 6 by a filter (one draw per level and
face) that samples level 0 with a wider lobe for each rougher level. The scene's materials and the ambient pass sample
the result. Nothing draws them again afterwards.

The game creates each as a 2D array of 6 layers, not as a cube map, while the shaders declare a cube. On NVN that is the
same storage. In Vulkan a cube view needs an image made with CUBE_COMPATIBLE, which the runtime gave only to NVN's cube
targets: no view could be made and a black stand-in was bound, so the filter wrote zeros and nothing was reflected.
Metals showed it most (the golden ball of the courtyard's fountain was black but for the sun's highlight). Cubes
the game loads (BC1 512x512 in a match, BC7 8x8 in the academy) are 2D arrays too. Its views do say cube
(nvnTextureViewSetTarget), but a rendered cube exists before its view, so the shape decides: square 2D arrays with a
multiple of 6 layers are now made cube compatible. Every such array registered in a match and in the academy had a cube
view. The log names the first other array a shader reads as a cube ("is read as a cube and was not made for it").

Two suspects were ruled out first by looking at the same camera shot: the draws skipped while their pipeline builds
(`MTF_PIPE_SKIP=0`) and the feedback layout (`MTF_FEEDBACK=restart`) leave the ball as black. From afar, in the scene's
first shot, the ball looks golden either way.

### What a match costs the GPU (22/12/2026)

`tools/run/scripts/matches.txt` on an RX 6700 XT (RADV, 2560x1440, 60 fps), its clock held at the peak:
`MTF_PASS_TIMING=draw` sums 4.2 ms of GPU work a frame in about 300 program pairs, and no pair takes more than 0.6 ms.
By target size, the 2560x1440 passes take 1.8 ms and the 1024x1024 ones, with the shadow maps, 1.8 ms. The process
used about 1.3 CPU cores.

So a match needs under a third of that card, but the runtime held a discrete AMD GPU at its peak clock for the whole
run, as Mario Kart World needs. The same match with each `MTF_GPU_CLOCKS`, means over 34 s of play:

| Mode | Clock | Busy | Power | Mean fps |
| --- | --- | --- | --- | --- |
| `peak` (the default before) | 2675 MHz | 31 % | 120 W | 59.8 |
| `standard` | 1810 MHz | 47 % | 62 W | 59.5 |
| `adaptive` (the default now) | 1811 MHz | 47 % | 62 W | 59.9 |
| `off` (amdgpu chooses) | 1300 MHz | 69 % | 52 W | 59.8 |

`off` takes a little less but leaves the GPU little room, and amdgpu's choice is what once left it at its lowest clock.
With a second match running as load, `adaptive` went to the peak by itself and the first stayed at 59.8 fps. Not
measured on other cards.

A stable pstate has one holder. When another process had it at the start, the runtime left the clocks alone for the
whole run: such a match stayed at about 720 MHz. It now waits for its turn. A report of an RX 9070 XT "100 % busy at
about 100 W" (Bazzite, 0.4.1) is not explained yet; `mtf.log` has a line a minute since 0.4.2 (`vk: GPU over 60 s`)
with load, clock, power and the game's own share, which tells a low clock from work that is not the game's.

### The size the game renders at (24/12/2026)

One function of the engine (`basic+0x125e8fc` in 327680) picks the size of each frame, scene and HUD alike:

1. By the performance mode: 2560x1440 docked, 1920x1080 in handheld mode; 1920x1080 and 1280x720 when an object at
   `basic+0x3e17e80` exists (not identified).
2. No larger than what `nn::vi::QueryDisplayBufferMaxResolution` answers: 0 is 1280x720, 1 1920x1080, 2 2560x1440,
   3 3840x2160.
3. Times 4/5 or 2/3 when `nn::oe::GetCurrentGraphicsScale` says 1 or 2.

When the size changes, the engine remakes its render targets and sets the window's crop. The window's own textures stay
at 2560x1440 times a multiplier (`basic+0x17999d4`, 1). The runtime had no answer for the second call, so `MTF_RESOLUTION`
is now that answer: no code of the game is patched, both versions take it, and it changes while the game plays.

GPU time of a match on an RX 6700 XT (`MTF_PASS_TIMING=1`, another program using the GPU too, so only the proportions
count): the full-size passes take 1.85 ms a frame at 2560x1440, 1.2-1.4 at 1920x1080 and 0.8-0.9 at 1280x720. The shadow
maps, 1.5-2.2 ms, do not depend on the resolution.

### The shadow cascades' geometry stage (24/12/2026)

The game draws the shared shadow casters once (434 draws in a match) and a passthrough geometry program sends each
triangle to the cascades of its viewport mask, as described [above](#geometry-programs-27112026). Only NVIDIA has
viewport masks in Vulkan, so the translated program has one invocation per viewport and leaves the ones whose bit is
clear. It had 16, NVN's viewport count, but the game sets four: 12 of 16 runs for every triangle drew nothing, and the
driver reserved output for them.

The runtime now lowers the module's `Invocations` to the viewports the draw has, when it builds the pipeline
(`vk_spirv_patch.c` `spirv_gs_adapt`, `VkPipeState.gs_inv`); the prepared shaders are the same. Measured by replaying
the same four frames of a match at 1280x720 (`--replay`, RX 6700 XT, four runs of each build, all within 0.1 ms):

| | 16 invocations | 4 |
| --- | --- | --- |
| 1024x1024 passes, ms a frame | 2.65 | 0.84 |
| GPU busy, ms a frame | 4.8-5.6 | 3.0-3.8 |

The frames are the same to the pixel. With a single invocation, which loses three cascades, they are not (the check that
the comparison sees the shadows), and the passes take 0.38 ms.

A replay needs `MTF_SPIRV` when the binary is not in `build/`: without the prepared shaders it skips the draws, and two
builds then compare equal.

### Attribute components a program does not write (27/12/2026)

The Fire Bar racket (challenge tower 2, level 2) left four flat orange discs on the court instead of fireballs. A frame
captured there and replayed (`mtf --replay`) shows two draws for each ball: the glow, which was seen, and the flames, a
4x4 sheet of R8 frames, which changed no pixel. Its fragment program multiplies its alpha by the w of generic attribute
3, and its vertex program writes only x, y and z of it. The console gives an unwritten component its value of
(0, 0, 0, 1), so w is 1; in Vulkan it is undefined, and was 0 here. The translator already did this for the position. Now
it does it for every generic attribute with a component left out in vertex and tessellation evaluation programs
(`sm86/translate/glsl/head.py`, `unwritten_attrs`), and the balls are seen. The omission is common (most vertex programs
leave some component out); it shows only where the fragment program reads it.

A census of the archive's 50,288 vertex and fragment pairs finds 66 whose fragment program reads an attribute the vertex
program does not have at all; none has been seen drawn wrong, and they are left as they are.

### A match in memory (23/12/2026)

Update 327680, where `tools/run/autoplay.py` reads it (`basic` loads at 0x7000e00000):

- The ball's position (three floats, metres: y up, the net at z = 0, the baselines near z = 12, player 1 at z > 0) heads
  a block of constants, likely of an effect drawn around it. Rows 3 and 4 of the block, (r, any, 50, 0) and
  (0, r, 1.5, 0), tell it from everything else: three copies in memory, all the ball. An object of the class with its
  vtable at `basic+0x1708a80` has the ball at +0x70 on the stadium's court, but stays at 0 on the jungle's.
- The game computes a shot's whole flight ahead: an array of positions a frame apart, 16 bytes each.
- The score is four bytes in `basic`'s data at `basic+0x3e4a832`: games of player 1 and of player 2, then points of each
  (0 to 3 for 0, 15, 30, 40; a plain count where a match goes to a number of points). The match reads them back: written
  to 3 and 0, the board shows 40-0 and the next point is the game.
- A character has no fixed address known yet. Its skeleton's matrices repeat the root's for each bone at rest, 20 to 30
  times, which no scenery in the court does: that is how the tool finds both.
- The towers' ring challenge counts its points in a 32-bit word on the heap. The board's copy follows 0x3c bytes after
  it, with the target (400) in the next word: write the copy and the game puts the count back; write the count and the
  challenge takes it. Passing the target starts extra time.
- The challenges with balls left (the Piranha Plants', the returns) keep them in a 32-bit word on the heap, 3 at the
  start, which the game reads back: kept at 3 the challenge does not end. In the Piranha Plants' the points are the word
  0x34 bytes before it and the target the one 0x20 after.
- Historia's obstacle course counts its points in a 32-bit word on the heap too, with the target 0x10 bytes before it.
  The game reads it back. It stays at one address over a retry, and the disc throw's block has another shape.
