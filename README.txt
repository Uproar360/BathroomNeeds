========================================================================
  BATHROOM NEEDS 0.8.1  —  Diaper .OBJ, Physical Foley & Going Animations
  For GTA VI (Xbox Series build 1.0.2.1) on LARP 1.3.0 / ViceHook / Kerosene
========================================================================

Welcome to Bathroom Needs 0.8.1!
(Hotfix over 0.8.0: eliminates IPC collision with older Kerosene builds via
Local\BathroomVisual08, uses exact MetaPed place category targeting so outer
pants/shorts always bulge and basebottoms skin is excluded, and fixes early
standalone init + short-shorts/high-waisted AABB classification.)

What's New in 0.8.x
-------------------

1. Fixed Showcase Sweatpants + New 1-Click "White Diaper Base" Outfit
   * Fixed the standalone MetaPed equip pipeline so "Equip Showcase Sweatpants"
     (Jason Classic Joggers 0xBD4DF054 / Lucia Terry Sweatpants 0xF5DB24BE) now
     properly removes conflicting bottoms (0x027AB720), streams the asset, and
     equips reliably with normal stock Kerosene!
   * Added 1-click "Equip White Diaper Base" right in Kerosene -> Addons ->
     Bathroom Needs: equips smooth full-coverage white shorts (Lucia White
     Cycle Shorts 0xB0E525BA / Jason White Swim Shorts 0xA5EAA271) — ideal
     for Diaper Shell Mode or wrapping a custom diaper.obj!

2. Import ANY Custom Diaper .OBJ Model + Built-In Diaper Shell Mode
   * Universal Arbitrary-Topology .OBJ Shrinkwrap: drop ANY 3D diaper model
     (any vertex count, triangles or quads!) into:
       mods\BathroomNeeds\diaper.obj        (clean/base diaper shell)
       mods\BathroomNeeds\diaper_messy.obj  (optional loaded/messy shell)
     and toggle "Toggle Diaper Shell / diaper.obj mode" (or set DiaperMode=1
     in BathroomNeeds.ini) or click "Reload custom .OBJ morph / diaper.obj".
     The engine auto-aligns your .obj to the character's pelvis/crotch and
     wraps the live GTA VI 0x4042 garment vertices onto it while keeping 100%
     valid GTA VI skeleton skinning and zero GPU crashes!
   * Built-In Diaper Shell Mode (works out of the box without any .obj):
     sculpts a thick, seamless padded diaper silhouette (puffed front panel,
     erased buttcrack, thick between-the-legs pad) even while clean, and
     swells/sags heavier when wet or messy!
   * Strengthened the 2-pass Cheek-Hiding Envelope Bridge and warmer earthy-
     brown pants-only darkening so white/light bottoms show visible stains.

3. 24 Physically-Modeled 44.1 kHz Foley Sounds Across All Gameplay
   * Replaced faint muffled noise with clear, audible physical acoustics
     (zero AI voice lines, zero 8-bit buzzers):
     - Bowel accidents (accident_heavy/bulky/loose): nonlinear low-frequency
       pressure-flutter bursts, wet squelch formant sweeps & fabric stretch.
     - Wetting accidents (wet_leak/full/drench): pressurized stream, cloth
       saturation, and lively puddle splash/drip transients.
     - Stomach gurgles (grumble1..2.wav): plays at 50%/80%/100% desperation &
       Hold-It cramps!
     - Restroom audio: porcelain bowl pee (toilet_pee1..2.wav), two-stage
       toilet flush on completion (flush1..2.wav), and sink faucet (wash1..2.wav).
     - Walking feedback: subtle wet/loaded squelch (squish1..2.wav) while
       walking stained.
   * Fixed audio blocking so accident & toilet sounds force-play immediately
     without being silently muted by ambient NPC chatter.

4. Realistic "Actually Going" Animations & Procedural Squat/Strain Posture
   * Uses verified GTA VI 1.0.2.1 Group 12 Squat scenarios (0x14EF9BBA /
     0x42ABB12B) for bowel & female wetting accidents, Pee (Male) (0xA1FE7ED0)
     for Jason wetting, and seated/hunched scenarios (0x48C38544 / 0xCF24DD08)
     for toilet visits!
   * Built-in real-time procedural Going/Strain Pose (on 0x04DA5740 with
     foot-planted 2-bone leg IK): bends both knees with feet planted, hunches
     the torso forward, and pulses rhythmically with pushing contractions even
     if a scenario is interrupted — plus brief involuntary halt during the
     peak 3-second release!

5. Everything From 0.7.0 Included
   * Works natively with NORMAL stock Kerosene.asi (36-row ABI v1 menu).
   * Long-session meters (Bladder 120m / Bowels 300m) + 50%/80%/100%
     desperation tiers + active 100% "HOLD IT! [H]" timing minigame.
   * Zero ReShade, zero PED::*WETNESS*, zero body-fat inflation, 100% reversible.


How to Install (30 Seconds — Works With Normal Stock Kerosene!)
---------------------------------------------------------------

1. Close GTA VI completely.
2. Keep your normal stock Kerosene.asi right where it is!
3. Copy everything INSIDE this ZIP's mods/ folder into your game's mods folder
   (the folder containing ViceHook.dll):
     - mods\BathroomNeeds.asi
     - mods\BathroomNeeds.ini
     - mods\BathroomNeeds\fx\      (splat_yellow.png & splat_brown.png)
     - mods\BathroomNeeds\voices\  (24 realistic 44.1 kHz physical foley WAVs)
   (Optional: drop your own diaper.obj / diaper_messy.obj in mods\BathroomNeeds\!)
   Your existing BathroomNeeds.v2.state stays 100% compatible.
4. Leave Shape/, source/, tests/, and scripts/ outside your live mods folder.
   (Only swap in Shape\Kerosene.asi if you specifically use Kerosene's Body
   Shape pose sliders at the same time as Bathroom Needs garment bones.)


Handy Controls
--------------

  H                "HOLD IT!" minigame tap at 100% desperation (HoldKey=72)
  Alt + Backspace  Instant clean & reset (wipes stains, splats, preview & deform)
  Alt + Delete     Trigger and SAVE a real bladder (pee) accident right away
  Alt + End        Trigger and SAVE a real bowel (mess) accident right away
  Alt + 6          7-second staged bowel preview (no Home/Spooner conflict!)
  Alt + 7          Cycle all 8 live looks (incl. Stage 3 Overloaded & Drench)
  Alt + 8          7-second staged wetting preview (organic foley, cling, tint)
  Alt + 9          Show live bone/mesh/tint telemetry, strength, & active preview
  Alt + [ or ]     Tone down / boost garment deform by 10% (0% to 200%)
  Alt + 0          Toggle Roleplay Mode (hides HUD, notices, and captions)
  Page Down        Use nearby toilet/urinal, or wash up at a sink/shower
  Alt + Page Down  Quick 2-second bladder stop at a toilet (with pee audio/anim)
  Page Up          Save a missed bathroom spot (tap twice in 3s to forget it)
  Alt + Page Up    Switch between always-on and auto-tuck HUD

Everything is also right inside stock Kerosene under Addons > Bathroom Needs.
