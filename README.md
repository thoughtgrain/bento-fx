# bento-fx

Forty-six audio effect plugins and nineteen MIDI FX for the [1010music bento](https://1010music.com), by Thoughtgrain. **[Download →](https://github.com/thoughtgrain/bento-fx/archive/refs/heads/main.zip)**

The headliner is **Kit Glitch**, a drum glitcher you morph from gentle to intense with one knob. Around it is a full studio set: filters, modulation, delays, reverbs, dynamics, distortion and EQ. Almost every plugin works both as a **Live FX** on the X/Y pad and as a **track insert**; Over Top, Cloud Verb, Tone Ring and Six String are pad-only, and Cloud Lite is insert-only. Every one that can be an insert fits in an insert's 64 KB memory limit. Version 1.2 (alpha) adds new controls to every effect, a mod LFO that can move any of an effect's controls, a vinyl simulator (**Needle Drop**), four performance effects (**Bloom Field**, **Halo Rise**, **Swell Press** and **Worn Copy**), five more that play with time, pitch and loss (**Twin Drive**, **Step Echo**, **Clock Shift**, **Data Rot** and **Echo Memory**), a pad-only "over the top" three-band squash (**Over Top**), a resonant filterbank (**Ring Bank**), a lush modulated reverb in two sizes (**Cloud Verb** and **Cloud Lite**), two pad-only string effects (**Tone Ring**, a resonator you slide through a scale, and **Six String**, plucked strings the sound plays), and keeps every effect under 30% of its CPU budget, so they keep running when the rest of the bento is busy.

New with SDK 1.3 are nineteen **MIDI FX**, which sit between a track's notes and its instrument and change what it plays: **Ratchet** (rolls and flams from each note), **Note Echo** (a delay for notes), **Feel** (tightens your playing onto the grid as you play, or loosens a stiff part), **Mutate** (loops your last notes and slowly changes them), **Euclid** (Euclidean rhythms), **Recall** (always listening: one button loops the last bars you played), **CC Motion** (a synced LFO sent as a MIDI controller), **Multi Motion** (four of those at once, each on its own controller), **Fill** (drum fills at the end of every few bars, from the drums in use), **Runner** (a quick scale run into each note), **Life** (a generator that grows patterns by the Game of Life), **Note Bend** (every note slides into pitch), **Key** (keeps notes in key, moves a pattern to the key you play, adds a harmony), **Note Gate** (lets notes through by rhythm, by bar or by hand), **Strum** (spreads a chord out in time), **Latch** (notes hold until the next ones), **Polyrhythm** (four Euclidean lanes of different lengths), **Stages** (an eight-stage sequencer of pitches and counts) and **Motion Arp** (an arpeggiator that also sends a synced controller). They follow the tempo and the project's key. See [MIDI FX](#midi-fx). Also new: **Vowel** (a formant filter that makes any sound talk), **Harmony** (one or two extra voices a third, a fifth or an octave away, in key), **Pump** (ducking in time with the song) and **Thump** (a tuned low drop under every hit); **Warm Strip**, a plain channel strip (drive, filter, compressor) with a button for each one's character; **Key Warp**, an insert for synths that gives every key its own tuning and its own glitches, buttons on most inserts, and effects that follow the project's key.

🎧 **Listen first:** [`audio/kit-glitch-demo.mp3`](audio/kit-glitch-demo.mp3) (Kit Glitch going from dry to wild) and [`audio/audition.mp3`](audio/audition.mp3) (the 1.1 effects, five seconds each, including a few since merged away; the order is in [`audio/audition-timeline.txt`](audio/audition-timeline.txt)).

---

## Contents

- [Installing](#installing)
- [Live FX, track insert or MIDI FX](#live-fx-track-insert-or-midi-fx)
- [The effects at a glance](#the-effects-at-a-glance)
- [Effect reference](#effect-reference): every control, with its range and default
- [MIDI FX](#midi-fx): nineteen plugins that change or make the notes a track plays
- [Usage guide](GUIDE.md): how I use every control, where the sweet spots are, and why
- [Memory, CPU and limits](#memory-cpu-and-limits)
- [Performance](#performance)
- [Troubleshooting](#troubleshooting)
- [Building from source](#building-from-source)
- [How I tested them](#how-i-tested-them)
- [What's in this repo](#whats-in-this-repo)
- [Changelog](#changelog)

---

## Installing

You need bento firmware 1.7.7 or later (plugin support for SDK 1.3). Older firmware refuses these plugins with "built for another SDK version": update the bento first.

1. [Download this repo as a zip](https://github.com/thoughtgrain/bento-fx/archive/refs/heads/main.zip) (or use the green **Code** button → **Download ZIP**) and unzip it. Inside its [`Plugins/`](Plugins) folder is one folder, **`Thoughtgrain`**, which holds every plugin. They're version 1.2, currently an alpha (see [How I tested them](#how-i-tested-them)).
2. **Updating from an earlier download? Delete the old folders first** (see [below](#updating-from-an-earlier-download)). They used to sit directly in `Plugins`, and the bento refuses a plugin it finds twice.
3. Copy the `Thoughtgrain` folder into the `Plugins` folder at the root of your microSD card, so the card has `Plugins/Thoughtgrain/kitglitch/plugin.elf` and so on. If the card has no `Plugins` folder yet, make one (or copy the whole `Plugins` folder over).
   **Merge, don't replace:** your card's `Plugins` folder may already hold other plugins (1010music's own, for example). Put `Thoughtgrain` in next to them.
4. Put the card back in the bento. The plugins show up in the FX browser, listed by category with **Thoughtgrain** as the creator.

To update later, replace the card's `Plugins/Thoughtgrain` folder with the new one. Nothing else on the card is touched.

The sixteen MIDI FX (Ratchet, Note Echo, Feel, Mutate, Euclid, Recall, CC Motion, Note Bend, Key, Note Gate, Strum, Latch, Polyrhythm, Stages, Motion Arp, Multi Motion, Fill, Runner and Life) are in the same `Thoughtgrain` folder and show up in a track's MIDI FX list instead.

### Updating from an earlier download

Until now each plugin's folder sat directly in `Plugins` (`Plugins/kitglitch`, `Plugins/abyssverb` ...). They've moved into `Plugins/Thoughtgrain`, so they can't collide with another developer's folder of the same name and an update is one folder. The bento reads both places, so if the old folders stay it finds every plugin twice and refuses the second copy ("duplicate plugin id"), which may be the new one.

So, once: delete these folders from the card's `Plugins` folder, then copy `Thoughtgrain` in. Leave anything that isn't on this list (other people's plugins, and the bento's own `index.xml`, `loaded.xml` and `crashed.txt`).

`abyssverb`, `bandstack`, `bloomfield`, `ccmotion`, `clockshift`, `cloudverb`, `combtine`, `creasefilter`, `crumble`, `datarot`, `dusklp`, `echomemory`, `euclid`, `feel`, `freqdrift`, `grainshift`, `greathall`, `gritforge`, `halorise`, `hotecho`, `ironverb`, `keywarp`, `kitglitch`, `morphfilter`, `mutate`, `needledrop`, `notebend`, `noteecho`, `overtop`, `petalecho`, `phaseblend`, `precisioneq`, `punchshaper`, `ratchet`, `recall`, `ringbank`, `sixstring`, `spiralflange`, `squeeze`, `stepecho`, `stepgate`, `stripeq`, `swellpress`, `tapewow`, `tonering`, `twindrive`, `vistachorus`, `worncopy`

(If my plugins are the only ones on the card, it's quicker to delete everything in `Plugins` and copy `Thoughtgrain` in.) Saved projects aren't affected: they find a plugin by its ID, not by where its file is.

You don't have to copy them all. Each effect is its own folder inside `Thoughtgrain` (Cloud Verb and Cloud Lite share one, and so do the five Tone Rings), so take only the ones you want, and keep them inside a `Thoughtgrain` folder on the card.

## Live FX, track insert or MIDI FX

**As a Live FX** (X/Y screen → tap **A** or **B** → pick the effect → **Load**):
- The effect runs only while you touch or hold the pad. The pad moves two controls, X and Y (listed for each effect below), and every other control stays at its default. I picked defaults that sound good as a Live FX.
- When you let go (without Hold), X and Y spring back to the middle of their range.
- The delays and reverbs ring out after you let go instead of cutting off. While they ring out, I cap their feedback and shorten long reverbs to 3 s, so the tail always ends.
- **Over Top, Tone Ring and Six String are Live FX only.** They don't show up in the Track FX list, since their two controls are made for the pad.
- **Tone Ring comes in five plugins:** Minor, Major, Penta (minor pentatonic) and Dorian each have their own scale and start on the project's root, and Tone Ring Key plays the project's scale. A pad has no knob to spare for a scale, so each is its own plugin. All five are in one folder and load together, at the cost of one.
- **Cloud Verb is Live FX only, and Cloud Lite is its insert version.** They're one reverb in two plugins (one folder): the Live FX can use 256 KB of memory and an insert only 64, so Cloud Verb uses the room for longer lines and Cloud Lite fits the insert limit. Cloud Verb has just Space and Bloom, since a Live FX's other controls can't be reached.
- Live FX get no note information, so anything that follows notes (Morph Filter's note envelope, Key Trk, Kit Glitch's Hits trigger, LFO restart on notes) only works as an insert. Morph Filter's **Source: Input** follows the audio instead, so it works as a Live FX too. Key Warp listens for hits in the audio when it gets no notes.

**As a track insert** (Mixer → select the track → **Track FX** → pick the effect → **Load**):
- Every control gets a knob. Settings are saved with the project and with track patches.
- The effect hears the track's notes, so Morph Filter's envelope, the **Key Trk** controls, Kit Glitch's **Hits** trigger, Key Warp's per-key tunings and the LFOs' **Phase** option can follow your playing.
- One insert per track, on up to eight tracks at once, and each track can use a different effect.

**As a MIDI FX** (a track's MIDI FX slot):
- The nineteen [MIDI FX](#midi-fx) work on notes, not sound: they take what the track plays (your playing and the sequencer's) and decide what its instrument hears.
- One MIDI FX per track, alongside its insert. Every control gets a knob or a button, and settings are saved with the project.
- What a MIDI FX plays isn't recorded. The bento records what you played, so you can change or remove the effect afterwards.

## The effects at a glance

| Effect | Category | X / Y pad | Summary |
|---|---|---|---|
| [Kit Glitch](#kit-glitch) | Multi | Glitch / Chaos | Stutters, reverses, pitch jumps, gates and crush, from gentle to intense, on the grid or on every hit |
| [Abyss Verb](#abyss-verb) | Reverb | Decay / Mix | Small rooms to vast halls; Decay sets the space's size too |
| [Band Stack](#band-stack) | EQ | Shift / Mix | Eight-band level shaper: flat at 100%, telephone or radio when you pull bands down |
| [Bloom Field](#bloom-field) | Delay & Loop | Pad / Glitch | Listens for each new note: it blooms into a pad, and its first moment repeats |
| [Clock Shift](#clock-shift) | Delay & Loop | Clock / Fdbk | Delay and micro-looper on one clock: slow it down and everything gets longer, lower and grainier |
| [Cloud Verb](#cloud-verb) | Reverb | Space / Bloom | Live FX only. Lush, slowly shifting cloud of a reverb, up to 40 s, with a swelling attack |
| [Cloud Lite](#cloud-verb) | Reverb | Decay / Bloom | Insert only. The same reverb in 64 KB, smaller at the top of Size |
| [Comb Tine](#comb-tine) | Filter | Freq / Fdbk | Deep, lo-fi tuned stereo comb: ringing strings or hollow tubes |
| [Crease Filter](#crease-filter) | Filter | Fold / Freq | Wavefolder into a resonant 8-mode filter |
| [Crumble](#crumble) | Multi | Rate Div / Bits | Lo-fi box: bits, sample rate, drive, ring mod, drop-outs, stutters |
| [Data Rot](#data-rot) | Multi | Loss / Drop Amt | A codec squeezed too hard: sparkly, watery dropouts, lost and stuck packets |
| [Dusk LP](#dusk-lp) | Filter | Freq / Reso | 24 dB resonant low-pass with a tempo-synced LFO |
| [Echo Memory](#echo-memory) | Delay & Loop | Scan / Collect | A delay with a 2.7 s memory: echoes pulled from anywhere in it, scattered, reversed or shifted |
| [Freq Drift](#freq-drift) | Modulation | Shift / Alt | Frequency shifter: from gentle phasing to metallic clang |
| [Grain Shift](#grain-shift) | Multi | Tune / Fdbk | Granular pitch shifter, ±2 octaves, with feedback cascades |
| [Grit Forge](#grit-forge) | Amp/Cabinet | Drive / Rectify | Distortion, rectifier, and noise that rides the signal |
| [Halo Rise](#halo-rise) | Reverb | Shimmer / Decay | Shimmer reverb: the tail climbs an octave (or a fifth) on every pass |
| [Harmony](#harmony) | Multi | Amount / Voice 1 | Adds one or two voices above or below, a third, a fifth or an octave away, in the project's key |
| [Iron Verb](#iron-verb) | Reverb | Size / Mix | Bright, dense early-digital plate character |
| [Key Warp](#key-warp) | Multi | Detune / Glitch | Every key gets its own tuning and its own glitch habits: sour and sweet keys, microtonal tunings, stutters and octave jumps on the notes |
| [Morph Filter](#morph-filter) | Filter | Freq / Type | Low-pass → band-pass → high-pass morph with an ADSR or an envelope follower |
| [Needle Drop](#needle-drop) | Multi | Wear / Crackle | A record player: crackle, hiss, rumble, wow and a worn, narrowing tone |
| [Over Top](#over-top) | Compressor | Depth / Shape | Pad only. "Over the top" three-band upward and downward squash: X is how hard, Y is which kind |
| [Petal Echo](#petal-echo) | Delay & Loop | Fdbk / Time | Stereo tempo delay with drive, ping-pong, wow, skew and tilt |
| [Phase Blend](#phase-blend) | Modulation | Speed / Fdbk | Phaser that blends four and six stages |
| [Precision EQ](#precision-eq) | EQ | 2 Freq / 2 Gain | Four-band parametric EQ |
| [Pump](#pump) | Compressor | Depth / Curve | The level ducks in time with the song and swells back: sidechain pumping without the sidechain |
| [Punch Shaper](#punch-shaper) | Compressor | Attack / Sustain | Transient shaper: more or less snap, more or less body |
| [Ring Bank](#ring-bank) | Filter | Reso / Sweep | Resonant filterbank: seven ringing bands that sing at the top, with a sweepable multimode contour |
| [Six String](#six-string) | Filter | Style / Pitch | Pad only. Six plucked strings the sound plays: smooth hum, strummed on every hit, or snapped plucks |
| [Spiral Flange](#spiral-flange) | Modulation | Speed / Fdbk | Barber-pole flanger that sweeps forever in one direction |
| [Squeeze](#squeeze) | Compressor | Thresh / Ratio | Stereo compressor with a sidechain high-pass |
| [Step Echo](#step-echo) | Delay & Loop | Fdbk / Int B | Delay whose clock steps through intervals, so the repeats come back as a melody |
| [Step Gate](#step-gate) | Other | Depth / Length | 16-step rhythmic gate locked to the song |
| [Swell Press](#swell-press) | Compressor | Dynamics / Swell | A compressor you play: compress, limit or sag; bouncy or twitchy gain; notes that swell in |
| [Thump](#thump) | Other | Amount / Pitch | Puts a low, tuned drop under every hit: weight for a thin kick, in the project's key |
| [Tone Ring](#tone-ring) | Filter | Note / Ring | Pad only. A string resonator you slide through a scale on the project's root: each new note pings, then rings (five plugins: Minor, Major, Penta, Dorian, Key) |
| [Twin Drive](#twin-drive) | Amp/Cabinet | A Drive / B Fuzz | An overdrive and a fuzz: chained either way, side by side, or ring-multiplied |
| [Vista Chorus](#vista-chorus) | Modulation | Depth / Speed | Wide three-voice chorus that keeps the lows centered |
| [Vowel](#vowel) | Filter | Vowel / Size | A formant filter: slides through A, E, I, O and U so drums and synths talk |
| [Warm Strip](#warm-strip) | Amp/Cabinet | Drive / Freq | A channel strip for colour: tape or tube drive, a low- or high-pass filter, and a one-knob compressor |
| [Worn Copy](#worn-copy) | Multi | Wow / Failure | Tape copied until it falls apart: wow, flutter, saturation, failures, four machines, and a tape stop |

---

## Effect reference

A few conventions that apply everywhere:

- **Controls come in the same order on every insert.** On the track FX screen, the first two knobs are always the effect's X and Y, so what you perform with on the pad is also where you reach first on the track. Knobs 3 to 7 (the rest of the top row) are the core of the sound. The second row starts with the shaping and character controls, then Mix, then the LFO where there is one, so it's in the same place on every effect that has it. The last knob (row 3) holds the one control you'll touch least. The exceptions: Ring Bank and Band Stack keep their bands first, Precision EQ starts with Preset, and where Y is Mix (Abyss Verb, Iron Verb) it's at knob 2. The tables below are in this order.
- **MIDI FX controls come in one order too:** what it plays and when, then how much, then the latching buttons, then the hold buttons. Where there's one control you'd ride while playing (Life's Evolve, Multi Motion's Amount), it's first.
- **One name for one idea.** Width is stereo width, HPF and LPF are the cuts, Output is the level out, Sens is how easily something triggers, In Key follows the project's key, Trig is what starts an event, Gate is a note's length, Loose is uneven timing, and Freeze is always the button that holds what's in an effect.
- **Defaults are starting points you can hear.** Every effect changes the sound the moment you add it, without jumping much in level, and as a Live FX everything but X and Y stays at these settings. The EQs start on a preset; set Preset to Off for a flat start.
- **Mix** blends dry and wet. On the delays and reverbs, the dry signal stays at full level up to 50% and the wet reaches full level at 50%, so 50% means "both at full".
- **Speed in steps** (Dusk LP, Comb Tine) means sequencer steps (16th notes) per LFO cycle, so 16 = one bar. It follows the tempo.
- **Phase** (Dusk LP, Comb Tine, Freq Drift): *Off* lets the LFO run free. 0/90/180/270 restart it at that point on every note (inserts only).
- **Key Trk** (Comb Tine, Dusk LP, Morph Filter): moves the tuning or cutoff with the notes on the track. C4 plays the knob's value as set; 100% follows the keyboard exactly. Inserts only.
- **Duck** (the four reverbs, Petal Echo): dips the wet while you play and lets it come up in the gaps. At 100% a full-level input takes it down about 19 dB; it falls back over about 250 ms.
- **Env** (Dusk LP, Comb Tine, Freq Drift, Phase Blend): the input's level moves the effect's main control (the cutoff, tuning, shift or notches), from −48 dB (none) to −6 dB (all of it): an auto-wah. Negative moves it the other way.
- **Buttons** (inserts only): some controls are buttons, in a row under the knobs on the Track FX screen. A *latching* button flips each time you press it and is saved with the project, like a knob. A *hold* button is on only while you hold it, and is never saved. The pad can't reach buttons, so as a Live FX they stay off (or at their default). The tables list them after the knobs.
- **Freeze** (the four reverbs, Petal Echo, Echo Memory): a latching button. It holds what's in the effect and stops taking new input. On the reverbs and Petal Echo it only holds while the effect is engaged; as a Live FX, letting go of the pad lets the tail ring out as usual.
- **Wet** (the four reverbs): a hold button that takes the mix all wet, for a wash out of a part.
- **Runaway** (Petal Echo, Step Echo, Clock Shift): a hold button that takes the feedback to its top, so the echoes build; let go and they decay.
- **The project's key:** Tone Ring and Six String follow it by themselves. Ring Bank and Comb Tine have an **In Key** button that tunes them to it, Harmony and Thump have one that keeps their notes in it, and Grain Shift's Scale has a Key choice. A chromatic project leaves them as they were.
- **Sync** (Phase Blend, Spiral Flange, Vista Chorus): locks the LFO or sweep to the song, from 4 bars down to a 16th. While the song plays it sits at the same place in the bar every time; stopped, it runs on at the synced rate.
- **The mod LFO** (eleven effects: Kit Glitch, Clock Shift, Crease Filter, Crumble, Data Rot, Echo Memory, Grit Forge, Morph Filter, Ring Bank, Step Echo and Twin Drive): see [below](#the-mod-lfo).
- **Preset** (the two EQs): a ready-made curve laid on top of the knobs, with Amount for how much. A plugin can't move its own knobs (the bento owns them), so the preset adds to them rather than setting them.
- **Sleep:** with no input above −80 dB for long enough that nothing is left ringing inside, an effect skips its work and passes the dry signal through, so silent tracks cost next to nothing. It wakes in the same block audio arrives. Worn Copy and Needle Drop don't sleep while their noise controls are up, since the hiss is part of the sound.
- **Safety limiter:** every output goes through a soft limiter that does nothing below 0.9 and never passes 1.5. That's why a screaming resonance or a +18 dB boost can't hurt your ears or knock the plugin offline (the bento turns off any plugin whose output goes non-finite).

### Kit Glitch

The drum glitcher. It cuts the audio into steps on the song's grid. At the start of each step it rolls dice: glitch this step or not, and if so, how. The possible events are a **stutter** (2 to 8 repeats, or a repeat of the previous step), a **reverse**, a **pitch jump** (an octave down, a fifth up, two octaves up and so on), a **tape stop**, a **gate** chop, or **crush**. Glitch sets how often and how hard; Chaos sets the flavor.

| Control | Range | Default | What it does |
|---|---|---|---|
| Glitch | 0–100% | 50% | **X.** 0 passes audio untouched. Low values give an occasional repeat or reverse; high values glitch almost every step with fast ratchets, accelerating rolls and grit |
| Chaos | 0–100% | 40% | **Y.** Low is rhythmic (stutters, gates); high is wild (reverses, pitch, tape stops, crush) |
| Grid | 1/8, 1/16, 1/32 | 1/16 | Step size. 1/8 needs about 91 BPM or faster and 1/16 about 46 BPM; slower than that, the step halves so it fits in memory |
| Pattern | Free, A–H | A | A–H make the dice repeat every two bars, so a glitch pattern plays the same way each time; each letter is a different pattern. *Free* never repeats |
| Trig | Grid, Hits, Touch | Grid | What starts the steps. Grid: the song's grid. Hits: each note on the track starts a fresh step, so stutters catch the drums' attacks (inserts; as a Live FX it stays on Grid). Touch: the pattern starts the moment you press the pad |
| Mix | 0–100% | 100% | Dry/wet |
| LFO Dest, Amt, Rate, Sync, Wave | see [the mod LFO](#the-mod-lfo) | Off | Dest can be: Glitch, Chaos, Mix |
| Repeat | Button (hold) | Off | A beat repeat. While you hold it, the last step's worth of audio loops, every step, from the moment you press. It stops recording while held, so the loop stays the same however long you hold it |
| Smash | Button (hold) | Off | While you hold it, Glitch goes all the way up |
| Rewind | Button (hold) | Off | While you hold it, the last third of a second plays backwards, round and round, and nothing new is recorded. Let go and it's back to the live sound. Hit it at the end of a bar for a reverse into the next |

**New in 1.2:** each stutter repeat crossfades from the last one over 1.5 ms, so ratchets sound like cuts rather than clicks smoothed over.

*Tip:* as an insert on a drum track, set Pattern to a letter and Glitch around 30%. You get a fill that repeats the same way every two bars.

### The mod LFO

Eleven effects have an LFO that can move one of their own controls: Kit Glitch, Clock Shift, Crease Filter, Crumble, Data Rot, Echo Memory, Grit Forge, Morph Filter, Ring Bank, Step Echo and Twin Drive. Those are the ones where a moving control opens up sounds the knobs alone can't reach. The others either move by themselves already (their own LFO, wow or pattern), are reverbs or dynamics where an LFO mostly just wobbled Mix, or are pad-only. Its five controls sit together after Mix, in the order you set them up: Dest, Amt, Rate, Sync, Wave. It's off until you pick a Dest and turn up Amt.

| Control | Range | Default | What it does |
|---|---|---|---|
| LFO Dest | Off, then the effect's own controls | Off | What it moves. Each effect's list is in its table below |
| LFO Amt | −100 to +100% | 0% | At 100% it swings the control half its range either way (in octaves for frequencies and other exponential controls), stopping at the range's ends. Negative flips it |
| LFO Rate | 0.02–10 Hz | 1 Hz | Speed, when Sync is Off |
| LFO Sync | Off, 4 bar, 2 bar, 1 bar, 1/2, 1/4, 1/8, 1/16 | Off | One cycle per note value. While the song plays it sits at the same place in the bar every time |
| LFO Wave | Sine, Tri, Saw, Ramp, Square, S&H | Sine | S&H holds a new random value each cycle. Ring Bank adds Env, an envelope follower. |

It works like turning the knob: the effect runs exactly as if you'd moved that control, once a block (every 2.7 ms). Most effects smooth their controls, so it glides; a few (Crease Filter's and Grit Forge's filters) step at that rate, which you may hear on fast, deep sweeps. Controls that would click or warble when moved (pre-delays, Abyss Verb's Decay, Iron Verb's Size, Grain Shift's Window, the Key Trk controls) aren't on the lists. Neither are choice controls; to change those on the pad, use the X/Y assignment instead.

It costs about 0.2–0.5% of the CPU budget at most, and about 1.3 KB of code per effect (see [Memory, CPU and limits](#memory-cpu-and-limits)).

### Abyss Verb

One reverb from small rooms to vast halls. **Decay** sets both how long it rings and how big the space sounds: under about 3 s the network's delay lines shrink, so short settings sound like a room rather than a clipped hall.

| Control | Range | Default | What it does |
|---|---|---|---|
| Decay | 0.2–30 s | 2.5 s | **X.** Time to fall 60 dB, and the size of the space |
| Mix | 0–100% | 40% | **Y.** Dry/wet. Past 50%, as the dry fades out, the wet gets a makeup by Decay, so short tails at full wet don't drop away |
| Pre | 0–150 ms | 15 ms | Pre-delay before the reverb starts |
| Early | 0–100% | 30% | Six early reflections, panned, spread with the space's size (7 to 49 ms after the pre-delay at full size). Below 0.5 s of Decay they come in by themselves, to give a small room its walls |
| Tr Freq | 500 Hz–16 kHz | 4 kHz | Where the tail's treble damping starts |
| Treble | 0–100% | 50% | How much treble above Tr Freq survives each pass. 100% keeps it bright; lower is darker |
| HPF | 20 Hz–2 kHz | 60 Hz | High-pass on what goes into the reverb (keeps kicks and bass out of the tail) |
| LPF | 500 Hz–20 kHz | 12 kHz | Low-pass on what goes in (the reverb itself stops at about 5 kHz, so settings above 4.5 kHz all sound the same) |
| Mod | 0–100% | 25% | Slowly moves two of the delay lines, which smooths the metallic ring long tails can get |
| Width | 0–150% | 100% | The tail's stereo width: 0 is mono, 150% is about as wide as it gets (the tail's left and right stop correlating) |
| Duck | 0–100% | 0% | Dips the tail while you play and lets it bloom in the gaps (about 14 dB down at 100% under a drum mix) |
| Freeze | Button (latches) | Off | Holds the tail: no loss, no new input (see the conventions above) |
| Wet | Button (hold) | Off | While you hold it, the mix goes all wet and the dry drops out: a wash to end a phrase on. Let go and it's back at Mix |

**New in 1.2:** below 0.5 s of Decay, two early reflections fade in, so the shortest settings sound like a room with walls rather than a short tail.

### Band Stack

Eight bands, each with its own level: a low shelf at 60 Hz, six bells (115 Hz to 2.6 kHz), a high shelf at 5 kHz. The bands are in series, not side by side, so 100% everywhere is perfectly flat. Pulling a band down cuts it by up to 40 dB (50% is −6 dB).

| Control | Range | Default | What it does |
|---|---|---|---|
| 60 … 5k (8 knobs) | 0–100% | 100% | Level of each band, labeled by its center frequency |
| Shift | −1 to +1 octave | 0 | **X.** Moves every band down or up together |
| Mix | 0–100% | 100% | **Y.** Dry/wet |
| Focus | 0–100% | 50% | How narrow the six bells are (Q 0.7 to 2.8; 50% is 1.4, as before). Low for broad tone shaping, high to pick out single bands |
| Preset | Off, Radio, Phone, Megaphone, Bass Cut, Dark, Scoop, Lo-Fi | Radio | A ready-made shape laid on top of the band knobs (the bento owns the knobs, so a preset can't move them): each band's level is the knob's times the preset's, and the preset makes up most of the level it takes away. Pull a knob down and it still cuts on top. Off is the knobs alone |
| Amount | 0–100% | 100% | How much of the preset: 0 is none, 100% all of it |

*Tip:* telephone voice: 60, 115, 215 and 5k at 0–5%, and 2.6k at 30%.

### Bloom Field

A sampler that listens. Every time a new note starts, two things happen: the note gets caught and **blooms into a pad** that holds under what you play next (Pad), and its **first moment repeats** until the next note cuts it off (Glitch). Play a chord, and the chord keeps sounding as a soft pad; play the next one, and the pad turns into it.

How it hears a note: a fast level follower against a slow one. When the fast one jumps past the slow one by enough, that's a new note. Sens sets how big the jump has to be and how quiet a note can be and still count.

The pad waits 25 ms after the note starts (so the attack doesn't end up in it), records the next 107 ms, then plays that back as two crossfading 50 ms grains from random places in the recording. That's why it sustains without a loop you can hear. Each new pad fades in over Swell while the last one fades out. Glitch records each note from its start for Size, then repeats it. While it's recording, the dry sound carries the note, so you never hear it twice at once.

| Control | Range | Default | What it does |
|---|---|---|---|
| Pad | 0–100% | 70% | **X.** The pad's level |
| Glitch | 0–100% | 0% | **Y.** The repeats' level |
| Size | 20–235 ms | 120 ms | How much of each note's start repeats |
| Sens | 0–100% | 50% | How easily it hears a new note: up hears smaller jumps (down to 1.3×) and quieter notes (down to −60 dB) |
| Octave | Down, Off, Up | Off | Plays the pad an octave down or up |
| Swell | 10 ms–3 s | 300 ms | How long each new pad takes to fade in (and the last one to fade out) |
| Sustain | 0–100% | 80% | How long the pad and the repeats hold: 0.2 s to fall 60 dB at 0%, 20 s just below 100%, forever at 100% |
| Error | 0–100% | 0% | Mistakes: grains detuned (up to a semitone) and reversed; repeats played backwards, at half speed, cut short, started somewhere else, or skipped |
| Texture | −100–100% | 0% | Left: fewer bits, down to 4. Right: gritty drive |
| Tone | 0–100% | 100% | A low-pass on the pad, from wide open (100%) down to 1 kHz |
| Detune | 0–100% | 0% | Plays the pad's two grains up to 25 cents apart, so it chorus-beats against itself |
| Mix | 0–100% | 50% | Dry and wet (the pad plus the repeats) |
| Width | 0–100% | 50% | Pans each grain somewhere random, for width (even from a mono source) |
| Hold | Button (latches) | Off | Stops listening: what it has stays, whatever you play |

It records and plays at 24 kHz, so the pad and the repeats stop at about 11 kHz. Memory is the limit on Size: two pad recordings and two glitch recordings (one plays while the next records) take the whole 64 KB.

### Clock Shift

A delay and a micro-looper that share one clock. The memory is a line of cells written at the clock's rate, so the clock sets everything: halve it and every time in the line doubles and whatever's already in it drops an octave, like slowing a tape. Lower clocks are also grainier, since each cell averages more of the input.

| Control | Range | Default | What it does |
|---|---|---|---|
| Clock | 48k … 2k (13 steps: octaves, with fifths and fourths between) | 16k | **X.** The memory's clock. Down is longer, lower and grainier |
| Fdbk | 0–100% | 45% | **Y.** Feedback, through Tone and a soft clip |
| Glide | 0–100% | 30% | How fast the clock reaches a new step. 0 jumps; higher swoops like a tape slowing |
| Time | 2–100% | 35% | The echo, as a share of the line: the line is 0.34 s at 48k, 1 s at 16k and 8 s at 2k, so lower clocks give longer echoes |
| Length | 2–100% | 25% | Loop length, as a share of the line |
| Play | Forward, Reverse, Half, Double, Half Rev | Forward | How the loop plays. Half and Double are an octave down and up |
| Tone | 500 Hz–16 kHz | 6 kHz | Low-pass on the echoes |
| Mix | 0–100% | 40% | Dry/wet |
| LFO Dest, Amt, Rate, Sync, Wave | see [the mod LFO](#the-mod-lfo) | Off | Dest can be: Clock, Glide, Time, Fdbk, Length, Tone, Mix |
| Loop | Button (latches) | Off | *On:* stops writing and plays the last Length of the line round and round, with a short crossfade at the seam |
| Runaway | Button (hold) | Off | While you hold it, the feedback goes all the way up and the echoes build. Let go and they decay at Fdbk |

### Cloud Verb

A lush, slowly shifting reverb for long, smeared tails: the huge ambient kind. It's one engine in two plugins, one per context, so the Live FX gets the bigger memory:

| Plugin | Where | Memory | Longest lines | Pre-delay |
|---|---|---|---|---|
| **Cloud Verb** | Live FX only | 150 KB | 680 ms | 10–60 ms (set by Space) |
| **Cloud Lite** | Track insert only | 60 KB | 170 ms | up to 150 ms |

They share an engine and Bloom, and sound the same at small sizes; Cloud Lite just can't get as big. As a Live FX only X and Y ever move, so **Cloud Verb has just two controls**, each moving several of the engine's at once. **Cloud Lite has all of them**, since an insert's knobs are all in reach. The engine is an 8-line feedback delay network at 12 kHz, like Abyss Verb, with every line read at a slowly moving point on its own sine. That keeps nudging the network's resonances by a few cents, so a long tail shimmers instead of ringing. (Abyss Verb moves two of its eight lines.) Three long allpass filters in front, 123 to 341 ms, smear a hit into a slow swell for Bloom.

**Cloud Verb** (on the pad):

| Control | Range | Default | What it does |
|---|---|---|---|
| Space | 0–100% | 50% | **X.** How big and how long, together: Size 30 to 100% (the far right uses all 680 ms), Decay 1.5 to 40 s (measured 1.4 to 40.6), Pre 10 to 60 ms, and the tail a little darker as it grows |
| Bloom | 0–100% | 50% | **Y.** The cloud: Bloom 0 to 100% (the reverb's peak moves from 0.3 to 0.8 s after a hit), Mod 30 to 80% with it, and Mix 30 to 55%, so it swells into the mix as you push up |

**Cloud Lite** (on a track):

| Control | Range | Default | What it does |
|---|---|---|---|
| Decay | 0.3–60 s | 6 s | **X.** How long the tail lasts (to −60 dB). It's set for the time you hear, so a darker Tone doesn't shorten it |
| Bloom | 0–100% | 50% | **Y.** From a clear attack (0) to all swell: at 100%, a hit's reverb peaks about 0.85 s later instead of 0.2 s |
| Size | 0–100% | 60% | How big the space is: the lines' lengths, as a share of what the plugin's memory allows. The level holds as it changes |
| Pre | 0–150 ms | 20 ms | Pre-delay before the reverb starts |
| Mod | 0–100% | 50% | How far the lines' reads move, up to 1.5 ms either way. At 0 the tail rings like a plain network; up, it turns to a smooth cloud |
| Speed | 0.05–3 Hz | 0.5 Hz | How fast they move. Each line runs at its own multiple of this, so they never line up. Fast and deep is a chorused, seasick wash |
| Tone | 0–100% | 50% | How much treble survives each pass. Down is dark and soft, up is bright and airy |
| HPF | 20–1000 Hz | 120 Hz | High-pass on what goes in, to keep the low end out of the wash |
| Duck | 0–100% | 0% | Dips the tail while you play and lets it bloom in the gaps |
| Freeze | Button (latches) | Off | Holds the tail (no loss, no new input) while engaged |
| Mix | 0–100% | 35% | Dry/wet; the dry stays full up to 50% |
| Width | 0–100% | 100% | The tail's stereo width, from mono to full |
| Wet | Button (hold) | Off | While you hold it, the mix goes all wet and the dry drops out: a wash to end a phrase on. Let go and it's back at Mix |

Cloud Verb rings out after you let go of the pad, shortened to 4 s at most.

### Comb Tine

A deep, lo-fi comb filter tuned to a pitch. It's a feedback comb and a feed-forward comb on the same delay: the feedback makes the peaks at the pitch's harmonics ring, and the feed-forward digs the notches between them, so the whole spectrum is carved into teeth (at the defaults, peaks stand nearly 40 dB above the notches). **Plus** rings like a plucked string; **Minus** sounds hollow and an octave lower. Left and right can be detuned apart, and an LFO can bend the tuning.

It's lo-fi on purpose, which also keeps it light on the CPU. The comb runs at half the sample rate on whole-sample delays, like an old sampler's: low and middle pitches tune within a cent or two, and high ones land in small steps (2.5 kHz plays about 70 cents flat; 4 kHz is exact). Each comb sample is held for two output frames, which adds a little grit up top. When the pitch moves, the delay slides toward its new length instead of jumping, so sweeps bend rather than click.

A deep comb takes out everything between its teeth, so drums and bass get quieter and thinner; for more body, lower Fdbk or bring in some dry with Mix.

| Control | Range | Default | What it does |
|---|---|---|---|
| Freq | 20 Hz–4 kHz | 220 Hz | **X.** The tuned pitch |
| Fdbk | 0–99% | 85% | **Y.** How deep the comb is and how long it rings. Level stays about even as you turn it up; a soft saturator keeps the highest settings in check |
| Detune | 0–100% | 10% | Left and right pulled apart, up to a semitone |
| LPF | 200 Hz–20 kHz | 20 kHz | Low-pass inside the feedback: lower is a duller, woodier ring. At 20 kHz it's off |
| Low | 20 Hz–1 kHz | 20 Hz | Everything below this stays out of the comb and dry, so a kick keeps its weight while the top rings. At 20 Hz it's off |
| Env | −100 to +100% | 0% | The input's level moves the tuning, up to an octave either way |
| Key Trk | 0–100% | 0% | Tuning follows the track's notes (inserts) |
| Sign | Plus, Minus | Plus | Polarity: string-like (peaks at the pitch's harmonics) or hollow (peaks between them, an octave lower) |
| Bits | 4–16 | 16 | Stores the comb's line at fewer bits, for grit in the ringing. 16 is clean |
| Speed | 0.125–64 steps | 8 | LFO cycle length, in steps |
| Depth | 0–100% | 0% | How far the LFO bends the tuning (up to an octave) |
| Shape | Sine, Tri, Saw, Ramp, Square, S&H | Sine | The built-in LFO's wave |
| Phase | Off, 0, 90, 180, 270 | Off | LFO restart point on each note (insert) |
| Mix | 0–100% | 100% | Dry/wet. Any dry signal fills the notches, so less than 100% softens the comb |
| In Key | Button (latches) | Off | Tunes the comb to the nearest note in the project's key, after Key Trk, Env and the LFO, so it can move and still land on the scale |

### Crease Filter

A wavefolder between a high-pass and a resonant filter, with distortion at the end. Folding bends the waveform's peaks back on themselves, which adds bright overtones; the filter then shapes them. The output turns down as Fold goes up, because folding on its own pushes everything toward full scale.

| Control | Range | Default | What it does |
|---|---|---|---|
| Fold | 0–100% | 30% | **X.** Fold amount; 0 is clean |
| Freq | 20 Hz–20 kHz | 3 kHz | **Y.** Filter cutoff |
| Reso | 0–100% | 20% | Filter resonance |
| Type | LP 4, LP 2, BP 2, HP 2, LP Notch, Notch, Two Notch, Off | LP 4 | Filter mode. *LP Notch* is a low-pass with a notch an octave above; *Two Notch* puts notches at Freq and an octave up |
| Dist | 0–100% | 0% | Distortion after the filter |
| Input | −12 to +18 dB | 0 dB | Level into the folder; more level means more folds |
| Output | −24 to +6 dB | −7 dB | Level into the filter |
| HPF | 20 Hz–2 kHz | 20 Hz | High-pass before the folder (folding lows makes mud) |
| LFO Dest, Amt, Rate, Sync, Wave | see [the mod LFO](#the-mod-lfo) | Off | Dest can be: Freq, Reso, Fold, Dist, HPF, Input, Output |

**New in 1.2:** no new controls, but it's 30% lighter: the filter type is chosen once a block, and the folder is skipped at Fold 0. I tried an anti-aliased triangle folder here; it aliased far more than this sine folder's smooth folds, so the sine stays and the sound is unchanged.

### Crumble

The lo-fi box. In order: stutter (Stutter) → overdrive → sample-rate and bit reduction → ring mod → drop-outs. Stutter and Drop roll dice on the song's grid and fade over 1.5 ms, so they cut cleanly without clicks.

| Control | Range | Default | What it does |
|---|---|---|---|
| Rate Div | 1–64 | 4 | **X.** Sample-rate reduction: each sample is held this many frames |
| Bits | 1–16 | 6 | Bit depth, now continuous (6.5 sits between 6 and 7 bits), so it sweeps smoothly. 16 is clean; 4 and below is crunchy |
| Drive | 0–100% | 0% | Overdrive before the crushing |
| Curve | Linear, mu-law | Linear | The quantizer. mu-law spends its steps on quiet sounds, like 8-bit samplers and phone lines: quiet tails stay, loud parts grit. It holds each value for at least 2 frames (Rate Div 2), to keep the CPU down |
| Dither | 0–100% | 0% | Noise before the quantizer: trades the buzzy edge of low bit depths for hiss |
| Rate | 1 Hz–5 kHz | 220 Hz | Ring-mod frequency |
| Ring | 0–100% | 0% | Ring-mod depth |
| Drop | 0–100% | 0% | How often the audio cuts out, and for how long (1 to 4 32nds) |
| Stutter | 0–100% | 0% | Chance of a stutter on each slice: the last slice repeats once or twice (once for slices over about 110 ms, which is all the memory allows) |
| St Time | 1/32, 1/16, 1/8, Rand | 1/16 | Stutter slice length. Slices are capped at about 170 ms, so 1/16 shortens below about 89 BPM and 1/8 below about 178 BPM |
| LFO Dest, Amt, Rate, Sync, Wave | see [the mod LFO](#the-mod-lfo) | Off | Dest can be: Bits, Rate Div, Drive, Ring, Rate, Drop, Stutter, Dither |
| Hold | Button (hold) | Off | While you hold it, every slice stutters (Stutter at 100%), at St Time's length |

On the pad, **Y** is Bits.

### Data Rot

The sound of audio squeezed too hard: a low-bitrate MP3, a video call breaking up. It works the way a codec loses sound. Every frame it measures eight bands (120 Hz to 9 kHz) and drops the ones much quieter than the loudest, so which bands survive flickers from frame to frame. That flicker is the sparkle. The bands work on the middle of the stereo image; the sides follow their average.

| Control | Range | Default | What it does |
|---|---|---|---|
| Loss | 0–100% | 55% | **X.** How readily quieter bands get dropped. More Loss drops more |
| Drop Amt | 0–100% | 15% | **Y.** How often Packets happens |
| Speed | 3–60 ms | 20 ms | Frame length. Short is a fizzy sparkle; long is a slow, watery flicker |
| Bands | 2–8 bands | 7 | How many bands are kept, from the bottom up. Lower is a lower bitrate |
| Weight | Dark, Neutral, Bright | Neutral | Which bands it favors keeping |
| Packets | Clean, Loss, Repeat | Loss | *Loss:* drops whole frames (a bad connection). *Repeat:* replays the last frame instead (a skipping CD) |
| Mix | 0–100% | 100% | Dry/wet |
| LFO Dest, Amt, Rate, Sync, Wave | see [the mod LFO](#the-mod-lfo) | Off | Dest can be: Loss, Speed, Bands, Drop Amt, Mix |
| Inverse | Button (latches) | Off | *On:* plays only what was taken away |
| Dropout | Button (hold) | Off | While you hold it, every packet drops: the signal cuts out in frames until you let go |

### Dusk LP

A resonant 24 dB/octave low-pass with a built-in LFO. **Lag** offsets the right channel's LFO for movement across the stereo field; **Width** pulls the two cutoffs apart.

| Control | Range | Default | What it does |
|---|---|---|---|
| Freq | 20 Hz–20 kHz | 1.2 kHz | **X.** Cutoff |
| Reso | 0–100% | 30% | **Y.** Resonance, up to the edge of self-oscillation |
| Drive | 0–100% | 0% | Saturates the input and the resonance itself, so the resonance growls and compresses on loud material instead of just getting louder |
| Env | −100 to +100% | 0% | The input's level opens the cutoff, up to 4 octaves: an auto-wah. Negative closes it on hits |
| Key Trk | 0–100% | 0% | Cutoff follows the track's notes (inserts) |
| Speed | 0.125–64 steps | 4 | LFO cycle length, in steps |
| Depth | −100% to +100% | 0% | LFO sweep, up to ±4 octaves. Negative flips the direction |
| Shape | Sine, Tri, Saw, Ramp, Square, S&H | Sine | The LFO's wave. S&H holds a new random value each cycle |
| Phase | Off, 0, 90, 180, 270 | Off | LFO restart point on each note (insert) |
| Lag | 0–100% | 0% | Right channel's LFO offset, up to half a cycle |
| Width | −100% to +100% | 0% | Left and right cutoffs pulled apart, up to an octave |

### Echo Memory

A delay with a memory. Everything you play goes into the last 2.7 seconds of memory (8-bit mu-law at 24 kHz, the grain of an old sampler), and the echoes are fragments pulled from anywhere in it. Each fragment is Time long and overlaps the next by half, so they join smoothly. The two sides pick their fragments separately.

| Control | Range | Default | What it does |
|---|---|---|---|
| Scan | 0–100% | 25% | **X.** How far back the fragments start. At 0 it's a plain delay of Time; up, it reaches back to the oldest moment it holds |
| Collect | 0–100% | 50% | **Y.** Writes the echoes back into the memory with what you play, so they echo again and the past builds on itself |
| Time | 20–1000 ms | 300 ms | Fragment length, and the echo time when Scan is 0 |
| Spread | 0–100% | 30% | How far each fragment's start wanders at random, and how far the two sides drift apart |
| Modify | Off, Reverse, Oct Up, Oct Down, Stutter, Random | Off | How each fragment plays. Stutter plays each start twice; Random picks one of the four per fragment |
| Drift | 0–100% | 20% | The Scan point wanders slowly on its own |
| Tone | 800 Hz–11 kHz | 6 kHz | Low-pass on the echoes |
| Mix | 0–100% | 40% | Dry/wet |
| LFO Dest, Amt, Rate, Sync, Wave | see [the mod LFO](#the-mod-lfo) | Off | Dest can be: Time, Scan, Spread, Collect, Drift, Tone, Mix |
| Freeze | Button (latches) | Off | The memory stops recording. The fragments keep pulling from what it holds, for as long as it's on |

### Freq Drift

A frequency shifter. Unlike a pitch shifter, it moves every frequency by the same number of Hz, so harmonics stop lining up. Small shifts give slow phasing and beating; big ones sound metallic and clangy. Under the hood, a pair of allpass chains splits the signal into two copies 90° apart, and mixing those with a sine and a cosine gives the shifted sound. The mirror image is suppressed by about 50 dB.

| Control | Range | Default | What it does |
|---|---|---|---|
| Shift | −100% to +100% | 10% | **X.** The shift. The knob is curved for fine control near zero: 10% ≈ 2.5 Hz, 34% ≈ 100 Hz, 50% ≈ 310 Hz, 100% = 2.5 kHz. Negative shifts down |
| Alt | 0–100% | 0% | **Y.** Blends to the opposite shift (up becomes down). Halfway gives ring-mod-like tones |
| Fdbk | 0–95% | 0% | Sends the shifted sound back in, so each pass shifts again: the classic spiraling, endlessly climbing or falling sound |
| Width | −100% to +100% | 0% | Left and right shifted apart, up to 50 Hz (slow stereo swirl) |
| Env | −100 to +100% | 0% | The input's level moves the shift, up to 500 Hz either way |
| Speed | 0.02–20 Hz | 0.3 Hz | LFO speed |
| Depth | 0–100% | 0% | LFO swing on the shift, up to ±200 Hz |
| Shape | Sine, Tri, Saw, Ramp, Square, S&H | Sine | The LFO's wave |
| Phase | Off, 0, 90, 180, 270 | Off | LFO restart point on each note (insert) |
| Lag | 0–100% | 0% | Right channel's LFO offset |
| Mix | 0–100% | 100% | Dry/wet |

### Grain Shift

A granular pitch shifter. Two read heads move through a delay line at the new speed, half a grain apart. Each fades in and out over its grain, so the jump back is never heard. Feedback sends the shifted sound back in to be shifted again, which makes climbing or falling cascades.

| Control | Range | Default | What it does |
|---|---|---|---|
| Tune | −24 to +24 semitones | +7 | **X.** The shift |
| Fdbk | 0–95% | 0% | **Y.** Feedback: cascades of fifths, octaves and so on |
| Window | 10–200 ms | 60 ms | Grain length: short is tight and buzzy, long is smooth and smeared |
| Spray | 0–100% | 0% | Starts each grain at a random extra delay, smearing the pitch into a cloud |
| Scale | Chrom, Major, Minor, Penta, Key | Chrom | Snaps the shift (Tune plus Mod) to the scale's nearest interval, so the Mod LFO steps through notes instead of sliding. Key uses the project's scale |
| Mod | 0–100% | 0% | LFO on the pitch, up to ±1 semitone (detune and vibrato) |
| Speed | 0.05–10 Hz | 0.5 Hz | LFO speed |
| Width | 0–100% | 0% | Pans each grain somewhere random as it starts, so the shifted sound scatters across the stereo field |
| HPF | 20 Hz–4 kHz | 20 Hz | High-pass on the wet sound |
| LPF | 200 Hz–20 kHz | 20 kHz | Low-pass on the wet sound (tames octave-up fizz) |
| Mix | 0–100% | 50% | Dry/wet |
| Reverse | Button (latches) | Off | Plays each grain backwards |

### Grit Forge

Distortion with character. In order: overdrive → blend toward the full-wave rectified signal (an octave-up buzz) → output low-pass. Noise goes through its own resonant filter and is multiplied by the distorted signal, so hiss and crackle only sound while the input does.

| Control | Range | Default | What it does |
|---|---|---|---|
| Drive | 0–100% | 40% | **X.** Overdrive (gain up to about 40×). The level is matched as you turn it, so at ordinary levels it stays within a few dB: Drive changes the tone, not the volume. Very hot input comes out a little quieter, as distortion does |
| Rectify | 0–100% | 0% | **Y.** Blend toward the rectified signal. A measured trim by Drive and Rectify keeps the level steady (rectifying otherwise lost up to 12 dB) |
| Bias | 0–100% | 0% | Pushes the wave off center into the saturator: even harmonics, and at the top a sputtering, gated edge like a dying fuzz |
| HPF | −100% to +100% | 0% | High-pass from 20 Hz up to 2.5 kHz. Negative puts it **before** the distortion (tighter, less mud); positive puts it **after** (thinner) |
| LPF | 200 Hz–20 kHz | 12 kHz | Output low-pass (tames fizz) |
| Noise | 0–100% | 0% | Level of the signal-following noise |
| N Freq | 100 Hz–16 kHz | 4 kHz | The noise filter's cutoff |
| N Reso | 0–100% | 30% | The noise filter's resonance |
| Mix | 0–100% | 100% | Dry/wet |
| LFO Dest, Amt, Rate, Sync, Wave | see [the mod LFO](#the-mod-lfo) | Off | Dest can be: Drive, Rectify, Bias, LPF, HPF, Noise, N Freq, N Reso, Mix |

**New in 1.2:** the drive's saturator is anti-aliased, so heavy drive on high notes stays clean instead of folding into inharmonic grit (about 10 dB less aliasing at full drive).

### Halo Rise

A shimmer reverb. A pitch shifter sits in the reverb's feedback, so every pass round the tail can come back an octave (or a fifth) higher, and held notes turn into a rising halo.

Under the hood: the input goes through a pre-delay and two diffusers into a four-line feedback delay network. The pitch shifter (two crossfading read heads, 62 ms apart) feeds back into it. Rise picks what goes into the shifter. At 0 it's the input, so you get one shifted layer under a normal tail. At 100% it's the tail itself, so each pass climbs again. The shifter's input is band-limited, and its output is soft-clipped, so a long climb can't run away.

| Control | Range | Default | What it does |
|---|---|---|---|
| Shimmer | 0–100% | 50% | **X.** How much of the shifted sound goes back in |
| Decay | 0.5–20 s | 5 s | **Y.** Time for the tail to fall 60 dB |
| Rise | 0–100% | 60% | What gets shifted: the input (0%, one layer) through to the tail itself (100%, climbs every pass) |
| Interval | Octave, Fifth, Oct+Fifth, Down Oct | Octave | How far each pass shifts |
| Size | 40–100% | 85% | The space's size (the network's line lengths) |
| Tone | 1–11 kHz | 6 kHz | Damping inside the tail: lower is darker and makes the climb fade sooner |
| HPF | 20 Hz–1 kHz | 150 Hz | Takes the lows out of what goes in, so the tail doesn't get muddy |
| Pre | 0–150 ms | 20 ms | Pre-delay |
| Detune | 0–100% | 0% | The shimmer drifts up to 30 cents either way, so each pass comes back slightly off and the halo choruses against the tail |
| Mod | 0–100% | 40% | Moves two of the lines slowly, so long tails don't ring |
| Width | 0–100% | 100% | The reverb's stereo width; 0 is mono |
| Duck | 0–100% | 0% | Dips the tail while you play and lets it bloom in the gaps |
| Mix | 0–100% | 35% | Dry and wet |
| Freeze | Button (latches) | Off | Holds the tail (no new input, no damping, no shimmer) while it's engaged |
| Wet | Button (hold) | Off | While you hold it, the mix goes all wet and the dry drops out: a wash to end a phrase on. Let go and it's back at Mix |

The network runs at 12 kHz like the other reverbs here, so the plain tail stops at about 5 kHz. The shimmer runs at 24 kHz and also goes straight to the output, so the halo keeps its sparkle up to about 10 kHz. As a Live FX it rings out after you let go, with the decay capped at 3 s.

### Harmony

Adds one or two voices above or below what's playing: a third, a fifth, an octave. With In Key on they follow the project's scale, so a lead becomes a duet or a trio that stays in key.

| Control | Range | Default | What it does |
|---|---|---|---|
| Amount | 0–100% | 60% | **X.** How loud the voices are |
| Voice 1 | Off, Oct Down, 6th Down, 5th Down, 4th Down, 3rd Down, 3rd Up, 4th Up, 5th Up, 6th Up, Oct Up | 3rd Up | **Y.** The first voice's interval |
| Voice 2 | the same | 5th Up | The second voice's |
| Balance | −100–100% | 0% | Leans toward voice 1 (left) or voice 2 (right) |
| Dry | 0–100% | 100% | The level of your own sound |
| Detune | 0–30 cents | 6 | Puts the voices a few cents either side of the note, so they don't sit dead on it |
| Width | 0–100% | 60% | Spreads voice 1 to the left and voice 2 to the right |
| Tone | 1–10 kHz | 6 kHz | Darkens the voices, so they sit behind you |
| Glide | 0–500 ms | 30 ms | How quickly a voice moves when its interval changes |
| Chords | Thicken, Octaves, Top Note, Rest | Thicken | What it does when the track plays more than one note at once, when no single interval can be right for all of them. *Thicken:* the voices stop harmonizing and sit a little either side of the notes, like a chorus, which suits any chord. *Octaves:* one voice an octave up, the other an octave down. *Top Note:* it harmonizes the highest note (a melody over held chords); the notes under it move by as much and may leave the key. *Rest:* the voices fade out, and come back for single notes |
| In Key | Button (latches) | On | *On:* the intervals follow the scale. A third above C is E in C major and E♭ in C minor; a third above D is F. *Off:* fixed intervals (major thirds and sixths, perfect fourths and fifths) |

**It wants to know what note you're playing.** To pick the right interval in the scale, and to shift cleanly, it reads the notes the track plays. So it's at its best as an insert on a track playing one note at a time: there the voices are on pitch and smooth. When the track plays a chord, Chords decides what happens. Without notes to read at all (as a Live FX) it takes the project's root note for the intervals, and the voices have a rougher, chorused edge, more so for wide intervals.

The voices are made from a mono sum at half the sample rate, so they're a little soft on top, and up to 30 ms behind you. It waits 85 ms after loading before the voices come in.

### Iron Verb

A bright, dense character reverb in the spirit of early digital plates, with wide-ranging controls that go from tight metal boxes to long, shimmering washes. The input runs through four diffusers into a two-branch "figure eight" tank; each branch feeds the other, and the output is tapped from several points for density and width.

| Control | Range | Default | What it does |
|---|---|---|---|
| Size | 30–100% | 80% | **X.** Scales every tank length: small is boxy and metallic, large is a plate |
| Mix | 0–100% | 40% | **Y.** Dry/wet. Past 50%, as the dry fades out, the wet gets a makeup by Size, so full wet holds its level |
| Fdbk | 0–98% | 70% | Decay (70% is about 3 s; 95% is about 13 s) |
| Bright | 0–100% | 60% | Treble in the tail (damping from 1.5 kHz up to the reverb's 5.4 kHz top; Air adds shimmer above it) |
| Pre | 0–150 ms | 10 ms | Pre-delay |
| Diffuse | 0–100% | 70% | How much the attack is smeared before the tank. Low keeps discrete echoes at the start |
| HPF | 20 Hz–1 kHz | 100 Hz | High-pass inside the tank |
| Air | 0–100% | 30% | Puts back the top the reverb's lower internal rate leaves out: lifts the tail's band above 3 kHz and adds harmonics up past 12 kHz |
| Mod | 0–100% | 30% | Slowly moves the allpasses where each branch starts, which keeps long tails from ringing |
| Gate | 0–100% | 0% (off) | The gated plate: while the input is above −30 dB the tail rings; when it stops, the tail holds for 500 ms (low settings) down to 100 ms (100%), then shuts. The 80s drum sound |
| Duck | 0–100% | 0% | Dips the tail while you play and lets it bloom in the gaps |
| Width | 0–100% | 100% | Stereo width: 0 is mono |
| Freeze | Button (latches) | Off | Holds the tank (see the conventions above) |
| Wet | Button (hold) | Off | While you hold it, the mix goes all wet and the dry drops out: a wash to end a phrase on. Let go and it's back at Mix |

### Key Warp

Every key gets its own tuning and its own habits. As an insert it hears the track's notes: each one bends the sound a little sharp or flat, by an amount that belongs to that key, and some keys glitch when you play them. It's made for synths. As a Live FX (no notes) each hit in the audio counts as a new key, so it works on the pad too.

The bend comes from a small pitch shifter, so the whole sound takes the newest key's tuning and a chord bends together. The sound comes out up to 30 ms late (15 on average), which is the shifter's reach.

| Control | Range | Default | What it does |
|---|---|---|---|
| Detune | 0–100% | 35% | **X.** How far the keys are off. With the Rand tunings, 100% is up to a semitone either way. With the others, 100% is the tuning as written, and less is partway there from equal temperament |
| Glitch | 0–100% | 25% | **Y.** How many keys glitch when you play them (in Mode: Free, how often a note does), and how fast the stutters get |
| Chaos | 0–100% | 40% | Which glitches. Low is rhythmic: stutters (the note's attack repeats 2 to 8 times) and gates (the step is chopped). High is wild: the first half of the step reversed, the step an octave up or down, and dives (the pitch starts an octave off and slides home) |
| Tuning | Rand A, Rand B, Rand C, Just, Pythag, Meantone, Quarter, Stretch | Rand A | Where each key's tuning comes from. *Rand:* every key has a random offset of its own, always the same for that key, so the keyboard has sweet and sour spots. *Just, Pythag, Meantone:* historical tunings built on the project's root. *Quarter:* the five keys between the scale's whole steps drop a quarter tone. *Stretch:* flat below middle C and sharp above, a semitone at two octaves out |
| Mode | Keys, Free | Keys | *Keys:* a key that glitches always glitches the same way, so you learn which keys bite. *Free:* every note rolls fresh dice |
| Rate | 1/8, 1/16, 1/32 | 1/16 | How long a glitch lasts, at the tempo (it halves at slow tempos to fit in memory) |
| Glide | 0–500 ms | 20 ms | How fast the tuning slides from one key's to the next |
| Drift | 0–100% | 20% | A slow wander on top, up to 15 cents |
| Width | 0–100% | 30% | Bends the left side flat and the right sharp, up to 12 cents each, for width |
| Mix | 0–100% | 100% | Dry/wet. Below 100% the dry and the bent sound beat against each other, like a chorus |
| Smash | Button (hold) | Off | While you hold it, every note glitches |
| Reroll | Button | Off | Press for a new random set: new tunings for Rand A, B and C, and new habits for every key. It goes back to the first set when the project reloads |

With Detune, Drift and Width all at 0 and no glitch playing, the sound passes straight through, untouched and with no delay.

### Morph Filter

A resonant filter that morphs smoothly from low-pass through band-pass to high-pass, with an ADSR envelope on the cutoff. As an insert, every note-on starts the envelope and its note-off releases it. A held envelope also releases by itself after 8 s, in case a note-off goes missing.

| Control | Range | Default | What it does |
|---|---|---|---|
| Freq | 20 Hz–20 kHz | 800 Hz | **X.** Cutoff |
| Type | 0–100% | 0% | **Y.** 0 = low-pass, 50% = band-pass, 100% = high-pass, with smooth morphing between. A makeup by Type and Reso keeps the in-between settings as loud as low-pass |
| Reso | 0–100% | 40% | Resonance |
| Drive | 0–100% | 0% | Saturates the input and the resonance, as in Dusk LP |
| Poles | 2, 4 | 2 | 2 is 12 dB/octave. 4 adds a second stage in front (without resonance) for 24 dB/octave |
| Env | −100% to +100% | 0% | Envelope amount, up to ±5 octaves. Negative closes the filter on each note |
| Source | Notes, Input | Notes | What drives the envelope. Notes: the ADSR. Input: the input's own level, followed with Attack and Release, for an auto-wah or a filter that opens on every hit (works as a Live FX too) |
| Key Trk | 0–100% | 0% | Cutoff follows the track's notes (inserts) |
| Attack | 0.5 ms–5 s | 5 ms | Envelope attack |
| Decay | 5 ms–10 s | 300 ms | Envelope decay |
| Sustain | 0–100% | 30% | Envelope sustain level |
| Release | 5 ms–10 s | 300 ms | Envelope release |
| LFO Dest, Amt, Rate, Sync, Wave | see [the mod LFO](#the-mod-lfo) | Off | Dest can be: Freq, Reso, Type, Env, Drive, Attack, Decay, Sustain, Release |
| Fire | Button (hold) | Off | Plays the envelope like a held note: press for attack and decay, let go for release. With it, Source: Notes works on tracks with no notes, and by hand |

### Needle Drop

A record player in a box. The input goes through a short delay whose length wanders once per turn of the record (the slow pitch drift of a disc that isn't quite centered, with a little faster flutter on top), then **Wear** (a low-pass that closes as the record gets played out, and a soft saturator on the mid), then **Width** (below 150 Hz it's always mono, as lows are cut on a record). On top sits the surface: **Crackle**, **Hiss** and **Rumble**. Pops land at random times, mostly small with the odd big one, each panned a little differently. Hiss is different on each side; rumble is the same on both (it's the motor and the bearing).

| Control | Range | Default | What it does |
|---|---|---|---|
| Wear | 0–100% | 30% | **X.** The top end closes (18 kHz down to 3 kHz) and the peaks round off |
| Crackle | 0–100% | 40% | **Y.** How loud the pops are |
| Density | 0–100% | 40% | How many: about one a second up to sixty |
| Hiss | 0–100% | 20% | Surface hiss (up to about −40 dB) |
| Rumble | 0–100% | 15% | Motor rumble, below 40 Hz (−51 dB at the default) |
| Wow | 0–100% | 20% | Pitch wander once per turn (about ±8 cents at the default), with flutter |
| Speed | 33, 45, 78 | 33 | The turntable speed: sets the wow rate (0.56, 0.75 or 1.3 Hz). 78 is also narrower and noisier, like shellac |
| Skip | 0–100% | 0% (off) | Now and then the needle jumps back a groove and plays the last turn again, one to three times, with a click at each jump; up to every other turn at 100%. The repeated turn is kept as mono at 12 kHz (all an insert's memory allows for 1.8 s), so it sounds a little dull and narrow, as a skipping record does |
| Width | 0–100% | 80% | Stereo width above 150 Hz |
| Mix | 0–100% | 100% | Dry/wet. The surface noise is part of the wet side |
| Jump | Button | Off | Press and the needle jumps back a groove right now, and plays the last turn once more |

While any of the surface controls is up it never sleeps, since a record keeps hissing between songs. Turn Crackle, Hiss and Rumble to zero if you want it silent with nothing playing.

### Over Top

**Live FX only.** "Over the top" compression: three bands, each pushed down when it's loud and pulled up when it's quiet, all at once. Tails, breaths and room sound jump forward, transients flatten, and everything gets dense and bright.

The well-known freeware plugin of this style has no public source, so I built this one on the open-source stand-in for it: the multiband compressor in the Vital synth (GPLv3). I read how it works and used its numbers; the code is my own.

- **Bands:** split at 120 Hz and 2.5 kHz (Linkwitz-Riley).
- **Two thresholds per band:**

  | Band | Pushed down above | Pulled up below |
  |---|---|---|
  | Lows | −28 dB, at 10:1 | −35 dB |
  | Mids | −25 dB, at 7:1 | −36 dB |
  | Highs | −30 dB, as hard as it goes | −35 dB |

  Below the lower threshold, the lift is 0.8 dB for every dB, up to 30 dB.
- **Makeup:** +16.3/+11.7/+16.3 dB.
- **Timing:** each band has its own attack (2.8/1.4/0.7 ms) and release (40/28/15 ms) on a mean-square level.

Where mine differs:

- **Noise floor:** sound under −70 dB isn't lifted, so the bento's noise floor doesn't hiss while you hold the pad.
- **Hits:** a sudden hit is caught within a third of a millisecond, so a band lifted in a quiet moment doesn't spike.
- **Crossovers:** gentler 12 dB/octave slopes, for CPU.

| Control | Range | Default | What it does |
|---|---|---|---|
| Depth | 0–100% | 60% | **X: how hard.** The first half blends from dry to fully squashed. The second half drives into it (up to +8 dB into the level detectors), so the far right is smashed |
| Shape | 0–100% | 50% | **Y: which kind.** 50% is the classic setting: both directions at full speed. Down from there, the lift fades out and it slows (to 4×): a punchy, pumping squash with more low end. Up from there, the push eases off and it speeds up (to 4× faster): tails explode, the highs fizz, and the top gets brighter |

A measured trim, read from a 5×5 grid over the pad, keeps the level near the dry signal wherever you press. There's no mod LFO: as a Live FX only X and Y move, so there'd be no way to set it.

### Petal Echo

A stereo tempo-synced delay that evolves: drive on the way in, ping-pong width, wow, left/right skew, and a tilt filter that darkens or thins each repeat.

| Control | Range | Default | What it does |
|---|---|---|---|
| Fdbk | 0–110% | 45% | **X.** Feedback. Past 100% the repeats grow until the loop's saturation holds them: the echoes swell into a wall. Letting go of the pad caps it at 85%, so it always fades |
| Time | 1/64 … 1/2 | 1/8d | **Y.** Delay time (halves if over about 660 ms; glides when changed) |
| Drive | 0–100% | 10% | Input saturation |
| Filter | −100% to +100% | −20% | Tilt in the loop. Negative darkens each repeat (low-pass down to 800 Hz); positive thins it (high-pass up to 2 kHz) |
| Width | 0–100% | 60% | 0 is plain stereo; 100% sends everything in on the left and bounces it (ping-pong) |
| Mod | 0–100% | 15% | Wow: slow wobble of the delay time |
| Age | 0–100% | 0% | Wears the loop: each pass is cut to fewer bits (16 down to 5) and held for up to 6 ticks, so later repeats crumble more than early ones |
| Duck | 0–100% | 0% | Dips the echoes while you play and brings them up in the gaps |
| Skew | −100% to +100% | 0% | Shortens one side's delay, by up to half: positive shortens the left, negative the right |
| Mix | 0–100% | 35% | Dry/wet |
| Freeze | Button (latches) | Off | Loops what's there with no loss and no new input (the wow stops while frozen) |
| Runaway | Button (hold) | Off | While you hold it, the feedback goes to 110%, so the echoes build and swell. Let go and they decay at Fdbk |

### Phase Blend

A phaser that blends between four and six stages, with an LFO that morphs from a falling ramp, through a triangle, to a rising ramp.

| Control | Range | Default | What it does |
|---|---|---|---|
| Speed | 0.02–10 Hz | 0.4 Hz | **X.** LFO speed |
| Fdbk | −90% to +90% | 40% | **Y.** Resonance; negative and positive give different notch patterns |
| Depth | 0–100% | 60% | Sweep range (up to ±2 octaves around Freq) |
| Freq | 80 Hz–8 kHz | 700 Hz | Center of the sweep |
| Env | −100 to +100% | 0% | The input's level moves the notches, up to 2 octaves; negative moves them down |
| Stages | 0–100% | 0% | 0 = four stages (two notches), 100% = six stages (three notches) |
| Shape | −100% to +100% | 0% | LFO shape: −100% falling ramp, 0 triangle, +100% rising ramp |
| Sync | Off, 4 bar … 1/16 | Off | Locks the LFO to the song (see the conventions above). Off uses Speed |
| Lag | 0–100% | 25% | Right channel's LFO offset, for stereo sweeps |
| Fdbk Tap | Out, 4th | Out | Feedback from the output (as before) or from after the fourth stage, which keeps the resonance on the two lower notches when Stages blends in six |
| Mix | 0–100% | 50% | 50% is the classic phaser sound (equal dry and phased) |

### Precision EQ

A four-band parametric EQ for detailed work. Bands 2 and 3 are bells. Band 1 can be a bell, a low shelf or a high-pass, and band 4 a bell, a high shelf or a low-pass. A band at 0 dB is skipped, so unused bands cost nothing.

| Control | Range | Default | What it does |
|---|---|---|---|
| Preset | Off, Smile, Warm, Bright, Presence, Mud Cut, Air, Bass Boost, De-harsh | Warm | A curve laid on top of the knobs (a preset can't move them): its four gains add to the four bands' gains, at wherever each band's frequency is set. They're aimed at the default frequencies (80 Hz, 400 Hz, 2.5 kHz, 9 kHz). Off is the knobs alone |
| 1 Type | Bell, Low Shelf, High-pass | Bell | Band 1's shape |
| 1 Freq / 1 Gain / 1 Q | 20 Hz–20 kHz / ±18 dB / 0.2–16 | 80 Hz / 0 / 0.7 | Band 1 |
| 2 Freq / 2 Gain / 2 Q | same | 400 Hz / 0 / 1 | Band 2 (**X** = Freq, **Y** = Gain) |
| 3 Freq / 3 Gain / 3 Q | same | 2.5 kHz / 0 / 1 | Band 3 |
| 4 Type | Bell, High Shelf, Low-pass | Bell | Band 4's shape |
| 4 Freq / 4 Gain / 4 Q | same | 9 kHz / 0 / 0.7 | Band 4 |
| Output | −18 to +12 dB | 0 dB | Output trim |
| Amount | 0–100% | 100% | How much of the preset: 0 is the knobs alone |

**New in 1.2:** frequency, gain and Q glide to where you set them (about 30 ms), so a fast sweep is smooth instead of stepping.

Q is the bandwidth: high is narrow. For High-pass and Low-pass, Q shapes the corner instead (0.7 is flat; higher adds a bump) and Gain is ignored. Shelves keep Q between 0.3 and 2 so the slope stays musical.

### Pump

The level ducks in time with the song and swells back: the sound of a kick pushing everything else down, without needing the kick.

| Control | Range | Default | What it does |
|---|---|---|---|
| Depth | 0–100% | 70% | **X.** How far the level drops |
| Curve | 0–100% | 50% | **Y.** How it comes back. Left is a quick dip that's back at full long before the next one (a tight pump). Right is a slow climb that only just gets there (a long, breathing one) |
| Rate | 1 bar, 1/2, 1/4, 1/8, 1/16 | 1/4 | How often it ducks |
| Offset | −50–50% | 0% | Moves the dip off the beat, by up to half a cycle either way |
| Trig | Grid, Notes, Touch | Grid | What starts each dip. *Grid:* the song's clock. *Notes:* each note the track plays (as an insert). *Touch:* each press of the pad |
| Split | 60 Hz–1 kHz | 200 Hz | With Lows on, what counts as low |
| Mix | 0–100% | 100% | How much of the ducking is applied |
| Lows | Button (latches) | Off | Ducks only what's below Split and leaves the top alone: room for a kick without the whole sound pumping |
| Open | Button (hold) | Off | No ducking while it's down |
| Shut | Button (hold) | Off | Held at the bottom while it's down |

The level takes about 3 ms to drop, so it doesn't click. With the song stopped, Grid keeps its own time at the tempo.

### Punch Shaper

A transient shaper: turn each hit's attack up or down, and the body after it, without changing the overall level. Two envelope followers, one fast and one slow, watch the signal. When the fast one leads, a hit is starting; when it falls behind, the sound is ringing out. The audio runs 1.3 ms behind the detector so gain changes land on the very start of a hit.

| Control | Range | Default | What it does |
|---|---|---|---|
| Attack | −24 to +24 dB | +6 dB | **X.** Boost or cut the start of each hit |
| Sustain | −24 to +24 dB | 0 dB | **Y.** Boost or cut the body and tail |
| A Time | ¼–4× | 1× | Stretches or shortens the attack stage relative to what Sens sets: long makes the whole front of a snare jump out, short just the click |
| S Time | ¼–4× | 1× | The same for the sustain stage |
| Sens | 0–100% | 50% | How quick the detectors are: low is broad, high is twitchy |
| Gate | −80 to 0 dB | −60 dB | Below this level nothing changes, so quiet noise isn't pumped up |
| Band | Full, Low, Mid, High | Full | What the detector listens to. *Low* shapes the kick without reacting to hats; *High* the reverse |
| B Freq | −2 to +2 octaves | 0 | Moves Band's split up or down: Low's 200 Hz, Mid's 1.2 kHz or High's 4 kHz |
| Clip | 0–100% | 0% | Drives the output (up to 12 dB) into a soft clipper just under full scale: a little keeps boosted attacks from spiking, a lot is the dense, loud front of a clipped drum bus |
| Output | −24 to +12 dB | 0 dB | Output trim |
| Mix | 0–100% | 100% | Dry/wet |

*Tip:* snappier drums: Attack +8, Sustain −6. Roomier drums: Attack −6, Sustain +8.

### Ring Bank

A resonant filterbank: seven bandpass filters side by side, each with its own level, that ring as you raise the resonance and sing on their own at the top of it. The bands sit about 1.1 octaves apart, at 60, 130, 280, 600, 1.3k, 2.8k and 6k. Each one keeps its peak at 0 dB, so Reso makes the bands narrower and longer-ringing rather than louder, and a makeup holds the level steady as they narrow.

| Control | Range | Default | What it does |
|---|---|---|---|
| 60 … 6k (7 knobs) | 0–100% | 50% | Each band's level. 50% is 0 dB, 100% boosts it 12 dB, 0 takes it out |
| Reso | 0–100% | 50% | **X.** Narrows every band (Q 1 to 32). Over its top half it also feeds the output back in through a soft clip, and from about 80% the bank sings on its own, at a steady level. As a Live FX it stops short of singing when you let go, so the ring dies away. The 6k band rings but won't sing: the loop's one-sample delay pulls it off its center |
| Contour | Manual, Low, Band, High, Notch | Manual | A shape over the levels. Manual is just the levels. Low and High pass everything below or above Sweep, Band is a peak about two bands wide, and Notch is a dip |
| Sweep | 0–100% | 50% | **Y.** Moves the Contour along the bank, like a cutoff. In Manual it slides the shape you set up or down by up to three bands (50% leaves it). The bands don't move, the levels do, so it sweeps in audible steps, like hardware filterbanks |
| Mix | 0–100% | 100% | Dry/wet |
| LFO Dest, Amt, Rate, Sync, Wave | see [the mod LFO](#the-mod-lfo) | Off | Wave has one more choice here, **Env**: an envelope follower on the input. Loud moves the Dest up (down with negative Amt), by the whole range at 100%. It rises in a few milliseconds, and Rate sets how fast it falls (1 Hz is about a second). Dest can be: Sweep, Reso, Mix, or any of the seven bands |
| In Key | Button (latches) | Off | Moves each band to the nearest note in the project's key (the labels stay as they are), so the bank rings in tune with the song |

The bands run at 24 kHz, after a small half-band filter so nothing above 12 kHz folds down into the 6k band.

### Six String

Six plucked strings that the sound going through plays. They're tuned in fifths and octaves over a root (root, fifth, octave, and so on up two and a half octaves), an open chord with no third, so it sits in a major or a minor song alike, panned from low on the left to high on the right. **Pad only.**

| Control | Range | Default | What it does |
|---|---|---|---|
| Style | 0–100% | 50% | **X.** How the sound reaches the strings. *Left, smooth:* fed all the time, so they hum along with everything, with a long (4 s), dark ring. *Middle, strum:* each hit sweeps across the strings 30 ms apart, alternating down and up, with a 1.5 s ring. *Right, pluck:* each hit snaps all six at once with a little click, short (0.35 s) and bright. In between, the strum tightens toward a pluck and the steady hum fades out toward the middle |
| Pitch | C2–C4 | C3 | **Y.** The root. It steps through the notes of the project's key (every semitone if the project is chromatic). A new root glides there over about 20 ms, like bending the strings |

A hit is a jump in level well past the recent average, so drums and plucked parts strum it best. A slow makeup keeps the strings at about the input's level, but never so high that their peaks pass 0.55, so plucks don't hit the limiter. Let go of the pad and they ring out.

The strings run at 24 kHz, which keeps them under the CPU ceiling, so their tone stops at about 11 kHz.

### Spiral Flange

A barber-pole flanger: the sweep keeps rising (or falling) and never turns around. Three delay taps sweep the same way, a third of a cycle apart, each fading in at the start of its sweep and out at the end, so together they sound like one endless sweep.

| Control | Range | Default | What it does |
|---|---|---|---|
| Speed | −100% to +100% | 25% | **X.** Sweep speed and direction: positive rises, negative falls, 0 holds the comb still. Curved, so small values are slow and fine |
| Fdbk | −90% to +90% | 50% | **Y.** Resonance. Negative and positive give different tones |
| Depth | 0–100% | 70% | Amount of flanged signal (this effect has no separate Mix) |
| Tune | 0–100% | 0% | Lowers the delay range: from flanging, through comb tones, to short slapback |
| LPF | 500 Hz–20 kHz | 8 kHz | Low-pass in the feedback |
| Width | 0–100% | 0% | Puts the right side's comb further along the sweep than the left's, so the sweep moves across the stereo field. A gentle widening: the sides differ by 2–3 dB |
| Sync | Off, 4 bar … 1/16 | Off | One sweep per note value, locked to the song; Speed's sign still picks up or down, and Speed 0 still holds |
| Thru-0 | Button (latches) | Off | Through-zero flanging: the dry is delayed to the middle of the sweep and the taps pass through it, inverted, so the comb collapses into the deep null of two tape machines flanged by hand |

### Squeeze

A stereo-linked compressor. The detector listens to a high-passed copy of the input, so heavy lows don't make the whole mix pump. It has a 6 dB soft knee.

| Control | Range | Default | What it does |
|---|---|---|---|
| Thresh | −48 to 0 dB | −18 dB | **X.** Level where compression starts |
| Ratio | 1.5:1 … 20:1 | 4:1 | **Y.** How hard it compresses above Thresh |
| Makeup | 0–24 dB | 0 dB | Gain added afterwards, on top of Auto |
| Attack | 0.1–100 ms | 10 ms | How fast it clamps down |
| Release | 10 ms–2 s | 150 ms | How fast it lets go |
| Knee | 0–12 dB | 6 dB | How gradually compression starts. 0 is a hard knee; 6 dB is the old fixed knee |
| Det HPF | 20–500 Hz | 20 Hz | High-pass on the detector only. Raise it to stop the kick from pumping everything |
| Glue | 0–100% | 0% | Program-dependent release, as bus compressors have: quick peaks recover at Release, held reduction recovers up to four times slower, so a mix holds together instead of pumping |
| Detect | Peak, RMS | Peak | Peak reacts to the loudest sample; RMS to the average over about 10 ms, smoother on sustained sounds |
| Link | 0–100% | 100% | 100% compresses both sides together; lower lets each side follow more of its own level, down to two separate compressors at 0 |
| Mix | 0–100% | 100% | Blend in the uncompressed sound (parallel compression) |
| Auto | Button (latches) | On | Adds back what the compressor takes from a signal at −12 dB, about what a mix's loud parts lose, so the level holds as you push Thresh down or Ratio up (within about 1 dB across the pad) |

### Step Echo

A delay whose clock steps through up to three intervals, so the repeats come back at new pitches. It works like a bucket-brigade delay when you change its clock: raise the clock a fifth and what's in the line plays a fifth up (and the delay gets shorter, as on the real thing). With feedback, each repeat that crosses a step picks up that step's change, so 0, +7, +12 turns one note into a rising arpeggio.

| Control | Range | Default | What it does |
|---|---|---|---|
| Fdbk | 0–100% | 55% | **X.** Feedback, through Tone and a soft clip |
| Time | 1/64 … 1/2 (13 values) | 1/8 | Delay time at Int A = 0. Times longer than 0.68 s halve until they fit |
| Int A, Int B, Int C | −12 to +12 semitones | 0, +7, +12 | The intervals the clock steps through. **Y** is Int B |
| Steps | 1, 2, 3 | 2 | How many of A, B and C it cycles through. 1 holds A |
| Rate | 1/64 … 1/2 (13 values) | 1/4 | How long each step lasts, in time with the song |
| Glide | 0–100% | 10% | Slides the clock between steps. 0 jumps; 100% takes the whole step |
| Tone | 800 Hz–12 kHz | 5 kHz | Low-pass in the loop |
| Mix | 0–100% | 30% | Dry/wet |
| LFO Dest, Amt, Rate, Sync, Wave | see [the mod LFO](#the-mod-lfo) | Off | Dest can be: Fdbk, Int A, Int B, Int C, Glide, Tone, Mix, Steps |
| Runaway | Button (hold) | Off | While you hold it, the feedback goes all the way up, so the melody keeps stacking on itself. Let go and it decays at Fdbk |

### Step Gate

A 16-step rhythmic gate (the classic trance gate). Pattern picks the 16 step levels, from your own Step knobs or 15 built-in patterns, and Length, Attack and Release shape every pulse. While the song plays, the steps follow its position, so the pattern stays locked to the bar. Stopped, it runs on its own at the tempo.

| Control | Range | Default | What it does |
|---|---|---|---|
| Depth | 0–100% | 85% | **X.** 0 is no gating; 100% is full silence between pulses |
| Length | 5–100% | 60% | **Y.** How much of each step the gate stays open |
| Pattern | Steps, Trance, Pulse, Offbeat, Gallop, Dotted, Build, 16ths, 8ths, Stutter, Tresillo, Clave, Accent, Fade, Half, Broken | Steps | The 16 step levels. Steps plays the Step knobs, which start on a syncopated pattern with softer ghost steps. Pulse is quarter notes, Half is half notes, Offbeat is the 8ths between beats. Tresillo (3-3-2) and Clave (son 3-2) are the Latin figures. Accent plays every 16th with the beats loud. Fade falls away over the bar, and Build rises into the next one |
| Rate | 1/32, 1/16, 1/8, 1/4 | 1/16 | Step length |
| Shape | Square, Down, Up, Tri | Square | Each pulse's outline inside Length. Down decays like a sidechain pump; Up swells |
| Swing | 50–75% | 50% | Lengthens the even steps and shortens the odd ones, still locked to the bar |
| Rotate | 0–15 | 0 | Shifts the pattern by steps |
| Random | 0–100% | 0% | Swaps steps for random levels. The random set changes each cycle and repeats every 8 cycles (8 bars at 1/16), so it's the same every playthrough |
| Attack | 0.5–100 ms | 2 ms | Fade-in of each pulse |
| Release | 1–500 ms | 25 ms | Fade-out of each pulse |
| R Offset | 0–8 steps | 0 | Runs the right side's pattern up to 8 steps behind the left's, so the gate bounces across the field |
| Mode | Volume, Filter | Volume | Filter gates a low-pass (150 Hz closed, wide open) instead of the volume: the gaps go dark rather than silent |
| Step 1–16 | 0–100% each | 100, 0, 60, 100, 0, 100, 60, 0, 100, 0, 60, 100, 0, 100, 0, 80% | Each step's level, for Pattern: Steps. 0 is a closed step |
| Fill | Button (hold) | Off | While you hold it, the steps run at 1/32: a roll |
| Open | Button (hold) | Off | While you hold it, the gate opens and the sound comes through whole |

### Swell Press

A compressor you play. One knob goes from gentle compression through limiting into *sag*. Physics changes how the gain moves (springy and bouncy, or nervous and twitchy), Swell fades every note in like a volume pedal, and the EQ moves with the compression.

Dynamics sets the slope above Sens. 0 does nothing, 50% is a limiter (infinite ratio), and past that it over-compresses: the harder you play, the quieter it gets, and the release slows down, like a pedal on a dying battery. The gain it takes at Sens comes back automatically, so turning Dynamics up changes the feel more than the level.

| Control | Range | Default | What it does |
|---|---|---|---|
| Dynamics | 0–100% | 50% | **X.** Compression (0–50%), limiting (50%), sag (50–100%) |
| Swell | 0–100% | 0% | **Y.** Off at 0. Each new note's gain drops to nothing and fades back in, over 20 ms to 2 s. On a busy part the gain never gets all the way back, so a makeup (up to +18 dB) follows what gets through: the attacks soften, the level holds |
| Sens | −48–0 dB | −24 dB | Where it starts working (the threshold) |
| Attack | 0.1–100 ms | 8 ms | How fast it clamps down |
| Release | 10 ms–2 s | 200 ms | How fast it lets go (up to 4× slower in sag) |
| Physics | −100–100% | 0% | Middle: an ordinary compressor. Left: the gain hangs on a 6 Hz spring and bounces after each hit. Right: the gain jitters at random, more the harder it works |
| Gate | 0–100% | 0% | Closes between notes: the threshold goes from −80 dB (0%) to −30 dB (100%) |
| Dyn EQ | −100–100% | 0% | Tilts the tone by up to ±9 dB as it compresses: up brightens what's squeezed, down darkens it |
| EQ Freq | 200 Hz–5 kHz | 1 kHz | Where the tilt pivots |
| Mix | 0–100% | 100% | Parallel compression |
| Output | −12–12 dB | 0 dB | Level after everything |

### Thump

Puts a low, tuned drop under every hit. It hears a hit (or is told of one) and plays a sine that starts high and falls fast to its note, like the body of a kick drum. Your sound passes through untouched; the thump is added to it.

| Control | Range | Default | What it does |
|---|---|---|---|
| Amount | 0–100% | 50% | **X.** How much of it is added |
| Pitch | 30–150 Hz | 50 Hz | **Y.** The note it lands on |
| Drop | 0–4 octaves | 2 | How far above its note it starts |
| Snap | 0–100% | 60% | How quickly it falls there: from 60 ms (a soft boom) to 8 ms (a click and a punch) |
| Decay | 40 ms–1 s | 250 ms | How long it rings |
| Drive | 0–100% | 20% | Pushes it into a soft clip, which adds harmonics so it's heard on small speakers |
| Sens | 0–100% | 50% | With Trig on Hits, how big a jump in level counts as a hit. Higher catches more |
| Trig | Hits, Notes, Touch | Hits | What sets it off. *Hits* listens to the sound. *Notes* takes the track's notes (as an insert): exact, and it won't fire on anything else. *Touch* fires on each press of the pad |
| In Key | Button (latches) | On | Moves Pitch to the nearest of the project's root note, so the thump is in tune with the song |
| Fire | Button | Off | Sets it off by hand |

After a hit it doesn't listen for another for 60 ms, so a hit's own ring doesn't set it off again.

### Tone Ring

A string resonator you play by sliding. X picks a note from a scale, and every time you slide onto a new one it **pings**: the string is struck at that pitch and rings, while the sound going through keeps it singing. The notes you slide past keep ringing too, so a slide leaves a trail behind it, like running a finger up a harp. **Pad only,** in five plugins. **Tone Ring Minor**, **Major**, **Penta** (minor pentatonic) and **Dorian** each play their own scale, starting on the project's root (a project in C sounds as it did before 1.3). **Tone Ring Key** plays the project's own scale, whichever of the bento's scales that is.

| Control | Range | Default | What it does |
|---|---|---|---|
| Note | three octaves of the scale | middle | **X.** The note, left to right over three octaves, starting on the project's root above C2. A note holds until you're a fifth of the way into the next, so resting on a boundary doesn't flutter. Touching the pad pings the note under your finger |
| Ring | 0–100% | 40% | **Y.** How long it rings and how much of the mix it takes. Bottom: 0.12 s, a dry pluck at 30% wet. Top: 8 s, a held tone at 90% wet with the dry down to 55%. The string gets a little brighter as it goes up |

It has four strings. A new note takes the one that's been ringing longest, fades it over a few milliseconds and retunes it, so you hear up to four notes at once. They're panned alternately left and right. A slow makeup keeps the ring at about the input's level whatever it catches (a long ring on a note that isn't in the music catches little), but never so high that its peaks pass 0.6. Over silence it still pings, so you can play it as an instrument.

The strings run at 24 kHz, which keeps them under the CPU ceiling.

### Twin Drive

Two different drives in one box. A is a smooth overdrive; B is a fuzz with its lows trimmed (so it stays tight) and its clipper pushed off-center (that's the sputtery edge). Both clippers are anti-aliased, and each drive is level-matched, so turning one up changes the tone more than the loudness.

| Control | Range | Default | What it does |
|---|---|---|---|
| A Drive | 0–100% | 50% | **X.** Overdrive, up to 26 dB of gain into a soft clipper |
| B Fuzz | 0–100% | 35% | **Y.** Fuzz, up to 38 dB of gain |
| A Tone | 800 Hz–16 kHz | 5 kHz | Low-pass after the overdrive |
| B Tone | 800 Hz–16 kHz | 3.5 kHz | Low-pass after the fuzz |
| Mode | A > B, B > A, Parallel, Ring | A > B | The order. The two series orders sound quite different, since the second drive shapes the first. Parallel runs them side by side. Ring multiplies them, for a ring-mod snarl that follows your playing |
| Blend | 0–100% | 70% | Series: how much of the second drive you hear (0% is the first alone). Parallel: A against B. Ring: the plain sum against the product |
| Output | −12 to +12 dB | 0 dB | Output trim |
| Mix | 0–100% | 100% | Dry/wet |
| LFO Dest, Amt, Rate, Sync, Wave | see [the mod LFO](#the-mod-lfo) | Off | Dest can be: A Drive, A Tone, B Fuzz, B Tone, Blend, Output, Mix |

### Vista Chorus

A wide stereo chorus for anything from subtle movement to a huge stereo image. The input is high-passed before the chorus, so the low end stays centered and tight. Three voices per side drift on slow LFOs, with the right side moving opposite to the left.

| Control | Range | Default | What it does |
|---|---|---|---|
| Depth | 0–100% | 50% | **X.** How far the voices drift (up to ±6 ms) |
| Speed | 0.05–8 Hz | 0.6 Hz | **Y.** Drift speed |
| Width | 0–100% | 80% | Stereo width of the chorus: 0 is mono |
| Shape | Sine, Tri | Sine | The LFO's wave. The triangle's even sweep is the classic ensemble sound |
| Voices | 1, 2, 3 | 3 | How many voices per side: one is a plain chorus or vibrato, three the ensemble |
| Sync | Off, 4 bar … 1/16 | Off | Locks the voices to the song, a third of a cycle apart, instead of drifting at their own rates |
| Age | 0–100% | 0% | Darkens the wet side (10 kHz down to 2.5 kHz) and adds a little hiss, like a tired bucket-brigade chip |
| HPF | 20 Hz–2 kHz | 150 Hz | Below this, the sound skips the chorus |
| Mix | 0–100% | 50% | Dry/wet |

**New in 1.2:** the delay line and its taps run at 24 kHz, the way bucket-brigade choruses did, which halves the work and softens the wet top a little.

### Vowel

A formant filter. It gives any sound a mouth: three resonant peaks placed where a voice puts them for A, E, I, O and U, and you move between them. Sweep it and drums, synths and noise start to talk.

| Control | Range | Default | What it does |
|---|---|---|---|
| Vowel | 0–100% | 30% | **X.** Slides through A (0%), E (25%), I (50%), O (75%) and U (100%), and everything between |
| Size | −12 to +12 st | 0 | **Y.** How big the mouth is. Left is a bigger, deeper voice (all the peaks move down, by up to an octave); right a smaller one |
| Sharp | 0–100% | 50% | How narrow the peaks are. Low is a soft, breathy colour; high a hard, ringing one |
| Env | −100–100% | 0% | Makes it talk by itself: the louder the sound, the further along the vowels it moves (or, turned left, back). Every drum hit says something |
| Mix | 0–100% | 100% | Dry and wet |
| Output | −12 to +12 dB | 0 dB | Output trim |
| LFO Dest | Off, Vowel, Size | Off | What the LFO moves |
| LFO Amt, Rate, Sync, Wave | | | The LFO, as on the other effects |

Three band-pass filters a side. It takes away a lot of the low end by its nature, so it suits breaks, leads and noise more than a bass.

### Warm Strip

A channel strip for colour: drive into a filter into a compressor, each with one knob that matters and a button for its character. Nothing wild. It's for making a sound fuller, rounder or more controlled, and it's the plain saturation and compression the other drives here aren't.

| Control | Range | Default | What it does |
|---|---|---|---|
| Drive | 0–100% | 35% | **X.** How hard the sound is pushed into the saturator: up to 20 dB (tape) or 30 dB (Tube). The level is brought back down as it goes up, so the knob changes the colour more than the volume |
| Freq | 20 Hz–20 kHz | 12 kHz | **Y.** The filter, 12 dB per octave, after the drive |
| Tone | −100–100% | 0% | Tilts the driven sound darker or brighter around 700 Hz, by about 4 dB each way |
| Reso | 0–100% | 0% | A peak at the cutoff. 0 is flat (no bump) |
| Compress | 0–100% | 30% | A whole compressor on one knob: as it goes up the threshold comes down (to −30 dB), the ratio goes up (to 6:1), and the level it takes away is added back. 0 is off |
| Mix | 0–100% | 100% | Dry and wet. Lower is parallel drive and compression |
| Output | −12 to +12 dB | 0 dB | Output trim |
| Tube | Button (latches) | Off | *Off (tape):* one gentle stage, and the top end softens as you drive it (from 18 kHz down to 7 kHz at full Drive). *On:* two stages, one into the next, for a firmer edge that keeps its highs |
| Asym | Button (latches) | Off | *Off:* both halves of the wave are treated alike, which gives odd harmonics: clean, a little hollow. *On:* one half is pushed harder, which adds even harmonics: thicker and warmer |
| HP | Button (latches) | Off | *Off:* low-pass. *On:* high-pass |
| Fast | Button (latches) | Off | The compressor's speed. *Off:* 20 ms in, 250 ms out, which lets the front of a note through and holds a mix together. *On:* 1 ms and 60 ms, which grabs drums |

The four buttons are the four the track screen shows. The order is fixed: drive, tone, filter, compressor. It adds no delay and uses no buffer.

### Worn Copy

Tape, copied until it falls apart. Wow and flutter, saturation, a tape that fails, four kinds of machine, how many generations of copying, and a tape stop.

The sound runs through a short delay line whose length moves, which bends the pitch. Wow is the slow drift (a random wander plus a 0.55 Hz turn, up to about 1.5%) and Flutter the fast one (9 and 13 Hz plus jitter, with a matching shiver in level). Each generation of copying loses about a sixth of the top and some bottom, hisses more, wobbles a bit more, and piles up more saturation.

| Control | Range | Default | What it does |
|---|---|---|---|
| Wow | 0–100% | 30% | **X.** Pitch drift: up to about 1.5% over the first half, then climbing to about two semitones of warble at the top |
| Failure | 0–100% | 0% | **Y.** The machine misbehaves: dropouts (20–200 ms dips), crinkles (the pitch dives and comes back) and, past halfway, sputters (a bad contact chattering) |
| Speed | 0.2–9 Hz | 0.55 Hz | How fast Wow turns. Wow keeps its depth at any Speed: slow is a drifting tape, fast a vibrato |
| Flutter | 0–100% | 20% | Fast pitch and level shiver |
| Saturate | 0–100% | 30% | Tape drive: quiet parts come up a little, loud ones squash |
| Model | Cassette, VHS, Reel, Microcass | Cassette | The machine: its band, how much it hisses, how much it wobbles |
| Copies | 1–10 | 1 | How many times the tape was copied (in between too) |
| Stop | Off, Quick, Normal, Slow | Off | The motor stops and the pitch falls to nothing, in 0.2 s (Quick), 0.5 s (Normal) or 1.2 s (Slow). Off again, it spins back up just as fast and slides back into time. The dry sound cuts out while it's stopped, so it works at any Mix |
| Hiss | 0–100% | 30% | Tape noise (Model and Copies scale it) |
| Tone | −100–100% | 0% | Moves the band down or up by up to an octave |
| Mix | 0–100% | 100% | Dry and wet (Hiss is in the wet) |
| Width | 0–100% | 30% | Lets the right channel wobble on its own |
| Brake | Button (hold) | Off | While you hold it, the tape stops (a Normal stop, 0.5 s). Let go and it spins back up, so you can play a stop in time |

The tape runs at 24 kHz (stored and processed), so even Reel stops at about 11 kHz. With Hiss up it never sleeps.

---

## MIDI FX

A MIDI FX sits between a track's notes and its instrument. It gets everything the track plays (what you play on the pads or keys, and what the sequencer plays) and decides what the instrument hears instead. Each track has one MIDI FX slot. What a MIDI FX plays isn't recorded: the bento records what went *in*, so you can change or remove the effect later.

| MIDI FX | Category | What it does |
|---|---|---|
| [Ratchet](#ratchet) | Arpeggiator | Turns each note into a roll: even, a burst, a Euclidean figure, or a flam. Rise is a build you hold |
| [Motion Arp](#motion-arp) | Arpeggiator | An arpeggiator that also sends a controller in time with itself: a filter that plucks on every note, or opens over four bars |
| [Note Echo](#note-echo) | Delay & Loop | A delay for notes, with pitch steps in key and a bounce that speeds up |
| [Feel](#feel) | Other | Snaps your playing to the grid as you play, or loosens a stiff part; swing, accents, velocity, length, and a slow wave over the bar |
| [Fill](#fill) | Generator | Plays a drum fill at the end of every few bars, made from the drums the pattern already uses, or whenever you hold its button |
| [Life](#life) | Generator | A grid of cells lives by the Game of Life, and each pass across it plays as notes in key: patterns that grow, drift and settle |
| [Mutate](#mutate) | Generator | Loops the last notes you played and slowly changes them |
| [Euclid](#euclid) | Generator | Euclidean rhythms from the keys you hold, or by itself on a drum track |
| [Polyrhythm](#polyrhythm) | Generator | Four Euclidean lanes of different lengths at once: patterns that take minutes to repeat |
| [Stages](#stages) | Generator | Eight stages, each a pitch and a count of repeats (or a rest): one note becomes a long line |
| [Recall](#recall) | Generator | Always listening: Capture loops the last bars you played, Shuffle deals its slices, and Answer mode plays your phrases back changed |
| [Key](#key) | Chord | Keeps notes in the project's key, moves a pattern to the key you play, and adds a harmony |
| [Runner](#runner) | Other | Fills the leap from one note to the next with a quick run up or down the scale |
| [Strum](#strum) | Chord | Spreads a chord's notes out in time, up, down or taking turns |
| [Note Gate](#note-gate) | Other | Decides which notes get through: by a rhythm, by bar, or while you hold a button |
| [Latch](#latch) | Other | Notes keep sounding after you let go, until the next ones take their place |
| [CC Motion](#cc-motion) | Modulation | A synced LFO sent as a MIDI controller, pitch bend or aftertouch |
| [Multi Motion](#multi-motion) | Modulation | Four synced LFOs at once, each sending its own MIDI controller, with one Amount to ride |
| [Note Bend](#note-bend) | Modulation | Every note slides into its pitch, from a fixed distance or from the last note |

A few things hold for all of them:

- **Time follows the song's tempo,** and keeps going while the transport is stopped, so they work when you're just playing.
- **Pitch stays in the project's key.** Wherever one of them makes or moves a note (Ratchet's and Note Echo's Pitch, Mutate), the note lands on the project's scale. A chromatic project leaves them alone.
- **The generators play while the song plays.** Mutate, Euclid, Polyrhythm, Stages, Life and Recall's loop are silent while the transport is stopped, unless you turn on **Free**. (Euclid, Polyrhythm, Stages and Life also play whenever a key is held.)
- **Played or sequenced.** The bento tells a MIDI FX which notes you played and which the sequencer did. Key's Follow uses that, and Note Gate and Latch can be set to work on one kind only.
- **No note is left hanging.** Every note one of these starts has its end worked out when it starts. If the same note is asked for twice at once, the first is ended before the second begins.
- **Rolls and echoes play out** after you let go, as you'd expect, in Ratchet and Note Echo.
- **Rate and Time values** are the same list everywhere: 1/64, 1/32, 1/16t, 1/16, 1/8t, 1/16d, 1/8, 1/4t, 1/8d, 1/4, 1/2t, 1/4d, 1/2.

They're small: 2 to 6 KB of code each, and a MIDI FX has no audio buffer.

### Ratchet

Turns each note into a roll. Every note that comes in becomes Count hits, laid out by Pattern. Made for drums, and good on bass and plucks.

| Control | Range | Default | What it does |
|---|---|---|---|
| Count | 1–8 | 3 | How many hits |
| Rate | note values | 1/32 | The gap between hits |
| Pattern | Even, Burst, Euclid, Flam | Even | *Even:* one hit every Rate. *Burst:* all of them squeezed into one Rate. *Euclid:* Count hits spread as evenly as they'll go over eight Rates (3 gives the tresillo). *Flam:* 25 ms apart and climbing to the played velocity: 2 is a flam, 3 a drag, 4 a ruff |
| Ramp | −100–100% | −40% | Fades the hits out (left) or in (right) |
| Gate | 10–100% | 50% | Each hit's length, as a share of the gap |
| Pitch | −12–12 st | 0 | Moves each hit up or down from the last, in the project's key |
| Chance | 0–100% | 100% | How many notes roll at all. The rest play as they were |
| Rise Len | 1, 2, 4 bars | 2 bars | How long Rise takes to reach 1/32 and full level. Hold on past it and it stays there |
| Repeat | Button (latches) | Off | The pattern keeps going for as long as the key is held: a note repeat |
| Roll | Button (hold) | Off | While it's down, every note rolls and repeats, whatever Chance says |
| Rise | Button (hold) | Off | A build. While it's down, the newest note rolls: quarter notes at first, then 1/8, 1/16 and 1/32, getting louder (from half its velocity to all of it) over Rise Len. Let go and it stops at once. A new note takes the roll over |
| Pressure | Button (latches) | Off | Puts the roll under your finger, for a controller that sends aftertouch. Press into a held note and it rolls; press harder and it's faster and louder (1/8, 1/16, 1/32, then 1/64). Ease off and it stops |

### Motion Arp

An arpeggiator that also sends a controller in time with itself, so one plugin plays the notes and moves the sound. A track has one MIDI FX slot, so an arp and CC Motion can't run together; this is both. Map the controller to a filter or an envelope amount on the track's instrument.

| Control | Range | Default | What it does |
|---|---|---|---|
| Order | Up, Down, Up/Down, Random, As Played, Chord | Up | The order of the held keys. *Up/Down* doesn't repeat the top and bottom notes. *Chord* plays them all on every step |
| Rate | note values | 1/16 | A note every Rate |
| Octaves | 1–4 | 1 | How many octaves it climbs through (in Chord, each step moves up one) |
| Gate | 10–100% | 50% | Each note's length, as a share of a step |
| Swing | 50–75% | 50% | How late every other step is |
| Chance | 0–100% | 100% | How likely each step is to play. Lower and some steps rest; the arp carries on from where it would have been, and a motion at *Note* waits for the next note that plays |
| Dest | CC, Pitch Bend, Pressure | CC | What the motion sends |
| CC | 1–119 | 1 (mod wheel) | Which controller, when Dest is CC |
| Shape | Fall, Rise, Sine, Triangle, S&H | Fall | How it moves. *Fall* starts at the top and comes down; *S&H* is a new random value each time |
| CC Rate | Note, 1/4, 1/2, 1 bar, 2, 4, 8 bars | Note | *Note:* the shape runs once for every note the arp plays, so Fall is an envelope on each note and S&H a new value per note. *A length:* the shape runs over that span of the song, so Rise at 4 bars is a slow opening |
| Depth | 0–100% | 0% | How far it swings either side of Center. At 0 it sends nothing, so it's a plain arp until you turn this up |
| Center | 0–100% | 50% | The middle of the swing |
| Latch | Button (latches) | Off | It keeps going after you let go, until the first key of the next chord |

It's locked to the song's clock and runs whenever keys are held, playing or stopped. The notes you hold aren't played themselves. The controller follows the same safety rules as [CC Motion](#cc-motion): it doesn't sweep through numbers while you turn CC, can't send 120–127, and skips bank select, data entry and the RPN controllers. The arp's notes are held back one block (under 3 ms), so each note's controller value is in place when it starts.

### Note Echo

A delay for notes. The instrument plays each echo as a fresh note with its own attack, so it sounds different from an audio delay: cleaner, and each echo can be a different pitch.

| Control | Range | Default | What it does |
|---|---|---|---|
| Time | note values | 1/8 | The gap to the first echo |
| Repeats | 1–8 | 3 | How many echoes |
| Decay | 0–90% | 30% | How much velocity each echo loses |
| Pitch | −12–12 st | 0 | Moves each echo up or down from the last, in the project's key, so one key becomes a run |
| Bounce | 0–100% | 0% | Shortens each gap (to 55% of the last at the top), so the echoes speed up like a ball coming to rest |
| Chance | 0–100% | 100% | Drops echoes at random |
| Dry | Button (latches) | On | Off plays only the echoes |
| Freeze | Button (latches) | Off | Keeps each note's last echo coming round, at the same level, for as long as it's on |

Each echo is as long as you held the note.

### Feel

The timing and touch of what you play. With the default it tightens your playing onto the grid as you play it, before the instrument (and your ears) get it. It can only make a note later, never earlier.

| Control | Range | Default | What it does |
|---|---|---|---|
| Grid | Off, 1/8, 1/8t, 1/16, 1/16t, 1/32 | 1/16 | Each note waits for the next grid line |
| Forgive | 0–50% | 25% | A note that's this far past a line or less (as a share of a step) plays at once instead of waiting for the next. 0 makes every late note wait; 50% lets through anything in the first half of a step |
| Swing | 50–75% | 50% | Pushes every other grid line later. It moves sequenced notes too, since they sit on those lines |
| Loose | 0–100% | 0% | Each note is late by a random amount, up to 30 ms: the opposite of Grid, for a stiff sequence |
| Vel Rand | 0–100% | 0% | Scatters the velocities |
| Dynamics | −100–100% | 0% | Left squeezes velocities toward a medium touch (all the way left, every note is the same). Right spreads them apart |
| Accent | Downbeat, Backbeat, Offbeat, Beats | Downbeat | Which places in the bar are leaned on: beat 1, beats 2 and 4, the "and"s, or every beat |
| Acc Amt | 0–100% | 0% | How hard: notes on those places get up to 35% louder and the rest up to 55% quieter. Where Vel Rand scatters, this is on purpose |
| Gate | 0–2 steps | 0 (as played) | Above 0, every note gets the same length, in grid steps (16ths with Grid off) |
| Chance | 0–100% | 100% | Lets only that share of the notes through |
| Wave | 1 beat, 2 beats, 1 bar, 2 bars | 1 bar | The span of a slow shape laid over the music: nothing at its start, most in the middle, nothing at the end. The next three controls follow it |
| Wv Time | 0–100% | 0% | Notes get later by the wave, up to a 16th in the middle, so the playing drags into the middle of the bar and catches up |
| Wv Vel | −100–100% | 0% | Notes get louder in the middle (right) or quieter (left), by up to 60% |
| Wv Pitch | −12–12 st | 0 | Notes move up or down by up to this much in the middle, kept in the project's key |

A note keeps its length: its end is as late as its start was. The wave can only push a note later (a live effect can't play a note before it arrives).

### Fill

Plays a drum fill for you at the end of every few bars, made from the drums the pattern is already using. Notes pass through. It remembers the last eight different notes the track played (on a drum track, the pads in use) and builds the fill from those.

| Control | Range | Default | What it does |
|---|---|---|---|
| Every | Off, 1, 2, 4, 8, 16 bars | 4 bars | How often a fill comes. Off leaves only the button |
| Length | 1/2 beat, 1 beat, 2 beats, 1 bar | 1 beat | How long it is: the end of the last bar |
| Rate | note values | 1/16 | A hit every Rate |
| Style | Roll, Climb, Fall, Scatter, Build | Climb | *Roll:* the newest note, over and over. *Climb:* up through the notes, lowest to highest, like toms. *Fall:* down through them. *Scatter:* any of them, at random. *Build:* the newest note at half speed, then Rate, then double |
| Density | 0–100% | 100% | How many of the hits are played |
| Swell | 0–100% | 50% | How much it grows from quiet to full across the fill |
| Replace | Button (latches) | On | On, the pattern's own notes are left out while the fill plays. Off, the fill goes on top |
| Fill | Button (hold) | Off | Plays a fill for as long as you hold it, whenever you like |

The automatic fills are counted from the song's bars, so they need the song to be playing. The button works stopped too. Until the track has played something, there's nothing to fill with.

### Life

A generator that grows its own patterns. An 8 by 8 grid of cells lives by the rules of Conway's Game of Life, and every pass across it is played as notes in the project's key.

The grid is read a column at a time, one column every Rate: each live cell in the column plays a note, the bottom row the lowest. After the eighth column the cells live or die by their neighbours (a live cell with two or three neighbours stays, a dead one with exactly three comes alive, and the edges wrap round), and the next pass plays the new grid.

| Control | Range | Default | What it does |
|---|---|---|---|
| Evolve | 0–100% | 100% | How often the grid moves on after a pass. Lower holds a pattern for a few passes; 0 freezes it into a loop |
| Rate | note values | 1/16 | A column every Rate, so a pass is eight of them |
| Note | 0–127 | 48 | The bottom row's note, with no key held |
| Step | 1–3 steps | 2 | How many steps of the scale apart the rows are. 2 stacks thirds, so columns come out as chords |
| Voices | 1–4 | 2 | The most notes a column plays at once (the lowest cells win) |
| Seed | 10–60% | 30% | How much of the grid starts alive when it's sown |
| Gate | 10–100% | 60% | Each note's length, as a share of a step |
| Velocity | 1–127 | 100 | How hard, with no key held |
| Chance | 0–100% | 100% | How likely each note is to play. Lower leaves some out, so a pattern that has settled still varies. The grid isn't touched |
| Reroll | Button | Off | Sows the grid again at random |
| Free | Button (latches) | Off | Plays while the transport is stopped too |

When the grid dies out or stops changing, it's sown again by itself, so it never falls silent for long. Hold a key and the bottom row moves to that note. The notes you hold aren't played themselves.

### Mutate

Remembers the last notes you played, loops them, and slowly changes them. Play a few notes, start the song, and the loop plays them back a step at a time; Change decides how long it stays the same.

| Control | Range | Default | What it does |
|---|---|---|---|
| Change | 0–100% | 20% | How often a step mutates as it plays. 0 never; a little drifts over minutes; at the top every pass is different |
| Length | 2–16 | 8 | How many notes the loop holds. Each new note you play pushes the oldest out |
| Rate | note values | 1/16 | The step length |
| Mode | Notes, Order, Both | Notes | *Notes:* a step gets a new note from the project's key, within Range of the one you played there. *Order:* a step trades places with another, so the notes stay yours. *Both:* one or the other |
| Range | 1–24 st | 7 | How far a mutated note may be from the one you played |
| Gate | 10–100% | 60% | Each note's length, as a share of a step |
| Chance | 0–100% | 100% | How likely each step is to play. Lower and some steps rest, different ones every pass. The loop isn't touched, and what you play still goes through |
| Lock | Button (latches) | Off | Nothing changes: no mutations, and new notes don't go into the loop |
| Free | Button (latches) | Off | The loop plays while the transport is stopped too |
| Clear | Button | Off | Empties the loop |

What you play always goes through, so you can play over the loop.

### Euclid

A rhythm generator: Hits pulses spread as evenly as they'll go over Steps steps. 3 over 8 is the tresillo, 5 over 8 the cinquillo, 5 over 16 a bossa. It plays the keys you hold, like an arpeggiator, or with no key held it plays Note while the song runs, so on a drum track it's a pattern with no programming. The notes you hold aren't played themselves: they're what it plays with.

| Control | Range | Default | What it does |
|---|---|---|---|
| Hits | 0–16 | 5 | Pulses in the cycle |
| Steps | 1–16 | 16 | Steps in the cycle |
| Rotate | 0–15 | 0 | Turns the pattern round |
| Rate | note values | 1/16 | The step length |
| Repeats | 0–4 | 0 | Extra hits after each pulse, evenly inside the step and each a little quieter. With Up or Down each one moves on a note, so pulses become runs |
| Order | Chord, Up, Down, Random | Chord | How held keys are used. *Chord:* all of them on every pulse. *Up, Down:* one a pulse, stepping through them. *Random:* any one |
| Range | 0–3 octaves | 0 | Up and Down carry on through this many extra octaves |
| Note | 0–127 | 60 | What it plays with no key held |
| Velocity | 1–127 | 100 | ... and how hard (held keys keep their own) |
| Accent | 0–100% | 30% | How much quieter the other pulses are than the first of each cycle |
| Gate | 10–100% | 50% | Each note's length, as a share of the gap |
| Chance | 0–100% | 100% | Drops pulses at random |
| Free | Button (latches) | Off | Plays Note while the transport is stopped too |

### Recall

It's always listening. Play something you like, press Capture, and the last few bars come back as a loop, locked to the song.

| Control | Range | Default | What it does |
|---|---|---|---|
| Mode | Loop, Answer | Loop | *Answer* makes it a partner instead of a looper: see below |
| Bars | 1, 2, 4, 8 bars | 2 bars | How far back Capture reaches |
| Slices | Off, 2, 4, 8, 16 | Off | Cuts the loop into that many equal pieces, for Shuffle |
| Vary | 0–100% | 40% | Answer mode: how much the answer differs. At 0 it's your phrase again. Higher, more notes are swapped for others from the phrase or moved a step or two in the project's key, with a different touch |
| Wait | 1/2 beat, 1 beat, 2 beats, 1 bar | 1 beat | Answer mode: how long you have to be quiet before it answers |
| Capture | Button | Off | Loops the last Bars bars, counted back from the nearest beat. With a loop already playing, it moves on: if you've played something new over the loop, that becomes the loop; if you haven't, the loop is dropped, everything is forgotten, and it listens again. In Answer mode it forgets the phrase |
| Overdub | Button (latches) | Off | What you play over the loop is added to it (and counts as part of the loop, not as something new to capture). Off, playing over the loop leaves it as it is |
| Shuffle | Button | Off | Deals the slices into a new order, with about one in four played backwards (its notes in reverse order). Every press is a new deal. Slices at Off is the loop as you played it; the loop itself is never changed |
| Free | Button (latches) | Off | The loop plays while the transport is stopped too |

**Answer mode.** Play a phrase and stop. After Wait of quiet, it plays the phrase back in your rhythm, starting on the next beat, changed by Vary. Then it listens for the next phrase. Start playing while it's answering and it stops to listen. It needs no button and no running song. Capture, Overdub, Bars, Slices and Shuffle are for Loop mode.

It remembers the last 64 notes, with their timing, length and velocity, to within a millisecond or so. A note you played a hair before the loop's first beat (up to a 32nd early) counts as part of it. What you play always goes through.

**What it can't do:** a plugin can't write into the bento's sequencer or to the card, so the loop lives in the plugin. It's gone when the project closes, and it isn't saved.

### Key

Everything to do with the project's key, in one place: it keeps notes in key, moves a pattern to the key you play, and adds a harmony. A project with no scale counts as major for the steps (and Lock has nothing to do).

| Control | Range | Default | What it does |
|---|---|---|---|
| Lock | Off, Snap, Filter | Snap | For wrong notes. *Snap* moves a note that's out of key to the nearest one in it. *Filter* leaves it out |
| Shift | −14–14 steps | 0 | Moves every note by that many steps of the scale, so a pattern keeps its shape and stays in key: 2 is a third up, −4 a fifth down |
| Base | 0–127 | 60 | Follow: the key that means "no change" |
| Harmony | Off, 3rd, 5th, Octave, Triad, 3rd Below, Oct Below, 7th, 9th, Open | 3rd | Adds a second voice in key, or a chord. *Triad* adds a third and a fifth, *7th* and *9th* stack more thirds on that, and *Open* spreads a triad wide (the fifth, and the third an octave up) |
| H Chance | 0–100% | 100% | How many notes get the harmony |
| H Level | 0–100% | 70% | The harmony's velocity, as a share of the note's |
| Invert | 0–3 | 0 | Turns the chord over: at 1 its lowest note goes up an octave, at 2 the lowest two, and so on |
| Follow | Button (latches) | Off | You play the shift. The keys you play stop sounding and transpose what the sequencer plays instead: play the key a step above Base and the pattern moves up a step. One pattern becomes a chord progression you play with a finger |
| Hold | Button (latches) | On | Follow: the shift stays when you let go. Off, the pattern goes home when you do |

A note that's already sounding keeps its pitch when the shift changes; the next note takes the new one. With Follow on, only what you play steers and only what the sequencer plays sounds.

### Note Gate

Decides which notes get through. It thins a busy part along a rhythm, lets a part play only on some bars, and opens or shuts by hand. Where Euclid makes notes, this chooses among the ones already there.

| Control | Range | Default | What it does |
|---|---|---|---|
| Hits | 0–16 | 5 | Open steps in the cycle, spread as evenly as they'll go. Equal to Steps lets everything through; 0, nothing |
| Steps | 1–16 | 8 | Steps in the cycle |
| Rotate | 0–15 | 0 | Turns the pattern round |
| Rate | note values | 1/16 | The step length. A note gets through if it lands on an open step (up to a quarter of a step early counts) |
| Play | 1–8 bars | 1 | A note also has to fall in the first Play bars ... |
| Of Bars | 1–8 | 1 | ... of every Of Bars. 1 of 1 is every bar |
| From Bar | 1–8 | 1 | Which bar the count starts on. Play 1, Of Bars 4, From Bar 4 is "only on the fourth bar": with a one-bar pattern, every fourth time round |
| Notes | All, Played, Sequenced | All | What it applies to. The rest goes straight through |
| Invert | Button (latches) | Off | Swaps it: what was let through is held back, and what was held back plays |
| Open | Button (hold) | Off | Everything gets through while it's down. With Hits at 0 it's a fill button: the part plays only while you hold it |
| Mute | Button (hold) | Off | Nothing gets through while it's down |

A note that gets through keeps its length. Open and Mute apply to the kind of notes chosen in Notes.

### Strum

Spreads a chord's notes out in time, like a hand across strings. Notes that arrive together are a chord.

| Control | Range | Default | What it does |
|---|---|---|---|
| Speed | 0–200 ms | 35 ms | The time from each note to the next |
| Dir | Up, Down, Up/Down, Random, As Played | Up | The order. *Up* is lowest first. *Up/Down* takes turns, chord by chord, like strumming |
| Curve | −100–100% | 0% | Right, the strum speeds up as it goes (each gap 60% of the last at the top). Left, it slows down |
| Vel Tilt | −100–100% | −30% | Left makes the later notes softer; right, the earlier ones |
| Loose | 0–100% | 0% | Makes the timing and touch a little uneven |
| Strum | Button | Off | Strums the keys you're holding again, so you can hold a chord and play its rhythm with the button |

To know a chord's notes before it plays the first one, it waits a moment for the rest: 10 ms for what you play (a single note is 10 ms late too). What the sequencer plays arrives all at once and isn't held up. A note keeps its length.

### Latch

Notes keep sounding after you let go, until the next ones take their place. For drones, for holding a chord while your hands do something else, and for a pad under a solo.

| Control | Range | Default | What it does |
|---|---|---|---|
| On | Button (latches) | On | The whole thing on or off. Off, the held notes are let go and it plays as normal |
| Mode | Chord, Toggle, Add | Chord | *Chord:* the first key of a new chord (pressed with no other key down) lets the old notes go; keys added while one is down join in. *Toggle:* each key turns its own note on, and off the next time. *Add:* everything stays until Clear |
| Notes | All, Played, Sequenced | Played | What it applies to. The rest plays as normal |
| Clear | Button | Off | Lets everything go at once |

It holds notes on purpose, so if a note is stuck, Clear (or On switched off) is how to end it.

### Polyrhythm

Four rhythm generators at once, each a Euclidean pattern with its own length, all stepping together. A lane with 16 steps and one with 7 only line up again after 112 steps, so the pattern they make together takes a long time to come round: the four as they come (16, 12, 10 and 7 steps) repeat after 105 bars.

| Control | Range | Default | What it does |
|---|---|---|---|
| Hits 1–4 | 0–16 | 4, 3, 3, 2 | Each lane's pulses. 0 turns the lane off |
| Steps 1–4 | 1–16 | 16, 12, 10, 7 | Each lane's length |
| Rotate 1–4 | 0–15 | 0 | Turns each lane's pattern round |
| Note 1–4 | 0–127 | 60, 64, 67, 72 | What each lane plays with no key held. On a drum track, set these to the pads you want |
| Rate | note values | 1/16 | The step length, for all four |
| Gate | 10–100% | 50% | Each note's length, as a share of a step |
| Velocity | 1–127 | 100 | How hard, with no key held (held keys keep their own) |
| Accent | 0–100% | 30% | How much quieter a lane's other pulses are than the first of its cycle |
| Chance | 0–100% | 100% | Drops pulses at random |
| Mute 1–4 | Buttons (latch) | Off | Silence a lane. These are the four buttons on the track screen, so you can bring lanes in and out as you play |
| Free | Button (latches) | Off | Plays while the transport is stopped too |

Hold keys and the lanes play those instead, the lowest key on lane 1 and so on round, for as long as they're held: a chord becomes a polyrhythm. The notes you hold aren't played themselves. Two lanes asking for the same note at the same moment play it once.

### Runner

Fills the gap between one note and the next with a quick run up or down the scale, so two notes become a flourish. When a note comes, it plays the notes of the project's key that lie between the last note and this one, then the note itself.

| Control | Range | Default | What it does |
|---|---|---|---|
| Rate | note values | 1/32 | The time for each note of the run |
| Steps | 1–8 | 4 | The most notes in a run. With a wide leap it plays the last few before the note, so the run always arrives |
| Reach | 2–24 st | 12 | The widest leap it runs at all. Past that, the note plays as it was |
| Run Vel | 10–100% | 60% | How loud the run is next to the note |
| Gate | 10–100% | 80% | The run notes' length, as a share of Rate |
| Dir | Both, Up, Down | Both | Limits it to leaps upward or downward |
| Chance | 0–100% | 100% | How many leaps get a run |

The note itself is later by the length of its run: a live effect can't play the run before it knows where it's going. Four steps at 1/32 is half a beat, so keep Rate quick and Steps low for parts that have to stay on the beat. Notes that come together are a chord: they share one delay, and only the first gets a run. A note keeps its length.

### Stages

A sequencer of eight stages, where each stage is a pitch and a count. A few sliders turn one note into a long line.

| Control | Range | Default | What it does |
|---|---|---|---|
| Pitch 1–8 | −12–12 st | 0, 0, 7, 3, 0, 10, 5, 12 | Each stage's note, in semitones from the note it starts from, kept in the project's key |
| Count 1–8 | 0–4 | 1, 2, 1, 1, 0, 1, 2, 1 | How many steps the stage lasts. 1 plays once, 2 to 4 repeat, and 0 is a rest one step long. Changing one moves everything after it, which is where the surprises come from |
| Stages | 1–8 | 8 | How many of the eight are used |
| Rate | note values | 1/16 | The step length |
| Gate | 10–100% | 60% | Each note's length, as a share of a step |
| Count As | Repeat, Tie | Repeat | What a count above 1 does. *Repeat* plays the note that many times. *Tie* holds one long note for that many steps |
| Dir | Forward, Backward, Pendulum | Forward | The order of the stages. *Pendulum* goes there and back |
| Note | 0–127 | 48 | What it starts from with no key held |
| Velocity | 1–127 | 100 | ... and how hard (a held key keeps its own) |
| Chance | 0–100% | 100% | How likely each note is to play. Lower leaves some out, different ones every time round. A tied note plays or rests whole |
| Free | Button (latches) | Off | Plays while the transport is stopped too |

It starts from the lowest key you hold, like an arpeggiator, and with no key held from Note, while the song plays. It's locked to the song's position, so it's in the same place every time the song comes round. Eight stages are anything from 8 to 32 steps long. The notes you hold aren't played themselves.

### CC Motion

An LFO that sends a MIDI controller, pitch bend or aftertouch to the track, in time with the song. Whatever the track has mapped to that controller moves; on an external track it goes out over MIDI. Notes pass straight through.

| Control | Range | Default | What it does |
|---|---|---|---|
| Dest | CC, Pitch Bend, Pressure | CC | What it sends |
| CC | 1–119 | 1 (mod wheel) | Which controller, when Dest is CC. Turning it doesn't sweep: it goes quiet while the knob moves and starts on the new number a third of a second after it stops |
| Shape | Sine, Triangle, Ramp, Saw, Square, S&H, Drift, Note, Velocity | Sine | *S&H* jumps to a new random value each cycle; *Drift* glides between them. *Note* and *Velocity* aren't LFOs: the value follows the pitch of the last note played (middle C is Center, and two octaves either way reach the ends of Depth) or how hard it was played. A filter that opens as you play higher, or a decay that shortens as you hit harder. Rate does nothing for those two |
| Rate | 8 bars … 1/16 | 1 bar | One cycle |
| Depth | 0–100% | 0% | How far it swings either side of Center. At 0 it sends nothing, so it does nothing until you turn this up |
| Center | 0–100% | 50% | The middle of the swing |
| Retrig | Button (latches) | Off | Off, it follows the song's position, so it's at the same place in the bar every time. On, every note starts the cycle over |
| One Shot | Button (latches) | Off | The cycle runs once from each note and then stays where it ended: with Ramp it rises over Rate and stays up, with Saw it falls and stays down. A swell or a fade per note. Set Dest to Pressure for aftertouch that grows as a note is held |

It sends a value only when it changes, once a block at most (about 375 a second), on the channel of the last note played.

A controller keeps the last value it was sent, so I've made it careful about what it touches. It can't send the channel mode messages (120–127: all sound off, reset controllers, all notes off), and it sends nothing on bank select (32), data entry (6, 38) or the RPN controllers (96–101). Volume (7) and expression (11) are allowed, since a tremolo is a fair thing to want, but they can leave a track quiet: if one does, set Center to 100% with Depth at 1%, wait a moment, then take Depth to 0.

### Multi Motion

Four LFOs at once, each sending its own MIDI controller in time with the song. [CC Motion](#cc-motion) moves one thing; this moves four, each at its own speed and in its own shape. Notes pass straight through.

| Control | Range | Default | What it does |
|---|---|---|---|
| Amount | 0–100% | 100% | Scales all four Depths at once. It's the one control to ride: at 0 every lane rests at its Center |
| CC 1–4 | 1–119 | 1, 74, 71, 10 | Each lane's controller number. Turning one doesn't sweep: that lane goes quiet while the knob moves and starts on the new number a third of a second after it stops |
| Shape 1–4 | Sine, Triangle, Ramp, Saw, Square, S&H, Drift, Note, Velocity | Sine, Triangle, Drift, S&H | Each lane's shape. *S&H* jumps to a new random value each cycle; *Drift* glides between them. *Note* and *Velocity* follow the last note's pitch or how hard it was played, as in CC Motion |
| Rate 1–4 | 8 bars to 1/16 | 1 bar, 2 bars, 4 bars, 1/4 | Each lane's cycle length |
| Depth 1–4 | 0–100% | 0% | How far each lane swings either side of its Center. A lane at 0 sends nothing, so nothing happens until you turn one up |
| Center 1–4 | 0–100% | 50% | The middle of each lane's swing |
| Retrig | Button (latches) | Off | Off, the lanes follow the song's position. On, every note starts all four cycles over |
| One Shot | Button (latches) | Off | Each cycle runs once from each note and stays where it ended |

The default numbers are only a starting point: 1 is the mod wheel, and 74, 71 and 10 are brightness, resonance and pan by MIDI custom, which an instrument may or may not follow. Set each CC to whatever the track has mapped.

It keeps CC Motion's safety rules, lane by lane: no channel mode messages (120–127), nothing on bank select (32), data entry (6, 38) or the RPN controllers (96–101). If two lanes are set to the same number, only the lower-numbered lane sends, so they don't fight. Each lane sends a value only when it changes, once a block at most, on the channel of the last note played. It sends controllers only; for pitch bend or pressure, use CC Motion.

### Note Bend

Every note slides into its pitch. It sends pitch bend to the track: each note starts bent away and glides home.

| Control | Range | Default | What it does |
|---|---|---|---|
| Range | 2, 12, 24, 48 st | 2 st | The instrument's pitch bend range. It has to match, or the slides come out the wrong size. A slide can't start further away than this |
| Start | −24–24 st | −2 | Where a note starts, in semitones from its pitch (From: Start). Negative scoops up into the note |
| Time | 5 ms–2 s | 80 ms | How long the slide takes |
| Curve | −100–100% | 0% | Left gets most of the way quickly. Right hangs back and arrives late |
| From | Start, Last Note | Start | *Last Note:* each note starts at the pitch of the one before, so lines glide from note to note like a portamento, whatever the instrument |
| Mono | Button (latches) | Off | One note at a time. A new note ends the one before, just after it starts, so an instrument set to glide or legato hears them overlap. Let go of it and it goes back to the newest key you're still holding, with a slide |

Pitch bend moves the whole channel, so it's for one note at a time: in a chord every note takes the newest one's slide (Mono makes sure of it). The notes are held back one block (under 3 ms), so the bend is in place when each note starts.

---

## Memory, CPU and limits

The bento gives each plugin a small block for its variables, plus an optional buffer: up to 64 KB as an insert and 256 KB as a Live FX. All of these fit in 64 KB so they work in both places.

**How the long ones fit.** The delays store audio as 16-bit samples at half the sample rate (24 kHz), and their whole echo loop runs at that rate. That's how a 660 ms stereo delay fits in 64 KB. The reverbs run at a quarter of the sample rate (12 kHz), so their tails stop at about 5 kHz (Iron Verb's Air puts shimmer back above that). I filter before and after, and the top end of an echo or a reverb tail is mostly absorbed in a real room anyway.

| Effect | Buffer | Code loaded |
|---|---|---|
| Kit Glitch | 64 KB | 8.0 KB |
| Abyss Verb | 37 KB | 6.9 KB |
| Band Stack | none | 4.8 KB |
| Bloom Field | 64 KB | 8.0 KB |
| Clock Shift | 64 KB | 4.4 KB |
| Cloud Verb, Cloud Lite | 150 KB, 60 KB | 12.1 KB (one file) |
| Comb Tine | 16 KB | 4.5 KB |
| Crease Filter | none | 8.0 KB |
| Crumble | 64 KB | 6.3 KB |
| Data Rot | 11 KB | 4.9 KB |
| Dusk LP | none | 4.4 KB |
| Echo Memory | 64 KB | 5.9 KB |
| Freq Drift | none | 4.7 KB |
| Grain Shift | 64 KB | 4.1 KB |
| Grit Forge | none | 4.8 KB |
| Halo Rise | 29 KB | 7.6 KB |
| Iron Verb | 31 KB | 6.5 KB |
| Key Warp | 64 KB | 8.1 KB |
| Morph Filter | none | 5.6 KB |
| Needle Drop | 51 KB | 5.2 KB |
| Over Top | none | 3.0 KB |
| Petal Echo | 64 KB | 5.7 KB |
| Phase Blend | none | 3.6 KB |
| Precision EQ | none | 4.4 KB |
| Punch Shaper | none | 3.4 KB |
| Ring Bank | none | 6.1 KB |
| Six String | 19 KB | 5.4 KB |
| Spiral Flange | 16 KB | 3.8 KB |
| Squeeze | none | 3.5 KB |
| Step Echo | 64 KB | 4.3 KB |
| Step Gate | none | 4.5 KB |
| Swell Press | none | 4.3 KB |
| Tone Ring (all five) | 13 KB | 5.4 KB (one file) |
| Twin Drive | none | 5.1 KB |
| Vista Chorus | 4 KB | 4.3 KB |
| Vowel | none | 3.6 KB |
| Harmony | 4 KB | 3.7 KB |
| Pump | none | 1.6 KB |
| Thump | none | 2.5 KB |
| Warm Strip | none | 3.5 KB |
| Worn Copy | 64 KB | 7.2 KB |

What the device allows:

- **Code space:** all the plugins loaded in one project share 65,280 bytes. Mine use 3.0–8.0 KB each, about 5.4 KB on average (Cloud Verb and Cloud Lite share one 12.1 KB file), so about 12 of them fit at once. If you hit the limit, Over Top, Punch Shaper, Squeeze, Phase Blend and Spiral Flange are the smallest, at 3 to 4 KB. A plugin only loads when something in the project uses it.
- **Buffered Live FX:** the bento has room for two buffered Live FX at a time (pads A and B), and each insert gets its own buffer.
- **CPU:** each running copy may use up to 5% of the audio CPU (500 cycles a sample). If a plugin goes over that for four blocks in a row, the bento turns it off. See [Performance](#performance) for where each one sits.
- **Per project:** up to 32 different plugins loaded, and up to 8 tracks with an insert.

## Performance

*Version 1.2 is an alpha: it hasn't been on a bento yet (see [How I tested them](#how-i-tested-them)).*

The bento turns a plugin off if it uses more than its CPU budget (500 cycles a sample, 64,000 a block) for four blocks in a row. Version 1.0 was too close to that line: once the rest of the bento got busy, the heavier effects dropped out. Version 1.1 cut the work by 56% across the set. For 1.2 I set a ceiling of **30% of the budget** for every effect in its heaviest setting, with all of its new controls turned up, and worked each one down to it.

I measure each plugin by building it with the SDK's exact compiler settings, running it on an emulated Cortex-M7 (QEMU's MPS2-AN500 board), and counting the instructions it runs per 128-frame block, at its defaults and at a busy setting (every band in use, high feedback, the new controls at their heaviest; they're listed in [`tools/busy.txt`](tools/busy.txt)). The table shows the heaviest, as a share of the 64,000-cycle budget. For 1.2 that includes the mod LFO at full depth and 10 Hz on every destination in turn (`fx.py bench --lfo`); its worst destination adds 0.2–0.8%. 1.2's busy settings ask more than 1.1's did, since they include the new features.

| Effect | v1.0 | v1.1 | v1.2 |
|---|---|---|---|
| Spiral Flange | 129% | 30% | 27.0% |
| Abyss Verb | 100% | 31% | 30.0% |
| Iron Verb | 87% | 33% | 29.5% |
| Freq Drift | 77% | 31% | 28.9% |
| Grain Shift | 74% | 36% | 29.9% |
| Petal Echo | 70% | 22% | 26.0% |
| Vista Chorus | 69% | 34% | 27.9% |
| Band Stack | 60% | 39% | 29.8% |
| Phase Blend | 56% | 20% | 23.0% |
| Crease Filter | 55% | 38% | 27.1% |
| Crumble | 49% | 26% | 28.2% |
| Comb Tine | 45% | 15% | 22.6% |
| Grit Forge | 39% | 23% | 28.2% |
| Kit Glitch | 36% | 26% | 27.5% |
| Precision EQ | 32% | 19% | 21.1% |
| Punch Shaper | 31% | 18% | 23.8% |
| Squeeze | 30% | 14% | 21.6% |
| Dusk LP | 19% | 13% | 26.0% |
| Morph Filter | 17% | 10% | 29.7% |
| Step Gate | 8% | 6% | 14.7% |
| Needle Drop | new | new | 29.8% |
| Bloom Field | new | new | 29.9% |
| Halo Rise | new | new | 29.9% |
| Worn Copy | new | new | 28.2% |
| Swell Press | new | new | 23.6% |
| Echo Memory | new | new | 29.8% |
| Data Rot | new | new | 28.5% |
| Twin Drive | new | new | 29.6% |
| Step Echo | new | new | 22.7% |
| Clock Shift | new | new | 20.7% |
| Over Top | new | new | 24.6% |
| Ring Bank | new | new | 27.4% |
| Cloud Verb | new | new | 29.9% |
| Cloud Lite | new | new | 29.6% |
| Tone Ring | new | new | 29.4% |
| Six String | new | new | 29.4% |
| Key Warp | new | new | 29.0% |
| Warm Strip | new | new | 28.9% |
| Vowel | new | new | 29.6% |
| Harmony | new | new | 26.9% |
| Thump | new | new | 22.9% |
| Pump | new | new | 9.1% |

**Crumble was the one over the line, so I rewrote it.** The old loop ran the grid, stutter, recording, ring mod and drop-outs every frame whether they were doing anything or not, about 90 instructions a frame before it even reached the crusher. Now I split each block into stretches at every grid point and wherever a stutter or drop-out starts or ends. Inside a stretch nothing changes, so each stage gets its own small loop, and only runs if it's active. mu-law is all integers now: `1 + 255|x|` as a float is already the G.711 log curve in its bit pattern, so I round that pattern to the step with a reciprocal multiply and turn it straight back, with no float conversions in between. The dither takes one random number a frame for both channels. Even so, mu-law costs about twice what Linear does, so it holds each value for at least two frames (SRR 2). Worst case is now 27.4% with mu-law and 24.8% with Linear at Rate Div 1, everything on, LFO included (it was 34.1% and 32.7%). The defaults, and any setting without Dither, Freeze or Drop, sound the same as before. Those three still behave the same way, but their random numbers come out in a different order.

Instructions are a floor, not the real cycle count. Cache misses on delay-line memory add cycles when the rest of the bento is busy, and a division takes many cycles but counts as one instruction. The bento's own meter (Project → Plugins → Developer) shows the real numbers; calibrating my figures against it is the next step.

Since the first 1.2 alpha I went looking for savings in every effect, to make room for the LFO:
- **Spiral Flange** (29.7% → 25.0%) and **Grain Shift** read both channels with one 32-bit load and the M7's 16-bit multiply-accumulates.
- **Grit Forge** (31.2% → 27.9%) and **Crumble** run in two passes per 32 frames, so each loop fits in registers instead of spilling to memory every frame.
- **The FDN reverbs** fold their mixing matrix's scale into the line gains.
- **Crumble** rounds with the M7's round-to-nearest instruction, turns its ring modulator as a rotating pair, and drops the safety limiter where every gain is at most 1.
- I tried a branch-free safety limiter for everything. It was 4% slower: the usual path through the existing one is a compare and a jump.

What changed in 1.2, in short:
- **Sleep.** With no input above −80 dB, and nothing left ringing inside, an effect skips its work and passes the dry signal. A silent track's effects cost almost nothing, which is most of the time on a busy project. It doesn't change the worst case, so the table doesn't show it.
- **The reverbs run at 12 kHz** instead of 16, with their delay lengths scaled to keep the same room times. Their tails stop at about 5 kHz rather than 7 (Iron Verb's new Air puts shimmer back above that).
- **Smarter loops.** The filter type, the trigger mode and the like are chosen once per block, not every frame; loops are split so stages that are off cost nothing; per-frame sine calls became rotating oscillators; Grain Shift reads both channels with one load and the M7's 16-bit multiply-accumulates; Freq Drift's allpass chains run four samples at a time; Band Stack runs four bands per pass.
- **Cheaper where it can't be heard.** Vista Chorus's line runs at 24 kHz, like a bucket-brigade chip; Grit Forge's noise layer is made every other frame; Needle Drop's rumble every 16.

Most effects sound the same as 1.1 at their defaults (Band Stack, Crease Filter, Crumble, Dusk LP, Freq Drift, Morph Filter, Phase Blend, Precision EQ, Punch Shaper, Squeeze and Step Gate are identical), and every one stays within 0.2 dB of 1.1's level. The audible changes: the reverbs (new rate, modulation, and the decay fix in the changelog), Vista Chorus's softer top, Kit Glitch's crossfaded repeats and Grit Forge's cleaner drive.

## Troubleshooting

**Check the Plugins page first:** Project menu (on the project browser, PROJ) → **Plugins**. It shows whether each plugin loaded and, if not, why. Its Developer tab shows each running plugin's average and peak CPU.

- **A plugin is grey in the FX browser:** the project's loaded plugins have used up the shared code space. Unload one you aren't using (or choose None on a pad), then try again.
- **A Live FX can't be chosen:** both buffered Live FX slots are already in use. Most of these effects use a buffer (see the table above), so pick an unbuffered one or free a pad.
- **A delay time sounds shorter than you set:** at slow tempos, long times halve to fit in memory (see Petal Echo).
- **Kit Glitch's 1/8 grid acts like 1/16:** same reason. Below about 91 BPM a 1/8 step doesn't fit, so it halves.
- **Morph Filter's Env does nothing:** with Source on Notes, the envelope needs notes, so it only works as a track insert. Set Source to Input to have the audio drive it instead.
- **A plugin is grey or won't load after 1.2:** the mod LFO made most of these about 1.3 KB bigger, so fewer fit in the shared code space at once (about 11). Unload one you aren't using.
- **Hiss or crackle with nothing playing:** that's Worn Copy's Hiss or Needle Drop's surface (Crackle, Hiss, Rumble). Turn them to zero and the effect goes quiet (and sleeps).
- **Freeze doesn't hold after I let go of the pad:** that's by design. Freeze holds only while the effect is engaged; on release the tail rings out like any other.
- **Phase on an LFO doesn't restart it:** same reason, inserts only. As a Live FX the LFO always runs free.

For anything else, the bento plugins channel on the 1010music Discord is the place to ask.

## Building from source

You need the [1010music plugin SDK](https://1010music.com) (1.3), Python 3.8+, the Arm GNU Toolchain (`arm-none-eabi-gcc` with newlib), and a desktop C compiler for the tests. The SDK's developer guide walks through setup on Windows, macOS and Linux; `python <sdk>/tools/mpsdk.py doctor` checks it.

From this repo's folder:

```sh
# Build everything into build/Plugins/Thoughtgrain (ready for the card)
python <sdk>/tools/mpsdk.py build src/*/ --out build

# Test one plugin the way the device will check it
python <sdk>/tools/mpsdk.py test src/kitglitch

# Hear one on your computer (48 kHz WAV in; values are 0..1 per control, in order)
python <sdk>/tools/mpsdk.py render src/dusklp drums.wav out.wav 0.5 0.8
```

Every effect includes [`src/tg_dsp.h`](src/tg_dsp.h), the shared building blocks: fast `pow2`/`log2`/`floor` approximations, smoothing ramps, one-pole filters, RBJ biquads (including a two-bands-at-a-time stereo runner), a zero-delay-feedback state-variable filter with precomputed coefficients, 16-bit and half-rate delay lines, allpass diffusers, LFO and tempo helpers, and the safety limiter. New in 1.2: note-to-pitch for Key Trk, an envelope follower, anti-aliased (ADAA) saturator and folder, LFO shapes and tempo sync, round-to-nearest 16-bit storage, and `tg_idle()`, the sleep check. Everything in it is `static inline`, so each plugin only carries what it uses.

[`src/kitglitch/demo.c`](src/kitglitch/demo.c) is the desktop harness that rendered its demo: it synthesizes a 120 BPM drum loop, automates Glitch and Chaos over time, and writes a WAV:

```sh
cd src/kitglitch
cc -O2 -I <sdk>/include demo.c -lm -o demo
./demo out.wav
```

**Measuring.** [`tools/fx.py`](tools/fx.py) runs the checks I use (set `BENTO_SDK` to the SDK folder first):

```sh
python tools/fx.py test                 # SDK test + build for every plugin, no warnings allowed
python tools/fx.py bench kitglitch      # instructions per block on an emulated Cortex-M7 (needs qemu-system-arm)
python tools/fx.py bench --lfo          # the same, with the mod LFO on each destination in turn
python tools/fx.py compare main         # how each effect's sound changed since a git ref (SNR and level)
python tools/fx.py fuzz                 # random audio, controls, buttons, tempo, key and notes, under sanitizers
```

[`tools/render.c`](tools/render.c) runs a plugin over raw audio on the desktop, with controls set by key, changed partway through (`freeze@2=1`), and notes at given times, so features like Freeze and Hits can be checked offline.

**If you change a plugin:** never rename a control's key or reuse one for a different control. The bento saves insert settings by key, so a renamed key loses everyone's saved value. Never change a plugin's `id` either. Adding and reordering controls is fine.

## How I tested them

Version 1.0 of each plugin was tested on a bento, and version 1.1 passed preliminary tests on one. Version 1.2 is an **alpha that hasn't been on a bento yet**: everything below passes, but it still needs a device check before it's merged into main. If one misbehaves on your bento, please open an issue.

Every plugin passes the SDK's `test`, which checks finite output with every control swept at odd block sizes, processing in place, `reset()` matching a fresh instance, and Live FX tails that end. Every one also passes `build` with no warnings. Beyond that, I measured each one against what it's supposed to do:

- **Pitch:** Grain Shift lands on its interval; Freq Drift shifts the right way by the right number of Hz and suppresses the mirror sideband by about 50 dB; Comb Tine tunes within 0.1%.
- **Time:** Petal Echo echoes within 2 ms of the note value; Step Gate opens and closes on its steps.
- **Reverbs:** measured decay matches the setting (Abyss Verb at 2.5 s measures 2.6 s).
- **Filters and EQs:** response curves match their settings; Band Stack is flat to 0.1 dB with every band at 100%.
- **Dynamics:** Squeeze's gain reduction matches its ratio and knee; Punch Shaper raises or lowers the crest factor in the direction its knobs say.
- **Levels:** each effect, run on a drum-and-pad loop, stays within a sensible range of the dry level.
- **Speed:** instruction counts on an emulated Cortex-M7 (see [Performance](#performance)), and every changed plugin compared against the previous version's output on the same audio, so I knew which changes altered the sound and by how much.
- **Fuzzing (new with the SDK 1.3 build):** every plugin runs 100,000 blocks of random audio (about 4.5 minutes) with everything changing under it at random: every control and button, the tempo (0 to 300 BPM), the key, the song starting, stopping and jumping, notes, the block size, and stretches of silence so the sleep paths run. It's built with the address and undefined-behavior sanitizers, so a read or write outside a plugin's memory, a hang, or a NaN stops the run. All 40 plugins pass three seeds. It found two real bugs, both fixed: Needle Drop's wow delay went below zero past about 40% Wow, which clicked loudly, and Bloom Field could ask for a grain longer than its memory with Octave up, Detune and Error together.
- **The four new effects, measured:**
  - *Harmony.* With an A (440 Hz) played and its note read, a third and a fifth up in C major come out at 523.5 and 659.5 Hz (C and E), and in C minor the third is 554.5 Hz. An octave down and up are 220.0 and 880.0. Over a four-note melody the third lands within 0.04 semitones of the right note for each (three semitones above A, D and E, four above C). With the note read, a voice's level is steady (0.0 dB of wobble) and its nearest stray partial is 22 dB below it; without, the level wobbles by 5 dB and the voice sits a few Hz off, which is the rough edge the guide warns about. Amount at 0 is the input. With C and E held together: Thicken puts the voices 1.6 Hz either side of each note; Octaves puts them near an octave down and up (within 5 Hz, since it can't tune itself to two notes at once); Top Note harmonizes the E exactly (G at 392.0 and B at 494.0 Hz) and moves the C by as much; Rest takes the voices to silence within 100 ms and brings them back when one note is let go. On single notes the output is identical with or without the Chords control.
  - *Vowel.* On noise, the peaks I could tell apart measure 720 and 2472 Hz for A, 533, 1845 and 2496 for E, 269 and 2267 for I, 562, 849 and 2431 for O, and 298, 873 and 2238 for U: within 2% of where a voice puts them. On noise the level stays within 3.5 dB of the input across Vowel and Sharp. On sounds with strong notes of their own it depends on whether a peak lands on one: on my drum loop, which has a tone in it, from 7 dB quieter to 8 dB louder as Vowel moves.
  - *Pump.* At the default, the level is 0.32 five milliseconds after the beat, 0.77 a quarter of the way to the next and back to 0.99 halfway. Open holds it at 1.0 and Shut at 1 minus Depth. With Lows on, a 60 Hz tone is ducked and a 3 kHz tone is within 0.1 dB of untouched. The biggest step between two samples on a constant input is 1%, so no clicks. Mix at 0 is the input.
  - *Thump.* Eight clicks get eight thumps, each starting 0.15 ms after its click; a steady tone gets none; a drum loop with 12 kicks and hats between gets 12. The pitch is at 65 Hz after 30 ms and 50.0 by 250 ms with Pitch at 50 Hz. With Key on and the project in A, it lands on 55.0 Hz. Level at 0 is the input.
  - *Kit Glitch's Rewind.* While held, the output matches the last third of a second reversed (correlation 0.998 on the first pass, 1.0 on the second), and after release it's the live input again. With Rewind off, Kit Glitch's output is identical to the last version's in five settings.
  - CPU, worst case: Vowel 29.6%, Harmony 26.9%, Thump 22.9%, Pump 9.1%, Kit Glitch 26.8%. Fuzz: three seeds of 150,000 blocks each, clean.
- **Warm Strip, measured:** with Mix at 0 the output is the input, sample for sample. The filter at 1 kHz takes a 5 kHz tone down 29 dB as a low-pass and a 110 Hz tone down 38 dB as a high-pass. With Asym off a 1 kHz tone gets no second harmonic at all (below −150 dB) and a third at −14 dB; with Asym on the second comes up to −17 dB, and no DC is left. Tube raises the fifth harmonic from −32 to −15 dB. Compress at 100% brings a 20 dB jump in level down to 6 dB (3 dB with Fast on). On a bass-and-tone test, noise and a drum loop, the level stays within about 3.5 dB of the input across Drive, Tube, Asym and Compress, except dense noise with heavy drive and compression together, which comes out up to 6 dB louder. Hiss from the drive folding back (aliasing) is under −47 dB on tones at 440 Hz and 1.2 kHz in every setting but Tube at full Drive (−35 dB); the worst case I found is a loud 4.3 kHz tone through Tube at full Drive, at −19 dB. 28.9% CPU at its busiest settings; three seeds of 150,000 fuzz blocks clean.
- **Key Warp, measured:**
  - Its tunings land where the table says: within 1.1 cents from middle C up, and within 3.5 cents in the two octaves below (the shifter splices the sound every 15 ms or so, which pulls low notes slightly). Half the Detune is half the offset, and the same key is off by the same amount every time.
  - Spread at 100% measures 12.2 cents flat on the left and 12.1 sharp on the right.
  - With everything at 0 its output is the input, sample for sample.
  - A synth's level stays within about 1.7 dB of the dry while it's bent, and glitches don't change the level (within 0.3 dB at Glitch 100%).
  - In Mode: Keys, playing a scale twice gives the same glitch on the same keys both times; in Free, 7 of 8 keys differ.
  - With no notes, drum hits trigger it instead.
- **MIDI FX:** each one passes the SDK's MIDI test, except that Latch fails its check that nothing sounds half a second after the keys come up, which is the point of Latch. My own test (`tools/note.c`, `fx.py fuzz`) plays 200,000 blocks of random notes into each, with every control and button changing, the tempo moving, and the transport starting, stopping and jumping, built with the sanitizers. It checks every note out, that no note is ended that wasn't on, that none is started twice, and that nothing is left on 40 seconds after everything is let go (Latch is switched off at that point: it's the one that holds notes on purpose). About half the notes are marked as played and half as sequenced. All nineteen pass three seeds. The fuzz now sends aftertouch as well. Measured on test notes:
  - Ratchet's hits land on their Rate (three at 1/32 are 0.125 beats apart), its Euclid figure with 3 hits is the tresillo, and a flam's hits are 25 ms apart.
  - Note Echo's echoes land on Time and last as long as the note was held. Frozen, the echo is still exactly on the beat after 40 beats.
  - Feel holds a note that's 40% of a step late until the next line, and lets one that's 20% late through. Swing at 66% puts the off-16ths at 0.33 and 0.83 of a beat. Loosen's lateness tops out at 29.7 ms.
  - Mutate with Change at 0 repeats what was played, in order. In Order mode the loop only ever holds the notes you played. Locked, every pass is identical.
  - Euclid's 5 over 16 plays steps 1, 5, 8, 11 and 14.
  - Recall plays a captured bar back with every note on its original time (to 1/960 of a beat) and at its original length, and an overdubbed note comes back a lap later. With four slices, a shuffled bar plays whole slices in a new order, and a backwards slice plays its two notes in reverse order. In Answer mode with Vary at 0, a phrase ending at beat 1.4 is answered from beat 3.0 (a beat of quiet, then the next beat) with the same gaps and lengths.
  - Ratchet's Rise over one bar plays hits a beat apart, then 1/8, 1/16 and 1/32 from beat 3, with velocity climbing from 50 to 100, and stops when the button comes up.
  - Feel's Backbeat accent at 100% gives 127 on beats 2 and 4 and 45 elsewhere from notes played at 100. Wv Time at 100% makes a note on beat 2 of the bar a 32nd late (the wave is at half there).
  - Note Bend's Mono ends the old note about 1.3 ms after the new one starts, and goes back to a held key when the newer one comes up.
  - CC Motion's One Shot with a Ramp at 1/4 climbs from 0 to 127 over one beat after each note and stays there.
  - Key: in C major, C♯ snaps to C and gets E above it as its third. With Follow, playing D moves a sequenced C–E–G to D–F–A, and A below moves it to A–C–E. Shift 2 with Triad in D minor turns D into F–A–C.
  - Note Gate's default (5 of 8 at 1/16) lets steps 1, 3, 5, 6 and 8 through, and Invert the other three. Play 1 of 4 from bar 4 lets through bars 4 and 8 only. With Hits at 0, notes get through only while Open is held.
  - Strum plays a sequenced four-note chord lowest first, 35 ms apart, each softer than the last, and ends each note as late as it started. Up/Down plays the second chord highest first. Pressing Strum ends and restarts the held notes.
  - Latch in Chord mode holds C and E after they're let go until the next key (G) is pressed, and ends both exactly there. Toggle turns a note on, off and on with three presses.
  - Polyrhythm's four lanes play their Euclidean patterns against one clock (lane 3, 3 over 10, on steps 1, 5 and 8), and it's silent while stopped unless a key is held or Free is on.
  - Ratchet's Pressure rolls a held note at 1/8 with aftertouch at 30, 1/32 at 70 and 1/64 at 120, and stops when it returns to 0. With Pressure off, the same aftertouch changes nothing.
  - Key's 7th, 9th and Open on C in C major play C–E–G–B, C–E–G–B–D and C–G–E (the E an octave up). Invert at 1, 2 and 3 turns C–E–G into E–G–C, G–C–E and the triad an octave up.
  - CC Motion's Note shape sends 0 for the C two octaves below middle C, 64 for middle C, 95 an octave above and 127 two octaves above. Velocity sends 1, 64 and 127 for notes played at those velocities.
  - Fill, with a kick, snare and hat pattern, plays kick, kick, snare, hat as sixteenths in the last beat of the bar with Climb, getting louder, and leaves the pattern's own notes out of that beat unless Replace is off. Build over a bar spaces its hits at twice Rate, then Rate, then half Rate, growing from 40 to 98 in velocity. With nothing remembered, the button plays nothing.
  - Runner, in C major, turns C then G into C, then D E F at 1/32 and G, and G then D into F E and D. A leap of an octave with Steps at 4 plays the last four scale notes before the top. Past Reach the note plays plain. In a chord only the first note runs and the rest are as late as it.
  - Life's passes differ at Evolve 100% and are identical at 0. Over 64 bars it played 1,326 notes on 8 pitches with 2 silent passes of 128, so it re-sows itself when it dies.
  - Multi Motion sends nothing at its defaults. With all four Depths at 50% the lanes run at once on their own numbers and rates (CC 1 changing about 500 times in four bars, CC 10 once a beat). Lane 1's sine peaks at 127 on beat 2 of the bar and reaches 0 on beat 4. Amount at 50% halves a lane's swing (32 to 95), and taking Amount to 0 ends on Center (64) and then sends nothing. Two lanes on one number send only the first lane's shape. Sweeping lane 2's CC knob from 74 to 14 while lane 1 runs sends on 1, 74 and 14 and nothing in between.
  - Motion Arp plays C–E–G up as C E G C E G a 16th apart, down over two octaves from the top G, and Up/Down without repeating the ends. Swing at 66% puts the off-steps at 0.33 of a beat. It stops on the step after the keys come up, and with Latch on it carries on until the next chord's first key. With Shape at Fall and CC Rate at Note, the controller is at 127 in the block before each note starts and falls to 0 by the next. Rise over 1 bar reads 31, 63, 95 and 127 at the four beats. At Depth 0 it sends nothing, and sweeping the CC knob from 1 to 74 sends to those two numbers only.
  - Stages at its defaults in C major plays C C C G D (rest) A F F C over ten steps, and comes round again on step 11.
  - Chance on Motion Arp, Mutate, Stages and Life: at 100% each plays the same notes as the version before it, in 60 of 60 runs with random settings. At 75, 50 and 25% they play about that share of the notes (Motion Arp 175, 124 and 66 of 252), every one where it was at 100%, and at 0 none.
  - CC Motion's sine swings 32 to 95 at Depth 50% (64 ± 32), in about 127 messages a bar, and sends nothing at its default Depth of 0.
  - Note Bend sends the bend one block before the note, and is back at center 82 ms later at the default 80 ms.
- **Buttons and key, measured:**
  - Every hold button matches its knob at the value it stands in for, bit for bit (Wet and Mix 100%, Runaway and Fdbk at the top, Smash and Glitch 100%, Fill and Rate 1/32, Hold and Freeze 100%, Brake and a Normal Stop), and the sound returns when it's let go.
  - Kit Glitch's Repeat loops one step exactly (each pass correlates 1.00 with the last) for as long as it's held.
  - Echo Memory's Freeze keeps playing at −21 dBFS three seconds after the input stops; unfrozen it has faded to −73.
  - Needle Drop's Jump replays the turn from 1.8 s earlier (33 rpm), then goes back to the live sound.
  - Tone Ring in a D# project plays 3.04 semitones up. Tone Ring Key in a minor project matches Tone Ring Minor bit for bit, and in a major one Tone Ring Major.
  - In Key puts Ring Bank's bands and Comb Tine on notes of the scale, within a quarter of a semitone (Comb Tine's delay is a whole number of ticks). Six String's roots land in key at every Y.
  - With no button pressed and a project in C, every plugin's output is identical to the build before, sample for sample.
- **New in 1.2, measured:**
  - Decay times now track the setting (Abyss Verb within 10%).
  - Freeze holds within a few dB over 5 s in all four effects, ignores new input, and lets go cleanly on release.
  - Keytrk follows the notes (Comb Tine at C5 tunes to 436 Hz from 220).
  - Morph Filter's 4-pole mode falls 45 dB over two octaves.
  - Spiral Flange's Thru-0 digs 37 dB notches.
  - Freq Drift's feedback stays stable at every shift.
  - Kit Glitch's Hits mode catches the attack on 22 of 24 hits, and its crossfades cut click energy by 7.5 dB.
  - Grit Forge's ADAA cuts aliasing by about 10 dB at full drive.
  - Crumble's mu-law keeps quiet tails 15 dB cleaner than linear at the same bits.
  - Step Gate's swing lands within a frame.
  - Step Echo's repeats land on their intervals (0, +7 and +12 measure as written); halving Clock Shift's clock drops the echo an octave, and its Half loop plays an octave down.
  - Echo Memory at Scan 0 echoes on Time (300 ms and 500 ms both measure within 10 ms); Oct Up and Oct Down land an octave either side, and Reverse keeps the pitch.
  - Over Top: its bands sum back flat to 0.2 dB. Across the pad it changes character, not just amount: at full Depth, a plucked note's tail comes up 15 dB against its attack at the bottom of the pad, 22 dB in the middle and 14 dB at the top, where the highs are 4 dB brighter. The drum mix's crest factor drops from 17 to 12–15 dB, with no peaks into the limiter.
  - Cloud Verb and Cloud Lite:
    - Decay measures within 2–9% of the setting at 1.5 and 6 s.
    - Their level stays within 1.7 dB of Abyss Verb's on pink noise, at every Size and Bloom.
    - The late tail's fine structure measures 5.5–5.7 dB, as smooth as noise. Abyss Verb measures 6.8–7.2, and Cloud Verb with Mod at 0 measures 7.9.
    - At full Bloom, a hit peaks 0.85 s after it lands instead of 0.2 s.
    - Freeze holds the tail.
  - Twin Drive stays within about 4 dB of the dry level across both drives in every mode.
  - Tone Ring tunes within 2 cents of its note at every octave, from C2 to C5. Its level holds within 3 dB of the dry mix across the pad, and a slide over silence leaves a trail of pinged notes at about −30 dBFS that ring out after release. Its CPU is measured mid-slide, with all four strings ringing (`xsweep` in `busy.txt` moves X every block).
  - Six String holds within about 1 dB of the dry level at every Style and Pitch, with peaks kept off the limiter. In strum, the strings answer each drum hit within 15–150 ms.
  - Sleep wakes in the same block a hit arrives, including one still in a reverb's pre-delay.

## What's in this repo

```
Plugins/
  Thoughtgrain/       Built plugins: copy this folder into the card's Plugins folder
    <name>/plugin.elf
src/
  tg_dsp.h            Shared DSP building blocks
  tg_ks.h             Plucked strings at half rate (Tone Ring, Six String)
  tg_midi.h           Shared parts for the MIDI FX: scheduled notes, held keys, the key
  <name>/<name>.c     One plugin per folder
  kitglitch/demo.c    Kit Glitch's desktop demo renderer
tools/
  fx.py               test, bench, compare and fuzz (see Building from source)
  render.c            Run a plugin over raw audio on the desktop
  note.c              Run or fuzz a MIDI FX on the desktop (prints the notes it plays)
  fuzz.c              Random audio and control changes under sanitizers (fx.py fuzz)
  bench.c, startup.c, link.ld   The emulated Cortex-M7 bench
  busy.txt            The busy settings the bench and compare use
audio/
  kit-glitch-demo.mp3       Kit Glitch: dry → gentle → intense → wild → dry
  audition.mp3              The other 24, five seconds each
  audition-timeline.txt     Where each effect starts in audition.mp3
```

## Changelog

**1.2.0 (alpha, not yet tested on a bento):** new controls for every effect, a new effect, and a 30% CPU ceiling.
- **Chance on four more MIDI FX,** asked for by a user: **Motion Arp**, **Mutate**, **Stages** and **Life** each have a Chance control. Under 100% some of their notes are left out at random, and everything else stays where it was (the arp keeps its place, Mutate's loop and Life's grid aren't touched). It starts at 100%, where each of the four plays exactly as before, so saved projects are unaffected. With Ratchet, Note Echo, Feel, Euclid, Polyrhythm and Runner, ten MIDI FX now have one.
- **Four effects moved in the browser.** Vista Chorus, Spiral Flange, Phase Blend and Freq Drift are now under **Modulation**, the category SDK 1.3 added for chorus, flanger and phaser.
- **Recall 1.2: Capture does Clear's job too,** so the Clear button is gone and Recall's four buttons all fit on the track screen. Press Capture with a loop playing: if you've played something new over it, that becomes the loop; if not, the loop is dropped and it starts listening again. If a loop already holds all 64 notes it can remember, there's no room to keep what you play over it, and Capture leaves silence; press it again to reset.
- **A tidy-up of names and order across the collection.** Nothing sounds different and saved projects are unaffected (controls are saved by a hidden key, which didn't change). The same idea now has the same name everywhere: for example Spread became **Width** on six effects, Low Cut and HP became **HPF**, Sense became **Sens**, Key became **In Key** on Harmony and Thump, and the knobs called Freeze on Bloom Field and Crumble are now **Pad** and **Stutter**, so Freeze only ever means the hold button. Cryptic labels were spelled out (SRR is **Rate Div**, Pkt Amt is **Drop Amt**, Gens is **Copies**, Crescend is **Swell**). Sixteen plugins had controls moved: Warm Strip's pad controls are now first, toggles that sat among knobs moved after them, Recall leads with Mode, and Life and Multi Motion lead with the control you ride. The full list of renames is in the pull request.
- **Four new effects**, for forty-six. **Vowel** is a formant filter that slides through A, E, I, O and U. **Harmony** adds one or two voices a third, fifth or octave away, in the project's key; as an insert it reads the track's notes to pick the right interval and to shift cleanly. **Pump** ducks the level in time with the song (or on each note, or each touch), on everything or just the lows. **Thump** puts a tuned sine drop under every hit, in the project's key.
- **Kit Glitch 1.3** has a **Rewind** button: hold it and the last third of a second plays backwards. Nothing else about it changes.
- Two ideas turned out to be here already, so I didn't build them again: the gated reverb is Iron Verb's **Gate** control, and the telephone and radio sounds are Band Stack's **Phone**, **Radio** and **Megaphone** presets.
- **Three new MIDI FX**, for nineteen: **Fill** (a drum fill at the end of every few bars, made from the drums the pattern uses, or on a button), **Runner** (a quick scale run into each note) and **Life** (an 8 by 8 Game of Life whose passes play as notes in key).
- **More in four MIDI FX.** Ratchet 1.2 has **Pressure**: with aftertouch, press into a note to roll it, harder for faster. Key 1.1 adds **7th, 9th and Open** to Harmony and an **Invert** control. CC Motion 1.2 and Multi Motion 1.1 add two shapes that aren't LFOs, **Note** and **Velocity**, so a controller can follow what you play. Every new control starts off: with them left alone, all four play exactly as before (checked note for note against the last versions).
- **New MIDI FX: Multi Motion**: four of CC Motion's LFOs at once, each with its own controller number, shape, rate, depth and center, plus one Amount that scales them all. CC Motion stays as it is, for one controller, pitch bend or pressure.
- **New MIDI FX: Motion Arp**, asked for by a user: an arpeggiator (Up, Down, Up/Down, Random, As Played, Chord; octaves, swing, latch) that also sends a controller, pitch bend or pressure in time with itself. Per note it's an envelope or a new random value on every step; over bars it's a slow sweep. For synced filter or envelope moves on an instrument, from the one MIDI FX slot a track has.
- **New effect: Warm Strip**, a channel strip for colour, asked for by a user: drive, then a low- or high-pass filter, then a one-knob compressor, with four buttons for their character (Tape or Tube, symmetric or asymmetric, low- or high-pass, slow or fast). It's the plain, not-too-wild saturation and compression the other drives here aren't.
- **Six new MIDI FX**, for fourteen: **Key** (keeps notes in the project's key, moves a pattern to the key you play, and adds a harmony), **Note Gate** (lets notes through by a rhythm, by bar, or while you hold a button), **Strum** (spreads chords out in time), **Latch** (notes hold until the next ones), **Polyrhythm** (four Euclidean lanes of different lengths) and **Stages** (eight stages of pitch and count).
- **More in five of the first eight.** Ratchet 1.1 has **Rise**, a build you hold: the roll doubles in speed and swells. Feel 1.1 has **Accent** (lean on the downbeat, backbeats, offbeats or every beat) and a **Wave** that pushes timing, velocity and pitch over the bar. Note Bend 1.1 has **Mono**. CC Motion 1.1 has **One Shot**, a swell or fade per note. Recall 1.1 has **Slices** and **Shuffle**, which deal the loop's pieces into a new order, and an **Answer** mode that plays your phrases back to you, changed. Recall now remembers 64 notes instead of 72, to make room. Nothing that was saved changes: every new control starts where the old behaviour was.
- **CC Motion 1.0.1: it no longer touches controllers you didn't pick.** Turning its CC knob used to send the LFO to every number the knob passed, volume (7) and expression (11) included, and a controller keeps the last value it's sent, so a track could be left silent even with the effect removed. Now it goes quiet while CC or Dest is being turned and starts on the new number once the knob rests. Depth starts at 0 and sends nothing there, so loading it changes nothing. The CC range is 1–119 (no channel mode messages), and bank select, data entry and the RPN controllers are skipped.
- **The plugins moved into one folder: `Plugins/Thoughtgrain`.** The bento now reads plugins two folders deep, so they're grouped under the creator's name: they can't collide with another developer's folder, and an update is one folder to replace. **If you're updating, delete the old folders from the card's `Plugins` folder first** (the list is in [Installing](#updating-from-an-earlier-download)), or the bento finds every plugin twice and refuses one copy. Saved projects aren't affected.
- **Eight MIDI FX**, the first here (see [MIDI FX](#midi-fx)): **Ratchet** (rolls, bursts, Euclidean figures and flams from each note), **Note Echo** (a note delay with pitch steps and a bounce), **Feel** (live quantize with forgiveness, swing, loosen, velocity and length), **Mutate** (loops your last notes and slowly changes them), **Euclid** (Euclidean rhythms from held keys, or alone on a drum track), **Recall** (always listening: Capture loops the last bars you played), **CC Motion** (a synced LFO as a controller, pitch bend or aftertouch) and **Note Bend** (every note slides into pitch). They follow the tempo and the project's key, and none can leave a note hanging.
- **New effect: Key Warp**, for synths. It follows the notes on the track and gives every key its own tuning (random sweet and sour keys, or just intonation, Pythagorean, meantone, quarter tones or a stretched piano on the project's root) and its own glitch habits: stutters, gates, reversed attacks, octave jumps and dives that land on the notes. Detune and Glitch are on the pad, with Smash and Reroll buttons. With no notes, hits in the audio stand in for them.
- **Buttons, the project's key, and the cut controls back.** SDK 1.3 added buttons and the project's key, and it shows 32 controls after all, so the 16-control cap never came.
  - **Buttons** (inserts only, under the knobs). Latching: Freeze on the four reverbs and Petal Echo, Hold on Bloom Field, Loop on Clock Shift, Reverse on Grain Shift, Inverse on Data Rot, Thru-0 on Spiral Flange and Auto on Squeeze are now buttons (saved settings carry over), and Echo Memory gets a **Freeze**. Hold buttons, all new:
    - **Wet** on the four reverbs: all wet while held, a wash.
    - **Runaway** on Petal Echo, Step Echo and Clock Shift: feedback to the top while held.
    - **Kit Glitch:** **Repeat** (a beat repeat of the last step) and **Smash** (full Glitch).
    - **Step Gate:** **Fill** (1/32 rolls) and **Open** (the gate opens).
    - **Morph Filter:** **Trig** plays the envelope by hand, so it works on tracks with no notes.
    - **Needle Drop:** **Jump** skips a groove now. **Data Rot:** **Dropout**. **Crumble:** **Hold** (every slice stutters). **Worn Copy:** **Brake** (the tape stops while held).
  - **Key.** The four Tone Rings start on the project's root, and a fifth, **Tone Ring Key**, plays the project's scale. Six String's roots step through the key. **In Key** on Ring Bank and Comb Tine tunes them to it, and Grain Shift's Scale gets a Key choice. A chromatic project, or one in C for Tone Ring, sounds as before.
  - **Back:** Step Gate's 16 **Step** knobs (Pattern's first choice is Steps again, and they start on the old Classic pattern), Comb Tine's **Bits**, Halo Rise's **Width**, Morph Filter's **Poles** and Precision EQ's preset **Amount**, each with its old name inside, so settings saved before the cut come back.
  - **Fixes**, found by a new fuzz test (`fx.py fuzz`, see [How I tested them](#how-i-tested-them)): Needle Drop clicked loudly with Wow past about 40% (its wow delay went below zero), and Bloom Field could read outside its pad with Octave up, Detune and Error together.
  - Every default sounds as before, sample for sample, and every effect stays at or under 30% CPU. To stay there, Morph Filter's 4-pole stage, Crumble's stutter and Needle Drop's skip memory got lighter. The skip memory now averages two frames of every four instead of all four, so a skip is a touch brighter.
- **Built with SDK 1.3, so it needs bento firmware 1.7.7 or later.** Older firmware refuses every plugin here with "built for another SDK version". The code is the same, byte for byte: only the SDK version stamped in each plugin changed, so the sound and CPU are exactly as before. Because every `plugin.elf` is a new file, a plugin the bento refused after a crash (`crashed; replace the file`) loads again once you copy it over.
- **New controls where the LFO came off.** Two shared building blocks, written once: **Duck** on Abyss Verb, Iron Verb, Cloud Lite and Halo Rise, and **Env** (the input's level moving the main control: an auto-wah) on Dusk LP, Comb Tine, Freq Drift and Phase Blend. And one-offs:
  - **Iron Verb:** Gate, the 80s gated plate.
  - **Halo Rise:** Detune, a slow drift on the shimmer.
  - **Needle Drop:** Skip, the needle jumping back a groove.
  - **Vista Chorus:** Voices (1–3) and Sync.
  - **Spiral Flange** and **Grain Shift:** Spread.
  - **Comb Tine** and **Freq Drift:** a Shape for their own LFO.
  - **Bloom Field:** Tone and Detune.
  - **Step Gate:** Stereo and a Filter mode.
  - **Squeeze:** Detect (Peak/RMS) and Link.
  - **Punch Shaper:** B.Freq.

  Every default sounds as before, and every effect stays at or under 30% CPU. Cloud Lite's planned Bass control didn't fit under the ceiling. Spiral Flange's Depth already works as its Mix, and Phase Blend's Lag already does what Spread would have, so neither got those.
- **What the merged effects did best lives on.** Abyss Verb gets Great Hall's **Early** reflections (six panned taps) and a **Width** up to 150%. Petal Echo's **Fdbk** goes to 110%, so it swells like Hot Echo did (its Width at 100% was already a ping-pong). Worn Copy gets Tape Wow's range: a **Speed** for the wow (0.2–9 Hz) and a Wow that reaches about two semitones of warble at the top. Defaults sound as before, except Abyss Verb's Early at 30%.
- **Fewer, clearer effects.** After a measured review of every effect, four that did another's job are gone: **Great Hall** (Abyss Verb covers it), **Hot Echo** (Petal Echo), **Tape Wow** (Worn Copy) and **Strip EQ** (Precision EQ). What made each one different moves to its sibling in the next update. Projects that used them will find them missing.
- **The mod LFO stays on 11 effects:** Kit Glitch, Clock Shift, Crease Filter, Crumble, Data Rot, Echo Memory, Grit Forge, Morph Filter, Ring Bank, Step Echo and Twin Drive. On the other 19 it barely moved the sound (mostly just wobbling Mix) or doubled the effect's own LFO, so it's gone. That frees about 25 KB of code across the set, so about 12 effects fit in a project instead of 11. Their sound is unchanged, bit for bit, and the freed slots get new controls in the next update.
- **Level and noise fixes, from a measured review of every effect:**
  - **Squeeze:** Y is now Ratio, not Makeup (which made the middle of the pad 12 dB louder), and Auto restores what a −12 dB signal loses. The pad holds within about 1 dB.
  - **Swell Press:** Swell gets a makeup that follows the energy getting through (it dropped up to 25 dB on drums), and full sag gets 8 dB more. Within 3 dB across the pad.
  - **Grit Forge:** a trim by Drive and Rect (Rect cost up to 12 dB).
  - **Morph Filter:** a makeup by Type and Reso (the middle of the pad sat 8 dB low).
  - **Twin Drive:** a DC blocker after the fuzz, which clips off-center on purpose and left a 0 Hz offset 26 dB under the signal.
  - **Crease Filter:** its cutoff glides across each block, every 16 frames, instead of stepping once a block, so an LFO sweep on Freq no longer zippers (stray energy from −50 down to −78 dB).
  - **Abyss Verb and Iron Verb:** past 50% Mix, as the dry fades out, the wet gets a makeup by Decay or Size; short tails at full wet were 4–9 dB under the dry. Below 50% nothing changes.
- **Two new pad-only string effects.** **Tone Ring** is a string resonator you play by sliding: X picks a note in a scale over three octaves, each new note pings the string, and Y sets how long it rings and how much of the mix it takes. It comes in four plugins (Minor, Major, Penta and Dorian, all in C) that share one folder. **Six String** is six strings in an open chord that the sound plays: X goes from a smooth hum through strumming on every hit to snapped plucks, and Y sets the root. Both run their strings at 24 kHz and stay under 30% CPU, Tone Ring measured mid-slide.
- **One control order for every insert.** Knobs 1 and 2 are now always the effect's X and Y, then the core sound, then shaping, Mix and the LFO, with the least-used control last (see the conventions in [Effect reference](#effect-reference)). The LFO's five controls now run Dest, Amt, Rate, Sync, Wave, in the order you set them up. Nothing was renamed and nothing sounds different: the bento saves settings by name, so saved projects load exactly as before, and the audio from every effect is identical, sample for sample, to the old order.
- **New effect: Needle Drop**, a record player: crackle, hiss, rumble, wow, wear, width and speed.
- **Every effect is heard the moment you add it.** Effects whose defaults did nothing now start somewhere useful: Crumble at 6 bits with SRR 4, and the three EQs on a preset (Band Stack: Radio, Precision EQ: Warm, Strip EQ: Smile). Subtle ones are a little stronger: Swell Press's Dynamics 50%, Squeeze's Auto on, and Mix 40% on Abyss Verb, Great Hall, Iron Verb and Hot Echo. Ones that jumped in level don't: Crease Filter's Out Lvl −7 dB. Saved projects keep their own settings.
- **EQ presets:** Band Stack, Precision EQ and Strip EQ get Preset and Amount controls: a curve laid on top of the knobs, level-matched, at no extra CPU.
- **Grit Forge's level now holds as you turn Drive up.** Its compensation only suited full-scale input, so at ordinary levels Drive made it up to 9 dB louder; a measured trim keeps it within a few dB. Projects that use it will be quieter than before.
- **Four new performance effects:** **Bloom Field** (a listening sampler: each note blooms into a pad and its start repeats), **Halo Rise** (shimmer reverb), **Swell Press** (a playable compressor: sag, bouncy or twitchy gain, swells, dynamic EQ) and **Worn Copy** (tape generations, failures and a tape stop).
- **Five more new effects:** **Twin Drive** (an overdrive and a fuzz, chained either way, side by side or ring-multiplied), **Step Echo** (a delay whose clock steps through intervals, so echoes become melodies), **Clock Shift** (a delay and micro-looper on one clock you slow down and speed up), **Data Rot** (a codec breaking up: sparkly dropouts and lost packets) and **Echo Memory** (a delay that pulls fragments from the last 2.7 s, scattered, reversed or shifted). All five start somewhere you can hear.
- **16 controls at most per plugin**, ready for the next SDK (which drops the limit from 32 to 16). Seven plugins were over:
  - **Step Gate** (31 → 15): the 16 Step knobs are gone. Pattern now holds 16 patterns, and the first, Classic, is the old Step knobs' default pattern, so a new Step Gate sounds as it did.
  - **Bloom Field:** its LFO loses Wave (sine only).
  - **Comb Tine:** Bits is gone (always 16-bit), and so is the Bits LFO destination.
  - **Halo Rise:** Width is gone (always full width), and so is the Width LFO destination.
  - **Morph Filter:** Poles is gone (always 12 dB/octave).
  - **Precision EQ:** the preset Amount is gone (a preset is always all the way in).
  - **Worn Copy:** Stop Tm moves into Stop, which is now Off, Quick, Normal or Slow (0.2, 0.5 or 1.2 s).

  Each removed control is now fixed at its old default (sine is the default LFO shape, and Normal is the old 500 ms stop), so every one of these sounds as it did when first loaded. Settings saved with the old controls won't carry over.
- **Band Stack moves to EQ** in the FX browser (it was under Filter), next to the other two EQs.
- **New effect: Over Top**, a Live FX-only "over the top" three-band upward and downward compressor modeled on Vital's open-source multiband compressor. X (Depth) blends in and then drives into it; Y (Shape) morphs from a slow, pumping downward squash, through the classic setting, to a fast, bright, fizzy lift.
- **New effect: Ring Bank**, a resonant filterbank. Seven ringing bandpass bands (60 Hz to 6 kHz) with their own levels, Reso on X (it sings near the top), and a Low, Band, High or Notch contour that Sweep (Y) moves along the bank. Its LFO has an extra Env shape, an envelope follower.
- **Shorter LFO labels**, so every label fits in 8 characters: LFO Shape is now **LFO Wave** and LFO Depth is now **LFO Amt**. Only the names on screen changed, so saved settings carry over.
- **New effect: Cloud Verb / Cloud Lite**, a lush modulated reverb: an 8-line network with all eight lines moving, Bloom (a swell built from three long allpasses), and Decay up to 60 s. It's one engine in two plugins: Cloud Verb (Live FX, 150 KB, lines up to 680 ms, with two pad controls, Space and Bloom, that each move several of the engine's) and Cloud Lite (insert, 60 KB, lines up to 170 ms, every control).
- **Tools:** `render.c` timed changes (`key=value@seconds`) now work (the time was looked for in the key). `fx.py bench` and `check.render_fx` take `folder/plugin` for the second plugin in a file, and the bench gives a plugin up to 256 KB.
- Usage guide: [`GUIDE.md`](GUIDE.md) goes through every control of every effect, with how I use it and why.
- **Reverbs:** Freeze and Mod on all three; Great Hall feeds the stereo difference into its tail; Abyss Verb adds early reflections under 0.5 s; Iron Verb gets Air. Their cores run at 12 kHz.
- **Delays and glitch:** Kit Glitch's Trigger (Grid, Hits, Touch) and crossfaded repeats; Petal Echo's Age, Duck and Freeze; Hot Echo's Warm and Duck; Crumble's continuous Bits, mu-law Curve and Dither.
- **Filters:** Keytrk on Comb Tine, Dusk LP and Morph Filter; Comb Tine's Low and Bits; Dusk LP's Drive and LFO Shape; Morph Filter's Input follower, 4-pole mode and Drive; Band Stack's Focus.
- **Modulation:** Vista Chorus's Age and triangle LFO; Phase Blend's Sync and FB From; Spiral Flange's Sync and through-zero mode; Tape Wow's Age; Grain Shift's Spray, Scale and Reverse; Freq Drift's Fdbk.
- **Dynamics, dirt and EQ:** Squeeze's Knee, Auto and Glue; Punch Shaper's A.Time, S.Time and Clip; Step Gate's Swing, Pattern and Shape; Grit Forge's anti-aliased drive and Bias; both EQs glide instead of stepping, and Strip EQ gets Drive.
- **Mod LFO** on every effect except the EQs: Rate, Sync, Shape, Depth and Dest, moving one of the effect's own controls.
- **Sleep:** effects skip their work through silence.
- **Fix:** 16-bit delay lines now round to nearest instead of truncating toward zero. Truncation shaved a little off every pass of a feedback loop, which cut quiet reverb tails short (Great Hall at Size 8 decayed in 3.4 s) and dulled the end of long echoes.
- Every effect is under 30% of the CPU budget in its heaviest setting, LFO included. Crumble got a rewrite to get there (27%, from 34%): see [Performance](#performance). Its mu-law curve now holds each value for at least two frames.
- `tools/` holds the bench, renderer and comparison scripts.

**1.1.2 (alpha):** Comb Tine goes lo-fi: half-rate, whole-sample delays and a held output make it grittier, even deeper (nearly 40 dB peak to notch) and much lighter (15% of the budget, from 27%). High pitches now tune in small steps.

**1.1.1 (alpha):** Comb Tine is a much deeper comb: a feed-forward path digs the notches, and it now defaults to 100% wet with the feedback low-pass open. Its level stays about even across the Fdbk range.

**1.1.0 (alpha):** much lighter on the CPU, 56% less work across the set and 60–77% on the heaviest effects, so they keep running when the rest of the bento is busy. See [Performance](#performance) for the numbers and what changed. The reverbs now run at 16 kHz internally (tails stop at about 7 kHz).

**1.0.0:** first release: Kit Glitch and 23 effects.

© 2026 Thoughtgrain.
