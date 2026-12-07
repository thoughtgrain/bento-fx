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
//  Memory: a 64 KB ring of 16-bit stereo audio (16,384 frames, 341 ms at
//  48 kHz), so it works as a Live FX and as a track insert.
//

#include "1010music_plugin.h"
#include <string.h>

#define kRingFrames		16384u				// Power of two, so the ring index is a mask
#define kRingMask		(kRingFrames - 1u)
#define kPatternTicks	(8u * MP_TICKS_PER_BEAT)	// Two bars of 4/4: the pattern length
#define kMinSlice		96u					// 2 ms: the shortest stutter slice
#define kDeclick		0.94f				// How fast a jump's offset fades (about 0.3 ms)
#define kGateSmooth		0.03f				// Gate on/off ramp (about 0.7 ms)


//-----------------------------------------------------------------------------
// Params
//-----------------------------------------------------------------------------

enum
{
	kParamGlitch,	// Gentle .. intense
	kParamChaos,	// Rhythmic .. wild
	kParamGrid,		// Step size
	kParamPattern,	// Free, or a repeating pattern A..H
	kParamMix,		// Dry/wet
	kParamCount
};

static const mp_param_desc k_params[kParamCount] =
{
	// key        label      min   max   default unit             curve
	{ "glitch",  "Glitch",  0.0f, 1.0f, 0.5f,   mp_unit_percent, mp_curve_linear },
	{ "chaos",   "Chaos",   0.0f, 1.0f, 0.4f,   mp_unit_percent, mp_curve_linear },
	{ "grid",    "Grid",    0.0f, 2.0f, 1.0f,   mp_unit_choice,  mp_curve_linear },
	{ "pattern", "Pattern", 0.0f, 8.0f, 1.0f,   mp_unit_choice,  mp_curve_linear },
	{ "mix",     "Mix",     0.0f, 1.0f, 1.0f,   mp_unit_percent, mp_curve_linear },
};

static const char* const k_grid_names[] = { "1/8", "1/16", "1/32" };
static const char* const k_pattern_names[] = { "Free", "A", "B", "C", "D", "E", "F", "G", "H" };
static const char* const* const k_choices[kParamCount] = { 0, 0, k_grid_names, k_pattern_names, 0 };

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

// floor(x) without a library call: truncate, then step down for negatives that weren't whole
static inline float tg_floor(float x)
{
	float t = (float)(int)x;
	return (x < t) ? t - 1.0f : t;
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

	memset(st, 0, sizeof(*st));		// Everything else starts at zero, as in a fresh plugin

	st->ring = ring;
	st->host = host;
	st->sample_rate = sample_rate;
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


//-----------------------------------------------------------------------------
// process
//-----------------------------------------------------------------------------

static void kitglitch_process(void* state, const mp_fx_block* blk)
{
	kitglitch_state* st = (kitglitch_state*)state;
	const float* params = blk->params;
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

	// Follow the song: when it's playing, keep the steps on its grid
	if (tr->playing)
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

	// Mix, ramped across the block
	float mix_target = clamp01(params[kParamMix]);
	if (!st->primed)
		st->mix = mix_target;
	float mix_step = (mix_target - st->mix) / (float)blk->frames;
	st->primed = 1;

	// Work in segments between step boundaries. Inside one, the event can't
	// change, so its state lives in locals (registers) and goes back to the
	// struct only when the segment ends.
	const float s16 = 1.0f / 32768.0f;
	float slot_scale = 0.0f;
	unsigned i = 0;
	while (i < blk->frames)
	{
		if (st->to_next <= 0.0f)
		{
			st->step = (st->step + 1u) % steps;
			st->to_next += step_frames;
			start_step(st, params, (unsigned)step_frames);
		}
		unsigned n = (unsigned)st->to_next;
		if ((float)n < st->to_next)
			n++;
		if (blk->frames - i < n)
			n = blk->frames - i;
		slot_scale = (float)st->gate_slots / step_frames;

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

		for (unsigned end = i + n; i < end; i++)
		{
			float in_l = blk->in_l[i];
			float in_r = blk->in_r[i];

			// Record first, so a slice can start at this very frame
			short* w = ring + 2u * (wpos & kRingMask);
			w[0] = to_short(in_l);
			w[1] = to_short(in_r);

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
			else if (ev != ev_none  &&  ev != ev_crush)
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
					// Next repeat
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

		st->to_next -= (float)n;
		st->wpos = wpos; st->valid = valid; st->t = t; st->len = len; st->jump = jump; st->hold_left = hold_left;
		st->pos = pos; st->speed = speed; st->mix = mix;
		st->off_l = off_l; st->off_r = off_r; st->last_l = last_l; st->last_r = last_r;
		st->gate_gain = gate_gain; st->held_l = held_l; st->held_r = held_r;
		st->was_dry = was_dry;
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
	MP_VERSION(1, 1, 0),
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
