========================================================================
  BATHROOM NEEDS 0.7.0  —  Standalone Stock-Kerosene Edition
  For GTA VI (Xbox Series build 1.0.2.1) on LARP 1.3.0 / ViceHook / Kerosene
========================================================================

Welcome to Bathroom Needs 0.7.0!

What's New in 0.7.0
-------------------

1. Works Natively With NORMAL Stock Kerosene.asi (No Custom Kerosene Needed!)
   * Built-in standalone 1.0.2.1 garment runtime inside mods\BathroomNeeds.asi!
     Just drop BathroomNeeds.asi + BathroomNeeds.ini + BathroomNeeds\ into your
     mods folder right next to your normal stock Kerosene.asi — NO replacing
     Kerosene.asi required!
   * Full 34-row menu registers automatically under Kerosene -> Addons ->
     Bathroom Needs (standard Kerosene Addon ABI v1).
   * Runs ALL visual features natively:
     - 0x4042 3D pants vertex sculpting (2-pass Cheek-Hiding Envelope Bridge +
       Omogatari-inspired low-slung weighted pouch + wet thigh cling + optional
       Blender .obj export & live morph loader)
     - 0x4D36F0 pants-only per-garment material darkening (Routes 0/1/2 — keeps
       shirt, hair, face, and skin 100% dry; zero PED::*WETNESS*, zero ReShade)
     - Localized 10-bone gm_l01_* garment pose + weighted walking sway
       (automatically yields if stock Kerosene's Body Shape pose hook is active
       so the two mods never fight or crash!)
     - One-click Showcase Sweatpants (Jason 0xBD4DF054 / Lucia 0xF5DB24BE)
   * Timed bowel preview moved from Alt+Home to Alt+6 so stock Kerosene's
     Spooner Mode hotkey (Home) is never triggered accidentally.
   * (Optional Shape\Kerosene.asi is still included if you ever want Kerosene's
     Body Shape pose features AND Bathroom Needs garment bones simultaneously.)

2. All AI Voice Lines Removed
   * Removed all 84 Kokoro AI TTS voice WAVs and voice playback code.
   * Keeps the 14 realistic 44.1 kHz organic foley WAVs (cloth-muffled pink-noise
     & water-droplet foley in mods\BathroomNeeds\voices\), clean text reaction
     captions (ReactionSubtitles=1), and verified GTA VI Stand scenario animations.

3. Long-Session Slower Meter Buildup
   * Bladder now takes 120 active minutes (2 hours) from 0% -> 100% by default
     (configurable 1..1440 minutes in BathroomNeeds.ini).
   * Bowels now take 300 active minutes (5 hours) from 0% -> 100% by default
     (configurable 1..1440 minutes in BathroomNeeds.ini).
   * Food and drink gains are scaled proportionally for realistic multi-hour
     free-roam sessions without spamming restroom trips.

4. Escalating 50% / 80% Desperation Tiers & Active 100% "HOLD IT!" Minigame
   * 50% (Getting full): early urgency cue, HUD wakes up with nearest restroom
     direction, mild stamina drain bump (1.12x), subtle restless idle.
   * 80% (Desperate!): serious urgency — pulsing screen-edge warning, slower
     movement (-7% to -12%) & faster stamina drain (1.35x-1.45x), stressed/ill
     animations, and periodic cramp camera jolts every 11-16 seconds!
   * 100% ("HOLD IT!" Timing Minigame): very distracting crisis! A live 60 FPS
     timing bar pops up at bottom-center while control stability drains and
     cramp jolts shake the camera:
     - Tap H (configurable HoldKey=72) while the moving cursor is inside the
       green HOLD ZONE to recover control and buy precious seconds to reach a
       restroom! Each wave gets slightly faster and tighter so you can't hold
       it forever.
     - Missing outside the green zone drops stability sharply with a camera jolt.
     - Reaching 0% control triggers an accident immediately!
     - Pauses cleanly whenever Kerosene's menu is open or during cutscenes, and
       can be toggled on/off anytime in Kerosene -> Addons -> Bathroom Needs.

5. Stability & Crash-Safety Hardening
   * Full code audit completed across both C11 plugin & C++17 garment runtime:
     fixed stale-pointer tint restoration, bone pose-thread data race, fitPose
     interaction, DllMain unload ordering, atomic hotkey synchronization,
     menu-open hotkey blocking, and paused character Instant Clean targeting.


How to Install (30 Seconds — Works With Normal Stock Kerosene!)
---------------------------------------------------------------

1. Close GTA VI completely.
2. Keep your normal stock Kerosene.asi right where it is!
3. Copy everything INSIDE this ZIP's mods/ folder into your game's mods folder
   (the folder containing ViceHook.dll):
     - mods\BathroomNeeds.asi
     - mods\BathroomNeeds.ini
     - mods\BathroomNeeds\fx\      (splat_yellow.png & splat_brown.png)
     - mods\BathroomNeeds\voices\  (14 realistic 44.1 kHz organic foley WAVs)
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
