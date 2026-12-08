# bento-fx

Twenty-four audio effect plugins for the [1010music bento](https://1010music.com), by Thoughtgrain. **[Download →](https://github.com/thoughtgrain/bento-fx/archive/refs/heads/main.zip)**

The headliner is **Kit Glitch**, a drum glitcher you morph from gentle to intense with one knob. Around it is a full studio set: filters, modulation, delays, reverbs, dynamics, distortion and EQ. Every plugin works both as a **Live FX** on the X/Y pad and as a **track insert**, and every one fits in an insert's 64 KB memory limit. Version 1.1 (alpha) makes them all much lighter on the CPU (the heaviest by 60–77%), so they keep running when the rest of the bento is busy.

🎧 **Listen first:** [`audio/kit-glitch-demo.mp3`](audio/kit-glitch-demo.mp3) (Kit Glitch going from dry to wild) and [`audio/audition.mp3`](audio/audition.mp3) (all 23 other effects, five seconds each; the order is in [`audio/audition-timeline.txt`](audio/audition-timeline.txt)).

---

## Contents

- [Installing](#installing)
- [Live FX vs track insert](#live-fx-vs-track-insert)
- [The effects at a glance](#the-effects-at-a-glance)
- [Effect reference](#effect-reference): every control, with its range and default
- [Memory, CPU and limits](#memory-cpu-and-limits)
- [Performance](#performance)
- [Troubleshooting](#troubleshooting)
- [Building from source](#building-from-source)
- [How I tested them](#how-i-tested-them)
- [What's in this repo](#whats-in-this-repo)
- [Changelog](#changelog)

---

## Installing

You need bento firmware with plugin support (SDK 1.0 / plugin ABI 1.0).

1. [Download this repo as a zip](https://github.com/thoughtgrain/bento-fx/archive/refs/heads/main.zip) (or use the green **Code** button → **Download ZIP**) and unzip it. The plugins are in its [`Plugins/`](Plugins) folder. They're version 1.1, currently an alpha (see [How I tested them](#how-i-tested-them)).
2. Copy the folders inside its `Plugins` folder into the `Plugins` folder at the root of your microSD card. If the card has no `Plugins` folder yet, copy the whole `Plugins` folder there.
   **Merge, don't replace:** your card's `Plugins` folder may already hold other plugins (1010music's own, for example). Copy these folders in next to them.
3. Put the card back in the bento. The plugins show up in the FX browser, listed by category with **Thoughtgrain** as the creator.

You don't have to copy all 24. Each effect is its own folder, so take only the ones you want.

## Live FX vs track insert

**As a Live FX** (X/Y screen → tap **A** or **B** → pick the effect → **Load**):
- The effect runs only while you touch or hold the pad. The pad moves two controls, X and Y (listed for each effect below), and every other control stays at its default. I picked defaults that sound good as a Live FX.
- When you let go (without Hold), X and Y spring back to the middle of their range.
- The delays and reverbs ring out after you let go instead of cutting off. While they ring out, I cap their feedback and shorten long reverbs to 3 s, so the tail always ends.
- Live FX get no note information, so anything that follows notes (Morph Filter's envelope, LFO restart on notes) only works as an insert.

**As a track insert** (Mixer → select the track → **Track FX** → pick the effect → **Load**):
- Every control gets a knob. Settings are saved with the project and with track patches.
- The effect hears the track's notes, so Morph Filter's envelope and the LFOs' **Phase** option can follow your playing.
- One insert per track, on up to eight tracks at once, and each track can use a different effect.

## The effects at a glance

| Effect | Category | X / Y pad | Summary |
|---|---|---|---|
| [Kit Glitch](#kit-glitch) | Multi | Glitch / Chaos | Grid-synced stutters, reverses, pitch jumps, gates and crush, from gentle to intense |
| [Abyss Verb](#abyss-verb) | Reverb | Decay / Mix | Small rooms to vast halls; Decay sets the space's size too |
| [Band Stack](#band-stack) | Filter | Shift / Mix | Eight-band level shaper: flat at 100%, telephone or radio when you pull bands down |
| [Comb Tine](#comb-tine) | Filter | Freq / Fdbk | Deep, lo-fi tuned stereo comb: ringing strings or hollow tubes |
| [Crease Filter](#crease-filter) | Filter | Fold / Freq | Wavefolder into a resonant 8-mode filter |
| [Crumble](#crumble) | Multi | SRR / Bits | Lo-fi box: bits, sample rate, drive, ring mod, drop-outs, stutters |
| [Dusk LP](#dusk-lp) | Filter | Freq / Reso | 24 dB resonant low-pass with a tempo-synced LFO |
| [Freq Drift](#freq-drift) | Multi | Shift / Alt | Frequency shifter: from gentle phasing to metallic clang |
| [Grain Shift](#grain-shift) | Multi | Tune / Fdbk | Granular pitch shifter, ±2 octaves, with feedback cascades |
| [Great Hall](#great-hall) | Reverb | Size / Mix | Big-space reverb with early reflections, up to 20 s |
| [Grit Forge](#grit-forge) | Amp/Cabinet | Drive / Rect | Distortion, rectifier, and noise that rides the signal |
| [Hot Echo](#hot-echo) | Delay & Loop | Fdbk / Time | Saturated tempo delay that can swell past 100% feedback |
| [Iron Verb](#iron-verb) | Reverb | Size / Mix | Bright, dense early-digital plate character |
| [Morph Filter](#morph-filter) | Filter | Freq / Type | Low-pass → band-pass → high-pass morph with an ADSR |
| [Petal Echo](#petal-echo) | Delay & Loop | Fdbk / Time | Stereo tempo delay with drive, ping-pong, wow, skew and tilt |
| [Phase Blend](#phase-blend) | Multi | Speed / Fdbk | Phaser that blends four and six stages |
| [Precision EQ](#precision-eq) | EQ | 2 Freq / 2 Gain | Four-band parametric EQ |
| [Punch Shaper](#punch-shaper) | Compressor | Attack / Sustain | Transient shaper: more or less snap, more or less body |
| [Spiral Flange](#spiral-flange) | Multi | Speed / Fdbk | Barber-pole flanger that sweeps forever in one direction |
| [Squeeze](#squeeze) | Compressor | Thresh / Makeup | Stereo compressor with a sidechain high-pass |
| [Step Gate](#step-gate) | Other | Depth / Length | 16-step rhythmic gate locked to the song |
| [Strip EQ](#strip-eq) | EQ | Mid Hz / Mid | Mixing-desk EQ: shelves, sweepable mid, cuts |
| [Tape Wow](#tape-wow) | Multi | Depth / Speed | Tape wobble, band-limiting and hiss |
| [Vista Chorus](#vista-chorus) | Multi | Depth / Speed | Wide three-voice chorus that keeps the lows centered |

---

## Effect reference

A few conventions that apply everywhere:

- **Mix** blends dry and wet. On the delays and reverbs, the dry signal stays at full level up to 50% and the wet reaches full level at 50%, so 50% means "both at full".
- **Speed in steps** (Dusk LP, Comb Tine) means sequencer steps (16th notes) per LFO cycle, so 16 = one bar. It follows the tempo.
- **Phase** (Dusk LP, Comb Tine, Freq Drift): *Off* lets the LFO run free. 0/90/180/270 restart it at that point on every note (inserts only).
- **Safety limiter:** every output goes through a soft limiter that does nothing below 0.9 and never passes 1.5. That's why a screaming resonance or a +18 dB boost can't hurt your ears or knock the plugin offline (the bento turns off any plugin whose output goes non-finite).

### Kit Glitch

The drum glitcher. It cuts the audio into steps on the song's grid. At the start of each step it rolls dice: glitch this step or not, and if so, how. The possible events are a **stutter** (2 to 8 repeats, or a repeat of the previous step), a **reverse**, a **pitch jump** (an octave down, a fifth up, two octaves up and so on), a **tape stop**, a **gate** chop, or **crush**. Glitch sets how often and how hard; Chaos sets the flavor.

| Control | Range | Default | What it does |
|---|---|---|---|
| Glitch | 0–100% | 50% | **X.** 0 passes audio untouched. Low values give an occasional repeat or reverse; high values glitch almost every step with fast ratchets, accelerating rolls and grit |
| Chaos | 0–100% | 40% | **Y.** Low is rhythmic (stutters, gates); high is wild (reverses, pitch, tape stops, crush) |
| Grid | 1/8, 1/16, 1/32 | 1/16 | Step size. 1/8 needs about 91 BPM or faster and 1/16 about 46 BPM; slower than that, the step halves so it fits in memory |
| Pattern | Free, A–H | A | A–H make the dice repeat every two bars, so a glitch pattern plays the same way each time; each letter is a different pattern. *Free* never repeats |
| Mix | 0–100% | 100% | Dry/wet |

*Tip:* as an insert on a drum track, set Pattern to a letter and Glitch around 30%. You get a fill that repeats the same way every two bars.

### Abyss Verb

One reverb from small rooms to vast halls. **Decay** sets both how long it rings and how big the space sounds: under about 3 s the network's delay lines shrink, so short settings sound like a room rather than a clipped hall.

| Control | Range | Default | What it does |
|---|---|---|---|
| Pre | 0–150 ms | 15 ms | Pre-delay before the reverb starts |
| Decay | 0.2–30 s | 2.5 s | **X.** Time to fall 60 dB, and the size of the space |
| Freq | 500 Hz–16 kHz | 4 kHz | Where the tail's treble damping starts |
| Gain | 0–100% | 50% | How much treble above Freq survives each pass. 100% keeps it bright; lower is darker |
| HPF | 20 Hz–2 kHz | 60 Hz | High-pass on what goes into the reverb (keeps kicks and bass out of the tail) |
| LPF | 500 Hz–20 kHz | 12 kHz | Low-pass on what goes in (the reverb itself stops at about 7 kHz, so settings above 6 kHz all sound the same) |
| Mix | 0–100% | 30% | **Y.** Dry/wet |

### Band Stack

Eight bands, each with its own level: a low shelf at 60 Hz, six bells (115 Hz to 2.6 kHz), a high shelf at 5 kHz. The bands are in series, not side by side, so 100% everywhere is perfectly flat. Pulling a band down cuts it by up to 40 dB (50% is −6 dB).

| Control | Range | Default | What it does |
|---|---|---|---|
| 60 … 5k (8 knobs) | 0–100% | 100% | Level of each band, labeled by its center frequency |
| Shift | −1 to +1 octave | 0 | **X.** Moves every band down or up together |
| Mix | 0–100% | 100% | **Y.** Dry/wet |

*Tip:* telephone voice: 60, 115, 215 and 5k at 0–5%, and 2.6k at 30%.

### Comb Tine

A deep, lo-fi comb filter tuned to a pitch. It's a feedback comb and a feed-forward comb on the same delay: the feedback makes the peaks at the pitch's harmonics ring, and the feed-forward digs the notches between them, so the whole spectrum is carved into teeth (at the defaults, peaks stand nearly 40 dB above the notches). **Plus** rings like a plucked string; **Minus** sounds hollow and an octave lower. Left and right can be detuned apart, and an LFO can bend the tuning.

It's lo-fi on purpose, which also keeps it light on the CPU. The comb runs at half the sample rate on whole-sample delays, like an old sampler's: low and middle pitches tune within a cent or two, and high ones land in small steps (2.5 kHz plays about 70 cents flat; 4 kHz is exact). Each comb sample is held for two output frames, which adds a little grit up top. When the pitch moves, the delay slides toward its new length instead of jumping, so sweeps bend rather than click.

A deep comb takes out everything between its teeth, so drums and bass get quieter and thinner; for more body, lower Fdbk or bring in some dry with Mix.

| Control | Range | Default | What it does |
|---|---|---|---|
| Speed | 0.125–64 steps | 8 | LFO cycle length, in steps |
| Depth | 0–100% | 0% | How far the LFO bends the tuning (up to an octave) |
| Phase | Off, 0, 90, 180, 270 | Off | LFO restart point on each note (insert) |
| Detune | 0–100% | 10% | Left and right pulled apart, up to a semitone |
| Freq | 20 Hz–4 kHz | 220 Hz | **X.** The tuned pitch |
| Sign | Plus, Minus | Plus | Polarity: string-like (peaks at the pitch's harmonics) or hollow (peaks between them, an octave lower) |
| Fdbk | 0–99% | 85% | **Y.** How deep the comb is and how long it rings. Level stays about even as you turn it up; a soft saturator keeps the highest settings in check |
| LPF | 200 Hz–20 kHz | 20 kHz | Low-pass inside the feedback: lower is a duller, woodier ring. At 20 kHz it's off |
| Mix | 0–100% | 100% | Dry/wet. Any dry signal fills the notches, so less than 100% softens the comb |

### Crease Filter

A wavefolder between a high-pass and a resonant filter, with distortion at the end. Folding bends the waveform's peaks back on themselves, which adds bright overtones; the filter then shapes them. The output turns down as Fold goes up, because folding on its own pushes everything toward full scale.

| Control | Range | Default | What it does |
|---|---|---|---|
| In Lvl | −12 to +18 dB | 0 dB | Level into the folder; more level means more folds |
| HP | 20 Hz–2 kHz | 20 Hz | High-pass before the folder (folding lows makes mud) |
| Fold | 0–100% | 30% | **X.** Fold amount; 0 is clean |
| Out Lvl | −24 to +6 dB | −3 dB | Level into the filter |
| Freq | 20 Hz–20 kHz | 3 kHz | **Y.** Filter cutoff |
| Reso | 0–100% | 20% | Filter resonance |
| Type | LP 4, LP 2, BP 2, HP 2, LP Notch, Notch, Two Notch, Off | LP 4 | Filter mode. *LP Notch* is a low-pass with a notch an octave above; *Two Notch* puts notches at Freq and an octave up |
| Dist | 0–100% | 0% | Distortion after the filter |

### Crumble

The lo-fi box. In order: stutter (Freeze) → overdrive → sample-rate and bit reduction → ring mod → drop-outs. Freeze and Drop roll dice on the song's grid and fade over 1.5 ms, so they cut cleanly without clicks.

| Control | Range | Default | What it does |
|---|---|---|---|
| Bits | 1–16 | 16 | Bit depth. 16 is clean; 4 and below is crunchy |
| Drive | 0–100% | 0% | Overdrive before the crushing |
| SRR | 1–64 | 1 | **X.** Sample-rate reduction: each sample is held this many frames |
| Drop | 0–100% | 0% | How often the audio cuts out, and for how long (1 to 4 32nds) |
| Rate | 1 Hz–5 kHz | 220 Hz | Ring-mod frequency |
| Ring | 0–100% | 0% | Ring-mod depth |
| Freeze | 0–100% | 0% | Chance of a stutter on each slice: the last slice repeats once or twice (once for slices over about 110 ms, which is all the memory allows) |
| F.Time | 1/32, 1/16, 1/8, Rand | 1/16 | Stutter slice length. Slices are capped at about 170 ms, so 1/16 shortens below about 89 BPM and 1/8 below about 178 BPM |

On the pad, **Y** is Bits.

### Dusk LP

A resonant 24 dB/octave low-pass with a built-in LFO. **Lag** offsets the right channel's LFO for movement across the stereo field; **Spread** pulls the two cutoffs apart.

| Control | Range | Default | What it does |
|---|---|---|---|
| Speed | 0.125–64 steps | 4 | LFO cycle length, in steps |
| Depth | −100% to +100% | 0% | LFO sweep, up to ±4 octaves. Negative flips the direction |
| Phase | Off, 0, 90, 180, 270 | Off | LFO restart point on each note (insert) |
| Lag | 0–100% | 0% | Right channel's LFO offset, up to half a cycle |
| Freq | 20 Hz–20 kHz | 1.2 kHz | **X.** Cutoff |
| Reso | 0–100% | 30% | **Y.** Resonance, up to the edge of self-oscillation |
| Spread | −100% to +100% | 0% | Left and right cutoffs pulled apart, up to an octave |

### Freq Drift

A frequency shifter. Unlike a pitch shifter, it moves every frequency by the same number of Hz, so harmonics stop lining up. Small shifts give slow phasing and beating; big ones sound metallic and clangy. Under the hood, a pair of allpass chains splits the signal into two copies 90° apart, and mixing those with a sine and a cosine gives the shifted sound. The mirror image is suppressed by about 50 dB.

| Control | Range | Default | What it does |
|---|---|---|---|
| Speed | 0.02–20 Hz | 0.3 Hz | LFO speed |
| Depth | 0–100% | 0% | LFO swing on the shift, up to ±200 Hz |
| Phase | Off, 0, 90, 180, 270 | Off | LFO restart point on each note (insert) |
| Lag | 0–100% | 0% | Right channel's LFO offset |
| Shift | −100% to +100% | 10% | **X.** The shift. The knob is curved for fine control near zero: 10% ≈ 2.5 Hz, 34% ≈ 100 Hz, 50% ≈ 310 Hz, 100% = 2.5 kHz. Negative shifts down |
| Spread | −100% to +100% | 0% | Left and right shifted apart, up to 50 Hz (slow stereo swirl) |
| Alt | 0–100% | 0% | **Y.** Blends to the opposite shift (up becomes down). Halfway gives ring-mod-like tones |
| Mix | 0–100% | 100% | Dry/wet |

### Grain Shift

A granular pitch shifter. Two read heads move through a delay line at the new speed, half a grain apart. Each fades in and out over its grain, so the jump back is never heard. Feedback sends the shifted sound back in to be shifted again, which makes climbing or falling cascades.

| Control | Range | Default | What it does |
|---|---|---|---|
| Tune | −24 to +24 semitones | +7 | **X.** The shift |
| Window | 10–200 ms | 60 ms | Grain length: short is tight and buzzy, long is smooth and smeared |
| Fdbk | 0–95% | 0% | **Y.** Feedback: cascades of fifths, octaves and so on |
| Mod | 0–100% | 0% | LFO on the pitch, up to ±1 semitone (detune and vibrato) |
| HPF | 20 Hz–4 kHz | 20 Hz | High-pass on the wet sound |
| LPF | 200 Hz–20 kHz | 20 kHz | Low-pass on the wet sound (tames octave-up fizz) |
| Speed | 0.05–10 Hz | 0.5 Hz | LFO speed |
| Mix | 0–100% | 50% | Dry/wet |

### Great Hall

A reverb for big spaces: early reflections, pre-delay and long, smooth tails. The core is an 8-line feedback delay network. Each line's gain is set so the tail falls 60 dB in **Size** seconds, with a damping low-pass in each line.

| Control | Range | Default | What it does |
|---|---|---|---|
| Pre | 0–100 ms | 20 ms | Pre-delay |
| Early | 0–100% | 40% | Level of the early reflections (six taps in the first 50 ms) |
| Damp | 0–100% | 45% | How fast the treble dies in the tail (damping from 18 kHz down to 1.5 kHz) |
| Size | 0.5–20 s | 4 s | **X.** Decay time |
| LPF | 1–20 kHz | 9 kHz | Low-pass on the reverb (it stops at about 7 kHz, so settings above that all sound the same) |
| HPF | 20 Hz–1 kHz | 80 Hz | High-pass on the reverb |
| Mix | 0–100% | 30% | **Y.** Dry/wet |

### Grit Forge

Distortion with character. In order: overdrive → blend toward the full-wave rectified signal (an octave-up buzz) → output low-pass. Noise goes through its own resonant filter and is multiplied by the distorted signal, so hiss and crackle only sound while the input does.

| Control | Range | Default | What it does |
|---|---|---|---|
| Drive | 0–100% | 40% | **X.** Overdrive (gain up to about 40×, with level compensation) |
| Rect | 0–100% | 0% | **Y.** Blend toward the rectified signal |
| HPF | −100% to +100% | 0% | High-pass from 20 Hz up to 2.5 kHz. Negative puts it **before** the distortion (tighter, less mud); positive puts it **after** (thinner) |
| LPF | 200 Hz–20 kHz | 12 kHz | Output low-pass (tames fizz) |
| Noise | 0–100% | 0% | Level of the signal-following noise |
| N.Freq | 100 Hz–16 kHz | 4 kHz | The noise filter's cutoff |
| N.Res | 0–100% | 30% | The noise filter's resonance |
| Mix | 0–100% | 100% | Dry/wet |

### Hot Echo

A warm, saturated tempo-synced delay. The saturator sits in the feedback loop with high- and low-pass filters, so each repeat gets grittier and narrower. Push Fdbk past 100% and the repeats swell into the saturator instead of fading.

| Control | Range | Default | What it does |
|---|---|---|---|
| Time | 1/64 … 1/2 (13 values, incl. triplets and dotted) | 1/8 | **Y.** Delay time. Times longer than about 660 ms halve until they fit (for example, 1/2 at 120 BPM). Changing it glides like tape |
| Ping | Off, On | On | *Off:* one echo, placed in the stereo field by Width. *On:* echoes bounce left and right |
| Width | −100% to +100% | 70% | Ping Off: pan (−100% left, +100% right). Ping On: how far the bounce goes (negative swaps sides) |
| Fdbk | 0–120% | 50% | **X.** Feedback. Over 100% swells |
| HPF | 20 Hz–2 kHz | 120 Hz | High-pass in the loop |
| LPF | 500 Hz–20 kHz | 6 kHz | Low-pass in the loop |
| Mix | 0–100% | 35% | Dry/wet |

### Iron Verb

A bright, dense character reverb in the spirit of early digital plates, with wide-ranging controls that go from tight metal boxes to long, shimmering washes. The input runs through four diffusers into a two-branch "figure eight" tank; each branch feeds the other, and the output is tapped from several points for density and width.

| Control | Range | Default | What it does |
|---|---|---|---|
| Size | 30–100% | 80% | **X.** Scales every tank length: small is boxy and metallic, large is a plate |
| Fdbk | 0–98% | 70% | Decay (70% is about 3 s; 95% is about 13 s) |
| Bright | 0–100% | 60% | Treble in the tail (damping from 1.5 kHz up to the reverb's 7 kHz top) |
| Pre | 0–150 ms | 10 ms | Pre-delay |
| Width | 0–100% | 100% | Stereo width: 0 is mono |
| Diffuse | 0–100% | 70% | How much the attack is smeared before the tank. Low keeps discrete echoes at the start |
| Low Cut | 20 Hz–1 kHz | 100 Hz | High-pass inside the tank |
| Mix | 0–100% | 30% | **Y.** Dry/wet |

### Morph Filter

A resonant filter that morphs smoothly from low-pass through band-pass to high-pass, with an ADSR envelope on the cutoff. As an insert, every note-on starts the envelope and its note-off releases it. A held envelope also releases by itself after 8 s, in case a note-off goes missing.

| Control | Range | Default | What it does |
|---|---|---|---|
| Attack | 0.5 ms–5 s | 5 ms | Envelope attack |
| Decay | 5 ms–10 s | 300 ms | Envelope decay |
| Sustain | 0–100% | 30% | Envelope sustain level |
| Release | 5 ms–10 s | 300 ms | Envelope release |
| Freq | 20 Hz–20 kHz | 800 Hz | **X.** Cutoff |
| Reso | 0–100% | 40% | Resonance |
| Type | 0–100% | 0% | **Y.** 0 = low-pass, 50% = band-pass, 100% = high-pass, with smooth morphing between |
| Env | −100% to +100% | 0% | Envelope amount, up to ±5 octaves. Negative closes the filter on each note |

### Petal Echo

A stereo tempo-synced delay that evolves: drive on the way in, ping-pong width, wow, left/right skew, and a tilt filter that darkens or thins each repeat.

| Control | Range | Default | What it does |
|---|---|---|---|
| Drive | 0–100% | 10% | Input saturation |
| Time | 1/64 … 1/2 | 1/8d | **Y.** Delay time (halves if over about 660 ms; glides when changed) |
| Fdbk | 0–100% | 45% | **X.** Feedback |
| Width | 0–100% | 60% | 0 is plain stereo; 100% sends everything in on the left and bounces it (ping-pong) |
| Mod | 0–100% | 15% | Wow: slow wobble of the delay time |
| Skew | −100% to +100% | 0% | Shortens one side's delay, by up to half: positive shortens the left, negative the right |
| Filter | −100% to +100% | −20% | Tilt in the loop. Negative darkens each repeat (low-pass down to 800 Hz); positive thins it (high-pass up to 2 kHz) |
| Mix | 0–100% | 35% | Dry/wet |

### Phase Blend

A phaser that blends between four and six stages, with an LFO that morphs from a falling ramp, through a triangle, to a rising ramp.

| Control | Range | Default | What it does |
|---|---|---|---|
| Speed | 0.02–10 Hz | 0.4 Hz | **X.** LFO speed |
| Depth | 0–100% | 60% | Sweep range (up to ±2 octaves around Freq) |
| Shape | −100% to +100% | 0% | LFO shape: −100% falling ramp, 0 triangle, +100% rising ramp |
| Lag | 0–100% | 25% | Right channel's LFO offset, for stereo sweeps |
| Freq | 80 Hz–8 kHz | 700 Hz | Center of the sweep |
| Fdbk | −90% to +90% | 40% | **Y.** Resonance; negative and positive give different notch patterns |
| Stages | 0–100% | 0% | 0 = four stages (two notches), 100% = six stages (three notches) |
| Mix | 0–100% | 50% | 50% is the classic phaser sound (equal dry and phased) |

### Precision EQ

A four-band parametric EQ for detailed work. Bands 2 and 3 are bells. Band 1 can be a bell, a low shelf or a high-pass, and band 4 a bell, a high shelf or a low-pass. A band at 0 dB is skipped, so unused bands cost nothing.

| Control | Range | Default | What it does |
|---|---|---|---|
| 1 Type | Bell, Low Shelf, High-pass | Bell | Band 1's shape |
| 1 Freq / 1 Gain / 1 Q | 20 Hz–20 kHz / ±18 dB / 0.2–16 | 80 Hz / 0 / 0.7 | Band 1 |
| 2 Freq / 2 Gain / 2 Q | same | 400 Hz / 0 / 1 | Band 2 (**X** = Freq, **Y** = Gain) |
| 3 Freq / 3 Gain / 3 Q | same | 2.5 kHz / 0 / 1 | Band 3 |
| 4 Type | Bell, High Shelf, Low-pass | Bell | Band 4's shape |
| 4 Freq / 4 Gain / 4 Q | same | 9 kHz / 0 / 0.7 | Band 4 |
| Output | −18 to +12 dB | 0 dB | Output trim |

Q is the bandwidth: high is narrow. For High-pass and Low-pass, Q shapes the corner instead (0.7 is flat; higher adds a bump) and Gain is ignored. Shelves keep Q between 0.3 and 2 so the slope stays musical.

### Punch Shaper

A transient shaper: turn each hit's attack up or down, and the body after it, without changing the overall level. Two envelope followers, one fast and one slow, watch the signal. When the fast one leads, a hit is starting; when it falls behind, the sound is ringing out. The audio runs 1.3 ms behind the detector so gain changes land on the very start of a hit.

| Control | Range | Default | What it does |
|---|---|---|---|
| Attack | −24 to +24 dB | +6 dB | **X.** Boost or cut the start of each hit |
| Sustain | −24 to +24 dB | 0 dB | **Y.** Boost or cut the body and tail |
| Sense | 0–100% | 50% | How quick the detectors are: low is broad, high is twitchy |
| Gate | −80 to 0 dB | −60 dB | Below this level nothing changes, so quiet noise isn't pumped up |
| Band | Full, Low, Mid, High | Full | What the detector listens to. *Low* shapes the kick without reacting to hats; *High* the reverse |
| Output | −24 to +12 dB | 0 dB | Output trim |
| Mix | 0–100% | 100% | Dry/wet |

*Tip:* snappier drums: Attack +8, Sustain −6. Roomier drums: Attack −6, Sustain +8.

### Spiral Flange

A barber-pole flanger: the sweep keeps rising (or falling) and never turns around. Three delay taps sweep the same way, a third of a cycle apart, each fading in at the start of its sweep and out at the end, so together they sound like one endless sweep.

| Control | Range | Default | What it does |
|---|---|---|---|
| Speed | −100% to +100% | 25% | **X.** Sweep speed and direction: positive rises, negative falls, 0 holds the comb still. Curved, so small values are slow and fine |
| Depth | 0–100% | 70% | Amount of flanged signal (this effect has no separate Mix) |
| Tune | 0–100% | 0% | Lowers the delay range: from flanging, through comb tones, to short slapback |
| Fdbk | −90% to +90% | 50% | **Y.** Resonance. Negative and positive give different tones |
| LPF | 500 Hz–20 kHz | 8 kHz | Low-pass in the feedback |

### Squeeze

A stereo-linked compressor. The detector listens to a high-passed copy of the input, so heavy lows don't make the whole mix pump. It has a 6 dB soft knee.

| Control | Range | Default | What it does |
|---|---|---|---|
| Thresh | −48 to 0 dB | −18 dB | **X.** Level where compression starts |
| Attack | 0.1–100 ms | 10 ms | How fast it clamps down |
| Release | 10 ms–2 s | 150 ms | How fast it lets go |
| Makeup | 0–24 dB | 0 dB | **Y.** Gain added afterwards |
| Ratio | 1.5:1 … 20:1 | 4:1 | How hard it compresses above Thresh |
| SC HPF | 20–500 Hz | 20 Hz | High-pass on the detector only. Raise it to stop the kick from pumping everything |
| Mix | 0–100% | 100% | Blend in the uncompressed sound (parallel compression) |

### Step Gate

A 16-step rhythmic gate (the classic trance gate). Each step has its own level, and Length, Attack and Release shape every pulse. While the song plays, the steps follow its position, so the pattern stays locked to the bar. Stopped, it runs on its own at the tempo.

| Control | Range | Default | What it does |
|---|---|---|---|
| Step 1 … Step 16 | 0–100% | a syncopated pattern | Each step's level. 0 is closed |
| Depth | 0–100% | 85% | **X.** 0 is no gating; 100% is full silence between pulses |
| Length | 5–100% | 60% | **Y.** How much of each step the gate stays open |
| Attack | 0.5–100 ms | 2 ms | Fade-in of each pulse |
| Release | 1–500 ms | 25 ms | Fade-out of each pulse |
| Rate | 1/32, 1/16, 1/8, 1/4 | 1/16 | Step length |
| Rotate | 0–15 | 0 | Shifts the pattern by steps |
| Random | 0–100% | 0% | Swaps steps for random levels. The random set changes each cycle and repeats every 8 cycles (8 bars at 1/16), so it's the same every playthrough |

### Strip EQ

A quick mixing-desk EQ: low and high shelves, a sweepable mid, high- and low-cut filters, and an output trim. A band at 0 dB is skipped. The cut filters are 12 dB/octave and are off at their extremes (20 Hz and 20 kHz).

| Control | Range | Default | What it does |
|---|---|---|---|
| Low | ±15 dB | 0 dB | Low shelf gain |
| Low Hz | 30–500 Hz | 100 Hz | Low shelf frequency |
| Mid | ±15 dB | 0 dB | **Y.** Mid bell gain |
| Mid Hz | 150 Hz–8 kHz | 1 kHz | **X.** Mid frequency |
| Mid Q | 0.3–4 | 0.8 | Mid bandwidth (high is narrow) |
| High | ±15 dB | 0 dB | High shelf gain |
| High Hz | 1.5–16 kHz | 8 kHz | High shelf frequency |
| HPF | 20 Hz–1 kHz | 20 Hz | Low cut (off at 20 Hz) |
| LPF | 1–20 kHz | 20 kHz | High cut (off at 20 kHz) |
| Gain | −18 to +12 dB | 0 dB | Output trim |

### Tape Wow

An old tape machine: pitch wobble, a narrowed frequency band, and hiss. The wobble comes from a short delay whose length drifts.

| Control | Range | Default | What it does |
|---|---|---|---|
| Speed | 0–10 Hz | 1.2 Hz | **Y.** Wobble speed. **0 = random**: an irregular wander, like a worn transport |
| Depth | 0–100% | 35% | **X.** Wobble depth (about ±1.4% pitch at 35%) |
| Base | 20 Hz–1 kHz | 60 Hz | Bottom of the band (a high-pass) |
| Width | 0.5–9 octaves | 7.5 | Band width above Base (sets the low-pass). Narrow it for an old-radio sound |
| Noise | 0–100% | 15% | Hiss level. Added after Mix, so it stays even with Mix down |
| N.HPF | 50 Hz–8 kHz | 2 kHz | Hiss high-pass: higher is a thinner hiss |
| Stereo | 0–100% | 30% | How differently the two channels wobble |
| Mix | 0–100% | 100% | Dry/wet |

### Vista Chorus

A wide stereo chorus for anything from subtle movement to a huge stereo image. The input is high-passed before the chorus, so the low end stays centered and tight. Three voices per side drift on slow LFOs, with the right side moving opposite to the left.

| Control | Range | Default | What it does |
|---|---|---|---|
| Depth | 0–100% | 50% | **X.** How far the voices drift (up to ±6 ms) |
| Speed | 0.05–8 Hz | 0.6 Hz | **Y.** Drift speed |
| HPF | 20 Hz–2 kHz | 150 Hz | Below this, the sound skips the chorus |
| Width | 0–100% | 80% | Stereo width of the chorus: 0 is mono |
| Mix | 0–100% | 50% | Dry/wet |

---

## Memory, CPU and limits

The bento gives each plugin a small block for its variables, plus an optional buffer: up to 64 KB as an insert and 256 KB as a Live FX. All of these fit in 64 KB so they work in both places.

**How the long ones fit.** The delays store audio as 16-bit samples at half the sample rate (24 kHz), and their whole echo loop runs at that rate. That's how a 660 ms stereo delay fits in 64 KB. The reverbs run at a third of the sample rate (16 kHz), so their tails stop at about 7 kHz. I filter before and after, and the top end of an echo or a reverb tail is mostly absorbed in a real room anyway.

| Effect | Buffer | Code loaded |
|---|---|---|
| Kit Glitch | 64 KB | 4.7 KB |
| Abyss Verb | 41 KB | 4.2 KB |
| Band Stack | none | 2.5 KB |
| Comb Tine | 16 KB | 2.1 KB |
| Crease Filter | none | 3.1 KB |
| Crumble | 64 KB | 2.5 KB |
| Dusk LP | none | 2.2 KB |
| Freq Drift | none | 2.7 KB |
| Grain Shift | 64 KB | 2.1 KB |
| Great Hall | 49 KB | 5.1 KB |
| Grit Forge | none | 1.9 KB |
| Hot Echo | 64 KB | 4.0 KB |
| Iron Verb | 51 KB | 4.6 KB |
| Morph Filter | none | 1.8 KB |
| Petal Echo | 64 KB | 4.2 KB |
| Phase Blend | none | 2.3 KB |
| Precision EQ | none | 3.5 KB |
| Punch Shaper | none | 2.6 KB |
| Spiral Flange | 16 KB | 2.1 KB |
| Squeeze | none | 1.9 KB |
| Step Gate | none | 2.1 KB |
| Strip EQ | none | 2.7 KB |
| Tape Wow | 8 KB | 2.6 KB |
| Vista Chorus | 4 KB | 2.8 KB |

What the device allows:

- **Code space:** all the plugins loaded in one project share 65,280 bytes. Mine use 1.8–5.1 KB each, so about 20 of them fit at once. A plugin only loads when something in the project uses it.
- **Buffered Live FX:** the bento has room for two buffered Live FX at a time (pads A and B), and each insert gets its own buffer.
- **CPU:** each running copy may use up to 5% of the audio CPU (500 cycles a sample). If a plugin goes over that for four blocks in a row, the bento turns it off. See [Performance](#performance) for where each one sits.
- **Per project:** up to 32 different plugins loaded, and up to 8 tracks with an insert.

## Performance

*Version 1.1 is an alpha: preliminary tests on a bento have passed, and more are under way.*

The bento turns a plugin off if it uses more than its CPU budget (500 cycles a sample, 64,000 a block) for four blocks in a row. Version 1.0 was too close to that line: once the rest of the bento got busy, the heavier effects dropped out. Version 1.1 cuts the work by 56% across the set, and by 60–77% on the heaviest.

I measured each plugin by building it with the SDK's exact compiler settings, running it on an emulated Cortex-M7 (QEMU's MPS2-AN500 board), and counting the instructions it runs per 128-frame block. Each one ran at its defaults and at busier settings (every EQ band in use, high feedback, and so on); the table shows the heavier of the two, as a share of the 64,000-cycle budget.

| Effect | v1.0 | v1.1 | Less work |
|---|---|---|---|
| Great Hall | 133% | 37% | 73% |
| Spiral Flange | 129% | 30% | 77% |
| Abyss Verb | 100% | 31% | 69% |
| Iron Verb | 87% | 33% | 62% |
| Freq Drift | 77% | 31% | 60% |
| Grain Shift | 74% | 36% | 52% |
| Petal Echo | 70% | 22% | 68% |
| Vista Chorus | 69% | 34% | 51% |
| Band Stack | 60% | 39% | 34% |
| Phase Blend | 56% | 20% | 63% |
| Crease Filter | 55% | 38% | 32% |
| Tape Wow | 54% | 25% | 55% |
| Hot Echo | 54% | 20% | 63% |
| Crumble | 49% | 26% | 47% |
| Comb Tine | 45% | 15% | 67% |
| Grit Forge | 39% | 23% | 42% |
| Strip EQ | 39% | 24% | 39% |
| Kit Glitch | 36% | 26% | 28% |
| Precision EQ | 32% | 19% | 40% |
| Punch Shaper | 31% | 18% | 43% |
| Squeeze | 30% | 14% | 53% |
| Dusk LP | 19% | 13% | 30% |
| Morph Filter | 17% | 10% | 42% |
| Step Gate | 8% | 6% | 26% |

Instructions are a floor, not the real cycle count. Cache misses on delay-line memory add cycles when the rest of the bento is busy, which is why version 1.0's figures under 100% could still get an effect turned off. The bento's own meter (Project → Plugins → Developer) shows the real numbers.

What changed, in short:
- **No math-library calls per sample.** `expf`, `logf`, `tanf` and `floorf` in the audio loops became fast approximations (accurate to better than 0.002%) or moved to once per block.
- **Coefficients and LFOs at control rate.** Filter coefficients, sweep positions and wobble are worked out once a block or every 4–16 frames, and stepped smoothly in between.
- **State in registers.** Every loop copies its state into local variables, so the compiler keeps it in registers instead of reloading it from memory every sample.
- **Less memory traffic.** Stereo delay lines are interleaved, the reverbs keep their rings at fixed offsets and their networks in 16-bit units, and EQ bands run two at a time over whole blocks.
- **Lower internal rates where it can't be heard.** The delays' echo loops run at 24 kHz, like their memory already did, and the reverbs run at 16 kHz.

Most effects sound the same as before; Band Stack, Strip EQ, Precision EQ, Freq Drift, Crumble (at its defaults) and Step Gate produce identical output. The audible differences: the reverbs' tails stop at about 7 kHz instead of about 11 kHz, the delays' repeats are a touch brighter, and the saturators in the feedback loops (and Grit Forge's drive) have a slightly firmer curve.

## Troubleshooting

**Check the Plugins page first:** Project menu (on the project browser, PROJ) → **Plugins**. It shows whether each plugin loaded and, if not, why. Its Developer tab shows each running plugin's average and peak CPU.

- **A plugin is grey in the FX browser:** the project's loaded plugins have used up the shared code space. Unload one you aren't using (or choose None on a pad), then try again.
- **A Live FX can't be chosen:** both buffered Live FX slots are already in use. Most of these effects use a buffer (see the table above), so pick an unbuffered one or free a pad.
- **A delay time sounds shorter than you set:** at slow tempos, long times halve to fit in memory (see Hot Echo and Petal Echo).
- **Kit Glitch's 1/8 grid acts like 1/16:** same reason. Below about 91 BPM a 1/8 step doesn't fit, so it halves.
- **Morph Filter's Env does nothing:** the envelope needs notes, so it only works as a track insert.
- **Phase on an LFO doesn't restart it:** same reason, inserts only. As a Live FX the LFO always runs free.

For anything else, the bento plugins channel on the 1010music Discord is the place to ask.

## Building from source

You need the [1010music plugin SDK](https://1010music.com) (1.0), Python 3.8+, the Arm GNU Toolchain (`arm-none-eabi-gcc` with newlib), and a desktop C compiler for the tests. The SDK's developer guide walks through setup on Windows, macOS and Linux; `python <sdk>/tools/mpsdk.py doctor` checks it.

From this repo's folder:

```sh
# Build everything into build/Plugins (ready for the card)
python <sdk>/tools/mpsdk.py build src/*/ --out build

# Test one plugin the way the device will check it
python <sdk>/tools/mpsdk.py test src/greathall

# Hear one on your computer (48 kHz WAV in; values are 0..1 per control, in order)
python <sdk>/tools/mpsdk.py render src/dusklp drums.wav out.wav 0.5 0.8
```

Every effect except Kit Glitch includes [`src/tg_dsp.h`](src/tg_dsp.h), the shared building blocks: fast `pow2`/`log2`/`floor` approximations, smoothing ramps, one-pole filters, RBJ biquads (including a two-bands-at-a-time stereo runner), a zero-delay-feedback state-variable filter with precomputed coefficients, 16-bit and half-rate delay lines, allpass diffusers, LFO and tempo helpers, and the safety limiter. Everything in it is `static inline`, so each plugin only carries what it uses.

Kit Glitch is self-contained. [`src/kitglitch/demo.c`](src/kitglitch/demo.c) is the desktop harness that rendered its demo: it synthesizes a 120 BPM drum loop, automates Glitch and Chaos over time, and writes a WAV:

```sh
cd src/kitglitch
cc -O2 -I <sdk>/include demo.c -lm -o demo
./demo out.wav
```

**If you change a plugin:** never rename a control's key or reuse one for a different control. The bento saves insert settings by key, so a renamed key loses everyone's saved value. Never change a plugin's `id` either. Adding and reordering controls is fine.

## How I tested them

Version 1.0 of each plugin was tested on a bento. Version 1.1 (the speed-up) is an **alpha**: it passes everything below and has passed preliminary tests on a bento, with more device testing still to come. If one misbehaves on your bento, please open an issue.

Every plugin passes the SDK's `test`, which checks finite output with every control swept at odd block sizes, processing in place, `reset()` matching a fresh instance, and Live FX tails that end. Every one also passes `build` with no warnings. Beyond that, I measured each one against what it's supposed to do:

- **Pitch:** Grain Shift lands on its interval; Freq Drift shifts the right way by the right number of Hz and suppresses the mirror sideband by about 50 dB; Comb Tine tunes within 0.1%.
- **Time:** Hot Echo and Petal Echo echo within 2 ms of the note value; Step Gate opens and closes on its steps.
- **Reverbs:** measured decay matches the setting (Great Hall at 4 s measures 4.0 s in the lows; Abyss Verb at 2.5 s measures 2.6 s).
- **Filters and EQs:** response curves match their settings; Band Stack is flat to 0.1 dB with every band at 100%.
- **Dynamics:** Squeeze's gain reduction matches its ratio and knee; Punch Shaper raises or lowers the crest factor in the direction its knobs say.
- **Levels:** each effect, run on a drum-and-pad loop, stays within a sensible range of the dry level.
- **Speed (v1.1):** instruction counts on an emulated Cortex-M7 (see [Performance](#performance)), and every optimized plugin compared against version 1.0's output on the same audio, so I knew which changes altered the sound and by how much.

## What's in this repo

```
Plugins/              Built plugins: copy these folders to the SD card
  <name>/plugin.elf
src/
  tg_dsp.h            Shared DSP building blocks
  <name>/<name>.c     One plugin per folder
  kitglitch/demo.c    Kit Glitch's desktop demo renderer
audio/
  kit-glitch-demo.mp3       Kit Glitch: dry → gentle → intense → wild → dry
  audition.mp3              The other 23, five seconds each
  audition-timeline.txt     Where each effect starts in audition.mp3
```

## Changelog

**1.1.2 (alpha):** Comb Tine goes lo-fi: half-rate, whole-sample delays and a held output make it grittier, even deeper (nearly 40 dB peak to notch) and much lighter (15% of the budget, from 27%). High pitches now tune in small steps.

**1.1.1 (alpha):** Comb Tine is a much deeper comb: a feed-forward path digs the notches, and it now defaults to 100% wet with the feedback low-pass open. Its level stays about even across the Fdbk range.

**1.1.0 (alpha):** much lighter on the CPU, 56% less work across the set and 60–77% on the heaviest effects, so they keep running when the rest of the bento is busy. See [Performance](#performance) for the numbers and what changed. The reverbs now run at 16 kHz internally (tails stop at about 7 kHz).

**1.0.0:** first release: Kit Glitch and 23 effects.

© 2026 Thoughtgrain.
