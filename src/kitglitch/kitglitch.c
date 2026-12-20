//
//  kitglitch.c
//  Kit Glitch: morphs a drum kit from gentle glitches to intense ones.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  How it works
//  ------------
//  The audio is cut into steps on the song's grid (1/8, 1/16 or 1/32). At the
//  start of each step the plugin rolls dice and decides whether to glitch that
//  step and how:
//
//    Stutter   loop the start of the step 2 to 8 times (a ratchet), or repeat
//              the previous step. Intense stutters can speed up as they go.
//    Reverse   play the previous step backwards
//    Pitch     loop a slice faster or slower (octave up or down, and so on)
//    Tape      slow the step down to a stop
//    Gate      chop the step into on/off pieces
//    Crush     lower the bit depth and sample rate
//
//  Glitch sets how often steps glitch and how hard: at 0 the plugin passes
//  audio through untouched; low values give the odd repeat or reverse; high
//  values glitch almost every step with fast ratchets, pitch jumps and grit.
//  Chaos moves the mix of events from rhythmic (stutters, gates) toward wild
//  (reverses, pitch, tape stops, crush).
//
//  Pattern A to H makes the dice repeat every two bars, so a glitch pattern
//  is musical and plays the same way each time; Free never repeats.
//
//  Trigger picks what starts the steps. Grid: the song's grid. Hits: each
//  note on the track starts a fresh step, so glitches land on the drums
//  themselves (inserts get notes; as a Live FX it falls back to Grid).
//  Touch: the pattern starts the moment you press the pad.
//
//  Memory: a 64 KB ring of 16-bit stereo audio (16,384 frames, 341 ms at
//  48 kHz), so it works as a Live FX and as a track insert.
//
//  1.2: each stutter repeat crossfades from the last one over 1.5 ms (the
//  old repeat plays on underneath while the new one comes in), so ratchets
//  sound like cuts rather than clicks smoothed over. Steps with no slice to
//  read run a shorter loop. With nothing coming in, it sleeps.
//
//  1.3: two buttons. Repeat, held, loops the last step's worth of audio
//  from the moment you press it, every step, a beat repeat: the ring stops
//  recording while it's held, so the loop stays put however long you hold
//  it. Smash, held, takes Glitch all the way up.
//

#include "../tg_dsp.h"

#define kRingFrames		16384u				// Power of two, so the ring index is a mask
#define kRingMask		(kRingFrames - 1u)
#define kPatternTicks	(8u * MP_TICKS_PER_BEAT)	// Two bars of 4/4: the pattern length
#define kMinSlice		96u					// 2 ms: the shortest stutter slice
#define kDeclick		0.94f				// How fast a jump's offset fades (about 0.3 ms)
#define kGateSmooth		0.03f				// Gate on/off ramp (about 0.7 ms)
#define kXfade			72u					// Stutter repeat crossfade, frames (1.5 ms)


//-----------------------------------------------------------------------------
// Params
//-----------------------------------------------------------------------------

enum
{
	kParamGlitch,	// Gentle .. intense
	kParamChaos,	// Rhythmic .. wild
	kParamGrid,	// Step size
	kParamPattern,	// Free, or a repeating pattern A..H
	kParamTrigger,	// Grid, Hits or Touch
	kParamMix,	// Dry/wet
	kMDest,
	kMDepth,
	kMRate,
	kMSync,
	kMShape, kParamRepeat, kParamSmash, kParamRewind, kParamCount
};

static const mp_param_desc k_params[kParamCount] =
{
	// key        label      min   max   default unit             curve
	{ "glitch",  "Glitch",  0.0f, 1.0f, 0.5f,   mp_unit_percent, mp_curve_linear },
	{ "chaos",   "Chaos",   0.0f, 1.0f, 0.4f,   mp_unit_percent, mp_curve_linear },
	{ "grid",    "Grid",    0.0f, 2.0f, 1.0f,   mp_unit_choice,  mp_curve_linear },
	{ "pattern", "Pattern", 0.0f, 8.0f, 1.0f,   mp_unit_choice,  mp_curve_linear },
	{ "trig",    "Trigger", 0.0f, 2.0f, 0.0f,   mp_unit_choice,  mp_curve_linear },
	{ "mix",     "Mix",     0.0f, 1.0f, 1.0f,   mp_unit_percent, mp_curve_linear },
	TG_MOD_PARAMS(3),
	TG_BUTTON("repeat", "Repeat"),	// Held: the last step loops (a beat repeat)
	TG_BUTTON("smash", "Smash"),		// Held: Glitch all the way up
	TG_BUTTON("rewind", "Rewind"),	// Held: the last third of a second plays backwards, round and round
};

