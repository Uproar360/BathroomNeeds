"""Generate expressive neural TTS voice lines for Jason (a) and Lucia (b) using Kokoro ONNX v1.0.
Produces 84 pre-rendered 24 kHz 16-bit PCM WAV clips (14 cues x 2 actors x 3 takes) and writes source/dialogue.h.
The game plays the pre-rendered WAV clips natively with zero Python or network dependency.
"""
from pathlib import Path
import json
import sys
import wave
import numpy as np
import onnxruntime as ort
from kokoro_onnx import Kokoro

# Format per row: (clip_prefix, base_speed, [3 Jason takes, 3 Lucia takes])
# 14 cues matching enum Cue in source/needs.h:
#   B70, G70, B90, G90, B100, G100, GOT_LEAK, GOT_WET, GOT_DRENCH,
#   GOT_SOILED, GOT_OVERLOAD, GOT_BOTH, RELIEF, CLEANED
script = [
    ('bladder70', 1.00, [
        "Man, I gotta find a restroom before too long.",
        "Should probably pull over at the next gas station.",
        "Bladder's starting to remind me I drank way too much.",
        "Okay, mental note. I need to find a bathroom soon.",
        "Ugh, shouldn't have chugged that whole drink.",
        "Hey, let's keep an eye out for a restroom around here.",
    ]),
    ('bowels70', 0.97, [
        "Whoa... okay, my stomach is definitely rumbling.",
        "Man, whatever I ate is already talking back to me.",
        "Gotta find a proper bathroom pretty soon here.",
        "Ugh... my stomach is starting to turn.",
        "Okay, that food did not love me. Need a bathroom soon.",
        "Mmph... definitely gonna need a real restroom pretty quick.",
    ]),
    ('bladder90', 1.07, [
        "Damn, okay, I really gotta piss right now.",
        "Come on, come on! Where's a bathroom around here?",
        "Seriously, I am cutting this way too close.",
        "Okay, seriously, I really gotta pee!",
        "Come on, there has to be a restroom somewhere nearby!",
        "Ugh, I can't keep walking around like this. I need a toilet!",
    ]),
    ('bowels90', 1.05, [
        "Oh man, that went straight through me. Need a toilet, now.",
        "Shit, my stomach's cramping up bad. Come on!",
        "No, no, hold together... where is the nearest stall?",
        "Oh, God, my stomach is killing me! Need a bathroom, now!",
        "Okay, bad idea, really bad idea. I need a toilet!",
        "Ugh, cramping so bad... please tell me there's a restroom close!",
    ]),
    ('bladder100', 1.13, [
        "Oh, hell! I can't hold this much longer!",
        "Come on, come on, I'm literally about to piss myself!",
        "No, no, no! Hold it, hold it, hold it!",
        "Oh God, I'm about to pee my pants! Hurry!",
        "I can't hold it! I literally can't hold it!",
        "Please, please, please! Not right here, not right now!",
    ]),
    ('bowels100', 1.13, [
        "Oh, shit! I'm not gonna make it!",
        "No, no, no! Come on, don't happen right here!",
        "Aw man, I'm gonna shit myself! Move!",
        "Oh no! No, no, no, I can't hold it anymore!",
        "Shit, I'm not gonna make it! Find a bathroom!",
        "Oh God, oh God, I'm about to lose it right here!",
    ]),
    ('wet_leak', 1.01, [
        "Ah, damn it! Just leaked a little. Gotta get to a bathroom.",
        "Whoa, okay, that was way too close. Pants are damp.",
        "Ugh, slipped a bit... hope nobody noticed that.",
        "Ah! Shoot, I just leaked! Okay, bathroom, right now!",
        "Oh, great. Definitely felt that. Need a restroom before it gets worse.",
        "Ugh, damn it, just a little leak... keep moving, keep moving.",
    ]),
    ('wet', 0.94, [
        "Aw man... I just pissed myself. Well, there go these pants.",
        "Damn it... totally soaked through. Feel it all down my legs.",
        "Oh, brutal... completely lost it. Need a sink, fast.",
        "Oh, no... I just peed myself! Great, totally soaked.",
        "Oh my God, my pants! Everything's soaked!",
        "Ugh, are you kidding me? I couldn't hold it. This is mortifying.",
    ]),
    ('wet_drench', 0.96, [
        "Aw, hell! Completely drenched, straight down to my shoes!",
        "Jesus, it just wouldn't stop. These pants are totally ruined!",
        "Oh man, flooded right through... I gotta get out of sight!",
        "Oh my God, it went everywhere! I'm completely drenched!",
        "No, no, no... straight down to my ankles! I need to disappear!",
        "Are you serious right now? Completely soaked waist to toe!",
    ]),
    ('soiled', 0.93, [
        "Aw, shit... I just crapped my pants. Unbelievable.",
        "Oh man... heavy, warm, and zero way to hide this. I need a shower.",
        "Well, that happened. Definitely walking funny till I find a sink.",
        "Oh my God... I just shit myself. Please tell me nobody saw that.",
        "No way... I actually didn't make it. I need a shower right now!",
        "Ugh, this feels awful... how am I supposed to walk around like this?",
    ]),
    ('overload', 0.95, [
        "Aw, come on, again?! My pants are completely overloaded!",
        "Oh, hell no... that was way too much. I can barely even walk!",
        "Man, this is rock bottom. Seriously, get me to a shower!",
        "No, no, no, not again! I am completely overloaded!",
        "Oh my God, it's so heavy! Please get me to a bathroom right now!",
        "This is officially the worst day of my life. I can barely move!",
    ]),
    ('both', 0.94, [
        "Oh, hell... both at once? I need a whole new outfit.",
        "Damn... soaked and messy. What a total disaster.",
        "Aw man, everything gave out at the same time. Find a shower, fast.",
        "Oh my God, both?! This is an absolute nightmare!",
        "No way... soaked and messy at the same time! I need clean clothes, now!",
        "I cannot believe this just happened. Somebody get me a shower!",
    ]),
    ('relief', 0.91, [
        "Ahhh... man, that is so much better.",
        "Phew. Okay, yeah, I really needed that.",
        "Whoa, cut that close. Feels awesome to finally go.",
        "Ahhh... oh, thank God. Much better!",
        "Phew! Okay, crisis officially averted.",
        "Oh, that feels so much better. Ready to roll again.",
    ]),
    ('clean', 0.94, [
        "Ahhh, finally clean. Good as new.",
        "Phew, fresh clothes, fresh start. Never speaking of that again.",
        "There we go. Squeaky clean and back in business.",
        "Oh, thank goodness. Fresh and clean again!",
        "Finally! Feels a million times better.",
        "Squeaky clean. Let's pretend that whole thing never happened.",
    ]),
]

