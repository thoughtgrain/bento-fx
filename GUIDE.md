# bento-fx usage guide

The [README](README.md) tells you what every control *is*: its range, its default, what it does. This guide is the other half. It covers how I actually use each one, where the sweet spots are, which controls lean on each other, and why they behave the way they do. Every effect gets a quick "start here" recipe, then a walk through its controls in the order they show up on the bento.

The audio effects come first. The eight [MIDI FX](#midi-fx) (Ratchet, Note Echo, Feel, Mutate, Euclid, Recall, CC Motion and Note Bend) have their own part at the end: they work on a track's notes instead of its sound, so the notes below about Live FX, Mix, Sleep and CPU don't apply to them.

A few things hold for all of them, so I'll say them once:

- **Live FX vs insert.** As a Live FX, only the two X/Y controls move; everything else sits at its default. So when I say "the default is a good Live FX," that's on purpose. Anything that follows notes (Key Trk, Phase restarts, Kit Glitch's Hits trigger, Morph Filter's note envelope) needs the effect on a track insert, because Live FX don't get notes.
- **Every effect is set up to be heard the moment you add it**, without a big jump in level. The EQs start on a preset; set it to Off for a flat start.
- **Mix on delays and reverbs** keeps the dry at full level up to 50% and brings the wet to full by 50%. So 50% isn't "half and half," it's "both at full." For a send-style sound on an insert, I park these at 20–35%.
- **Sleep.** Every effect stops working through silence and passes the dry signal, so leaving one on an empty track costs almost nothing. Worn Copy and Needle Drop stay awake while their noise is up, because the hiss is part of the sound.
- **The same layout everywhere.** On a track insert, knobs 1 and 2 are always X and Y, so the two controls I perform with on the pad are also the first two I find on the track. The rest of the top row is the core sound; the second row is shaping and character, then Mix, then the LFO (Dest, Amt, Rate, Sync, Wave), so on the effects that have one, the LFO sits in the same spot. The one knob on the third row is the control I touch least. I kept the bands first on Ring Bank and Band Stack, because a filterbank reads left to right like a spectrum, and Precision EQ starts with Preset. The walk-throughs below follow this order.
- **CPU.** Every effect stays under 30% of its budget in its heaviest setting, so you can stack them without the bento switching any off. Code space is the real limit: about 12 effects loaded in one project at once. They all live on the card, so swap them per project.

---

## Contents

- [The mod LFO (on eleven effects)](#the-mod-lfo)
- Glitch and lo-fi: [Kit Glitch](#kit-glitch) · [Key Warp](#key-warp) · [Crumble](#crumble) · [Bloom Field](#bloom-field) · [Data Rot](#data-rot)
- Reverbs: [Abyss Verb](#abyss-verb) · [Iron Verb](#iron-verb) · [Halo Rise](#halo-rise) · [Cloud Verb (and Cloud Lite)](#cloud-verb)
- Delays: [Petal Echo](#petal-echo) · [Step Echo](#step-echo) · [Clock Shift](#clock-shift) · [Echo Memory](#echo-memory)
- Filters: [Band Stack](#band-stack) · [Comb Tine](#comb-tine) · [Crease Filter](#crease-filter) · [Dusk LP](#dusk-lp) · [Morph Filter](#morph-filter) · [Vowel](#vowel) · [Ring Bank](#ring-bank) · [Tone Ring](#tone-ring) · [Six String](#six-string)
- Pitch and modulation: [Freq Drift](#freq-drift) · [Grain Shift](#grain-shift) · [Harmony](#harmony) · [Phase Blend](#phase-blend) · [Spiral Flange](#spiral-flange) · [Vista Chorus](#vista-chorus)
- Tape and vinyl: [Worn Copy](#worn-copy) · [Needle Drop](#needle-drop)
- Dynamics and dirt: [Squeeze](#squeeze) · [Swell Press](#swell-press) · [Punch Shaper](#punch-shaper) · [Grit Forge](#grit-forge) · [Twin Drive](#twin-drive) · [Warm Strip](#warm-strip) · [Pump](#pump) · [Thump](#thump) · [Over Top](#over-top) · [Step Gate](#step-gate)
- EQ: [Precision EQ](#precision-eq)
- [MIDI FX](#midi-fx): [Ratchet](#ratchet) · [Motion Arp](#motion-arp) · [Note Echo](#note-echo) · [Feel](#feel) · [Mutate](#mutate) · [Euclid](#euclid) · [Polyrhythm](#polyrhythm) · [Stages](#stages) · [Recall](#recall) · [Key](#key) · [Strum](#strum) · [Note Gate](#note-gate) · [Latch](#latch) · [CC Motion](#cc-motion) · [Multi Motion](#multi-motion) · [Note Bend](#note-bend) · [Fill](#fill) · [Runner](#runner) · [Life](#life)

---

## The mod LFO

Eleven effects have the same five controls, together after Mix and in this order: Kit Glitch, Clock Shift, Crease Filter, Crumble, Data Rot, Echo Memory, Grit Forge, Morph Filter, Ring Bank, Step Echo and Twin Drive. I took it off the rest, where it mostly wobbled Mix or doubled an LFO the effect already has. They run one LFO that moves one of the effect's own controls, as if you were turning that knob yourself.

- **LFO Dest** — Start here. Nothing happens until it's set to something other than Off. The list is different for each effect, and I picked controls that sound good moving.
- **LFO Amt** — How far it moves the control: at 100% it sweeps half the control's range either way. I start around 20–30% and go up from there. Negative flips the direction, which matters for Saw and Ramp. On frequency-type controls (Hz, times) the sweep is in octaves, so 30% on a filter cutoff is a musical wobble rather than a jump to the top.
- **LFO Rate** — 0.02 to 10 Hz, used when Sync is Off. Below 0.2 Hz is "slowly evolving," 0.5–3 Hz is "obviously moving," and above 5 Hz starts to sound like tremolo or vibrato.
- **LFO Sync** — Locks the cycle to the song, from 4 bars down to a 16th. While the song plays, it lands in the same spot in the bar every time, so a modulated filter or gate repeats the same way each pass. I use 1 bar or 2 bars for sweeps and 1/4 or 1/8 for rhythmic movement.
- **LFO Wave** — Sine and Tri for smooth sweeps. Saw (falling) and Ramp (rising) for builds and drops. Square to flip between two settings. S&H for a new random value every cycle, which is great on Size, Freq or Error-type controls for "something different every bar."

**Why it's a block-rate LFO.** It moves the control once per 128-frame block (2.7 ms). Most effects already smooth their controls inside a block, so you hear a glide, not steps. It costs about 0.2% CPU.

---

## Kit Glitch

**What I reach for it for:** turning a straight drum loop into something that sounds programmed by a person with too much coffee. It works on anything, but it's built for drums.

**Start here:** load it on the drum track, Trig on Hits, Pattern A, Glitch 40%, Chaos 30%. Play the loop and push Glitch up and down. When you find a pattern you like, keep that letter; it'll repeat the same way every two bars.

- **Glitch (X)** — The intensity knob, and the one you'll perform with. Under 20% you get a stray repeat or reverse every so often, which is great for keeping a loop alive without anyone noticing. 50% is busy. 80%+ is a full breakdown, with ratchets and rolls on almost every step.
- **Chaos (Y)** — The *character* knob. Low Chaos keeps the glitches rhythmic (stutters, gates), so the groove survives. High Chaos brings in reverses, pitch jumps, tape stops and crush, which are more dramatic but less "in the pocket." For live use I keep Chaos low and ride Glitch, then flick Chaos up for a fill.
- **Grid** — The step size the dice roll on. 1/16 is the natural one. 1/32 makes everything twitchier and more ratchety. 1/8 is lazy and broad. At slow tempos the step halves to fit in memory, so don't be surprised if 1/8 at 70 BPM acts like 1/16.
- **Pattern** — The reason this is usable live. A–H make the random choices repeat every two bars, so the glitch becomes part of the arrangement instead of noise. Free never repeats, which is good for a one-off fill or a jam.
- **Trig** — Grid follows the song's grid. **Hits** restarts each step on the track's notes, so stutters land exactly on the attacks; it's my default on drums (inserts only). **Touch** starts the pattern the moment you press the pad, which makes it feel like a performance pad.
- **Mix** — I leave it at 100%, so the edits stay sharp. Lower it if you want the straight loop running underneath the glitches.
- **LFO** — Glitch on a 4-bar Ramp gives you a build that falls apart toward the drop. S&H on Chaos changes the flavor every bar.
- **Repeat** (button) — A beat repeat. Hold it and the last step loops from that moment, as long as you hold. Change Grid first to pick the size of the loop: 1/8 for a chunky repeat, 1/32 for a buzz.
- **Smash** (button) — Hold it for full Glitch. It's the fill button: leave Glitch low and hit Smash at the end of the bar.
- **Rewind** (button) — Hold it and the last third of a second plays backwards, over and over. Press it on the last beat of a bar and let go on the one: a reverse swell into the downbeat. It works with Glitch at 0, so it can be the only thing the effect does.

---

## Key Warp

**What I reach for it for:** making a synth feel like a strange, slightly broken instrument with a personality. Every key is a little off in its own way, and some keys bite back with a glitch. It turns a plain sequence into something that sounds hand-tuned and unstable.

**Start here:** put it on a synth track. The default (Rand A at 35%, Glitch 25%) makes a few keys sour and a few keys glitchy. Play a scale slowly and listen for which is which, then write the part around them. For chords, try Tuning on Just with Detune at 100%: the home key's chords go smooth and still.

- **Detune (X)** — How far off the keys are. 15–35% is "old synth that needs a service". 60%+ is properly microtonal, with keys landing between the notes. With Just, Pythag or Meantone, 100% is the real tuning.
- **Glitch (Y)** — How many keys glitch. At 25% it's a few keys; play around them or lean on them. At 100% every note glitches.
- **Chaos** — Low keeps it rhythmic: stutters and chops that sit in the groove. High brings reversed attacks, octave jumps and dives, which sound more like the synth is misfiring.
- **Tuning** — Rand A, B and C are three different random keyboards. Just makes thirds and fifths pure in the project's key (and rough in distant keys, which is half the fun). Quarter drops the in-between keys a quarter tone for an instant Middle Eastern tilt. Stretch makes the low end flat and the top sharp, like an old piano.
- **Mode** — Keys is the default and the point: the same key always does the same thing, so it's an instrument you can learn. Free rolls dice on every note, for when you want surprise instead.
- **Rate** — How long a glitch lasts. 1/16 fits most parts. 1/32 is a quick hiccup, 1/8 a big gesture.
- **Glide** — How fast the tuning slides between keys. Short is crisp. Push it up and each note swoops into its tuning, like a drunk portamento.
- **Drift** — A slow wander of the pitch. A little makes it feel analog.
- **Width** — Left goes flat, right goes sharp. It's a wide, gentle chorus even with Detune at 0.
- **Mix** — 100% is the bent sound alone. Around 50% the dry and the bent sound beat against each other.
- **Smash** (button) — Hold it and every note glitches. Use it for a fill.
- **Reroll** (button) — Deals a new random keyboard. Press it until you like which keys are sour, but note it goes back to the first set when the project reloads.

**Why the whole sound bends, not each note.** It works on the audio coming out of the synth, where the notes are already mixed together, so a chord takes the newest key's tuning. On a mono line that's exactly per-key tuning. On chords it's more like the whole synth leaning with each new note.

**As a Live FX** it can't see notes, so each hit in the audio counts as a new key. On drums or a loop that gives every hit its own tuning and the odd glitch.

---

## Crumble

**What I reach for it for:** lo-fi on purpose. Sampler grit, broken digital, a toy keyboard, a phone line.

**Start here:** the defaults, Bits 6 and Rate Div 4, are an obvious lo-fi crunch. Bits 8 with Drive 20% is a classic 8-bit sampler. Then try Curve on mu-law for a darker, quieter-tail crunch.

- **Rate Div (X)** — Sample-rate reduction: each sample held for this many frames. 2–4 takes the sparkle off. 8–16 is aliasing heaven: metallic, inharmonic upper tones. 32+ is a gritty buzz. This is the one I ride live.
- **Bits** — Continuous, so you can sweep it smoothly. 12 sounds "vintage sampler." 8 is obviously crunchy. Below 5 it turns into buzz and fizz. Because it's continuous, it's lovely on the LFO.
- **Drive** — Overdrive *before* the crusher. A little pushes the signal up into more of the quantizer's steps, so it crunches more evenly. A lot gives you a fuzz-into-bitcrusher sound.
- **Curve** — Linear is the normal bitcrusher. mu-law spends its steps on quiet sounds, like 8-bit samplers and phone codecs, so quiet tails stay clean while loud parts get gritty. It's the more "musical" crunch. It holds each value for at least 2 frames (as if Rate Div were 2) to save CPU, which you won't hear once you're crushing anyway.
- **Dither** — Adds noise before the quantizer. At very low bit depths it trades the buzzy, gated edge for hiss, which sounds smoother. I use it around 4–6 bits on pads.
- **Rate / Ring** — Ring modulation. Low Rates (under 20 Hz) act like a choppy tremolo. 100–500 Hz goes bell-like and metallic. Ring sets how much. On drums, a low Ring at 200 Hz or so adds a tuned clang.
- **Drop** — Random cut-outs on the grid. A little is a "bad cable" effect; a lot chops the sound into a stuttery rhythm.
- **Stutter / St Time** — Chance of a short stutter on each slice, and the slice length. Stutter at 20% with St Time at 1/16 is a nice "it's glitching a bit" on loops. Rand picks a new length each time.
- **LFO** — Bits or Rate Div on a slow sine is the classic "dirtier, cleaner, dirtier" sweep.
- **Hold** (button) — Hold it and every slice stutters. Set St Time first for the size of the stutter.

---

## Bloom Field

**What I reach for it for:** playing over myself. Every new note or chord becomes a pad that holds underneath while I keep playing, and/or a little looping repeat of that note's start. It's the most "instrument-like" effect in the set.

**Start here:** on a synth or keys track as an insert, Mix 50%, Pad 70%, Glitch 0, Sustain 80%, Swell 300 ms. Play slow chords. Each chord should bloom in a moment after you play it and hold until the next. Then bring Glitch up to hear the repeats.

- **Pad (X)** — The pad's level. As a Live FX, X and Y become a pad-vs-repeats mixer, which is a fun thing to perform with.
- **Glitch (Y)** — The repeats' level. The repeat plays the first Size of each note over and over until the next note cuts it off. The note plays dry while it's being recorded, so you never hear it doubled.
- **Size** — How long the repeated slice is. 20–60 ms gives a buzzy, granular stutter. 100–150 ms catches a pluck's attack. 235 ms (the max) catches a whole short note. It's capped by memory: the four recordings fill all 64 KB.
- **Sens** — How easily it hears a new note. This is the control people will fight with, so here's the logic: it compares a fast level follower to a slow one, and a note is "new" when the fast one jumps past the slow one. Raising Sens lowers the jump it needs (down to 1.3×) and lets quieter notes count (down to −60 dB). On a clean synth, 30–50% works. On a dense drum loop, keep it low, or it'll re-trigger constantly and the pad will never settle. If it's missing notes, turn it up.
- **Octave** — Plays the pad an octave down or up. Up is shimmery and great with Width; down is a sub-pad that thickens a thin sound.
- **Swell** — How long each new pad fades in, and how long the old one takes to fade out. Short (10–50 ms) makes chord changes snappy. 1–3 s gives slow, washy transitions, like a string section catching up.
- **Sustain** — How long the pad and the repeats hold. Around 50% they fade over a couple of seconds, which is nice when you play sparsely. At 100% they hold forever, until the next note replaces them.
- **Error** — Mistakes: detuned and reversed grains in the pad, and repeats that go backwards, drop an octave, cut short, start elsewhere or get skipped. 15–30% adds life. 70%+ falls apart beautifully.
- **Texture** — Left takes bits away (down to 4) for a lo-fi pad; right adds a gritty drive. The center is clean.
- **Tone** — A low-pass on the pad, from wide open down to 1 kHz. Pull it down to sink the pad behind what you're playing.
- **Detune** — Plays the pad's two grains up to 25 cents apart, so it beats against itself like a chorused string pad.
- **Mix** — 50% keeps your playing up front with the pad underneath. At 100% you hear only the pads and repeats, which is great for ambient beds where the dry attack would be too much.
- **Width** — Pans each grain somewhere random, so the pad goes wide even from a mono source. 50% is a comfortable width; 100% feels like it's all around you.
- **Hold** (button) — Stops listening. Whatever pad and repeat it has right now stay, whatever you play on top. It's my favorite performance move: play a chord, Hold on, solo over it, Hold off.
- **How it works, and why that matters:** 25 ms after a note starts (past its attack), it records the next 107 ms and plays it back as two crossfading 50 ms grains from random spots. That's why the pad has no audible loop point. It also means very short staccato notes give a thin pad, because there's not much body to record. Sustained notes bloom best.

---

## Data Rot

**What I reach for it for:** the sound of a stream falling apart. A pad that sounds like it's coming through a bad video call, drums with that watery low-bitrate shimmer, or a breakdown where the signal keeps dropping out.

**Start here:** the defaults (Loss 55%, Speed 20 ms, a few lost packets) are an obvious "bad MP3" on almost anything. Push Loss toward 80% for the full underwater sound, then pull Bands down to 4 or 5 to sound like a really cheap stream.

- **Loss (X)** — The main knob. Every frame, each of the eight bands is compared with the loudest one, and anything too far below it is dropped. Loss sets how far below counts as "too far," so more Loss drops more. Below 30% it's a faint sparkle on the highs. 50–70% is the classic low-bitrate warble. Past 85% only the loudest band or two survive, which turns chords into a thin, whistling outline.
- **Drop Amt (Y)** — How often Packets happens. 10–20% is "occasionally glitchy." 50% is broken. I ride this one live on a breakdown, since it goes from fine to falling apart in one move.
- **Speed** — How long each frame lasts. This is the "texture" knob. 3–8 ms flickers so fast it becomes a fizzy, chirpy sparkle. 15–30 ms is the familiar codec warble. 40–60 ms is slow and swimmy, with each frame's choice clearly audible. The chirps come from the band gains changing at each frame's edge, so shorter frames mean more edges.
- **Bands** — How many bands are kept, from the bottom up. 8 is everything; 4 or 5 sounds like a stream that's dropped to its lowest quality, because the top bands are gone entirely. It's a great LFO destination on a slow S&H: the bitrate "renegotiates" every bar.
- **Weight** — Tilts which bands it'd rather keep. Dark keeps the low end solid and lets the top flicker, which is kinder on drums. Bright does the opposite and gets thin and sizzly fast. Neutral just goes by level.
- **Packets** — What happens to whole frames. Loss drops them to silence, which is the bad-connection dropout. Repeat replays the previous frame instead, so it sounds like a skipping CD or a frozen call. Clean turns this off so you only get the band flicker.
- **Mix** — I keep it at 100%. The effect already passes the kept bands through untouched, so lowering Mix mostly just fills the holes back in.
- **LFO** — Loss on a slow sine gives you a signal that drifts in and out of quality. Speed on S&H changes the texture every cycle.
- **Inverse** (button) — Plays only what was taken away. With Loss up, it's a ghostly, airy version of the sound made from everything the codec threw out. It's surprisingly nice on pads at a lower Mix.
- **Dropout** (button) — Hold it and the signal drops out in frames, like a call cutting out. Tap it in time for a stutter.

**Why it only rots the middle.** The bands work on the mono middle of the stereo image, and the sides just follow their average gain. That saved enough CPU to keep it under 30%, and it's close to what real codecs do anyway: they spend the fewest bits on the stereo difference.

---

## Abyss Verb

**What I reach for it for:** general-purpose space, from small rooms to huge halls, all on one knob.

**Start here:** the defaults (Decay 2.5 s, Mix 40%) are a clear medium room. Move Decay to set the size, and drop Mix to about 25% to tuck it behind a busy mix.

- **Decay (X)** — Time to fall 60 dB, and it sets the size of the space too: short decays sound like rooms, long ones like halls. Under 0.5 s you also get early reflections, which make it sound like a real small room.
- **Mix (Y)** — See the note at the top: 50% is "both at full."
- **Pre** — Pre-delay. 10–30 ms keeps the dry attack clear of the reverb, so a vocal or snare stays articulate. 60 ms+ is an obvious gap, a slap before the wash.
- **Early** — Six panned reflections off the walls before the tail arrives, spaced with the room's size. Around 30% they give the space a shape; up high it sounds like a big, hard room. I took them from Great Hall when it folded into this one.
- **Tr Freq / Treble** — The treble damping. Tr Freq is where it starts; Treble is how much above it survives each pass. Treble at 100% is bright and metallic; 30–50% is a natural, darker hall. Darker tails sit behind a mix better.
- **HPF** — High-pass on what goes *in*. I keep it at 100–200 Hz on full mixes so the kick and bass don't turn into a muddy rumble in the tail.
- **LPF** — Low-pass on what goes in. The reverb itself tops out around 5 kHz, so anything above 4.5 kHz sounds the same; use it below that to darken the input.
- **Mod** — Slowly moves two delay lines, which breaks up the metallic ring long tails get. 25% is subtle; 60%+ gets a gentle chorus in the tail. Turn it down for drums if you want a dead-still room.
- **Width** — 100% is the network as it is; 150% widens the tail until its left and right stop correlating, the way a big hall wraps around you. Pull it under 100% if the reverb is fighting the mix's stereo image.
- **Duck** — Dips the tail while you play and lets it bloom in the gaps, so a long reverb stays out of the way of the next phrase. I run it around 40–60% on vocals and leads.
- **Freeze** (button) — Holds the tail forever with no new input. Hit it at the end of a phrase to get an instant drone pad.
- **Wet** (button) — Hold it and the mix goes all wet. I use it to wash out the end of a phrase: hold on the last note, let go on the downbeat.

---

## Iron Verb

**What I reach for it for:** bright, dense, early-digital plate character. Snares, vocals, anything that should sparkle.

**Start here:** the defaults: Size 80%, Fdbk 70%, Bright 60%, Air 30%, Mix 40%. Drop Mix to about 25% on a busy mix.

- **Size (X)** — Scales every tank length. Small (30–50%) is a boxy, metallic chamber, which is great for weird drums. Large is a plate.
- **Mix (Y)** — Dry/wet.
- **Fdbk** — The decay: 70% is about 3 s, 95% about 13 s.
- **Bright** — Treble in the tail. Turn it up for that classic shimmering plate.
- **Pre** — Pre-delay.
- **Diffuse** — How much the attack is smeared before the tank. Low keeps discrete early echoes, a grainy, "digital" start; high is smooth.
- **HPF** — High-pass *inside* the tank, so the lows thin out with every pass. 200–300 Hz is a clean plate.
- **Air** — Puts back the top end the reverb's lower internal rate leaves out, by lifting the tail above 3 kHz and adding harmonics up past 12 kHz. That's the sparkle.
- **Mod** — Keeps long tails from ringing.
- **Gate** — The gated plate, the big 80s snare. The tail rings while the input is above −30 dB, holds after it stops (500 ms at low settings down to 100 ms at the top) and then shuts. Push Size up and Gate to 70% on a snare for the classic sound.
- **Duck** — Dips the tail while you play and lets it bloom in the gaps.
- **Width** — 0 is mono; useful if you want the reverb to sit behind a centered vocal.
- **Freeze** (button) — Holds the tank.
- **Wet** (button) — Hold it and the mix goes all wet. I use it to wash out the end of a phrase: hold on the last note, let go on the downbeat.

---

## Halo Rise

**What I reach for it for:** shimmer. Held notes and pads turn into a rising, glowing halo, and it's great at the end of a phrase.

**Start here:** Decay 5 s, Shimmer 50%, Rise 60%, Interval Octave, Mix 35%. Play a held chord and let it ring.

- **Shimmer (X)** — How much of the pitch-shifted sound goes back into the reverb. 20–30% is a subtle octave glow. 60%+ is the full "choir of angels."
- **Decay (Y)** — Time to fall 60 dB. Shimmer needs time to climb, so I rarely go below 3 s with Rise up.
- **Rise** — The interesting one. It picks what gets shifted. At 0, it's the dry input, so you get one shifted layer sitting under a normal reverb. At 100%, it's the tail itself, so every pass shifts again and the sound keeps climbing. Halfway is a nice balance: a clear octave with a gentle climb.
- **Interval** — How far each pass shifts. Octave is the classic shimmer. Fifth is more harmonic and less sugary. Oct+Fifth climbs fast and bright. Down Oct sinks into a dark, organ-like bed.
- **Size** — The space's size. Smaller sounds tighter and more "boxed"; I leave it high.
- **Tone** — Damping inside the tail. It also decides how high the climb goes before it fades, because each pass gets damped. Lower Tone gives a gentler, warmer halo that doesn't get piercing.
- **HPF** — Keeps the lows out of the input. Shimmer on bass is mud, so 150–300 Hz is a good range.
- **Pre** — Pre-delay.
- **Detune** — The shimmer drifts up to 30 cents either way, slowly, so each pass comes back a hair off and the halo choruses against itself. A little (20–30%) makes it feel alive; all the way is seasick in a good way.
- **Duck** — Dips the halo while you play and lets it rise in the gaps.
- **Mix** — Dry/wet. On a pad track, 50% is lush.
- **Mod** — Moves two lines slowly so long tails don't ring.
- **Width** — The reverb's stereo width. Pull it in to keep a wide shimmer from crowding the mix.
- **Freeze** (button) — Holds the tail with no input and no further shimmer, so whatever's there sustains as is.
- **Wet** (button) — Hold it and the mix goes all wet. I use it to wash out the end of a phrase: hold on the last note, let go on the downbeat.
- **Why it sounds bright even though the reverb runs at 12 kHz:** the tail itself stops at about 5 kHz, like the other reverbs, but the shimmer runs at 24 kHz and also goes straight to the output. So the halo sparkles up to about 10 kHz.

---

## Cloud Verb

**What I reach for it for:** the big ambient wash: pads that turn into weather, a single piano note that becomes a room-sized chord, a vocal that dissolves. Cloud Verb is the Live FX and Cloud Lite the track insert. They're the same reverb, but Cloud Lite can't get as big.

**Cloud Verb, on the pad.** A Live FX only ever gets X and Y, so I gave it just two controls, each moving several things at once:

- **Space (X)** — Small and short on the left, a canyon on the right. It moves Size (30 to 100%, so the far right uses all 680 ms of line), Decay (1.5 to 40 s), Pre (10 to 60 ms, so bigger spaces start a little later) and Tone (a bit darker as it grows, as big spaces are).
- **Bloom (Y)** — The cloud. It moves Bloom (from a clear attack to a slow swell), Mod (more movement as it gets cloudier) and Mix (30 to 55%), so pushing up makes the reverb both swell in and come forward.
- **Duck** (Cloud Lite) — Dips the cloud while you play and lets it swell up in the gaps; huge Decays stay usable on busy parts.

**Start here:** press the middle of the pad: about an 8-second space with a half-swelling attack. Then drag up-right for the full cloud, or down-left for a short, clear room.

**Cloud Lite, on a track,** has every control:

- **Decay (X)** — How long it lasts, 0.3 to 60 seconds. Above about 20 s, notes pile up into a drone. I set it for the time you hear, so darkening Tone doesn't make it shorter.
- **Bloom (Y)** — The cloud's attack. At 0 the reverb starts right away. Going up blends in a copy that's been smeared through three long allpass filters (123, 224 and 341 ms), so the reverb swells in instead. At 100%, a hit's reverb peaks most of a second after it. It's my favorite thing to ride: low for rhythm, high for washes.
- **Size** — How big the space is. On Cloud Verb the top end is enormous (lines up to 680 ms, so the echoes inside the tail are spread far apart and it sounds like a canyon); on Cloud Lite the top is a big hall. The level holds as you move it, so it's safe to sweep.
- **Pre** — A gap before the reverb starts. 20–60 ms keeps vocals and drums clear of their own tail.
- **Mod** — How far each line's read point drifts (up to 1.5 ms). This is what makes it a cloud. Every reverb network has resonances that ring if you listen closely; moving the lines keeps nudging them by a few cents, so the tail shimmers instead. At 0 you'll hear the ring come back.
- **Speed** — How fast they drift. Each of the eight lines runs at its own multiple of Speed, so they never line up. 0.2–0.6 Hz is smooth; 2–3 Hz with Mod high is a deep, chorused, seasick wash.
- **Tone** — How much treble survives each trip around the loop. Low is soft and dark (it sits behind a mix), high is airy.
- **HPF** — Cuts lows before they go in. Long reverbs turn bass into mud, so 120 Hz is the default; go higher on full mixes.
- **Freeze** (button) — Holds whatever's in the tail, forever, while you play over it.
- **Mix** — 35% by default; the dry stays at full level up to 50%.
- **Width** — 100% is fully wide; pull it in if the tail is taking over the stereo field.
- **Wet** (button) — Hold it and the mix goes all wet. I use it to wash out the end of a phrase: hold on the last note, let go on the downbeat.

**How it compares to Abyss Verb.** Same rate (12 kHz) and the same kind of network, but all eight lines move instead of two, Cloud Verb can be five times bigger (its longest line is 680 ms to Abyss Verb's 125), and it has Bloom. On a measure of how much a tail rings (the fine ripple in its spectrum), Cloud Verb comes out as smooth as plain noise, and Abyss Verb a little rougher. Abyss Verb is still my pick for rooms and realistic halls; Cloud Verb is for when the reverb is the sound.

**Why two plugins.** A Live FX can have 256 KB of memory and a track insert only 64. One plugin has to declare one size, so the reverb comes as two plugins built from the same code: the bigger one for the pad, the smaller one for tracks.

---

## Petal Echo

**What I reach for it for:** stereo delays with character: drive, wow, ping-pong, and repeats that wear away.

**Start here:** Time 1/8 dotted, Fdbk 45%, Width 60%, Mix 30%.

- **Fdbk (X)** — Feedback, up to 110%. Past 100% each repeat comes back louder until the saturation in the loop holds it, so a phrase swells into a wall of echoes (the trick Hot Echo used to do). Let go of the pad and it caps at 85%, so it fades.
- **Time (Y)** — Delay time; it glides when changed.
- **Drive** — Input saturation. A little warms things up; a lot makes the delay itself distort.
- **Filter** — Tilt in the loop. Negative darkens each repeat (tape-like); positive thins it (lo-fi radio).
- **Width** — 0 is plain stereo; 100% sends everything in on the left and ping-pongs it.
- **Mod** — Wow: a slow wobble in the delay time. 15% is subtle tape; 40%+ is seasick.
- **Age** — Wears the loop: each pass loses bits and gets held, so later repeats crumble more than early ones. My favorite control on this effect; 30–50% is beautiful on keys.
- **Duck** — Echoes dip while you play.
- **Mix** — Dry/wet.
- **Skew** — Shortens one side's delay by up to half, which makes interesting off-grid stereo rhythms. Small amounts just widen things.
- **Freeze** (button) — Loops what's there forever with no new input, so it's a built-in looper. Turn it on, play over the loop, turn it off.
- **Runaway** (button) — Hold it and the feedback goes past 100%, so the echoes build. Let go before it gets too hot and it falls back to Fdbk. It's the dub move without touching the knob.

---

## Step Echo

**What I reach for it for:** turning one note into a melody. Every repeat can come back at a new pitch, so a single stab becomes an arpeggio that climbs (or falls) as it fades.

**Start here:** the default alternates between the original pitch and a fifth up, every beat. Play short, separated notes and you'll hear it straight away. Then set Steps to 3 for 0, +7, +12: one note becomes a rising arpeggio.

- **Fdbk (X)** — How many repeats you get, and so how long the melody runs. Around 50% you hear three or four steps; 80%+ keeps it climbing for bars. A soft clip in the loop keeps the high settings musical.
- **Int B (Y)** — On the pad, Y sweeps the second interval, so you can play the melody's shape live.
- **Time** — The echo time at Int A = 0, as a note value. 1/8 or 1/16 gives the busiest melodies, since there are more repeats per step. Longer times halve to fit in memory.
- **Int A, Int B, Int C** — The intervals, in semitones. This is how it works: the delay is a line of cells moving at a clock rate, and each interval re-clocks it. Raise the clock a fifth and everything already in the line plays a fifth up, and the delay gets shorter by the same ratio. With feedback, each repeat that passes through a step picks up that step's shift on top of what it already had. So intervals stack: +7 every step climbs in fifths. Octaves and fifths stay musical; try −5 and +5 for a swaying feel, or +12, −12 for octave jumps.
- **Steps** — How many intervals it cycles through. 1 holds Int A, which makes it a plain pitch-shifted delay. 2 alternates. 3 runs the full sequence.
- **Rate** — How long each step lasts, in time with the song. 1/4 is my starting point. 1/16 makes every repeat land on a different step, which gets wild fast.
- **Glide** — Slides between steps. At 0 it jumps; 10% gives a slight scoop into each new pitch, like a real BBD being re-clocked. Up near 100% it's always sliding, which is a lovely seasick effect.
- **Tone** — Darkens every repeat. Each pass through the loop goes through it again, so the later steps get softer and further away.
- **Mix** — 30% by default. Since it's a delay, the dry stays at full level up to 50%.
- **LFO** — Int B on a slow S&H gives a different melody every cycle. Glide on a sine wobbles between stepped and smeared.
- **Runaway** (button) — Hold it and the melody keeps stacking on itself. Let go and it decays at Fdbk.

---

## Clock Shift

**What I reach for it for:** slowing a delay right down until it turns into something dark and grainy, then catching a moment of it in a loop and playing it backwards.

**Start here:** the default, Clock 16k with 35% Time, is a clean, slightly soft echo. Grab the pad and pull Clock (X) down: the echo gets longer and drops in pitch, like a tape slowing down. Then set Loop On and try each Play.

- **Clock (X)** — The heart of it. Everything (delay and loop) lives in one line of memory written at this rate. Halve the clock and every time in the line doubles, and whatever's already in it plays an octave lower. The steps go in octaves with fifths and fourths between, so moves stay in tune. Lower clocks are grainier too, because each cell averages more of the input, so 2k–4k is a murky, lo-fi place.
- **Fdbk (Y)** — Repeats, through Tone and a soft clip. With a low clock and high feedback it builds into a dark, smeared wash.
- **Glide** — How fast the clock gets to a new step. At 0 it jumps (with a click of pitch). 30% is a quick tape swoop. Up high, each move becomes a slow dive or rise, which is the sound I'm usually after.
- **Time** — The echo, as a share of the line. Since the line's length follows the clock, so does the echo: at 48k the whole line is 0.34 s, at 16k about 1 s, at 2k a full 8 s. So the same Time setting gives a slapback at the top and a huge, slow echo at the bottom.
- **Length** — How much of the line loops. Short (5–10%) stutters; 25–50% catches a phrase. Like Time, it's a share of the line, so the clock changes how long it is.
- **Play** — How the loop plays: forward, reverse, half (octave down), double (octave up) or half reversed. Change Clock while looping and the loop changes pitch along with it, which is the trick I use most.
- **Tone** — Low-pass on the echoes. Pairs with low clocks: the lower you go, the darker it already is.
- **Mix** — 40%; the dry stays at full up to 50%.
- **LFO** — Clock on a slow sine with Glide around 50% is a warped-record wobble. Clock on S&H gives jumps between octaves every cycle.
- **Loop** (button) — On stops the writing and plays the last Length of the line round and round. It's always listening, so you just switch it on at the right moment and the last bit you played is caught. A short crossfade hides the seam.
- **Runaway** (button) — Hold it and the echoes build. Try it while turning Clock down.

---

## Echo Memory

**What I reach for it for:** echoes that don't just repeat. It remembers the last 2.7 seconds of what I played and builds the echoes out of fragments from anywhere in there, so the past comes back scattered, shuffled and sometimes backwards.

**Start here:** the defaults reach a little way back with a bit of scatter. Play a phrase and you'll hear bits of it come back, not quite in order. Then turn Collect up past 70% and let it build on itself.

- **Scan (X)** — How far back into the memory the fragments start. 0 is "just Time ago." All the way up reaches the oldest moment it holds, almost 3 seconds back. Sweeping it live is like scrubbing through what you just played.
- **Collect (Y)** — Feedback, but for the memory. It writes the echoes back in alongside what you play, so fragments of fragments come back too. 30% is a gentle trail. 80%+ keeps everything layering up into a dense, shifting bed. As a Live FX it's capped while ringing out, so the tail still ends.
- **Time** — Each fragment's length. At Scan 0 it's also the echo time, so it behaves exactly like a plain delay there. Short fragments (30–80 ms) get granular and fizzy. 200–500 ms keeps phrases recognizable.
- **Spread** — How much each fragment's start wanders at random, and how far apart the two sides wander. 0 keeps it orderly; 50%+ shuffles the past into a cloud. Because the two sides pick their fragments separately, Spread is also what makes it wide.
- **Modify** — How each fragment plays. Reverse is the obvious one and sounds great with longer Times. Oct Up and Oct Down shift each fragment by an octave. Stutter plays each start twice. Random picks one of those four for every fragment, which is my favorite with Collect up: things come back reversed, then an octave down, then stuttered.
- **Drift** — Lets the Scan point wander slowly on its own, so even with your hands off it the echoes keep shifting around in time.
- **Tone** — Darkens the echoes. With Collect high, every generation passes through it again, so older layers fade into the background.
- **Mix** — 40%; the dry stays at full up to 50%.
- **LFO** — Scan on a slow triangle sweeps back and forth through the memory. Modify isn't on the list, but Spread on S&H gives a new amount of chaos each cycle.
- **Freeze** (button) — Stops the memory recording, so the fragments keep playing what's in there. Freeze a chord, then play over it.

**Why 8-bit.** To fit 2.7 seconds into 64 KB, the memory stores each sample as 8-bit mu-law (the same curve as a phone line or an old sampler). Quiet sounds keep their detail and loud ones get a little grit. With Collect up, that grit builds generation by generation, which suits the "decaying memory" idea.

---

## Band Stack

**What I reach for it for:** quick tone shaping and "telephone/radio/walkie-talkie" filtering, without fiddling with Q and gain.

**Start here:** it opens on the Radio preset, so you hear it straight away. Try the other presets, then shape on top with the band knobs; set Preset to Off for a flat start.

- **60 … 5k (eight levels)** — Each band's level. Flat is all at 100%. It's subtractive, so you shape by *removing*: pull down 60, 120, 2.5k and 5k for an AM radio.
- **Shift (X)** — Moves every band up or down an octave together. Sweeping it while bands are pulled down slides the whole "radio" around, a lovely, vocal-like movement.
- **Mix (Y)** — Dry/wet.
- **Preset** — A ready-made shape laid on top of the band knobs. The bento owns the knobs, so a preset can't move them; instead each band's level is the knob's times the preset's. That means pulling a knob down still cuts, on top of the preset. Each preset also makes up most of the level it takes away, so Phone doesn't suddenly go quiet. Radio and Lo-Fi are the most useful all-rounders; Megaphone is great on vocals; Bass Cut and Dark are gentle fixes.
- **Amount** — Blends from no preset (0) to all of it (100%). Riding it is a smooth way into a telephone effect.
- **Focus** — How narrow the bands are. Low is broad, gentle tone shaping. High picks out single bands, so with most bands down and Focus high you get resonant, whistly peaks.

---

## Comb Tine

**What I reach for it for:** tuned resonance. It turns drums and noise into strings, tubes and bells, and makes anything metallic.

**Start here:** Freq 220 Hz, Fdbk 85%, Mix 100%. Run a drum loop through it: the hits ring at the pitch.

- **Freq (X)** — The pitch. Set it to the key of the track, or use Key Trk.
- **Fdbk (Y)** — How deep the comb is and how long it rings. The level stays about even as you raise it, so you can push it without a jump. Above 95% it rings for ages.
- **Detune** — Pulls left and right apart in pitch, up to a semitone. A little sounds wider and less "static."
- **LPF** — Low-pass inside the feedback. Lower gives a duller, woodier ring; 20 kHz is off.
- **Low** — Keeps everything below this out of the comb, so a kick keeps its weight while the top rings. I set it around 150 Hz on drum loops.
- **Env** — The input's level bends the tuning, up to an octave either way: hits pitch the ring up (or down, negative) and it settles back as they fade.
- **Key Trk** — The tuning follows the track's notes (inserts). At 100%, it plays in tune with your MIDI.
- **Sign** — Plus is string-like (peaks at the harmonics). Minus is hollow and an octave lower (peaks between them), like blowing over a bottle.
- **Bits** — Fewer bits in the comb's line, for a gritty, lo-fi ring. 16 is clean.
- **Speed / Depth / Phase** — The internal LFO that bends the tuning. Depth up to an octave. Speed in steps (16 = one bar). Phase restarts it on each note (inserts). Slow and shallow gives a vibrato-like shimmer.
- **Shape** — The built-in LFO's wave. S&H on a synced Speed gives a new tuned note every cycle.
- **Mix** — 100% gives the deepest comb; any dry fills the notches back in and softens it.
- **In Key** (button) — Snaps the comb to the nearest note in the project's key. Turn it on, then sweep Freq or let Env move it: it steps through the scale instead of sliding.

---

## Crease Filter

**What I reach for it for:** West-coast style folding into a resonant filter. It's great on simple waves, bass and percussion.

**Start here:** Fold 30%, Freq 3 kHz, Type LP 4, Reso 20%.

- **Fold (X)** — Fold amount; 0 is clean. Simple waves turn bright and harmonically rich.
- **Freq (Y)** — Filter cutoff. Folding adds highs, the filter tames them, and that combination is the sound.
- **Reso** — Resonance.
- **Type** — LP 4 is the smooth classic. BP 2 is vocal and thin. The notches (LP Notch, Notch, Two Notch) carve holes for phaser-ish or vocal tones. Off runs the folder alone.
- **Dist** — Distortion after the filter, for more bite.
- **Input** — Level into the folder. More level means more folds, so it's a second Fold knob. Turn it up on quiet sources.
- **Output** — Level into the filter. Lower it if Reso gets aggressive.
- **HPF** — High-pass before the folder. Folding lows makes mud; 100–200 Hz keeps the fold clean.
- **LFO** — Fold on a slow sine: the timbre breathes.

---

## Dusk LP

**What I reach for it for:** the bread-and-butter 24 dB resonant low-pass, with a built-in tempo LFO for sweeps and wobbles.

**Start here:** Freq 1.2 kHz, Reso 30%, then sweep Freq.

- **Freq (X)** — Cutoff.
- **Reso (Y)** — Resonance, up to the edge of self-oscillation.
- **Drive** — Saturates the input and the resonance, so the resonance growls and compresses on loud material instead of just getting louder. This makes high Reso usable on drums.
- **Env** — The input's level opens the cutoff, up to four octaves: an auto-wah. With Freq low, Reso around 50% and Env up, every hit quacks. Negative closes the filter on hits instead, for a ducking, breathing sound.
- **Key Trk** — The cutoff follows the notes (inserts), so high notes don't get muffled.
- **Speed / Depth / Phase / Lag / Shape** — The internal LFO. Speed in steps (4 = a quarter note), Depth up to ±4 octaves, Phase restarts it on notes, Lag offsets the right channel for stereo motion, Shape picks the wave. Square at 4 steps is a dubstep-style wobble; Ramp is a rising pump; S&H is a random filter.
- **Width** — Pulls the left and right cutoffs apart, up to an octave. It's wider and more alive.

---

## Vowel

**What I reach for it for:** making things talk. A drum break that says "wow-ee-ow", a saw lead with a mouth, a noise sweep that sounds like breath.

**Start here:** put it on a drum loop and slide X on the pad. Then try Env at 60%.

- **Vowel (X)** — A at the left, then E, I, O, U at the right. The fun is in moving it: the in-between positions are what make it sound like speech.
- **Size (Y)** — The size of the voice. Down is a giant, up is a child. Moving both at once on the pad is the most expressive thing it does.
- **Sharp** — Low for a gentle vocal colour laid over a sound. High for a hard, robotic vowel that rings.
- **Env** — It moves with the sound's level, so every hit sweeps through a vowel by itself. Positive on drums gives each hit a "wah"; negative gives an "ow".
- **LFO Dest / Amt / Rate / Sync** — A slow synced sweep of Vowel makes a pad chant in time.
- **Mix / Output** — At 50–70% Mix the original keeps its body and the vowel sits on top. The level jumps about with the material (a peak landing on a note is loud), so use Output to trim.

It removes most of the low end, so on a full mix or a bass, lower Mix.

---

## Morph Filter

**What I reach for it for:** filters that move by themselves: envelope sweeps on every note, auto-wah from the input, and smooth morphs between filter types.

**Start here:** Freq 800 Hz, Reso 40%, Type 0 (low-pass), Env 50%, Source Notes (on a synth track).

- **Freq (X)** — Cutoff.
- **Type (Y)** — Morphs low-pass → band-pass → high-pass smoothly. Sweeping it is a different kind of movement from sweeping Freq: the tone changes character.
- **Reso** — Resonance.
- **Drive** — Saturates the input and resonance.
- **Poles** — 2 is the gentler 12 dB/octave slope. 4 is 24 dB/octave, which sounds more like a classic synth filter and cuts harder.
- **Env** — How far the envelope moves the cutoff, up to ±5 octaves. Negative closes on each note, which makes a backwards-sounding pluck.
- **Source** — Notes uses the ADSR (inserts). **Input** follows the audio level, so it's an auto-wah or a filter that opens on every hit, and it works as a Live FX too.
- **Key Trk** — The cutoff follows the notes (inserts).
- **Attack / Decay / Sustain / Release** — The envelope. Fast attack with a 200–400 ms decay and low sustain is the classic synth "pew." With Source on Input, only Attack and Release matter: they set how fast it follows the level.
- **LFO** — Type on a slow sine morphs the filter's character over a bar.
- **Fire** (button) — Plays the envelope by hand, like holding a note. It's how I use the ADSR on audio tracks, which have no notes: set Env, then tap Fire on the beat.

---

## Ring Bank

**What I reach for it for:** turning anything into something tuned and ringing. Drums become metallic and vocal, pads turn into chords of whistles, and at the top of Reso it sings by itself, so I can play it like an instrument with the X/Y pad.

**Start here:** the default rings all seven bands at middle resonance: an obvious, vocal color that keeps the level close to the dry. Push Reso (X) up past 80% and hit a drum: the bank keeps singing after the hit. Then set Contour to Band and drag Sweep (Y) around.

- **The seven band knobs** — Each band's level, labeled by its center. 50% is 0 dB, so you can boost (up to +12 dB at 100%) or cut. I pull out 60 and 130 on drums to stop the low end booming, and push 600 and 1.3k for a talking, vowel-like ring. A boosted band also rings louder and sings sooner, because it gives the feedback more to work with.
- **Reso (X)** — Two things at once. On the bottom half, it narrows the bands (Q from 1 to 32), so they ring longer and sound more tuned. On the top half it also feeds the output back into the input through a soft clip. Around 80% the loop passes the point of no return and the loudest band keeps going on its own: that's the singing. The clip holds it at a steady level, so it never runs away. As a Live FX, when you let go, it pulls back just below that point so the ring dies away instead of droning forever.
- **Contour** — A shape laid over the band levels. Manual is just your levels. Low and High pass everything below or above the Sweep point (about a band and a half of slope). Band is a peak about two bands wide, the classic resonant bandpass. Notch is a dip. With the levels at 50%, Contour plus Sweep turns the bank into a multimode filter.
- **Sweep (Y)** — Moves the Contour along the bank, like a cutoff knob. The bands themselves never move; only their levels do, so a sweep steps from band to band. That's how hardware filterbanks sound, and it's what makes a sweep sound like a melody at high Reso. In Manual, Sweep slides the shape you set up or down by up to three bands (50% leaves it as set), so you can draw a shape and then play it.
- **Mix** — 100% by default: the bank is the effect. Lower it to keep the dry's attack under the ringing.
- **LFO** — The usual Waves, plus **Env**: an envelope follower on the input. With Env on Sweep and Contour on Band, it's an auto-wah: loud hits open it up, and Rate sets how fast it falls back (2–4 Hz is snappy). Negative Amt closes it on hits instead. Env on Reso makes loud parts ring more. An S&H on Sweep at high Reso plays random tuned notes every cycle.
- **In Key** (button) — Moves every band onto a note of the project's key, so the ringing is in tune with the song. With Reso up, it turns drums into a chord.

**How it works.** Each band is a two-pole bandpass that keeps its peak at 0 dB, so turning up Reso makes it narrower, not louder. A narrower band passes less sound, so a makeup grows with Reso (the square root of Q) up to halfway, where the feedback starts adding level of its own. The bank runs at half the sample rate, which is how seven stereo bands fit under 30% of the CPU.

**The one limit.** The feedback comes back one sample (1/24000 s) late. That's nothing at 60 Hz, but at 6 kHz it's a quarter of a cycle, which pulls the loop off the band's center. So the 6k band rings with Reso but never sings on its own.

---

## Tone Ring

**What I reach for it for:** playing a melody on top of whatever's going through, without a keyboard. Slide across the pad and every note you land on pings like a struck string, in key, and rings out under the music. It's a resonator you perform rather than set.

**Start here:** set the project's key, then load Tone Ring Key: it plays that scale, from that root. Or pick one of the other four for a scale of its own, started on the project's root: Penta (the minor pentatonic) fits almost anything minor. Load it on a pad, hold Y around the middle, and slide X slowly left to right. Then flick back and forth between two notes, and push Y up to let the trail ring.

- **Note (X)** — The scale over three octaves, from the project's root above C2 on the left. Each new note takes a fresh string and pings it, and the ones you left keep ringing, so a fast slide is a harp run and a slow one is a melody. A note holds until you're a fifth of the way into the next one, so a finger resting on a boundary doesn't stutter between them. Touching the pad pings whatever's under your finger, so tapping works too.
- **Ring (Y)** — Two things together. Low, the strings die in about a tenth of a second and the mix stays mostly dry: plucky pings over the track. High, they ring for up to 8 seconds and take over the mix, so held notes become drones and slides become chords. The ring also gets a touch brighter as it rises. For a performance I start low and push up for the big moment.

**Why there are five of them.** A Live FX only ever gets X and Y, so the scale can't be a knob. I made each scale its own plugin instead, all in one file. They load together and cost one plugin's worth of code. Since SDK 1.3 a plugin can see the project's key, so all five start on its root, and Tone Ring Key plays its scale too. In a project in C the first four sound exactly as they did.

**How it works.** Each string is a Karplus-Strong loop: a delay line exactly one period long, with a gentle low-pass inside, feeding back into itself. Anything that goes in comes out as a decaying tone at that pitch, with the low-pass making the high harmonics die first, like a real string. I tune each one by subtracting the low-pass's own delay (a fraction of a sample) from the line, which keeps every note within 2 cents. The newest string hears the input, scaled so a long ring doesn't get louder, only longer. A long, narrow ring only picks up sound that's near its note, so a slow makeup brings it back to about the input's level, capped so its peaks stay out of the limiter. There are four strings, and a new note takes the oldest one: a 3 ms fade, a clean retune, then a 3 ms burst of noise as the strike. The strings run at 24 kHz, which halves their cost; their own low-pass keeps them well under 12 kHz anyway.

---

## Six String

**What I reach for it for:** turning drums and plucky parts into a strummed instrument. Every kick and snare strums six strings in an open chord, so a beat becomes a rhythm part, in whatever key I point it at.

**Start here:** load it on a pad over a drum loop, X in the middle (strum), Y in the middle (C3). Hold the pad: each hit strums the chord. Slide X right for tight, snappy plucks and left for a sustained hum, and move Y to change chords.

- **Style (X)** — How the sound reaches the strings. **Smooth** (left) feeds everything in all the time, so the strings hum along like the sympathetic strings on a sitar: a long, dark halo that blurs the track. **Strum** (middle) listens for hits and sweeps across the strings 30 ms apart on each one, alternating down and up like a real strumming hand, with a ring of about a second and a half. **Pluck** (right) snaps all six at once with a little click, short and bright, closer to a harp or a muted guitar. In between, the strum tightens toward a pluck and the hum fades out toward the middle, so the whole axis is usable.
- **Pitch (Y)** — The root, from C2 to C4, stepping through the notes of the project's key (every semitone in a chromatic project), so the strings stay in key wherever your finger is. The chord is root, fifth, octave, and so on up: no third, so it fits a major or a minor song. A new root glides there over about 20 ms, like bending the strings, so sliding Y while it rings sounds like a slide guitar.

**What counts as a hit.** A jump in level well past the recent average. Drums, plucked basses and staccato chords strum it cleanly. A smooth pad barely triggers it, which is what the left end of X is for.

**How it works.** The same Karplus-Strong strings as Tone Ring: six delay lines tuned in fifths and octaves, panned low on the left to high on the right. In strum and pluck, each hit opens a short window of the input into each string (40 ms tapering to 6 ms at the pluck end), and that slice of drum becomes the pick. When all six windows open at once, the strings' first passes add up, so each gets less (down to a sixth). A slow makeup keeps the strings at about the input's level, but it also watches each block's peak before it plays it, so a hot kick after quiet hats can't spike into the limiter.

---

## Freq Drift

**What I reach for it for:** frequency shifting: from slow, subtle phasing to inharmonic, metallic clang, plus endlessly climbing spirals.

**Start here:** Shift 10% (about 2.5 Hz), Mix 100%. It's a slow, swirly phasing. Then try 34% (about 100 Hz) for clang.

- **Shift (X)** — Curved so the fine stuff near zero is easy to dial in. A few Hz is a phaser-like swirl. Tens to hundreds of Hz gets inharmonic and bell-like, because a shifter moves every partial by the same Hz, unlike a pitch shifter. Negative shifts down.
- **Alt (Y)** — Blends toward the opposite shift. Halfway sounds like ring modulation.
- **Fdbk** — Sends the shifted sound back in, so each pass shifts again: endlessly climbing or falling spirals. Above 70% it's a dramatic effect.
- **Width** — Shifts left and right apart (up to 50 Hz) for a slow stereo swirl.
- **Env** — The input's level moves the shift, up to 500 Hz either way, so loud notes clang further than quiet ones.
- **Speed / Depth / Phase / Lag** — The LFO on the shift amount (up to ±200 Hz).
- **Shape** — The LFO's wave. Square flips between two shifts; S&H jumps to a new one every cycle.
- **Mix** — Dry/wet. Around 50% with a small Shift gives the classic "barber-pole phaser."

---

## Harmony

**What I reach for it for:** turning a single line into a duet or a trio that stays in key, without programming the other parts.

**Start here:** use it as an insert on a track playing a lead, one note at a time, with the project's key set. You get a third and a fifth above, panned either side.

- **Amount (X)** — How loud the extra voices are. 30–40% is a hint; 70%+ is a full chord.
- **Voice 1 (Y) / Voice 2** — The intervals. Third and fifth up is a triad. Third down and third up is close and sweet. Oct Down under a lead thickens it without adding harmony. Set a voice to Off for a duet.
- **Balance** — Leans toward one voice.
- **In Key** (button) — On, the intervals bend to the scale, so nothing lands on a wrong note. Off for fixed intervals, which is what you want for parallel fifths or octaves on purpose.
- **Detune / Width** — A few cents and some width make the voices sound like other players, not copies.
- **Tone** — Turn it down so the harmonies sit behind the lead.
- **Glide** — Higher, and a voice slides to its new interval when you change Voice 1 on the pad.
- **Dry** — Down to 0 for the harmony alone.
- **Chords** — What happens when you play more than one note. Thicken (the default) turns the voices into a gentle chorus, so chords just get wider. Octaves adds weight above and below. Top Note keeps harmonizing your melody while you hold a chord under it. Rest drops the voices out for chords, so the harmony only answers your single-note lines.

It reads the track's notes to know where in the scale you are, and to shift cleanly. As a Live FX, where there are no notes to read, it still works but the voices are rougher and assume the root note. It's a little behind you (up to 30 ms), like a second player.

---

## Grain Shift

**What I reach for it for:** pitch shifting, with harmonies, octaves, cascading feedback and granular clouds.

**Start here:** Tune +7, Window 60 ms, Mix 50%. That's a fifth above.

- **Tune (X)** — The shift in semitones (±24).
- **Fdbk (Y)** — Feeds the shifted sound back in, so it shifts again: cascades of fifths and octaves climbing up. It's gorgeous on pads at 50–70%.
- **Window** — Grain length. Short (10–30 ms) is tight but buzzy, good for drums. Long (100–200 ms) is smooth and smeared, good for pads. 60 ms is the all-rounder.
- **Spray** — Starts each grain at a random extra delay, smearing the pitch into a cloud. 30%+ goes ambient.
- **Scale** — Snaps the shift (Tune plus Mod) to a scale, so the Mod LFO steps through notes instead of sliding. With Mod high and Scale on Penta, you get random pentatonic arpeggios. Key uses the project's scale.
- **Mod / Speed** — An LFO on pitch, up to ±1 semitone. Low Mod is a chorus-like detune; higher is vibrato.
- **Width** — Pans each grain somewhere random as it starts, so the shifted sound scatters across the stereo field. With Spray up it becomes a wide, glittering cloud.
- **HPF / LPF** — Filters on the wet sound. LPF tames octave-up fizz; HPF keeps octave-down from muddying.
- **Mix** — Dry/wet.
- **Reverse** (button) — Plays each grain backwards, for a dreamy, reversed-shimmer texture.

---

## Phase Blend

**What I reach for it for:** classic phasing, from gentle swirl to deep resonant sweeps.

**Start here:** Speed 0.4 Hz, Depth 60%, Fdbk 40%, Mix 50%.

- **Speed (X)** — LFO speed. Slow (0.1–0.5 Hz) is the classic slow sweep; fast (3–6 Hz) is a vibrato-ish warble.
- **Fdbk (Y)** — Resonance. Negative and positive give different notch patterns, so try both.
- **Depth** — Sweep range around Freq.
- **Freq** — Center of the sweep. Low centers are dark and throaty; high ones are airy.
- **Env** — The input's level moves the notches, up to two octaves: play harder and the phaser opens up. Negative pushes them down on hits instead.
- **Stages** — 0 is four stages (two notches, softer); 100% is six (three notches, deeper and more vocal).
- **Shape** — Triangle at 0, ramps at the extremes for one-way sweeps.
- **Sync** — Locks the sweep to the song.
- **Lag** — Offsets the right channel's LFO for stereo movement.
- **Fdbk Tap** — Out (the original) or 4th, which keeps the resonance on the two lower notches when you blend in six stages. It's more controlled at high Fdbk.
- **Mix** — 50% is the classic phaser (equal dry and phased). Moving away from 50% weakens the notches.

---

## Spiral Flange

**What I reach for it for:** the barber-pole flanger: a sweep that goes up (or down) forever without ever resetting.

**Start here:** Speed 25%, Depth 70%, Fdbk 50%.

- **Speed (X)** — Speed and direction: positive rises, negative falls, 0 holds still (a static comb). Curved for fine control at slow speeds.
- **Fdbk (Y)** — Resonance. Positive and negative have different tones.
- **Depth** — Amount of flanged signal. There's no separate Mix, so this is it.
- **Tune** — Lowers the delay range: from flanging, through comb tones, to a short slapback.
- **LPF** — Low-pass in the feedback; it tames harshness at high Fdbk.
- **Width** — Puts the right side's comb further along the sweep than the left's, so the endless rise moves across the stereo field. It's a gentle widening rather than a hard split.
- **Sync** — One sweep per note value, locked to the song.
- **Thru-0** (button) — Through-zero flanging: the sweep passes through the dry and inverts, giving that deep null of two tape machines flanged by hand. It's the most "real" flange sound here.

---

## Vista Chorus

**What I reach for it for:** wide, lush chorus that keeps the low end centered and solid.

**Start here:** Depth 50%, Speed 0.6 Hz, Width 80%, Mix 50%.

- **Depth (X)** — How far the voices drift. Higher is more detuned and seasick.
- **Speed (Y)** — Drift speed. Slow (0.2–0.8 Hz) is lush; fast (3+ Hz) is a warbly vibrato chorus.
- **Width** — Stereo width; 0 is mono.
- **Shape** — Sine is smooth; Tri is the classic ensemble sweep.
- **Voices** — One voice per side is a plain chorus (or a vibrato at full Mix); three is the lush ensemble. Fewer voices also cost less CPU.
- **Sync** — Locks the voices to the song, a third of a cycle apart, so the shimmer pulses with the bar instead of drifting.
- **Age** — Darkens the wet side and adds a little hiss, like a tired bucket-brigade chip. 30–50% sounds vintage.
- **HPF** — Below this, the sound skips the chorus, so the bass stays mono and focused. 150–250 Hz is right for full mixes.
- **Mix** — Dry/wet.

---

## Worn Copy

**What I reach for it for:** tape that's been copied over and over: the nostalgia sound. Plus a tape stop for transitions.

**Start here:** Model Cassette, Wow 30%, Flutter 20%, Saturate 30%, Copies 1. Then turn Copies up slowly and listen to it degrade.

- **Wow (X)** — Pitch drift, a mix of a random wander and a steady turn at Speed. Up to halfway it's subtle (up to about 1.5%): 20–30% is "old tape." Past that it climbs to about two semitones of warble at the top, which is seasick at slow Speeds and a deep vibrato at fast ones.
- **Failure (Y)** — The machine misbehaving: dropouts, crinkles (the pitch dives and recovers) and, past halfway, sputters (a bad contact chattering). 10–20% is a tape that's seen some use. As a Live FX, Y gives you "break it" on demand.
- **Speed** — How fast Wow turns, 0.2 to 9 Hz. Wow keeps its depth whatever the Speed, so at the top of Wow, slow is a seasick tape and fast is a deep vibrato (this is where Tape Wow's warble lives now).
- **Flutter** — The fast shiver (9 and 13 Hz plus jitter), in pitch and a little in level. It's what makes tape sound like tape rather than a chorus. Keep it lower than Wow for realism.
- **Saturate** — Tape drive. Quiet parts come up a little and loud ones squash, so it also acts like gentle compression. 30% is warm; 80%+ is crushed.
- **Model** — The machine: its band, how much it hisses and wobbles. Cassette is the all-rounder. VHS is darker and steadier. Reel is the cleanest and widest. Microcass is narrow, noisy and wobbly: an answering machine or a dictaphone.
- **Copies** — How many times the tape was copied, and it works in between too. Each generation loses about a sixth of the top and some bottom, hisses more, wobbles a bit more, and saturates more. 1–3 is subtle; 6–10 is a 10th-generation dub that's barely there. This is the knob that makes it more than another tape effect.
- **Stop** — The motor stops and the pitch falls to nothing; set it back to Off and it spins back up, then slides back into time. The dry cuts out while it's stopped, so it works at any Mix. Quick (0.2 s) is a tape-machine power cut, Normal (0.5 s) the classic "power off," and Slow (1.2 s) a long wind-down.
- **Hiss** — Tape noise; Model and Copies scale it. It's in the wet, so Mix takes it away.
- **Tone** — Moves the band down or up by up to an octave, for a darker or brighter machine.
- **Mix** — Dry/wet. At 100% you get the full tape; lower blends.
- **Width** — Lets the right channel wobble on its own. A little is natural stereo tape; a lot is a wide, wobbly image.
- **Brake** (button) — Hold it and the tape stops; let go and it spins back up. A tape stop you can play in time, without reaching for Stop.
- **Why it's darker than you might expect:** the tape runs at 24 kHz, so even Reel tops out around 11 kHz. Real tape loses that range anyway.

---

## Needle Drop

**What I reach for it for:** vinyl: crackle, hiss, rumble, wow and worn tone, on anything that sounds too clean.

**Start here:** Crackle 40%, Density 40%, Wear 30%, Speed 33.

- **Wear (X)** — The top closes (18 kHz down to 3 kHz) and the peaks round off. This is the "how old is the record" knob.
- **Crackle (Y)** — How loud the pops are.
- **Density** — How many: about one per second up to sixty. Low Density with high Crackle gives occasional big pops (a dusty record); high Density with low Crackle is a constant fizz (a worn one).
- **Hiss** — Surface hiss.
- **Rumble** — Motor rumble below 40 Hz. Keep it low on full mixes, since it takes up headroom.
- **Wow** — Pitch wander once per turn of the record.
- **Speed** — 33, 45, 78. It sets the wow rate, and 78 is also narrower and noisier, like shellac.
- **Skip** — Every so often the needle jumps back a groove and plays the last turn of the record again, one to three times, with a click at each jump. At 78 a turn is under a second, so skips are quick stutters; at 33 a whole 1.8 s loops. The repeated turn is stored as mono at 12 kHz (that's all an insert's memory holds for 1.8 s), so a skip goes a little dull and narrow, which suits a skipping record anyway.
- **Width** — Stereo width above 150 Hz. Old records are narrower.
- **Mix** — The surface noise is part of the wet.
- **Jump** (button) — Press it and the needle jumps back a groove right then. It's Skip, on purpose and in time.

---

## Squeeze

**What I reach for it for:** a straightforward, clean compressor for buses and tracks.

**Start here:** the defaults (Thresh −18 dB, Ratio 4:1, Attack 10 ms, Release 150 ms, Auto on) are a solid all-rounder.

- **Thresh (X)** — Where compression starts. Turn it down until the peaks sound controlled, then back off a little.
- **Ratio (Y)** — 2–4:1 for gentle control, 8:1+ for hard leveling, 20:1 as a limiter. On the pad, Y steps through the eight ratios, so pushing up squashes harder while Auto holds the level.
- **Makeup** — Gain after compression, on top of Auto. It used to be on Y, which made the middle of the pad 12 dB louder than dry.
- **Attack** — Fast (under 5 ms) catches transients and flattens punch. Slower (10–30 ms) lets the hit through and clamps the body, which makes it *more* punchy.
- **Release** — Fast pumps; slow smooths. Around 100–200 ms is natural for most material.
- **Knee** — Soft (6–12 dB) is transparent; 0 is a hard, obvious knee.
- **Det HPF** — High-pass on the detector only. Raise it to 100–150 Hz on a full mix, so the kick stops pumping everything.
- **Glue** — Program-dependent release: quick peaks recover fast, sustained squeezing recovers slower. It's the "bus compressor" feel; 50% on a drum bus.
- **Mix** — Parallel compression: crush it hard and blend it in at 30–50% for punch without losing dynamics.
- **Detect** — Peak catches every transient; RMS follows the average loudness over about 10 ms, which is smoother and more musical on pads, vocals and full mixes.
- **Link** — 100% compresses both sides together, so the stereo image holds. Lower lets each side react more to its own level, down to two separate compressors at 0.
- **Auto** (button) — Adds back about what the compressor takes, so the level holds while you move Thresh. It's handy when you're dialing in.

---

## Swell Press

**What I reach for it for:** compression as a performance effect. Sag, bounce, twitch, volume swells, and a tone that changes with how hard you play.

**Start here:** the defaults: Dynamics 50% (a limiter), Sens −24 dB, Physics 0. That's a firm, ordinary compressor. Then try Swell 40% on a guitar or synth: every note fades in like a volume pedal.

- **Dynamics (X)** — One knob for three behaviors. 0–50% is compression getting harder, up to a limiter at 50%. Past 50% is **sag**: it over-compresses, so the harder you hit the quieter it gets, and the release slows down, like a pedal on a dying battery. Sag is great on drums for a squashed, breathing, "pumped" feel, and on bass for a soft, spongy attack. The level it takes at Sens comes back automatically, so this knob changes the feel more than the volume.
- **Swell (Y)** — Off at 0. Turn it up and each new note's volume drops to nothing and fades back in, over 20 ms to 2 s. Short settings soften attacks; long ones turn plucks into bowed swells. It listens for notes the same way Bloom Field does, so play cleanly for the best tracking.
- **Sens** — The threshold. Lower means it works on more of the signal.
- **Attack / Release** — As on any compressor. In sag, the release stretches up to 4×.
- **Physics** — How the gain *moves*. Center is a normal compressor. Turn it left and the gain hangs on a spring tuned to about 6 Hz: after each hit it bounces and wobbles before settling. On drums it's a rubbery, elastic groove; further left it rings longer. Turn it right and the gain gets nervous, jittering at random, more the harder it's working. That's a broken, twitchy, lo-fi compressor sound that's great on loops.
- **Gate** — Closes between notes (threshold −80 to −30 dB). With heavy compression, the noise floor comes up between notes, and Gate cleans that up.
- **Dyn EQ** — Tilts the tone by up to ±9 dB *as it compresses*. Positive brightens what's being squeezed, so hard hits open up. Negative darkens them, which makes loud parts warmer and tames harshness. It only moves when the compressor's working, so quiet parts are untouched.
- **EQ Freq** — Where the tilt pivots. Around 1 kHz is general; 3 kHz focuses on presence.
- **Mix** — Parallel compression. With sag or Physics left, 40–60% keeps the natural attack and layers the effect underneath.
- **Output** — Level after everything.

---

## Punch Shaper

**What I reach for it for:** changing the shape of drums without compressor side effects: more snap, less ring, or the other way round.

**Start here:** Attack +6 dB, Sustain 0. Snare and kick get more crack.

- **Attack (X)** — Boost or cut the start of each hit. Positive is punchier; negative softens hits, so drums sit further back.
- **Sustain (Y)** — Boost or cut the body and tail. Negative dries out a roomy drum loop; positive makes things ring and bloom.
- **A Time / S Time** — Stretch or shorten the attack and sustain stages. A long A Time makes the whole front of a snare jump out, not just the click.
- **Sens** — How quick the detectors are. High is twitchy and catches every little transient; low is broad.
- **Gate** — Below this level nothing changes, so quiet noise isn't pumped up.
- **Band** — What the detector listens to. Low shapes the kick without reacting to hats; High shapes hats and snares without the kick triggering it.
- **B Freq** — Moves the Band's split up or down by up to two octaves, so Low can listen just to a sub kick (−1) or Mid can find a snare's crack (+1).
- **Clip** — Drives the output into a soft clipper. A little stops boosted attacks from spiking; a lot is the dense, loud front of a clipped drum bus.
- **Output / Mix** — Trim and blend.

---

## Grit Forge

**What I reach for it for:** distortion with options: overdrive, rectified fuzz, and noise that rides the signal.

**Start here:** Drive 40%, Rectify 0, HPF −30% (before the distortion), LPF 8 kHz.

- **Drive (X)** — Overdrive. The level is matched as you turn it (measured at ordinary mix levels), so it adds dirt, not volume. Very hot input comes out a little quieter, which is just what distortion does.
- **Rectify (Y)** — Blends toward the rectified signal: an octave-up, gated fuzz character.
- **Bias** — Pushes the wave off-center into the saturator: even harmonics, and at the top a sputtering, dying-fuzz edge.
- **HPF** — The sign matters. Negative puts the high-pass *before* the distortion: tighter, less mud, the trick for distorting bass or kicks. Positive puts it after: thinner.
- **LPF** — Output low-pass; it tames fizz. 6–8 kHz is amp-like.
- **Noise / N Freq / N Reso** — Noise that follows the signal's level, filtered. It adds air, breath or grit that comes and goes with the playing. Lovely on drums.
- **Mix** — Parallel distortion: 30–50% keeps the clean body under the grit.
- **LFO** — Bias on a slow sine: the fuzz sputters in and out.

---

## Twin Drive

**What I reach for it for:** dirt with options. Two very different drives, an overdrive and a fuzz, and four ways to combine them. It covers everything from a warm push to a sputtering, ring-modulated snarl.

**Start here:** the default runs the overdrive into a bit of fuzz. It's an obvious grit without a big jump in level. Switch Mode to B > A and listen to how different the same two drives sound in the other order.

- **A Drive (X)** — The overdrive: up to 26 dB of gain into a smooth soft clipper. Low settings warm things up and thicken them; high settings are a full, compressed drive. Each drive has a measured level trim, so turning it up changes the tone much more than the loudness.
- **B Fuzz (Y)** — The fuzz: up to 38 dB of gain into a clipper pushed off-center. That off-center push is what makes it sputter and break up unevenly, like a starved fuzz pedal. The lows are trimmed before it (below about 150 Hz), so it stays tight instead of farting out on bass.
- **A Tone** — A low-pass after the overdrive. Pull it down to 2–3 kHz for a darker, amp-like sound.
- **B Tone** — A low-pass after the fuzz. Fuzz gets harsh quickly, so this is the one I reach for first.
- **Mode** — A > B runs the overdrive into the fuzz: the fuzz gets a hotter, smoother signal and sounds thicker. B > A runs the fuzz into the overdrive, which rounds off the fuzz's spiky edges. Parallel runs both side by side. Ring multiplies the two, so they intermodulate: a metallic snarl that follows your playing, great on bass and synth leads.
- **Blend** — What it balances depends on Mode. In the series modes, it's how much of the second drive you hear (0% is the first drive alone). In Parallel it's A against B. In Ring it's the plain sum against the product, so lower Blend keeps it recognizable.
- **Output** — Output trim, for when you want it louder or quieter than the dry.
- **Mix** — 100% by default. 50–70% keeps the dry's attack under the drive, which works well on drums.
- **LFO** — Blend on a slow sine in Ring mode gives you a snarl that comes and goes. A Tone on a synced triangle is an auto-wah-ish sweep.

**Why it doesn't fizz.** Both clippers are anti-aliased: instead of clipping each sample, they clip the average over the step between samples (the antiderivative trick). That stops the high harmonics from folding back down as inharmonic fizz, which matters most at the high gains the fuzz runs at.

---

## Warm Strip

**What I reach for it for:** the everyday job: a bit of warmth, a bit of control, a bit of filtering, on anything, without it turning into an effect. Drums, bass, a whole bus.

**Start here:** the default is tape drive at 35% with light compression. Turn Drive up until you hear it, then back a little.

- **Drive (X)** — Colour first, grit later. Under 40% it thickens; past 70% it's audibly driven. The volume stays about level as you turn it, so you're hearing the tone change, not loudness.
- **Tube** (button) — Off is tape: softer, and it rounds off the top as you push, so it flatters harsh sources. On is firmer and brighter and holds an edge, which suits bass and drums that need to cut.
- **Asym** (button) — On adds even harmonics, which reads as warmth and weight. I turn it on for bass and vocals, off for a cleaner, tighter drive on drums.
- **Tone** — Tilt after the drive. A little left takes the fizz off heavy drive; a little right restores air that tape took away.
- **Freq (Y) / Reso / HP** (button) — A plain filter after the drive. As a low-pass it tames the top of a driven sound (4–8 kHz). With HP on it cleans up lows that the drive thickened (60–150 Hz). Reso adds a bump at the cutoff; keep it low for a strip, higher if you're sweeping the pad.
- **Compress** — One knob. 20–40% just evens things out. 60% and up is audible squash, with the level made up for you.
- **Fast** (button) — Off lets the front of each note through, which keeps punch: use it on a mix or anything sustained. On clamps quickly, for drums and plucks you want levelled.
- **Mix** — 40–60% with Drive and Compress pushed is parallel processing: weight without losing the dynamics.
- **Output** — Trim.

On the pad, X is Drive and Y is Freq, so pushing right dirties it and pulling down closes the filter (or thins it, with HP on).

---

## Pump

**What I reach for it for:** making a pad, a bass or a whole bus breathe with the kick, when there's no way to feed the kick in. Also plain rhythmic movement on anything sustained.

**Start here:** the default ducks on every quarter note. Put it on a pad and start the song.

- **Depth (X)** — How much. 40–60% is a mix trick you feel more than hear. 80%+ is the effect, on purpose.
- **Curve (Y)** — The feel. Low is a quick, tight dip, good at fast tempos and for bass. High is the long, sucking swell of French house.
- **Rate** — 1/4 for four-on-the-floor. 1/8 for a faster throb. 1/2 or 1 bar for slow swells.
- **Offset** — If the thing you're ducking under isn't on the beat (an offbeat bass, a snare on 2 and 4), slide the dip to it.
- **Trig** — Grid is the usual. Notes makes it duck on each note the track itself plays, which gives every note a soft attack. Touch lets you duck by hand from the pad.
- **Lows / Split** (button) — Ducks only the low end. This is the tidy version: the kick gets its room and the top of the sound doesn't pump at all.
- **Open / Shut** (buttons) — Open stops the pumping for a bar (a breakdown). Shut holds it down.

## Thump

**What I reach for it for:** kicks that have click but no weight, and giving anything percussive a low note that's in tune with the track.

**Start here:** put it on a kick. Each hit gets a 50 Hz drop under it, moved to the project's root. Turn Amount up until you feel it.

- **Amount (X)** — How much thump. It's added, so watch the low end doesn't get too hot: 30–50% is usually plenty.
- **Pitch (Y) / In Key** (button) — Where it lands. With In Key on it snaps to the root, which is nearly always what you want under a bassline. Turn In Key off to tune by ear, or to use it as a tom.
- **Drop / Snap** — The front of it. Drop 2–3 with Snap high is a tight modern kick; Drop 1 with Snap low is a soft, round boom. Drop at 0 is just a sine note.
- **Decay** — Short (80–150 ms) keeps out of the bass's way. Long (500 ms+) is an 808-style tail.
- **Drive** — Adds harmonics. Without some, a 50 Hz thump vanishes on a phone or laptop.
- **Trig / Sens** — Hits listens to the audio, and Sens sets how easily it fires: lower it if hats set it off, raise it if it misses soft kicks. On a track with more than a kick on it, switch to Notes (as an insert) and it fires on the track's notes exactly.
- **Fire** (button) — A thump by hand. With Trig on Touch, the pad does the same.

---

## Over Top

**What I reach for it for:** the "everything louder, everything closer" move on the main mix. Hit the pad on a breakdown and the reverb tails, hat ghosts and room sound all jump forward; let go and the mix drops back to normal. It's Live FX only, so it lives on pad A or B.

**Start here:** press near the middle of the pad. That's the classic setting, half blended in: obvious, but not wrecked. Then drag right for harder, up for brighter and fizzier, down for punchier.

- **Depth (X): how hard.** It's two moves in one. The left half blends from dry to fully squashed, like a parallel compression fader. The right half keeps it fully squashed and drives into it: the level detectors see up to 8 dB more, so more of every band is over the top threshold and pushed down hard. Center-right is my sweet spot; the far right is a brick of sound, great for a few bars.
- **Shape (Y): which kind.** It moves four things at once, so every height on the pad sounds different:
  - **Middle:** the classic setting. Both directions at full, normal speed. The densest, most "over the top" spot.
  - **Down:** the upward lift fades out and it slows down (up to 4×), with a little more low end. That turns it into a punchy, pumping multiband compressor: the kick ducks everything and it breathes back. Good for glue on drums.
  - **Up:** the downward push eases off and it speeds up (up to 4× faster), and the top gets brighter. Tails and noise explode, the highs fizz and flutter, and quiet details sound right in your ear.

**How it works.** It splits the mix into lows (under 120 Hz), mids and highs (over 2.5 kHz). Each band has two thresholds: above the upper one it's pushed down hard (10:1 on the lows up to as hard as it goes on the highs), and below the lower one it's pulled up (0.8 dB for every dB under, up to 30 dB). Between the two it's left alone. Then each band gets a big makeup boost. The result is that every band is herded into a narrow window of level, which is why everything comes out sounding the same loudness: dense and forward.

**Where the numbers come from.** The freeware plugin everyone knows for this sound isn't open source, so I couldn't read its code. The open-source stand-in for it is the multiband compressor in the Vital synth (GPLv3), so I studied that. The crossover points, thresholds, ratios, makeup gains and per-band attack and release times are Vital's defaults. The code is my own: copying GPL code would have put the whole project under the GPL.

**Where mine differs, and why:**
- **No lift for very quiet sound.** Vital will lift silence by 30 dB. On the bento that means hiss every time you hold the pad, so sound under about −70 dB is left alone.
- **Hits are caught straight away.** Holding a quiet band 30 dB up and then waiting 1–3 ms to react to a hit let the hit through as a spike; on hats they slammed into the output limiter. Mine reacts within a third of a millisecond.
- **Gentler crossovers** (12 dB/octave, for CPU). They're the in-phase kind, so lifting a quiet band adds to its neighbors and never cancels them.

**Why no other controls.** As a Live FX, only X and Y ever move, and every other control sits at its default. So I made each axis move several things at once, and a level trim measured over the whole pad keeps it from jumping in volume as you move.

---

## Step Gate

**What I reach for it for:** rhythmic chopping: trance gates, sidechain-style pumps, offbeat stabs.

**Start here:** the default (Pattern Steps, Rate 1/16, Depth 85%, Length 60%) is an obvious syncopated chop. Then step through Pattern to find the groove.

- **Depth (X)** — 0 is no gating; 100% is silence between pulses. 60–80% keeps some sound between pulses, so it's less choppy.
- **Length (Y)** — How much of each step stays open. Short is staccato; long is smooth.
- **Pattern** — The 16 step levels. Steps plays your own Step knobs; the other 15 are built in. Offbeat and Gallop are instant grooves. Tresillo and Clave give a Latin push, and Stutter gives bursts and gaps. Accent keeps everything moving with the beats on top. Build and Fade are for the bars around a drop. Pair any of them with Rotate to move the accent and Random to vary it.
- **Rate** — Step length.
- **Shape** — Each pulse's outline. Down decays like a sidechain pump (Pattern Pulse + Shape Down = instant "ducked to the kick"). Up swells.
- **Swing** — Shuffles the steps while staying locked to the bar.
- **Rotate** — Shifts the pattern, so you can put the accent somewhere else in the bar.
- **Random** — Swaps steps for random levels, but repeats every 8 cycles, so it's consistent every playthrough.
- **Attack / Release** — Fade in and out of each pulse. A few ms avoids clicks; longer is a soft, breathing gate.
- **R Offset** — Runs the right side's pattern up to 8 steps behind the left's, so the gate bounces from side to side. 2 or 3 steps on a pad sounds great.
- **Mode** — Volume gates the level (the classic trance gate). Filter gates a low-pass instead, so the gaps go dark rather than silent, which keeps a pad's body there.
- **Step 1–16** — Each step's level, for Pattern: Steps. Draw your own gate: full steps for hits, half levels for ghost notes, 0 for gaps.
- **Fill** (button) — Hold it and the steps run at 1/32, a roll. Great for the last beat of a bar.
- **Open** (button) — Hold it and the gate opens, so the full sound comes through. Use it to let a phrase breathe, then drop back into the chop.

---

## Precision EQ

**What I reach for it for:** surgical EQ. Four bands with full control.

**Start here:** it opens on the Warm preset. For surgical work, set Preset to Off: boost a band, sweep its frequency to find the problem or the sweet spot, then cut or boost to taste.

- **Preset** — A curve laid on top of your knobs: its four gains add to the four bands' gains wherever each band's frequency is set. They're aimed at the default frequencies (80 Hz, 400 Hz, 2.5 kHz, 9 kHz), so move a band and its part of the preset moves with it. Presence and De-harsh are the ones I use most on vocals; Mud Cut on anything boxy.
- **Band 1 (Type, Freq, Gain, Q)** — Bell, Low Shelf or High-pass. As a High-pass it's a low cut; Q shapes the corner.
- **Bands 2 and 3** — Bells. Band 2 is on X (Freq) and Y (Gain) as a Live FX, which makes it a sweepable resonant boost to perform with.
- **Band 4** — Bell, High Shelf or Low-pass.
- **Q** — Low is broad and musical; high (4+) is narrow for notching out a ring or a hum.
- **Output** — Trim after the EQ.
- **Amount** — How much of the preset. 50% is a subtler version of the same curve.

---

# MIDI FX

These sit in a track's MIDI FX slot, between its notes and its instrument. They change what the instrument is told to play, so they work with any instrument on the track, and what they play isn't recorded: the sequencer keeps what you actually played. The [README](README.md#midi-fx) has every control's range and default.

Two things I lean on with all of them. They stay in the project's key wherever they make or move a note, so set the key first. And the ones that make notes without you (Mutate, Euclid, Polyrhythm, Stages, Life and Recall's loop) only play while the song plays unless you turn on Free, so nothing drones on when you hit stop.

## Ratchet

**What I reach for it for:** hi-hat rolls, snare flams and machine-gun fills without programming them. Put it on a drum track and the sequence you already have gets rolls on top.

**Start here:** the default (3 hits at 1/32, fading) on a hat pattern. Then turn Chance down to 30% so only some hits roll.

- **Count / Rate** — How many hits, how far apart. 2 or 3 at 1/32 is the classic trap hat. 4 at 1/64 is a buzz.
- **Pattern** — Even is the ratchet. Burst packs them all into one Rate, a tight flurry whatever the Count. Euclid spreads them over eight Rates, which turns one note into a little rhythm (3 is the tresillo). Flam is for snares: 2 hits is a flam, 3 a drag, 4 a ruff.
- **Ramp** — Left fades the roll out, like a bounce. Right fades it in, a crescendo into the next beat.
- **Gate** — Short for tight, separate hits; long so they run together on a synth.
- **Pitch** — Each hit steps up or down, in key. On a bass, 3 hits with Pitch +2 is an instant little run.
- **Chance** — The one that makes it musical. 100% rolls everything; 20–40% drops a roll in now and then.
- **Repeat** (button) — Hold a pad and it keeps hitting at Rate: a note repeat.
- **Roll** (button) — Hold it and everything rolls. Leave Chance at 0 and Roll becomes the fill button.
- **Rise** (button) / **Rise Len** — The build before a drop. Hold Rise and play (or let the sequencer play) a snare: it rolls in quarters, then 8ths, 16ths and 32nds, getting louder, and reaches the top after Rise Len. Let go on the downbeat. I set Rise Len to the length of the build (2 bars usually) and press Rise exactly that far before the drop. It rolls whatever note came last, so on a busy drum track it follows the pattern around; on a track with just the snare it's clean.
- **Pressure** (button) — For a keyboard or pad controller with aftertouch. Turn it on, hold a note and lean in: it starts rolling, and pressing harder goes from 8ths up to 64ths and gets louder. It's the most playable way to do a roll, because the speed is in your finger.

## Motion Arp

**What I reach for it for:** an arp that sounds alive: the filter snaps open on every note, or the whole pattern slowly brightens. It's the arp and the modulation in the one MIDI FX slot.

**Start here:** hold a chord: it's a plain 16th-note arp going up. Now map CC 1 to the instrument's filter cutoff (or use something that already answers the mod wheel) and turn Depth up to 60%: every note plucks.

- **Order / Octaves** — Up over 2 octaves is the classic. Up/Down is smoother. As Played lets you choose the order with your fingers. Chord turns it into a rhythmic stab that climbs with Octaves.
- **Rate / Gate / Swing** — 1/16 with Gate at 40–50% is tight. Long Gate (90%+) runs the notes together on a pad. Swing at 58–62% gives it a shuffle.
- **Chance** — Under 100% some steps rest. The arp doesn't lose its place, so the notes that do play are the ones that would have been there. 70–85% makes a machine-straight arp breathe; 40% is sparse and broken. With the motion at Note, a rest doesn't fire it.
- **Latch** (button) — Hands free. Play a chord, let go, and it keeps going until you play the next one.
- **Dest / CC** — What it moves. A CC mapped to cutoff is the main use. Pitch Bend with a small Depth and Fall gives each note a little scoop down.
- **Shape / CC Rate** — The two together decide what the motion is. Fall at Note is a pluck envelope on every note. Rise at Note is a swell into each note. S&H at Note is a different brightness per note, the classic random filter arp. Rise at 4 or 8 bars opens the filter across a section; Sine at 1 bar breathes.
- **Depth / Center** — Start with Center at 50% and bring Depth up. For a pluck that closes fully, Center 50% and Depth 100%; for a subtle one, Center where the filter normally sits and Depth 20–30%.

Depth starts at 0, where it sends nothing at all, so it never touches a controller until you ask.

## Note Echo

**What I reach for it for:** echoes where each repeat is a real note. On a pluck or a mallet it's cleaner than an audio delay, and with Pitch it writes melodies.

**Start here:** default on a pluck. Then Pitch +3 or +4 with Repeats at 5: one key plays a rising run in key.

- **Time / Repeats / Decay** — The usual delay controls, but Decay works on velocity, so how the echoes fade depends on how the instrument answers velocity.
- **Pitch** — Each echo moves on by this many semitones, snapped to the key. +12 climbs octaves. −1 or −2 falls down the scale.
- **Bounce** — The gaps shrink, so the echoes speed up like a dropped ball. With 6 or more Repeats and Decay around 10% it's the bouncing-ball effect. It's great on a single snare or rimshot.
- **Chance** — Thins the echoes at random, so the same phrase never echoes the same way twice.
- **Dry** (button) — Off, you only hear the echoes. Useful when another track plays the dry part.
- **Freeze** (button) — The last echo keeps coming round. Catch a note, freeze it, and play over the pulse.

## Feel

**What I reach for it for:** playing pads live and having it come out in time. It's the first thing I'd put on any track I finger-drum.

**Start here:** default (Grid 1/16, Forgive 25%). Play a beat. Notes you hit a little late pass straight through; notes you hit early wait for the line.

- **Grid** — The lines notes wait for. 1/16 for most playing, 1/8 for simple parts, a triplet grid for shuffles. Off turns the quantize off, so you can use the rest alone.
- **Forgive** — It can't move a late note back, so this decides what "late" means. At 25%, a note up to a quarter of a step late plays now, and anything later waits for the next line. If your playing drags, raise it. If you rush, it doesn't matter: early notes always wait.
- **Swing** — Pushes the off-beats late. 58–62% is a gentle shuffle, 66% is triplet swing. It swings sequenced notes too.
- **Loose** — The opposite job: makes a rigid sequence a little sloppy, up to 30 ms late. With Grid off and Loose at 30–50%, a programmed part breathes.
- **Vel Rand / Dynamics** — Rand scatters velocities, for hats that don't sound stamped out. Crv to the left evens out an uneven hand; all the way left every hit is the same strength.
- **Gate** — Gives every note the same length. Short values turn held pads into stabs.
- **Chance** — Thins a part out. 70% on a busy hat line leaves holes in it.
- **Accent / Acc Amt** — Leans on places in the bar. Backbeat at 40% makes a flat hat line nod on 2 and 4; Offbeat lifts the "and"s for a house feel; Downbeat marks the one. It works on the sequencer's notes as well as yours, so it's a quick way to give a programmed part dynamics.
- **Wave / Wv Time / Wv Vel / Wv Pitch** — A slow rise and fall across a beat, a bar or two. Wv Vel at 30–50% over 1 bar makes a part swell into the middle of every bar and fall away. Wv Time at 20–40% lets it drag there and catch up, which reads as a player leaning back. Wv Pitch is the odd one: at +3 or +5 over 2 bars, a repeated note climbs the scale and comes home. Keep Wv Time low on drums that have to stay tight.

## Fill

**What I reach for it for:** a drum track that doesn't sound like a four-bar loop. Every fourth bar ends with a fill I didn't have to program, and it's made of the drums already playing, so it fits.

**Start here:** put it on a drum track and play the song. At the end of bar 4 it plays a one-beat fill up through the kit.

- **Every / Length** — How often and how long. 4 bars and 1 beat is a light touch. 8 bars and 2 beats is a proper fill at the end of each phrase. 1 bar and 1/2 beat is a little pickup into every bar.
- **Style** — Climb and Fall are tom runs, in whatever the kit's pads are. Roll is a snare roll if the snare came last. Scatter is the messy one. Build speeds up, for the end of a section.
- **Rate** — 1/16 is a normal fill; 1/32 is frantic.
- **Density** — Under 100% knocks hits out, so fills aren't all the same.
- **Swell** — Fills that grow into the downbeat. Turn it down for flat, machine-like fills.
- **Replace** (button) — On, the beat stops for the fill, like a drummer. Off, the fill plays over the beat.
- **Fill** (button) — A fill now, for as long as you hold it. Set Every to Off and the button is the only way, for playing fills by hand.

## Life

**What I reach for it for:** something to play against. It's never the same twice, but it isn't random either: shapes hold for a while, move across the bar and break up.

**Start here:** start the song. It plays two-note chords in key from its own grid. Hold a key to move it; press Reroll if it's settled into something dull.

- **Rate** — 1/16 gives a pass every half bar. Slower (1/8) is more like a chord sequence.
- **Step / Voices** — Step 2 with Voices 2–3 gives stacked thirds, so it sounds harmonic. Step 1 with Voices 1 is a wandering melody.
- **Evolve** — The control to ride. At 100% it changes every pass. At 30–50% you get a pattern for a bar or two before it moves on. Turn it to 0 when you hear one you like and it loops until you turn it back up.
- **Seed** — Low (15–20%) starts sparse and often dies quickly; high (40–50%) starts crowded.
- **Chance** — Leaves notes out at random without touching the grid. With Evolve at 0 the loop is frozen, and Chance at 60–80% keeps it from sounding like a loop.
- **Reroll** (button) — A new start.
- **Note / Velocity / Gate / Free** — Where it sits, how hard, how long, and whether it plays with the song stopped.

## Mutate

**What I reach for it for:** a sequence that evolves by itself. I play eight notes, press play, and let it wander while I work on something else, then lock it when it does something good.

**Start here:** play 8 notes, start the song. Change at 20% changes a note every few bars. Push Change up, listen, pull it back to 0 or hit Lock when you like a pass.

- **Change** — One knob from "my riff" to "chaos". Under 10% it's a riff with the odd surprise. 30–50% is generative. At 100% it never repeats.
- **Length / Rate** — How many notes, how fast. An odd Length (5 or 7) against a 4/4 beat gives a phrase that keeps shifting against the bar.
- **Mode** — Notes brings in new pitches, in key and near what you played. Order only shuffles your own notes around, which keeps the harmony exactly yours. Both does either.
- **Range** — How far a new note may stray. 3–5 keeps the shape of the melody; 12+ leaps around.
- **Gate** — Short for a pluck line, long for legato.
- **Chance** — Change alters what a step plays; Chance decides whether it plays at all. 70–80% opens holes in the line, in different places every pass, and it works with Lock on, so a locked loop can still vary in rhythm.
- **Lock** (button) — Stops all change. Also stops your playing getting into the loop, so you can play over it.
- **Free** (button) — Lets it play with the song stopped.
- **Clear** (button) — Start over.

## Euclid

**What I reach for it for:** rhythms I wouldn't program. On a drum track it's a pattern from three knobs. On a synth, hold a chord and it becomes a rhythmic figure.

**Start here:** on a drum track, set Note to the pad you want and start the song. Sweep Hits from 3 to 9. Then try Steps at 12 or 7 for patterns that turn against the bar.

- **Hits / Steps / Rotate** — The pattern. Rotate moves where it starts, which changes the feel more than you'd think: 3 over 8 rotated is a different groove each way.
- **Rate** — The step length.
- **Repeats** — Extra hits after each pulse. One or two on a hat is a built-in ratchet. With Order on Up and a held chord, each pulse becomes a small run.
- **Order / Range** — Chord stabs all the held notes. Up and Down arpeggiate them along the rhythm, through Range extra octaves. Random picks.
- **Note / Velocity** — What it plays alone.
- **Accent** — How much the first pulse of the cycle stands out.
- **Gate / Chance** — Length, and how many pulses actually sound.
- **Free** (button) — Plays with the song stopped.

Two of these on two tracks with different Steps (16 against 12, say) is a polyrhythm.

## Recall

**What I reach for it for:** not losing the thing I just played. I noodle with the song running, and when something works I press Capture.

**Start here:** start the song, play. When you like the last two bars, press Capture just after the bar ends. It loops what you played, in time.

- **Bars** — How far back it reaches. Set it before you press Capture.
- **Capture** (button) — Takes the last Bars bars, up to the nearest beat, so press it around the end of the phrase. It's also how you move on. Play something new over the loop and press it again: the new playing becomes the loop. Press it without having played anything new and the loop is dropped, ready for the next idea.
- **Overdub** (button) — Adds what you play to the loop, layer by layer. Turn it off and the loop is safe to play over. Overdubbed notes are part of the loop, so they don't count as "something new" for Capture.
- **Free** (button) — The loop plays with the song stopped.
- **Slices / Shuffle** (button) — Variations on a loop you've captured. Set Slices to 4 or 8 and press Shuffle: the loop's pieces come back in a new order, some backwards. Press again for another. When one's good, leave it; Slices to Off is your original. 4 slices of a 1-bar loop moves whole beats around, which stays musical; 16 is closer to a scramble.
- **Mode: Answer** — A different instrument altogether: call and response. Play a phrase and stop, and it plays it back a beat or so later, changed a little. **Vary** at 0 is an echo of the phrase; 30–50% keeps your rhythm and swaps notes around; at 100% it's only loosely related. **Wait** is how long a pause counts as "finished": 1 beat for quick trading, 1 bar if you leave gaps inside your phrases. It needs no button and no running song, so it's good for just playing.

It's a looper for a session, not a recorder: the loop isn't saved with the project and can't be put into the sequencer. If it's a keeper, record the track's audio, or play it into the sequencer while it loops in your ears.

## Polyrhythm

**What I reach for it for:** drum patterns that don't loop every bar. Four lanes of different lengths drift against each other, so a simple setup keeps turning up new combinations for minutes.

**Start here:** put it on a drum track, set Note 1–4 to four pads (kick, snare, two hats), and start the song. Then change one lane's Steps by one.

- **Hits / Steps / Rotate (per lane)** — Each lane is a small Euclidean pattern. Keep one lane on 16 steps as the anchor (the kick, 4 hits) and give the others odd lengths: 12, 10, 7. The further the lengths are from each other, the longer before the whole thing repeats.
- **Note (per lane)** — The pad or pitch each lane plays.
- **Rate** — The step, for all four. 1/16 is the usual.
- **Accent** — Makes the first hit of each lane's cycle stand out, so you can hear the lanes turning over.
- **Chance** — A little under 100% adds drop-outs on top.
- **Mute 1–4** (buttons) — The performance controls. Start with three lanes muted and bring them in one at a time.
- **Free** (button) — Plays with the song stopped.

On a synth track, hold a chord: each lane takes one of its notes, and the chord turns into a slowly shifting pattern. It stops when you let go.

## Runner

**What I reach for it for:** ornament. A plain melody gets little runs into its notes, like a player filling in between them.

**Start here:** play two notes a fifth apart, slowly. The second arrives after a quick run up the scale.

- **Rate / Steps** — Together these are how long the run is, and that's how late the note lands. 1/32 with 2–3 steps is a grace run you barely notice as late. 1/16 with 6–8 steps is a slow, obvious glissando.
- **Reach** — Stops it running across big leaps. At 12 it runs within an octave and leaves wider jumps alone.
- **Run Vel** — Keep the run under the note (40–60%) so the note still reads as the arrival.
- **Dir** — Up only is a classic: runs up into high notes, none coming down.
- **Chance** — At 30–50% only some leaps get one, which sounds more like a choice.

It's better on leads and arps than on anything that has to be dead on the beat.

## Stages

**What I reach for it for:** bass lines and sequences made by moving a few sliders instead of programming steps. It's quick to get somewhere I wouldn't have written.

**Start here:** start the song with nothing held: it plays its default line from Note. Now change Count 2 from 2 to 3 and hear everything after it shift.

- **Pitch 1–8** — Each stage's note, in semitones from where it starts, pulled into the project's key. Small moves (0, 3, 5, 7) make bass lines; an octave here and there (12) makes it jump.
- **Count 1–8** — The interesting half. 1 is a single note, 2–4 repeat it, 0 is a rest. Because every stage after a change moves, one slider reshuffles the rhythm of the whole line.
- **Stages** — How many are used. 3 or 5 stages against a 4/4 beat gives a line that rolls over the bar.
- **Count As** — Repeat for a driving, repeated-note line; Tie for long and short notes, which sounds more like a melody.
- **Dir** — Pendulum doubles the length of the line for free.
- **Rate / Gate** — The step and how much of it each note fills.
- **Chance** — Under 100% some notes are left out, different ones each time round, so a short line stops repeating exactly. 80% is a light touch.
- **Note / Velocity / Free** — What it plays from with no key held, and whether it plays with the song stopped.

Hold a key and the whole line moves to start from that note, so you can play the line's root through a chord progression with one finger.

## Key

**What I reach for it for:** three jobs. Playing pads without wrong notes, turning one sequenced pattern into a progression, and thickening a line with a harmony.

**Start here:** set the project's key. The default snaps anything out of key and adds a third above every note.

- **Lock** — Snap fixes wrong notes; Filter drops them, which is better for fast playing where a snapped note would double its neighbour. Off if you only want the harmony.
- **Shift** — Moves everything by scale steps. Automating nothing, just turning it: 0, then −2, then −4 walks a riff down the scale and it's always in key.
- **Follow / Hold / Base** (buttons) — The one I like most. Sequence a one-bar riff in the key's root, turn Follow on, and now the keys you play don't sound: they move the riff. Play the root, the fourth, the fifth. With Hold on (the default) it stays where you put it; off, it comes home when you let go. Base is the key that means "where it was written", middle C unless you change it.
- **Harmony / H Chance / H Level** — 3rd or 5th for thickness, Triad to turn single notes into chords, Octave for weight. H Chance at 30–50% adds it only now and then, which sounds less mechanical. Turn H Level down so the harmony sits behind the note. 7th and 9th turn one finger into jazz chords; Open is the wide voicing that suits pads. **Invert** moves the chord's bottom notes up an octave, which changes its colour without changing the chord: try 1 or 2 when a chord sounds muddy low down.

## Strum

**What I reach for it for:** making sequenced chords sound played. Block chords become strums, or slow rolls like a harp.

**Start here:** default on a track with chords: lowest note first, 35 ms apart, each a little softer.

- **Speed** — 15–40 ms is a guitar strum. 80–150 ms is a harp or a slow roll. 0 turns it off.
- **Dir** — Up/Down is the natural one for a rhythm part: down on one chord, up on the next.
- **Curve** — To the right the strum accelerates, the way a hand does.
- **Vel Tilt** — Left makes the first note the loudest, which is what a pick does.
- **Loose** — A little (10–20%) stops every strum being identical.
- **Strum** (button) — Hold a chord with one hand and play its rhythm with the button.

Playing live, it waits 10 ms to collect the chord, which you may feel on fast single-note lines. Sequenced chords aren't delayed.

## Note Gate

**What I reach for it for:** getting more out of a pattern without editing it. A part that only comes in on the fourth bar, a hat line thinned to a rhythm, a fill that only plays while I hold a button.

**Start here:** put it on a busy hat track. The default lets 5 of every 8 sixteenths through.

- **Hits / Steps / Rotate / Rate** — Which steps are open. Hits equal to Steps is fully open. Fewer hits thins the part along a Euclidean rhythm; Rotate chooses which of its notes survive.
- **Play / Of Bars / From Bar** — When, in bars. Play 1, Of Bars 4, From Bar 4 is the classic "every fourth bar" variation: sequence a fill and it only happens at the end of each four. Play 2 of 4 gives a part that's in for two bars and out for two.
- **Notes** — Set it to Sequenced and what you play live always gets through.
- **Invert** (button) — Hear what was being left out. Flip it for the second half of a section.
- **Open** (button) — Hold for everything. With Hits at 0 the part is silent until you hold Open: a fill button.
- **Mute** (button) — Hold for silence: a drop.

## Latch

**What I reach for it for:** drones and held chords with my hands free, and a pad that stays under a solo.

**Start here:** play a chord and let go: it stays. Play another: it replaces it. Clear lets it go.

- **Mode** — Chord for changing chords as you go. Toggle to build a drone a note at a time and take notes back out. Add to stack everything until you press Clear.
- **Notes** — Played is the default, so the sequencer's notes aren't held forever. Sequenced latches the pattern's notes instead, which turns a few short notes into a growing drone.
- **On** (button) — Off lets everything go and plays normally.
- **Clear** (button) — Silence now.

## CC Motion

**What I reach for it for:** movement on a parameter that has none, in time with the song: a filter that opens over 4 bars, a mod wheel wobble on every 8th.

**Start here:** map CC 1 to something on the track's instrument (or use an instrument that already answers the mod wheel), then turn Depth up: it starts at 0 and sends nothing until you do. The shape is a one-bar sine.

- **Dest / CC** — What to send. Pitch Bend with a small Depth is vibrato. Pressure is for instruments that answer aftertouch.
- **Shape** — Ramp over 4 or 8 bars is a build. Square at 1/8 is a trill between two values. S&H is a new random setting every cycle; Drift is a slow random wander.
- **Rate** — The cycle length.
- **Depth / Center** — How far it swings and around where. Set Center where the control normally sits.
- **Retrig** (button) — Off, it's locked to the song. On, each note starts the shape again, so a Saw becomes an envelope on every note.
- **One Shot** (button) — The shape runs once per note and stops where it ended. Ramp with Dest on Pressure is aftertouch that grows as you hold a pad, for instruments that answer it. Saw is a filter that closes after each note and stays closed until the next.
- **Shape: Note / Velocity** — Not LFOs. Note makes the controller follow the pitch you play: brighter as you go up, the way a synth's keyboard tracking works. Velocity makes it follow how hard you hit: map it to a filter or a decay and soft notes are darker or shorter. Depth sets how much, and negative isn't possible, so for "harder is darker" set it up at the instrument.

## Multi Motion

**What I reach for it for:** making a static sound move in several ways at once: the filter breathing over two bars while the resonance drifts and the pan jumps about. One CC Motion can't, and a track has one MIDI FX slot.

**Start here:** map four things on the track's instrument to four controller numbers and set CC 1–4 to match. Then turn Depth 1 up, listen, and add the others one at a time. Nothing is sent until a Depth comes up.

- **CC / Shape / Rate / Depth / Center (per lane)** — Each lane is a small CC Motion. Give them different Rates on purpose: 1 bar, 2 bars, 4 bars and 1/4 against each other don't line up for a long time, so the sound keeps changing without sounding random. Slow shapes (Sine, Triangle, Drift) on tone controls; S&H on something that can jump, like pan or a sample start. The **Note** and **Velocity** shapes aren't LFOs: a lane set to Note makes its controller follow how high you play (keyboard tracking for a filter), and Velocity how hard.
- **Amount** — All four Depths at once. Set the lanes up at full strength, then ride Amount: 0 is the plain sound, 100% is everything moving. It's the control I'd put under a finger.
- **Retrig** (button) — Every note restarts all four, so each note gets the same combined shape: a patch that evolves the same way every time you play.
- **One Shot** (button) — Each lane runs once per note and holds. Four envelopes of different lengths from one note: a Saw at 1/8 on the filter, a Ramp at 1 bar on something slow.

If two lanes are on the same number, only the first sends. It's controllers only; pitch bend and pressure are CC Motion's.

## Note Bend

**What I reach for it for:** scoops and glides on instruments that don't have glide. A bass that slides between notes, a lead that falls into each one.

**Start here:** set Range to match the instrument's bend range (2 is the usual default). Default scoops up 2 semitones into each note over 80 ms.

- **Start** — How far away a note starts. −1 or −2 is a vocal scoop. +12 with a short Time is a laser zap.
- **Time** — Fast (20–40 ms) is a blip on the attack. 150 ms and up is a real slide.
- **Curve** — Left snaps most of the way and eases in. Right hangs on the start note and arrives late.
- **From** — Last Note is the portamento: each note starts where the last one was. You'll want Range at 12 or more (and the instrument set to match) so wide jumps fit.
- **Range** — Has to match the instrument. If slides overshoot or fall short, this is why.
- **Mono** (button) — Makes the track play one note at a time, which is what a slide wants. Hold one key and tap another above it for trills: letting go of the upper one slides back down.

It's for one note at a time. In a chord, all the notes share the newest note's slide, so I turn Mono on for basses and leads.