// The mod LFO's destinations (Dest 1, 2, ...): Glitch, Chaos, Mix
static const unsigned char k_mod_to[] = { kParamGlitch, kParamChaos, kParamMix };
static const char* const k_mod_names[] = { "Off", "Glitch", "Chaos", "Mix" };

static const char* const k_grid_names[] = { "1/8", "1/16", "1/32" };
static const char* const k_pattern_names[] = { "Free", "A", "B", "C", "D", "E", "F", "G", "H" };
static const char* const k_trigger_names[] = { "Grid", "Hits", "Touch" };
static const char* const* const k_choices[kParamCount] = { 0, 0, k_grid_names, k_pattern_names, k_trigger_names, 0, TG_MOD_CHOICES(k_mod_names), 0, 0, 0 };
enum { trig_grid, trig_hits, trig_touch };

static const unsigned k_grid_ticks[] = { MP_TICKS_PER_BEAT / 2, MP_TICKS_PER_BEAT / 4, MP_TICKS_PER_BEAT / 8 };

// Stutter repeats per step. Gentle glitches only reach the first few entries.
static const unsigned k_ratchets[] = { 1, 2, 2, 4, 3, 4, 6, 8 };

// Pitch event speeds. More chaos reaches further down the table.
static const float k_speeds[] = { 0.5f, 2.0f, 0.75f, 1.5f, 0.25f, 3.0f };


//-----------------------------------------------------------------------------
// State
//-----------------------------------------------------------------------------

enum
{
	ev_none,
	ev_stutter,
	ev_reverse,
	ev_pitch,
	ev_tape,
	ev_gate,
	ev_crush,
};

typedef struct
{
	short*				ring;			// Interleaved stereo, kRingFrames frames
	const mp_host_api*	host;
	float				sample_rate;

	unsigned	wpos;			// Frames written since reset (the ring index is wpos & kRingMask)
	unsigned	valid;			// Frames of the ring holding audio we wrote, up to kRingFrames
	unsigned	primed;			// 0 until the first block

	// Grid
	float		to_next;		// Frames until the next step starts
	unsigned	step;			// Step within the two-bar pattern
	unsigned	t;				// Frames into the current step
	unsigned	step_ticks;		// Ticks per step, after shortening to fit the ring
	unsigned	rng;			// Dice for Pattern Free

	// The current step's event
	unsigned	ev;
	unsigned	src;			// Where its slice starts (a wpos value)
	unsigned	len;			// Slice length, in frames
	unsigned	reverse;		// Play the slice backwards
	unsigned	forward;		// The slice is audio arriving in this step (else the previous step)
	float		pos;			// Read position in the slice
	float		speed;			// Frames of slice per output frame
	float		speed_mul;		// Tape stop: speed shrinks by this every frame
	float		accel;			// Stutter: each repeat is this much shorter (1 = steady)

	unsigned	gate_mask;		// Gate: bit n set = slot n plays
	unsigned	gate_slots;
	float		gate_gain;		// Smoothed gate level

	float		crush_scale;	// Crush: quantizer steps per unit, 0 = off
	unsigned	crush_hold;		// Crush: frames to hold each sample
	unsigned	hold_left;
	float		held_l, held_r;

	// Declick: a jump in the signal leaves an offset that fades out quickly
	unsigned	jump;
	unsigned	was_dry;		// The last frame was the input, untouched (so no jump from it)
	float		off_l, off_r;
	float		last_l, last_r;

	float		mix;			// Smoothed mix

	// Crossfade between stutter repeats: the old repeat's read position
	unsigned	xf_left;
	float		xpos;

	unsigned	engaged;		// Last block's engaged, for Touch
	unsigned	repeat;			// 1: Repeat is held: the ring stops recording, and every step loops rep_src. 2: Rewind is, and it plays backwards
	unsigned	rep_src, rep_len;
	unsigned	heard_note;		// A note has arrived, so Hits can run (it's an insert)
	unsigned	quiet, hold;	// Sleeping through silence
	tg_mod		mod;			// The mod LFO
} kitglitch_state;


