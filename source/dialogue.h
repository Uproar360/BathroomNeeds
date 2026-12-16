/* Text-only reaction captions (14 cues x 2 actors x 3 variations; zero AI voice audio). */
#define CAPTION_TAKES 3
static const char *const scripts[LINE_COUNT][PLAYERS*CAPTION_TAKES]={
    /* B50 */
    {"Could use a restroom sometime soon.", "Bladder's starting to make itself known.", "Might want to keep an eye out for a gas station.",
     "Mental note: find a bathroom before too long.", "Starting to feel that drink catching up.", "Should probably look for a restroom soon."},
    /* G50 */
    {"Stomach's starting to rumble a bit.", "Gonna need a proper bathroom before long.", "Feeling some pressure building up.",
     "Stomach's starting to turn a little.", "Should probably plan a quick pit stop soon.", "Definitely gonna need a real restroom soon."},
    /* B80 */
    {"Seriously gotta pee right now... where's a bathroom?", "Cutting this way too close — bladder's throbbing.", "Can't keep running around like this. Need a toilet.",
     "Okay, seriously, I really gotta go!", "There has to be a restroom somewhere nearby...", "Bladder's killing me — need to find a toilet fast!"},
    /* G80 */
    {"Stomach's cramping up bad — need a stall now.", "Holding it together... where's the nearest restroom?", "Really bad time for cramps. Find a bathroom fast!",
     "Ugh, my stomach is killing me! Need a bathroom now!", "Cramping hard — gotta find a toilet before this gets ugly.", "Can't keep holding this forever... need a restroom!"},
    /* B100 */
    {"Can't hold this much longer — focus!", "Right on the edge! Hold it together!", "Not right here, not right now — HOLD IT!",
     "About to lose control — hurry up!", "Literally can't hold it — stay focused!", "Please, just a little longer — find a toilet!"},
    /* G100 */
    {"Not gonna make it unless I focus — HOLD IT!", "Cramps hitting hard — don't lose it right here!", "At the breaking point — find a restroom NOW!",
     "Can't hold it anymore — stay focused!", "Oh no, oh no — HOLD IT together!", "About to lose it right here — move!"},
    /* GOT_LEAK */
    {"Damn it... just leaked a little. Need a bathroom now.", "Way too close — pants are already damp.", "Slipped a bit... gotta get to a washroom.",
     "Shoot, just leaked! Bathroom, right now!", "Definitely felt that... need a restroom before it gets worse.", "Just a little leak... keep moving!"},
    /* GOT_WET */
    {"Too late... completely soaked through.", "Lost it — need a sink or shower, fast.", "Pants are totally soaked. Gotta wash up.",
     "Couldn't hold it... completely soaked.", "Total disaster — need a sink or shower now.", "Soaked right through... gotta get out of sight."},
    /* GOT_DRENCH */
    {"Floodgates gave out — drenched straight down!", "It just wouldn't stop... these pants are ruined.", "Flooded right through — need a shower immediately.",
     "Completely drenched! Need a shower right now!", "Straight down to the shoes... gotta disappear.", "Soaked waist to toe — find a washroom!"},
    /* GOT_SOILED */
    {"Ugh... couldn't hold it. Need a shower bad.", "Heavy, warm, and zero way to hide this.", "Definitely walking funny until I find a sink.",
     "Oh no... actually didn't make it. Need a shower now!", "This feels awful... gotta find a bathroom fast.", "Completely messed up — need to wash up ASAP."},
    /* GOT_OVERLOAD */
    {"Again?! Pants are completely overloaded!", "Way too much — can barely even walk!", "Rock bottom. Get to a shower right now!",
     "Not again! Completely overloaded!", "So heavy — can barely move! Need a bathroom now!", "Absolute worst-case scenario — find a shower!"},
    /* GOT_BOTH */
    {"Both at once... need a whole new outfit.", "Soaked and messy — total disaster.", "Everything gave out at once. Find a shower fast!",
     "Both at the same time?! Absolute nightmare!", "Soaked and messy — need clean clothes right now!", "Total meltdown — get to a shower!"},
    /* RELIEF */
    {"Ahhh... much better.", "Phew. Really needed that.", "Cut that close — feels great to finally go.",
     "Ahhh... so much better!", "Phew! Crisis officially averted.", "Feels a million times better. Ready to roll."},
    /* CLEANED */
    {"Finally clean. Good as new.", "Fresh start. Never speaking of that again.", "Squeaky clean and back in business.",
     "Fresh and clean again!", "Feels a million times better.", "Squeaky clean — back on track."},
};
