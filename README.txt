========================================================================
  BATHROOM NEEDS 0.6.0  —  Omogatari-Inspired 3D Pants Deformation
  For GTA VI (Xbox Series build 1.0.2.1) on LARP 1.3.0 / ViceHook / Kerosene
========================================================================

Hey there — welcome to Bathroom Needs 0.6.0!

Thanks for all the live testing feedback in LARP 1.3.0 — every single piece
went straight into this build:
* Whole-model wetness glitch? GONE. All native PED::*WETNESS* calls have been
  permanently ripped out and replaced with pants-only per-garment material
  darkening (0x4D36F0) so your shirt, hair, face, and skin stay 100% dry.
* Wanted Omogatari-style weighted pouch shaping & one dedicated pants model?
  You've got both! The waistband stays anchored up top while a heavy,
  low-slung weighted pouch drops below the glutes with radiating tension folds
  (all the way through 3 progressive stages), plus one-click Showcase Light
  Gray Sweatpants AND a built-in Blender .obj export + live morph loader!
* Needed an instant clean button for debugging? Tap Alt + Backspace (or hit
  "Instant clean & reset" at the very top of the Kerosene menu) anytime.
* Those old 8-bit chiptune foley noises? Replaced from scratch with realistic
  44.1 kHz organic cloth-muffled pink-noise & water-droplet foley (zero
  sine/buzzer oscillators!).

Still zero ReShade, zero 2D screen overlays, and zero inflating body fat.


What's New in 0.6.0
-------------------

1. Omogatari-Inspired Low-Slung Pouch & Multi-Stage Pants Sculpting
   Through the companion Kerosene build (Shape\Kerosene.asi, 0.12.1-alpha+bn6),
   your character's underlying body stays 100% untouched while the pants
   themselves do all the work:
   * Anchored waistband, heavy low-slung pouch: direct 0x4042 pants vertex
     sculpting walks CPed +0x28 -> +0x150 -> +0x30 across every LOD. The waist
     above the hip line stays pinned cleanly so the pants don't look like
     enlarged anatomy; below the glutes, fabric drops into a rounded, weighted
     pouch with radiating hip-to-pouch tension folds and wet-fabric thigh cling.
   * 3 Progressive Stages: Heavy Load / Full Blowout / Loose Mess (Stage 1),
     Double Mess (Stage 2, +30%), and Overloaded (Stage 3, +58% low-slung
     pouch & sag!).
   * Localized gm_l01_* garment bones + weighted walking sway: hooks inside
     Kerosene's verified 1.0.2.1 pose callback (0x04DA5740 / 0x04DA4DB0) and
     drives only the 10 lower-rear/crotch garment bones with a damped spring
     that sways and settles while you walk and jog.

2. Dedicated Showcase Pants Model + Custom Blender .obj Morph Pipeline
   Want one reliable pair of pants where every fold, pouch curve, and wet
   darkening shift pops cleanly?
   * One-Click Showcase Sweatpants: open Kerosene -> Addons -> Bathroom Needs
     and pick "Equip Showcase Sweatpants". It instantly equips the verified
     1.0.2.1 Light Gray Heather Melange sweatpants via Kerosene's wardrobe:
       - Jason: Classic Joggers (Light Gray Heather Melange, 0xBD4DF054)
       - Lucia: Terry Sweatpants (Light Gray Heather Melange, 0xF5DB24BE)
   * Custom Blender Sculpted Pants (Zero RPF9 Patching Needed!):
     Because OpenRAGE can't stream loose .zdr files into LARP 1.3.0 yet,
     0.6.0 gives you a direct live Blender morph workflow right on the 0x4042
     pants buffer:
       1. Wear your Showcase Sweatpants (or any pants) and click
          "Export worn pants mesh (.obj)" in Kerosene.
       2. Open mods\BathroomNeeds\pants_export_<pieceID>.obj in Blender.
       3. Sculpt the pouch/sag/folds WITHOUT adding, deleting, or reordering
          vertices (keep vertex count identical!).
       4. Export as .obj (Keep Vertex Order, no triangulate) to:
            mods\BathroomNeeds\pants_morph_<pieceID>.obj
          (or per-type: pants_morph_heavy_<id>.obj, pants_morph_bulky_<id>.obj,
           pants_morph_loose_<id>.obj, pants_morph_wet_<id>.obj).
       5. Click "Reload custom Blender morph (.obj)" in Kerosene — your custom
          Blender sculpt blends live on your pants with walking sway!