//-----------------------------------------------------------------------------
// Helpers
//-----------------------------------------------------------------------------

static unsigned hash32(unsigned x)
{
	x ^= x >> 16;
	x *= 0x7feb352du;
	x ^= x >> 15;
	x *= 0x846ca68bu;
	x ^= x >> 16;
	return x;
}

// A dice roll 0..1 (never 1), the k-th one for this step
static float roll(unsigned base, unsigned k)
{
	return (float)(hash32(base + k * 0x9E3779B9u) >> 8) * (1.0f / 16777216.0f);
}

static float clamp01(float x)
{
	return (x < 0.0f) ? 0.0f : (1.0f < x) ? 1.0f : x;
}

static short to_short(float x)
{
	x *= 32768.0f;
	if (32767.0f < x)
		x = 32767.0f;
	if (x < -32768.0f)
		x = -32768.0f;
	return (short)x;
}

//-----------------------------------------------------------------------------
// init / reset
//-----------------------------------------------------------------------------

static void kitglitch_reset(void* state)
{
	kitglitch_state* st = (kitglitch_state*)state;
	short* ring = st->ring;
	const mp_host_api* host = st->host;
	float sample_rate = st->sample_rate;
	unsigned hold = st->hold;

	memset(st, 0, sizeof(*st));		// Everything else starts at zero, as in a fresh plugin

	st->ring = ring;
	st->host = host;
	st->sample_rate = sample_rate;
	st->hold = hold;
	st->rng = 0x2545F491u;
	st->speed = 1.0f;
	st->speed_mul = 1.0f;
	st->accel = 1.0f;
	st->gate_gain = 1.0f;
	st->was_dry = 1;		// Nothing has played yet: starting is not a jump
}


static void kitglitch_init(void* state, const mp_init_info* info)
{
	kitglitch_state* st = (kitglitch_state*)state;
	st->ring = (short*)info->buffer;
	st->host = info->host;
	st->sample_rate = info->sample_rate;
	st->hold = (unsigned)(0.36f * info->sample_rate / 128.0f) + 2u;	// A slice still playing out
	kitglitch_reset(state);
}


//-----------------------------------------------------------------------------
// A new step: roll the dice and set up its event
//-----------------------------------------------------------------------------