def warm_voice_dsp(samples: np.ndarray, sr: int) -> np.ndarray:
    """Gentle broadcast/dialogue polish: remove sub-85 Hz DC/rumble and add soft warmth."""
    # 1st-order high-pass at ~85 Hz
    rc = 1.0 / (2.0 * np.pi * 85.0)
    alpha = rc / (rc + 1.0 / sr)
    hp = np.empty_like(samples)
    y = 0.0
    prev_x = 0.0
    for i in range(len(samples)):
        x = float(samples[i])
        y = alpha * (y + x - prev_x)
        prev_x = x
        hp[i] = y
    # Soft dialogue compressor / tape warmth
    rms = float(np.sqrt(np.mean(hp * hp)) + 1e-9)
    hp = hp * (0.115 / rms)
    hp = np.tanh(hp * 1.18) / np.tanh(1.18)
    peak = float(np.max(np.abs(hp)) + 1e-9)
    if peak > 0.88:
        hp *= 0.88 / peak
    return hp

def main() -> None:
    root = Path(__file__).resolve().parent.parent
    dst = root / 'mods' / 'BathroomNeeds' / 'voices'
    paths = Path(sys.argv[1])

    opt = ort.SessionOptions()
    opt.inter_op_num_threads = 1
    opt.intra_op_num_threads = 4
    session = ort.InferenceSession(str(paths / 'kokoro-v1.0.int8.onnx'), opt, providers=['CPUExecutionProvider'])
    tts = Kokoro.from_session(session, str(paths / 'voices-v1.0.bin'))
    style = tts.get_voice_style

    # Rich, natural, grounded character blends:
    # Jason (a): warm, slightly rugged American male
    # Lucia (b): expressive, lively, warm female
    voices = [
        0.48 * style('am_michael') + 0.30 * style('am_eric') + 0.22 * style('am_fenrir'),
        0.44 * style('af_bella')   + 0.36 * style('af_heart') + 0.20 * style('af_nova'),
    ]

    # Clean old voice clips under a/ and b/ so no stale files linger
    for sub in ('a', 'b'):
        d = dst / sub
        d.mkdir(parents=True, exist_ok=True)
        for old in d.glob('*.wav'):
            old.unlink()

    out = [
        '/* Expressive dialogue (14 cues x 2 actors x 3 takes). Generated by voices.py (Kokoro v1.0). */',
        '#define VOICE_TAKES 3',
        'static const char *const clips[LINE_COUNT]={' + ','.join(json.dumps(row[0]) for row in script) + '};',
        'static const char *const scripts[LINE_COUNT][PLAYERS*VOICE_TAKES]={',
    ]

    for name, base_speed, words in script:
        assert len(words) == 6, f'Expected 6 takes (3 Jason + 3 Lucia) for {name}'
        out.append('    {' + ', '.join(json.dumps(word) for word in words) + '},')
        for n, word in enumerate(words):
            actor = n // 3
            take = n % 3
            d = dst / ('a', 'b')[actor]
            f = d / f'{name}{take + 1}.wav'
            # Subtle per-take cadence variation so consecutive takes feel spontaneous
            spd = base_speed + (take - 1) * 0.025 + (0.015 if actor == 1 else -0.01)
            samples, sr = tts.create(word, voice=voices[actor], speed=spd, lang='en-us')
            assert sr == 24000
            samples = np.asarray(samples, dtype=np.float64)
            nd = np.flatnonzero(np.abs(samples) > 0.006)
            if len(nd) > 0:
                samples = samples[max(0, nd[0] - 840):min(len(samples), nd[-1] + 2400)]
            samples -= samples.mean()
            samples = warm_voice_dsp(samples, sr)
            if len(samples) > 450:
                samples[:140] *= np.linspace(0.0, 1.0, 140)
                samples[-280:] *= np.linspace(1.0, 0.0, 280)
            samples = np.pad(samples, (200, 1600))
            dur = len(samples) / sr
            assert 0.35 < dur < 6.5, f'Unexpected duration {dur:.2f}s for {f.name}'
            with wave.open(str(f), 'wb') as wav:
                wav.setnchannels(1)
                wav.setsampwidth(2)
                wav.setframerate(sr)
                wav.writeframes(np.rint(samples * 32767.0).astype('<i2').tobytes())
            print(f'{sub_label(actor)}/{f.name:18s} {dur:.2f}s  {word}', flush=True)

    out.append('};')
    (root / 'source' / 'dialogue.h').write_text('\n'.join(out) + '\n', encoding='utf-8')
    print(f'Done! Generated {len(script) * 6} expressive voice clips and wrote source/dialogue.h.')

def sub_label(actor: int) -> str:
    return 'a' if actor == 0 else 'b'

if __name__ == '__main__':
    main()