3. Zero Whole-Model Wetness — Universal Pants-Only Darkening (No ReShade)
   * Every PED::*WETNESS* native (which soaked hair, face, and shirts in LARP
     1.3.0) has been permanently removed from BathroomNeeds.asi.
   * Instead, Shape\Kerosene.asi uses GTA VI 1.0.2.1's verified per-garment
     tiletint rebuild (0x4D36F0) strictly on lower-body slots (pants, shorts,
     skirts, dresses, undies, swimsuits — leaving shirts, hair, face, and skin
     100% dry).
   * Now supports ALL THREE Modmee routes (layered, forced, AND Route 2 bare /
     borrowed presets for stock preset==0 pants — 2,061 of 3,066 GTA VI items!)
     with boosted 3D wet crotch droop & inner-thigh suction cling, and puts the
     exact original preset & wrinkle state back on clean/unload.

4. Instant Clean & Reset (Alt + Backspace) & Menu Stability Fixes
   Testing different looks or want a quick reset?
   * Tap Alt + Backspace anytime (or pick "Instant clean & reset" at the very
     top of Kerosene -> Addons -> Bathroom Needs) to wipe stains, screen splats,
     debuffs, previews, and garment sculpting in one frame.
   * Menu-stability fixes in 0.6.0:
     - Full-screen splats automatically pause while Kerosene's menu is open so
       nothing ever blocks or competes with the menu overlay.
     - Alt + Home (timed preview) no longer accidentally toggles Kerosene's
       LARP Spooner Mode (VK_HOME).
     - Shape\Kerosene.asi wraps garment runtime ticks in a two-layer C++/SEH
       firewall so a garment memory glitch can never kill Kerosene's menu fiber.

5. Yellow & Brown Health/Stamina-Style Bars + One Big Drunk-Style Screen Splat
   * Docked right where your Health & Stamina bars sit in the bottom-left corner
     (Yellow for Bladder, Brown for Bowels), with 3 dock presets in Kerosene
     ("Below Health & Stamina", "Beside Health & Stamina", or "Above Minimap").
   * Bar Overfill & Big Drunk/High-Style Screen Splat (pure ViceHook drawImage
     PNGs in mods\BathroomNeeds\fx\ — zero ReShade!):
     When a bar hits 100% or an accident triggers, a glob launches straight out
     of the overflowing bar, smacks onto your screen with a crisp camera jolt
     (CAM::SHAKE_GAMEPLAY_CAM JOLT_SHAKE), and settles into ONE big, smooth,
     semi-translucent swaying drunk/high-style splat + vignette over your screen
     that gently breathes and slides until you clean up (Alt + Backspace or wash).
   * Reversible Movement & Stamina Debuff (AccidentDebuff=1):
     Uses verified 1.0.2.1 PED::SET_PED_MOVE_RATE_OVERRIDE (0x5AF5C62EF7A407F0)
     and PED::_SET_STAMINA_DEPLETION_MULTIPLIER (0x7A276DB410A5C2DD) for a
     gentle -5% to -24% heavy/soggy movement drag while stained. Resets cleanly
     to 1.0x the instant you wash up, hit Alt + Backspace, or toggle it off.

6. Upgraded Animations, 84 Neural TTS Voicelines & 44.1 kHz Organic Foley
   * 84 brand-new expressive Kokoro v1.0 voicelines (14 cues x 3 takes each for
     Jason and Lucia), including dedicated lines for Damp Leak, Total Drench,
     and Double/Overloaded blowouts!
   * Upgraded GTA VI 1.0.2.1 Stand scenarios: real Pee (Male) animation + soft
     pee audio for quick leaks, Mirror Oversink (Female) / Mirror Tall for
     washing up at sinks, faster urgency/accident reactions, and subtle
     uncomfortable idles while walking around stained.
   * All 14 foley clips in mods\BathroomNeeds\voices\ run at 44.1 kHz using
     cloth-muffled pink noise & water droplets (zero 8-bit oscillators!).


Honest Breakdown: What's Verified vs Limitations
------------------------------------------------

VERIFIED (1.0.2.1 offsets/hashes verified & all offline tests pass):
* Core plugin (mods\BathroomNeeds.asi): meters, saves, 53 bathroom fixtures +
  128 custom spots, 378 food/drink items, 84 Kokoro voicelines + 14 realistic
  44.1 kHz foley clips, native ViceHook drawImage big screen splats, Alt+Delete
  pee hotkey, Alt+Backspace instant clean, Alt+7 8-mode preview cycling, and
  zero PED::*WETNESS* native calls anywhere in the binary.
* 0x4042 pants vertex sculpting (GarmentMesh=1) + 2-pass Cheek-Hiding Envelope
  Bridge + MeshWidenBox=1 + Blender .obj export/morph loader: verified 1.0.2.1
  CPed appearance chain and OpenRAGE RDNA2 8-byte quantized lane codec.
* Localized gm_l01_* garment bones & spring (GarmentBones=1, GarmentSpring=1):
  runs inside Kerosene's verified 1.0.2.1 pose hook.
* Pants-only tiletint darkening (PantsTint=1): verified 1.0.2.1 0x4D36F0 call
  and byte-checked sites (0x4D36F0, 0x35B55D5, 0x4D3B83, 0x4D3910, 0x4D3920)
  supporting layered, forced, AND bare/borrow routes on lower-body MetaPed slots.