static void start_step(kitglitch_state* st, const float* params, unsigned step_frames)
{
	float glitch = clamp01(params[kParamGlitch]);
	float chaos = clamp01(params[kParamChaos]);
	unsigned pattern = (unsigned)(params[kParamPattern] + 0.5f);

	// The dice: the same rolls for the same step of a pattern, or fresh ones
	unsigned base;
	if (pattern == 0)
	{
		st->rng ^= st->rng << 13;
		st->rng ^= st->rng >> 17;
		st->rng ^= st->rng << 5;
		base = st->rng;
	}
	else
		base = hash32(pattern * 0x51ED27u + st->step * 0x632BE5ABu);

	st->t = 0;
	st->ev = ev_none;
	st->pos = 0.0f;
	st->speed = 1.0f;
	st->speed_mul = 1.0f;
	st->accel = 1.0f;
	st->reverse = 0;
	st->forward = 1;
	st->src = st->wpos;
	st->len = step_frames;
	st->gate_mask = ~0u;
	st->gate_slots = 1;
	st->crush_scale = 0.0f;
	st->crush_hold = 1;
	st->hold_left = 0;
	st->xf_left = 0;

	// How likely this step is to glitch: none at 0, almost every step at 1
	float chance = (glitch < 0.005f) ? 0.0f : 0.1f + 0.85f * glitch;

	if (roll(base, 0) < chance)
	{
		// Which event: stutters always; the rest grow with Glitch and Chaos
		float w[6];
		w[0] = 1.0f;											// Stutter
		w[1] = 0.1f + 0.5f * chaos;								// Reverse
		w[2] = (0.05f + 0.8f * chaos) * glitch;					// Pitch
		w[3] = 0.4f * chaos * glitch * glitch;					// Tape
		w[4] = 0.35f * glitch * (1.0f - 0.5f * chaos);			// Gate
		w[5] = 0.15f + 0.5f * chaos * glitch;					// Crush

		float total = w[0] + w[1] + w[2] + w[3] + w[4] + w[5];
		float pick = roll(base, 1) * total;
		unsigned kind = 0;
		while (kind < 5  &&  w[kind] <= pick)
			pick -= w[kind++];

		// A slice from the previous step must still be in the ring when the
		// step ends, and must be audio we wrote
		unsigned back_max = kRingFrames - step_frames - 64u;
		if (st->valid < back_max)
			back_max = st->valid;

		switch (kind)
		{
			case 0:		// Stutter
			{
				unsigned reach = 1u + (unsigned)(7.0f * glitch);
				unsigned r = k_ratchets[(unsigned)(roll(base, 2) * (float)(reach + 1u)) % 8u];
				st->ev = ev_stutter;
				st->len = step_frames / r;
				if (r == 1)
				{
					// Repeat the previous step, if we have it; else split this one
					if (step_frames <= back_max)
					{
						st->forward = 0;
						st->src = st->wpos - step_frames;
					}
					else
						st->len = step_frames / 2u;
				}
				// Intense stutters can speed up, each repeat shorter than the last
				if (0.5f < glitch  &&  roll(base, 3) < 0.6f * glitch)
					st->accel = 0.8f - 0.15f * chaos;
				break;
			}

			case 1:		// Reverse the previous step (or its second half)
			{
				unsigned len = (roll(base, 2) < 0.5f) ? step_frames : step_frames / 2u;
				if (back_max < len)
					len = back_max;
				if (len < kMinSlice)
				{
					st->ev = ev_stutter;		// Nothing to reverse yet
					st->len = step_frames / 2u;
					break;
				}
				st->ev = ev_reverse;
				st->reverse = 1;
				st->forward = 0;
				st->len = len;
				st->src = st->wpos - len;
				break;
			}

			case 2:		// Pitch: a slice looped at another speed
			{
				unsigned reach = 2u + (unsigned)(4.0f * chaos);
				float speed = k_speeds[(unsigned)(roll(base, 2) * (float)(reach + 1u)) % 6u];
				unsigned r = (roll(base, 3) < glitch) ? 2u : 1u;
				unsigned len = step_frames / r;
				st->ev = ev_pitch;
				st->speed = speed;
				if (1.0f < speed)
				{
					// Faster than real time: read the previous step, which is all there
					if (back_max < len)
						len = back_max;
					if (len < kMinSlice)
					{
						st->ev = ev_stutter;
						st->speed = 1.0f;
						st->len = step_frames / 2u;
						break;
					}
					st->forward = 0;
					st->src = st->wpos - len;
				}
				st->len = len;
				break;
			}

			case 3:		// Tape stop over the step
				st->ev = ev_tape;
				st->speed_mul = expf(logf(0.03f) / (float)step_frames);
				break;

			case 4:		// Gate: chop into slots, the first always plays
			{
				st->ev = ev_gate;
				st->gate_slots = (0.5f < glitch) ? 8u : 4u;
				unsigned bits = hash32(base ^ 0xA5A5A5A5u);
				unsigned keep = 0;
				float density = 0.75f - 0.35f * glitch;
				for (unsigned n = 0; n < st->gate_slots; n++)
					if (n == 0  ||  roll(bits, n) < density)
						keep |= 1u << n;
				st->gate_mask = keep;
				break;
			}

			default:	// Crush
			{
				float amount = glitch * (0.5f + 0.5f * roll(base, 2));
				float bits = 10.0f - 7.0f * amount;			// 10 bits down to 3
				st->ev = ev_crush;
				st->crush_scale = powf(2.0f, bits - 1.0f);
				st->crush_hold = 1u + (unsigned)(amount * (4.0f + 20.0f * chaos));
				break;
			}
		}

		// Wild and intense: add grit on top of the event
		if (st->ev != ev_crush  &&  roll(base, 4) < (glitch - 0.5f) * chaos * 2.0f)
		{
			st->crush_scale = powf(2.0f, 6.0f - 2.0f * glitch);
			st->crush_hold = 1u + (unsigned)(6.0f * chaos);
		}
	}

	if (st->len < kMinSlice)
		st->len = kMinSlice;

	// From untouched audio into an event that starts on the live input (or
	// none), the signal is continuous: no jump to smooth over
	unsigned starts_live = (st->forward  &&  !st->reverse  &&  st->crush_scale == 0.0f);
	if (!(st->was_dry  &&  starts_live))
		st->jump = 1;
}


