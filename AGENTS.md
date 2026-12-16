# AGENTS.md — Bathroom Needs (GTA VI 1.0.2.1 / LARP 1.3.0)

Shared engineering handbook for **Antigravity (Gemini)**, **ChatGPT / Codex**, and human contributors working together on **Bathroom Needs**. Read this before editing any code.

---

## 1. Target Environment & Architecture

- **Game:** GTA VI Xbox Series build `1.0.2.1` (`game_scarlett_master.exe` PE timestamp `1794606036`)
- **Runtime:** Windows PC via **LARP 1.3.0**, **ViceHook**, and **normal stock `Kerosene.asi`** (optional `Shape/Kerosene.asi` `0.12.1-alpha+bn6` also supported)
- **Primary Windows x64 `.asi` plugin:**
  1. **`mods/BathroomNeeds.asi`** (C11 `source/*.c` + C++17 `source/garment_standalone.cpp`):
     - Long-session bladder/bowel simulation (`120m` / `300m` defaults), save state (`BathroomNeeds.v2.state`), 53 bathroom fixtures + 128 custom spots, 378 food/drink items, bottom-left yellow/brown bars, 50%/80%/100% desperation tiers + active 100% `[H]` Hold-It timing minigame, native ViceHook `drawImage` big drunk-style screen splats (`mods/BathroomNeeds/fx/`), 14 realistic 44.1 kHz organic foley WAVs (`mods/BathroomNeeds/voices/`, zero AI voice lines), GTA VI Stand scenario animations, reversible movement/stamina debuff, and 34-row stock Kerosene ABI v1 addon menu.
     - **Built-in standalone garment engine (`source/garment_standalone.cpp`):** works natively alongside **normal stock `Kerosene.asi`** (yields automatically if optional `Shape/Kerosene.asi` IPC is live):
       - **2-pass Cheek-Hiding Envelope Bridge + low-slung pouch sculpting** directly on the worn pants `0x4042` quantized vertex buffer across all LODs (with Blender `.obj` export & live morph blending).
       - **Localized 10-bone `gm_l01_*` garment pose + damped walking spring** on `0x04DA5740` / `0x04DA4DB0` (cleanly skips if stock Kerosene's `KEROSENE_POSE_HOOK` is already active).
       - **Pants-only per-garment material darkening** via verified `0x4D36F0` `tiletint` (Routes 0/1/2) + native MetaPed Showcase Sweatpants equip.
  2. **Optional `Shape/Kerosene.asi`** (C++17, clean `ACDevkit/Kerosene` @ `ed2c0613067c97b11d9ae04e0d80580c20121819` + `Shape/shape.patch` + `Shape/garment_deform.h` + `Shape/garment_runtime.h` + `source/visual_link.h`): optional companion if using Kerosene's Body Shape pose sliders alongside Bathroom Needs garment bones simultaneously.

---

## 2. Hard Rules (NEVER Violate)

1. **NO ReShade.** ReShade crashes LARP 1.3.0 on startup. All visuals must use native ViceHook (`drawRect`, `drawText`, `createTexture`, `drawImage`) or in-memory game garment buffers.
2. **NO global `PED::*WETNESS*` natives.** Never call `0x150500A642E44E63`, `0x8F175D3406300A44`, `0xF84ACFE64AB7A1B6`, `0x255BC181638DF889`, or `0x44CB6447D2571AA0` — confirmed in 1.0.2.1 to soak the entire character head-to-toe. Both `tests/test_host.c` and `scripts/build.sh` fail if any of these hashes appear.
3. **NO inflating underlying anatomy or body fat.** Never touch `butt_size`, `butt_fat`, `bm_l_butt`, `bm_r_butt`, or push `gm_l01_c_pelvis_lb/rb` outward/backward. Keep the 2-pass Cheek-Hiding Envelope Bridge (flattens buttcrack & under-butt crease without inflating upper cheeks or clipping skin).
4. **NO invented native hashes, PTFX names, or memory offsets.** Every native hash, scenario hash, MetaPed place hash, and RVA must be verified against 1.0.2.1 (`Kerosene`, `Modmee`, or `ViceHook`).
5. **Protect Kerosene's `uiMain` menu fiber.**
   - Every garment runtime call invoked from `bodyshape::tick` (`bnPollIpc`, `bnBonesSync`, `bnMeshTickSafe`) must remain behind the two-layer C++ `try/catch(...)` + SEH `__try/__except` firewall in `Shape/garment_runtime.h`.
   - Always pause full-screen splat drawing when `menu_open` is true (`source/hud.c` + `source/plugin.c`).
   - Keep the `!(ui::keyMods(spKey) & ui::kModAlt)` guard in `Shape/shape.patch` (`spooner.cpp`) so `Alt + Home` never hijacks LARP's Spooner Mode (`VK_HOME`).
6. **Preserve backward compatibility & reversibility.**
   - Keep `BathroomNeeds.v2.state` binary compatibility.
   - Every mutation (mesh vertices, `0x4042` box header, `gm_l01_*` bones, `0x4D36F0` / `0x4D3920` / `0x4D3910` / wrinkle tint, movement rate, stamina multiplier) must restore cleanly on `Alt + Backspace` (Instant Clean), wash-up, character switch, or unload.

---

## 3. Verified 1.0.2.1 Hashes & Sites Used

- **Gameplay / Debuff / Camera:**
  - `PED::SET_PED_MOVE_RATE_OVERRIDE` = `0x5AF5C62EF7A407F0`
  - `PED::_SET_STAMINA_DEPLETION_MULTIPLIER` = `0x7A276DB410A5C2DD`
  - `CAM::SHAKE_GAMEPLAY_CAM` = `0xAFADFAD6264CE4B9` (only `JOLT_SHAKE` = `0x08C64645` works in 1.0.2.1)
  - `PERSCHAR::_SET_PERSCHAR_DIRT_ZONE_LEVEL` = `0x5599F0AA2537F0C7` (`lowerzone` = `0x186C51D3`, experimental/off by default)
- **Verified Stand Scenarios (`source/reactions.c`):**
  - `Pee (Male)` `0xA1FE7ED0`, `Mirror Oversink (Female)` `0x1F808E07`, `Mirror Tall` `0x9A394245`, `Wait #1` `0x27800188`, `Wait #2` `0xC6315488`, `Stressed` `0x151CCB19`, `Tweak (Male)` `0x5FD414D0`, `Ill` `0xCEAEE720`, `Exhausted` `0xCFC20DF1`.
- **Verified Showcase Sweatpants (`Shape/garment_runtime.h`):**
  - Jason: `0xBD4DF054` (Classic Joggers, Light Gray Heather Melange)
  - Lucia: `0xF5DB24BE` (Terry Sweatpants, Light Gray Heather Melange)
- **Verified `0x4D36F0` Pants-Only Tiletint Sites (`Shape/garment_runtime.h`, all byte-checked at runtime):**
  - Request `0x4D36F0`, Setup `0x35B55D5`, Populate `0x4D3B83`, Commit `0x4D3910`, Bare Loop Store `0x4D3920`, Shader Var `0x99177AD3`.

---

## 4. Build, Test & Release Commands

### Run all 3 offline test suites (required before every commit!)
```bash
./scripts/build.sh test
```
Or manually:
```bash
gcc -std=c11 -O2 -Wall -Wextra -Werror tests/test_needs.c source/needs.c source/state.c -lm -o /tmp/test_needs && /tmp/test_needs
gcc -std=c11 -O2 -Wall -Wextra -Werror tests/test_host.c source/plugin.c source/needs.c source/state.c source/hud.c source/tracking.c source/clothing.c source/reactions.c -lm -o /tmp/test_host && /tmp/test_host
g++ -std=c++20 -O2 -Wall -Wextra -Werror -Isource tests/test_shape.cpp -o /tmp/test_shape && /tmp/test_shape
```

### Cross-compile Windows x64 `.asi` binaries & release ZIP (requires Zig 0.14.1)
```bash
# Build BathroomNeeds.asi + run tests + verify zero banned wetness hashes:
ZIG=/path/to/zig ./scripts/build.sh plugin

# Build BOTH BathroomNeeds.asi + Shape/Kerosene.asi + BathroomNeeds-LARP-0.6.0.zip:
ZIG=/path/to/zig KEROSENE_SRC=/path/to/Kerosene ./scripts/build.sh all
```

### Asset Generators (Python)
- `python3 source/foley.py` — regenerates the 14 realistic 44.1 kHz organic foley WAVs in `mods/BathroomNeeds/voices/`
- `python3 source/splats.py` — regenerates `mods/BathroomNeeds/fx/splat_yellow.png` and `splat_brown.png`
- `python3 source/voices.py` — regenerates the 84 Kokoro v1.0 neural TTS voicelines (`mods/BathroomNeeds/voices/{a,b}/*.wav`)

---

## 5. Collaboration Workflow (Vibe Coding!)

- Every push to `main` or PR triggers **`.github/workflows/build.yml`**, which automatically:
  1. Runs all 3 offline test suites (`-Wall -Wextra -Werror`)
  2. Cross-compiles **`mods/BathroomNeeds.asi`** AND **`Shape/Kerosene.asi`** using Zig 0.14.1
  3. Verifies PE32+ x64 headers, exports/imports, and zero `PED::*WETNESS*` hashes
  4. Uploads a fresh, ready-to-install **`BathroomNeeds-LARP-0.6.0.zip`** in the GitHub Actions run artifacts!
- Keep PRs/commits focused, always run `./scripts/build.sh test` before pushing, and never commit compiled `.asi` / `.zip` / `.state` files into git history.