STRAIGHT TALK ON TECHNICAL LIMITATIONS:
* Pants-only darkening vs localized oval wet patch:
  0x4D36F0 tiletint adjusts the equipped pants' garment material color — so
  while your shirt, skin, hair, and shoes stay 100% dry and untouched, the
  darkening applies across the pants garment as a whole rather than painting
  a localized crotch-only spot (per-pixel wet patches without ReShade would
  require streaming custom edited .ttpf textures, which LARP 1.3.0 / RPF9
  signature checks currently block). Toggle PantsTint OFF anytime in Kerosene
  or BathroomNeeds.ini if you prefer pure 3D cling/pouch sculpting without
  garment-wide darkening.
* OpenRAGE loose .zdr/.ttpf streaming:
  OpenRAGE's or_loader.dll still doesn't stream custom .zdr models or .ttpf
  textures into LARP 1.3.0. Our built-in .obj export + live morph loader works
  around that cleanly by applying your Blender sculpt directly to the live
  0x4042 pants buffer in memory.


How to Install (Takes 60 Seconds)
---------------------------------

1. Close GTA VI completely.
2. Back up your live mods folder (especially Kerosene.asi, BathroomNeeds.ini,
   and BathroomNeeds.v2.state) somewhere OUTSIDE the game's mods folder.
3. If you still have 0.5.0's ReShade files (NeedsClothing.addon64 / .fx),
   delete them. You do NOT need ReShade.
4. Copy everything INSIDE this ZIP's mods/ folder into the folder containing
   ViceHook.dll:
     - mods\BathroomNeeds.asi
     - mods\BathroomNeeds.ini
     - mods\BathroomNeeds\fx\      (splat_yellow.png & splat_brown.png!)
     - mods\BathroomNeeds\voices\  (84 Kokoro voicelines + 14 realistic 44.1 kHz foley clips)
   Leave your existing BathroomNeeds.v2.state in place — it loads right up!
5. Move your stock Kerosene.asi to your backup folder and drop
   Shape\Kerosene.asi (0.12.1-alpha+bn6) into its place. Keep Kerosene's data
   folder intact. Disable Modmee Character Editor or any other clothing/body
   hook while testing so two mods don't fight over the same vertex/tint buffers.
6. Leave Shape/, source/, and tests/ outside your live mods folder.

Want to roll back? Close the game and put your backed-up Kerosene.asi back
(or remove BathroomNeeds.asi). Zero game files or GTA saves are ever touched.


First-Run Test Drive
--------------------

1. Load into story mode on foot as Jason or Lucia.
2. Open Kerosene -> Addons -> Bathroom Needs and click "Equip Showcase Sweatpants"
   (or wear any pants/jeans/shorts you like).
3. Tap Alt + 9. You should see:
     "Bones ready | Mesh ready | Tint on | 115% | Prev: Off"
4. Tap Alt + Delete to trigger a pee accident (or Alt + End for a bowel accident),
   or tap Alt + 7 to step through all 8 live looks:
     [1/8] Heavy Load -> [2/8] Full Blowout -> [3/8] Loose Mess ->
     [4/8] Overloaded (Stage 3!) -> [5/8] Damp Leak -> [6/8] Full Soak ->
     [7/8] Total Drench -> [8/8] Soaked + Full Blowout -> Off
5. Walk, jog, and check out the cheek-hiding low-slung pouch, dry upper body,
   and big swaying screen splat. Use Alt + [ / Alt + ] to dial strength (0% to
   200%), and tap Alt + Backspace anytime for an instant clean & reset!


Handy Controls
--------------

  Alt + Backspace  Instant clean & reset (wipes stains, splats, preview & deform)
  Alt + Delete     Trigger and SAVE a real bladder (pee) accident right away
  Alt + End        Trigger and SAVE a real bowel (mess) accident right away
  Alt + 7          Cycle all 8 live looks (incl. Stage 3 Overloaded & Drench)
  Alt + Home       7-second staged bowel preview (organic foley, ramp, reaction)
  Alt + 8          7-second staged wetting preview (organic foley, cling, pants tint)
  Alt + 9          Show live bone/mesh/tint telemetry, strength, & active preview
  Alt + [ or ]     Tone down / boost garment deform by 10% (0% to 200%)
  Alt + 0          Toggle Roleplay Mode (hides HUD, notices, and captions)
  Page Down        Use nearby toilet/urinal, or wash up at a sink/shower
  Alt + Page Down  Quick 2-second bladder stop at a toilet (with pee audio/anim)
  Page Up          Save a missed bathroom spot (tap twice in 3s to forget it)
  Alt + Page Up    Switch between always-on and auto-tuck HUD

Everything is also right inside Kerosene under Addons > Bathroom Needs.