// Repeat: whatever the step rolled, it loops the captured slice (the ring
// isn't recording, so the slice stays put)
static void hold_repeat(kitglitch_state* st)
{
	st->ev = (st->repeat == 2u) ? ev_reverse : ev_stutter;
	st->src = st->rep_src;
	st->len = st->rep_len;
	st->forward = 0;
	st->reverse = (st->repeat == 2u);
	st->speed = 1.0f;
	st->speed_mul = 1.0f;
	st->accel = 1.0f;
	st->crush_scale = 0.0f;
	st->gate_mask = ~0u;
	st->gate_slots = 1;
}


//-----------------------------------------------------------------------------
// One segment: frames i .. i + n - 1, all in one step. Inlined twice: with
// slice reading (stutter, reverse, pitch, tape) and without (none, gate,
// crush), so the plain steps run a shorter loop.
//-----------------------------------------------------------------------------

static inline __attribute__((always_inline)) void run_segment(kitglitch_state* st, const mp_fx_block* blk,
	unsigned i, unsigned n, float slot_scale, float mix_step, const unsigned slicing, const unsigned record)
{
	const float s16 = 1.0f / 32768.0f;
		// The event, fixed for this segment
	const unsigned ev = st->ev, reverse = st->reverse, forward = st->forward, src = st->src;
	const float accel = st->accel, speed_mul = st->speed_mul, crush_scale = st->crush_scale;
	const float crush_inv = (0.0f < crush_scale) ? 1.0f / crush_scale : 0.0f;
	const unsigned crush_hold = st->crush_hold, gate_mask = st->gate_mask, gate_slots = st->gate_slots;
	short* const ring = st->ring;
	// And what changes as it plays
	unsigned wpos = st->wpos, valid = st->valid, t = st->t, len = st->len, jump = st->jump, hold_left = st->hold_left;
	float pos = st->pos, speed = st->speed, mix = st->mix;
	float off_l = st->off_l, off_r = st->off_r, last_l = st->last_l, last_r = st->last_r;
	float gate_gain = st->gate_gain, held_l = st->held_l, held_r = st->held_r;
	unsigned was_dry = st->was_dry;

	unsigned xf_left = st->xf_left;
	float xpos = st->xpos;

		for (unsigned end = i + n; i < end; i++)
	{
		float in_l = blk->in_l[i];
		float in_r = blk->in_r[i];

		// Record first, so a slice can start at this very frame
		if (record)
		{
			short* w = ring + 2u * (wpos & kRingMask);
			w[0] = to_short(in_l);
			w[1] = to_short(in_r);
		}

		float y_l = in_l;
		float y_r = in_r;
		unsigned dry = (crush_scale == 0.0f);
		float gate_target = 1.0f;

		if (ev == ev_gate)
		{
			unsigned slot = (unsigned)((float)t * slot_scale);
			if (gate_slots <= slot)
				slot = gate_slots - 1u;
			gate_target = (float)((gate_mask >> slot) & 1u);
		}
		else if (slicing)
		{
			if (reverse  ||  !forward  ||  pos != (float)t)
				dry = 0;		// Not simply the live input any more
			unsigned i0 = (unsigned)pos;
			if (reverse)
			{
				const short* r = ring + 2u * ((src + (len - 1u - i0)) & kRingMask);
				y_l = (float)r[0] * s16;
				y_r = (float)r[1] * s16;
			}
			else
			{
				float frac = pos - (float)i0;
				unsigned i1 = i0 + 1u;
				if (len <= i1)
					i1 = 0;
				if (forward  &&  t < i1)
					i1 = i0;			// Not recorded yet
				const short* a = ring + 2u * ((src + i0) & kRingMask);
				const short* b = ring + 2u * ((src + i1) & kRingMask);
				float a_l = (float)a[0], a_r = (float)a[1];
				y_l = (a_l + ((float)b[0] - a_l) * frac) * s16;
				y_r = (a_r + ((float)b[1] - a_r) * frac) * s16;

				// Crossfade: the last repeat plays on past its end, fading out
				if (xf_left)
				{
					unsigned x0 = (unsigned)xpos;
					if (forward  &&  t < x0)
						x0 = t;				// Not past what's recorded
					const short* c = ring + 2u * ((src + x0) & kRingMask);
					float g = (float)xf_left * (1.0f / (float)kXfade);
					y_l += ((float)c[0] * s16 - y_l) * g;
					y_r += ((float)c[1] * s16 - y_r) * g;
					xpos += speed;
					xf_left--;
				}
			}

			if (ev == ev_tape)
			{
				float g = fminf(4.0f * speed, 1.0f);		// Fade out as it stops
				y_l *= g;
				y_r *= g;
				speed *= speed_mul;
			}

			pos += speed;
			if ((float)len <= pos)
			{
				// Next repeat: forward slices crossfade from the old one
				// (which reads on past its end); reverse ones declick
				if (!reverse)
				{
					xpos = pos;
					xf_left = kXfade;
				}
				pos -= (float)len;
				if (accel < 1.0f)
				{
					len = (unsigned)((float)len * accel);
					if (len < kMinSlice)
						len = kMinSlice;
					pos = 0.0f;
				}
				if ((float)len <= pos)
					pos = 0.0f;
				if (reverse)
					jump = 1;
			}
		}

		// The gate level always moves smoothly, so a gate fades back in after its step
		gate_gain += (gate_target - gate_gain) * kGateSmooth;
		if (0.9999f < gate_gain)
			gate_gain = 1.0f;
		y_l *= gate_gain;
		y_r *= gate_gain;

		// Crush: hold each sample for a while, on fewer levels
		if (0.0f < crush_scale)
		{
			if (hold_left == 0)
			{
				held_l = tg_floor(y_l * crush_scale + 0.5f) * crush_inv;
				held_r = tg_floor(y_r * crush_scale + 0.5f) * crush_inv;
				hold_left = crush_hold;
			}
			hold_left--;
			y_l = held_l;
			y_r = held_r;
		}

		// Declick: start from where the last frame ended, then let it go
		if (jump)
		{
			off_l = last_l - y_l;
			off_r = last_r - y_r;
			jump = 0;
		}
		if (off_l != 0.0f  ||  off_r != 0.0f)
		{
			y_l += off_l;
			y_r += off_r;
			off_l *= kDeclick;
			off_r *= kDeclick;
			if (fabsf(off_l) < 1e-6f)
				off_l = 0.0f;
			if (fabsf(off_r) < 1e-6f)
				off_r = 0.0f;
		}
		last_l = y_l;
		last_r = y_r;
		was_dry = dry  &&  gate_gain == 1.0f  &&  off_l == 0.0f  &&  off_r == 0.0f;

		blk->out_l[i] = in_l + (y_l - in_l) * mix;
		blk->out_r[i] = in_r + (y_r - in_r) * mix;

		mix += mix_step;
		t++;
		wpos++;
		valid += (valid < kRingFrames);
	}


	st->wpos = wpos; st->valid = valid; st->t = t; st->len = len; st->jump = jump; st->hold_left = hold_left;
	st->pos = pos; st->speed = speed; st->mix = mix;
	st->off_l = off_l; st->off_r = off_r; st->last_l = last_l; st->last_r = last_r;
	st->gate_gain = gate_gain; st->held_l = held_l; st->held_r = held_r;
	st->was_dry = was_dry;
	st->xf_left = xf_left;
	st->xpos = xpos;
}


