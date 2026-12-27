# runtime/ui/glyphs

The game's button icons redrawn for the controller or keyboard in use, and the menu's own.

| File | What it is |
|---|---|
| `glyphs.c`, `glyphs.h` | The icons the game has as textures (`layout/sys_padicon.narc` and others), known by the hash of their texels and redrawn on upload with Xbox, PlayStation or keyboard and mouse buttons, following the bindings; uploaded again when those change. `MTF_BUTTON_ICONS` (auto: the last device). `--probe-glyphs` checks them, and saves every icon for every device in the folder `MTF_GLYPH_DUMP` names |
| `glyph_text.c` | The icons inside the game's texts: a code point of their own per device, drawn over what nn::fontll makes (patch set `button_codes`) |
| `icon_table.h` | The known textures: hash, size, format, meaning, style. Written by `tools/analysis/button_icons.py` |
| `glyph_draw.c`, `glyph_draw.h` | Drawing those icons: shapes by signed distance and text with stb_truetype (from SavageWindRecomp, MIT), as coverage that `glyphs.c` paints in the game's styles |
| `pad_icons.cpp`, `pad_icons.h` | The same icons with ImGui primitives for the "Controller" column of Controls (F1 menu and start screen) |