//-----------------------------------------------------------------------------
// process
//-----------------------------------------------------------------------------

static void kitglitch_process(void* state, const mp_fx_block* blk)
{
	kitglitch_state* st = (kitglitch_state*)state;
	float mod_copy[kParamCount];
	const float* params = tg_mod_run(&st->mod, blk, st->sample_rate, k_params, kParamCount, kMDest, k_mod_to, sizeof(k_mod_to), mod_copy);
	float smash_copy[kParamCount];
	if (tg_on(params[kParamSmash]))
		params = tg_override(params, smash_copy, kParamCount, kParamGlitch, 1.0f);
	const mp_transport* tr = blk->transport;

	// Step size in frames, from the tempo and Grid. A step must fit in the
	// ring, so at slow tempos it halves until it does (1/8 needs 90 BPM or
	// more, 1/16 needs 45).
	float tempo = (0.0f < tr->tempo_bpm) ? tr->tempo_bpm : 120.0f;
	float frames_per_tick = st->sample_rate * 60.0f / (tempo * (float)MP_TICKS_PER_BEAT);
	unsigned grid = (unsigned)(params[kParamGrid] + 0.5f);
	if (2u < grid)
		grid = 2u;
	unsigned ticks = k_grid_ticks[grid];
	while (30u < ticks  &&  (float)(kRingFrames - 512u) < (float)ticks * frames_per_tick)
		ticks /= 2u;
	float step_frames = (float)ticks * frames_per_tick;
	unsigned steps = kPatternTicks / ticks;

	// Trigger: Grid follows the song; Hits and Touch run their own clock
	// from a note or a press (Hits follows the grid until a note arrives,
	// so as a Live FX, which gets none, it stays Grid)
	unsigned trig = (unsigned)(params[kParamTrigger] + 0.5f);
	if (trig_touch < trig)
		trig = trig_touch;
	if (tg_note_on(blk))
		st->heard_note = 1;
	unsigned own_clock = (trig == trig_touch)  ||  (trig == trig_hits  &&  st->heard_note);
	if (trig == trig_touch  &&  blk->engaged  &&  !st->engaged)
	{
		st->step = steps - 1u;		// Pressed: the pattern starts now, at step 0
		st->to_next = 0.0f;
	}
	st->engaged = blk->engaged;

	// Follow the song: when it's playing, keep the steps on its grid
	if (tr->playing  &&  !own_clock)
	{
		unsigned in_pattern = mp_ticks_mod(tr->song_ticks, kPatternTicks);
		unsigned ours = st->step * ticks + (unsigned)((float)st->t / frames_per_tick);
		unsigned diff = (in_pattern > ours) ? in_pattern - ours : ours - in_pattern;
		if (kPatternTicks - diff < diff)
			diff = kPatternTicks - diff;

		if (!st->primed  ||  ticks != st->step_ticks  ||  3u < diff)
		{
			unsigned into = in_pattern % ticks;
			st->step = in_pattern / ticks;
			st->t = (unsigned)((float)into * frames_per_tick);
			st->to_next = (float)(ticks - into) * frames_per_tick;
			st->ev = ev_none;
			st->crush_scale = 0.0f;
			st->gate_mask = ~0u;
			if (!st->was_dry)
				st->jump = 1;
			if (into == 0)
			{
				// Right on a step: start it now
				st->step = (st->step + steps - 1u) % steps;
				st->to_next = 0.0f;
			}
		}
	}
	else if (!st->primed  ||  ticks != st->step_ticks)
	{
		st->step = steps - 1u;		// The first step is step 0
		st->to_next = 0.0f;
	}
	st->step_ticks = ticks;

	// Repeat: a press captures the last step's worth of audio and loops it
	// from now; letting go goes back to the dice, and forgets what was
	// recorded before (the ring has a gap where it stopped)
	// Rewind is the same hold, but of as much as the ring has (a third of
	// a second), played backwards and on across the steps.
	unsigned rep_btn = tg_on(params[kParamRewind]) ? 2u : tg_on(params[kParamRepeat]) ? 1u : 0u;
	if (rep_btn  &&  st->repeat != rep_btn)
	{
		unsigned len = (rep_btn == 2u) ? kRingFrames - 512u : (unsigned)step_frames;
		if (st->valid < len)
			len = st->valid;
		if (kMinSlice <= len)
		{
			st->repeat = rep_btn;
			st->rep_src = st->wpos - len;
			st->rep_len = len;
			hold_repeat(st);
			st->pos = 0.0f;
			st->xf_left = 0;
			st->jump = 1;
		}
	}
	else if (!rep_btn  &&  st->repeat)
	{
		st->repeat = 0;
		st->valid = 0;
		st->ev = ev_none;
		st->jump = 1;
	}

	// Mix, ramped across the block
	float mix_target = clamp01(params[kParamMix]);
	if (!st->primed)
		st->mix = mix_target;
	float mix_step = (mix_target - st->mix) / (float)blk->frames;
	st->primed = 1;

	// Asleep: nothing coming in, and nothing of ours still playing, for
	// longer than a slice can last. The grid keeps time; the ring rests.
	if (tg_idle(&st->quiet, st->hold, (st->was_dry  &&  !st->repeat) ? 0.0f : 1.0f, blk))
	{
		memcpy(blk->out_l, blk->in_l, blk->frames * sizeof(float));
		memcpy(blk->out_r, blk->in_r, blk->frames * sizeof(float));
		st->to_next -= (float)blk->frames;
		while (st->to_next <= 0.0f)
		{
			st->step = (st->step + 1u) % steps;
			st->to_next += step_frames;
		}
		st->ev = ev_none;
		st->crush_scale = 0.0f;
		st->gate_mask = ~0u;
		st->valid = 0;
		st->mix = mix_target;
		return;
	}

	// Work in segments between step boundaries (and, with Hits, notes).
	// Inside one, the event can't change, so its state lives in locals
	// (registers) and goes back to the struct only when the segment ends.
	float slot_scale = 0.0f;
	unsigned i = 0;
	unsigned note = 0;
	while (i < blk->frames)
	{
		// Hits: a note-on here starts a step now
		unsigned next_hit = blk->frames;
		if (trig == trig_hits)
		{
			while (note < blk->note_count  &&  (blk->notes[note].type != MP_NOTE_ON  ||  blk->notes[note].offset < i))
				note++;
			if (note < blk->note_count)
			{
				next_hit = blk->notes[note].offset;
				if (next_hit == i)
				{
					st->to_next = 0.0f;
					note++;
					next_hit = blk->frames;
					while (note < blk->note_count  &&  (blk->notes[note].type != MP_NOTE_ON  ||  blk->notes[note].offset <= i))
						note++;
					if (note < blk->note_count)
						next_hit = blk->notes[note].offset;
				}
			}
		}
		if (st->to_next <= 0.0f)
		{
			st->step = (st->step + 1u) % steps;
			st->to_next += step_frames;
			float pos = st->pos;
			start_step(st, params, (unsigned)step_frames);
			if (st->repeat == 2u)
				st->pos = pos;			// Rewind carries on from where it was
		}
		if (st->repeat)
			hold_repeat(st);
		unsigned n = (unsigned)st->to_next;
		if ((float)n < st->to_next)
			n++;
		if (blk->frames - i < n)
			n = blk->frames - i;
		if (next_hit - i < n)
			n = next_hit - i;
		slot_scale = (float)st->gate_slots / step_frames;

		if (st->ev == ev_none  ||  st->ev == ev_crush  ||  st->ev == ev_gate)
			run_segment(st, blk, i, n, slot_scale, mix_step, 0u, 1u);
		else
			run_segment(st, blk, i, n, slot_scale, mix_step, 1u, !st->repeat);
		i += n;
		st->to_next -= (float)n;
	}
	st->mix = mix_target;
}


//-----------------------------------------------------------------------------
// The descriptor
//-----------------------------------------------------------------------------

const mp_fx_desc mp_kitglitch_desc =
{
	MP_ABI_VERSION,
	"com.thoughtgrain.kitglitch",
	"Kit Glitch",
	MP_VERSION(1, 3, 0),
	kParamCount,
	k_params,
	kParamGlitch,			// X-Y pad X: gentle .. intense
	kParamChaos,			// X-Y pad Y: rhythmic .. wild
	sizeof(kitglitch_state),
	kRingFrames * 2u * sizeof(short),	// 64 KB: fits a track insert
	kitglitch_init,
	kitglitch_reset,
	kitglitch_process,
	0,						// No tail
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices,
	"Thoughtgrain",
	MP_CATEGORY_MULTI,
};

MP_FX_ENTRY(mp_kitglitch_desc);
