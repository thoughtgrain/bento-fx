//
//  keywarp.c
//  Key Warp: every key gets its own tuning and its own habits. It listens to
//  the notes on the track and bends the sound of each one a little sharp or
//  flat, from a tuning table, and some keys glitch when you play them:
//  stutters, reversed attacks, octave jumps, dives and chops.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  How it works
//  ------------
//  Detune: the sound goes through a small pitch shifter (two read heads on a
//  delay line, one fading in as the other fades out, 30 ms apart). Each
//  note-on looks its key up in the Tuning table and sets how far the shifter
//  bends, in cents; Glide slides there. The whole sound takes the newest
//  key's tuning, so a chord bends together.
//
//    Rand A, B, C   each key has a random offset of its own, up to a
//                   semitone either way at Detune 100%. The same key is
//                   always off by the same amount, so the keyboard has sweet
//                   and sour spots you can learn. Reroll deals a new set.
//    Just           5-limit just intonation on the project's root: pure
//                   thirds and fifths in the home key, wolves elsewhere
//    Pythag         Pythagorean: pure fifths, wide thirds
//    Meantone       quarter-comma meantone
//    Quarter        the five keys between the scale's whole steps drop a
//                   quarter tone
//    Stretch        flat below middle C and sharp above, like a stretched
//                   piano, a semitone at two octaves out
//
//  For the four fixed tunings, Detune 100% is the tuning as written, and
//  less is partway there from equal temperament.
//
//  Drift adds a slow wander on top (up to 15 cents), and Spread bends the
//  left side flat and the right sharp (up to 12 cents each), for width.
//
//  Glitch: on a note-on, the key may glitch for one step (Rate):
//
//    Stutter   the note's attack repeats 2 to 8 times
//    Gate      the step is chopped into on/off pieces
//    Reverse   the first half of the step plays back reversed
//    Octave    the step plays an octave up or down
//    Dive      the pitch starts an octave off and slides home
//
//  Glitch sets how many keys do it, and Chaos moves the mix from rhythmic
//  (stutter, gate) to wild (reverse, octave, dive). In Mode: Keys, a key
//  that glitches always glitches the same way, so it's part of the
//  instrument: you learn which keys bite. In Free, every note rolls fresh
//  dice. Smash, held, makes every note glitch.
//
//  With no notes (a Live FX, or a track that never sends any), each hit in
//  the audio counts as a new key, so it still works on a pad.
//
//  Memory: a 64 KB ring of 16-bit stereo (341 ms). The shifter and the
//  glitches both read it. With nothing coming in, it sleeps; waking, it
//  clears the 30 ms of the ring the shifter can reach back into.
//

#include "../tg_dsp.h"

#define kRing		16384u					// Frames; a power of two
#define kMask		(kRing - 1u)
#define kWin		1440					// The shifter's window, frames (30 ms)
#define kWinQ		(kWin << 16)			// ... in 16.16 fixed point, as the read heads' delays are kept
#define kHalfQ		(kWinQ / 2)
#define kMinQ		(3 << 16)				// The nearest a read head gets to the write head (3 frames)
#define kDiveFrames	32u						// A dive's pitch steps this often
#define kDeclick	0.94f					// How fast a jump's offset fades (about 0.3 ms)
#define kGateFrames	72.0f					// The gate's fade, frames (1.5 ms)
#define kMaxFrames	128u					// Longer blocks run in parts

enum
{
	kDetune, kGlitch, kChaos, kTuning, kMode, kRate, kGlide, kDrift, kSpread, kMix,
	kSmash, kReroll, kParamCount
};

static const mp_param_desc k_params[kParamCount] =
{
	{ "detune", "Detune", 0.0f, 1.0f,   0.35f, mp_unit_percent, mp_curve_linear },
	{ "glitch", "Glitch", 0.0f, 1.0f,   0.25f, mp_unit_percent, mp_curve_linear },
	{ "chaos",  "Chaos",  0.0f, 1.0f,   0.4f,  mp_unit_percent, mp_curve_linear },
	{ "tuning", "Tuning", 0.0f, 7.0f,   0.0f,  mp_unit_choice,  mp_curve_linear },
	{ "mode",   "Mode",   0.0f, 1.0f,   0.0f,  mp_unit_choice,  mp_curve_linear },
	{ "rate",   "Rate",   0.0f, 2.0f,   1.0f,  mp_unit_choice,  mp_curve_linear },
	{ "glide",  "Glide",  0.0f, 500.0f, 20.0f, mp_unit_ms,      mp_curve_linear },
	{ "drift",  "Drift",  0.0f, 1.0f,   0.2f,  mp_unit_percent, mp_curve_linear },
	{ "spread", "Spread", 0.0f, 1.0f,   0.3f,  mp_unit_percent, mp_curve_linear },
	{ "mix",    "Mix",    0.0f, 1.0f,   1.0f,  mp_unit_percent, mp_curve_linear },
	TG_BUTTON("smash", "Smash"),			// Held: every note glitches
	TG_BUTTON("reroll", "Reroll"),			// Press: a new random set of tunings and habits
};

static const char* const k_tuning_names[] = { "Rand A", "Rand B", "Rand C", "Just", "Pythag", "Meantone", "Quarter", "Stretch" };
static const char* const k_mode_names[] = { "Keys", "Free" };
static const char* const k_rate_names[] = { "1/8", "1/16", "1/32" };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, k_tuning_names, k_mode_names, k_rate_names, 0, 0, 0, 0, 0, 0 };

enum { tune_rand_a, tune_rand_b, tune_rand_c, tune_just, tune_pythag, tune_meantone, tune_quarter, tune_stretch };

// The fixed tunings: cents away from equal temperament for each step above
// the project's root
static const float k_tunings[4][12] =
{
	{ 0.0f, 11.7f, 3.9f, 15.6f, -13.7f, -2.0f, -9.8f, 2.0f, 13.7f, -15.6f, 17.6f, -11.7f },			// Just (5-limit)
	{ 0.0f, -9.8f, 3.9f, -5.9f, 7.8f, -2.0f, 11.7f, 2.0f, -7.8f, 5.9f, -3.9f, 9.8f },				// Pythagorean
	{ 0.0f, -24.0f, -6.8f, 10.3f, -13.7f, 3.4f, -20.5f, -3.4f, -27.4f, -10.3f, 6.8f, -17.1f },		// Quarter-comma meantone
	{ 0.0f, -50.0f, 0.0f, -50.0f, 0.0f, 0.0f, -50.0f, 0.0f, -50.0f, 0.0f, -50.0f, 0.0f },			// Quarter tones on the in-between keys
};

static const unsigned k_rate_ticks[] = { MP_TICKS_PER_BEAT / 2, MP_TICKS_PER_BEAT / 4, MP_TICKS_PER_BEAT / 8 };
static const unsigned char k_ratchets[] = { 2, 2, 3, 4, 4, 6, 8 };

enum { ev_none, ev_stutter, ev_gate, ev_reverse, ev_octave, ev_dive };


//-----------------------------------------------------------------------------
// State
//-----------------------------------------------------------------------------

typedef struct
{
	short*		ring;				// Interleaved stereo, kRing frames
	float		sample_rate;

	unsigned	wpos;				// Frames written (the ring index is wpos & kMask)
	unsigned	awake;				// 0 until the first block after a reset or a sleep
	unsigned	primed;

	// The newest key and its tuning
	int			note;				// -1 before the first
	float		cents_to;			// Where the tuning is headed
	float		cents;				// Where it is (Glide)
	unsigned	reroll;				// How many times Reroll was pressed
	unsigned	reroll_was;
	unsigned	heard_note;			// A note has arrived: stop listening for hits
	unsigned	rng;				// Dice for Mode: Free
	unsigned	hits;				// Hits heard, when there are no notes

	// The shifter
	int			delay[2];			// Each side's first read head: its delay, 0 .. kWinQ (16.16 frames)
	float		shift;				// How much of the output is the shifter's (0 when nothing bends)
	float		drift[2];			// The drift LFOs' phases

	// The hit detector (no notes)
	float		fast, slow;
	unsigned	cool;				// Blocks until the next hit may count

	// The glitch in progress
	unsigned	ev;
	unsigned	t;					// Frames since the note
	unsigned	step;				// The event's length, frames
	unsigned	src;				// Where the note started in the ring (a wpos value)
	unsigned	slice;				// Stutter: the slice length. Reverse: half the step
	unsigned	gate_mask, gate_slots;
	float		ev_ratio;			// Octave and dive: the pitch ratio on top of the tuning
	float		ev_oct;				// Dive: the same in octaves, sliding home
	float		ev_slide;			// Dive: octaves it moves a frame (0: not sliding)

	float		gate_gain;
	unsigned	jump;				// Smooth over a jump at the next frame
	float		off_l, off_r, last_l, last_r;
	float		mix;

	unsigned	quiet, hold;
} keywarp_state;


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

// A dice roll 0..1 (never 1), the k-th one from a base
static float roll(unsigned base, unsigned k)
{
	return (float)(hash32(base + k * 0x9E3779B9u) >> 8) * (1.0f / 16777216.0f);
}

static void keywarp_reset(void* state)
{
	keywarp_state* st = (keywarp_state*)state;
	short* ring = st->ring;
	float sample_rate = st->sample_rate;
	unsigned hold = st->hold;

	memset(st, 0, sizeof(*st));
	st->ring = ring;
	st->sample_rate = sample_rate;
	st->hold = hold;
	st->note = -1;
	st->rng = 0x2545F491u;
	st->delay[0] = kHalfQ;			// The near read heads carry the sound at first (the ring is empty)
	st->delay[1] = kHalfQ - (72 << 16);	// ... and the two sides' windows turn over at different times
	st->drift[1] = 0.4f;
	st->ev_ratio = 1.0f;
	st->gate_gain = 1.0f;
	st->gate_mask = ~0u;
	st->gate_slots = 1;
}

static void keywarp_init(void* state, const mp_init_info* info)
{
	TG_HELLO(info, "Key Warp 1.2.0");
	keywarp_state* st = (keywarp_state*)state;
	st->ring = (short*)info->buffer;
	st->sample_rate = info->sample_rate;
	st->hold = tg_hold_blocks(0.4f, info->sample_rate);		// A glitch still playing out
	keywarp_reset(state);
}

// A key's tuning: cents away from equal temperament, before Detune scales it
static float key_cents(const keywarp_state* st, unsigned tuning, int note, const mp_transport* tr)
{
	if (tuning <= tune_rand_c)
		return 200.0f * roll(hash32((tuning + 1u) * 0x51ED27u + st->reroll * 0x2C1B3C6Du) + (unsigned)note * 0x632BE5ABu, 0) - 100.0f;
	if (tuning == tune_stretch)
		return tg_clamp((float)(note - 60) * (100.0f / 24.0f), -100.0f, 100.0f);
	int degree = (note - (int)(tr->key_root % 12u)) % 12;
	if (degree < 0)
		degree += 12;
	return k_tunings[tuning - tune_just][degree];
}

// A note-on at this frame: retune, and maybe start a glitch
static void new_note(keywarp_state* st, const float* p, int note, const mp_transport* tr, unsigned step)
{
	unsigned tuning = tg_choice(p[kTuning]);
	if (tune_stretch < tuning)
		tuning = tune_stretch;
	st->note = note;
	st->cents_to = key_cents(st, tuning, note, tr);

	// Whatever was playing ends here
	if (st->ev == ev_stutter  ||  st->ev == ev_reverse)
		st->jump = 1;
	st->ev = ev_none;
	st->ev_ratio = 1.0f;
	st->ev_slide = 0.0f;
	st->gate_mask = ~0u;
	st->gate_slots = 1;
	st->t = 0;
	st->step = step;
	st->src = st->wpos;

	// The dice: the key's own (the same every time), or fresh ones
	float glitch = tg_clamp(p[kGlitch], 0.0f, 1.0f);
	float chaos = tg_clamp(p[kChaos], 0.0f, 1.0f);
	unsigned base;
	if (tg_choice(p[kMode]) == 0u)
		base = hash32(0xA511E9B3u + st->reroll * 0x2C1B3C6Du + (unsigned)note * 0x9E3779B9u);
	else
	{
		st->rng ^= st->rng << 13;
		st->rng ^= st->rng >> 17;
		st->rng ^= st->rng << 5;
		base = st->rng;
	}
	float chance = tg_on(p[kSmash]) ? 1.0f : (glitch < 0.005f) ? 0.0f : 0.05f + 0.9f * glitch;
	if (chance <= roll(base, 0))
		return;

	// Which glitch: rhythmic ones at low Chaos, the wild ones as it rises
	float w[5];
	w[0] = 1.0f;								// Stutter
	w[1] = 0.5f * (1.0f - 0.6f * chaos);		// Gate
	w[2] = 0.1f + 0.7f * chaos;					// Reverse
	w[3] = 0.05f + 0.9f * chaos;				// Octave
	w[4] = 0.05f + 0.7f * chaos;				// Dive
	float pick = roll(base, 1) * (w[0] + w[1] + w[2] + w[3] + w[4]);
	unsigned kind = 0;
	while (kind < 4u  &&  w[kind] <= pick)
		pick -= w[kind++];

	switch (kind)
	{
		case 0:
		{
			// More Glitch reaches the faster ratchets
			unsigned reach = 2u + (unsigned)(4.99f * glitch);
			unsigned r = k_ratchets[(unsigned)(roll(base, 2) * (float)reach) % 7u];
			st->ev = ev_stutter;
			st->slice = step / r;
			if (st->slice < 96u)
				st->slice = 96u;
			break;
		}
		case 1:
		{
			st->ev = ev_gate;
			st->gate_slots = (roll(base, 2) < 0.5f) ? 4u : 8u;
			unsigned keep = 1u;					// The first piece always plays
			for (unsigned n = 1; n < st->gate_slots; n++)
				if (roll(base, 3u + n) < 0.55f)
					keep |= 1u << n;
			st->gate_mask = keep;
			break;
		}
		case 2:
			st->ev = ev_reverse;
			st->slice = step / 2u;
			break;
		case 3:
			st->ev = ev_octave;
			st->ev_ratio = (roll(base, 2) < 0.5f) ? 2.0f : 0.5f;
			break;
		default:
			// Start an octave off and slide home by the end of the step
			st->ev = ev_dive;
			st->ev_oct = (roll(base, 2) < 0.6f) ? 1.0f : -1.0f;
			st->ev_ratio = tg_pow2(st->ev_oct);
			st->ev_slide = -st->ev_oct / (float)step;
			break;
	}
}


//-----------------------------------------------------------------------------
// The shifter. Each side has two read heads a half window apart. A head's
// delay moves a little every frame (shrinking bends up, growing bends down),
// and when it runs off either end of the window it jumps to the other end;
// each head fades to nothing where it jumps and the other carries the sound.
// Delays are 16.16 fixed point, so a frame's work is adds and shifts: the
// index is the top half, the fraction (the same for both heads, since they
// sit a whole number of frames apart) the bottom.
//-----------------------------------------------------------------------------

// Whether a head's delay is in the window's near half (it's the far half's
// turn to fade out), given which way it's moving
static inline unsigned near_half(int delay, int move)
{
	return (move < 0) ? (delay <= kHalfQ) : (delay < kHalfQ);
}

// Frames until a side's window turns: its delay reaching the middle (the
// fade changes direction) or an end (the head jumps)
static inline unsigned to_turn(int delay, int move)
{
	if (move == 0)
		return ~0u;
	unsigned lower = near_half(delay, move);
	if (0 < move)
		return (unsigned)(((lower ? kHalfQ : kWinQ) - delay + move - 1) / move);
	return (unsigned)((delay - (lower ? 0 : kHalfQ) - move - 1) / -move);
}

// A side's delay after n frames, jumped back into the window if it ran off
static inline int moved(int delay, int move, unsigned n)
{
	delay += move * (int)n;
	while (kWinQ <= delay)
		delay -= kWinQ;
	while (delay < 0  ||  (delay == 0  &&  move < 0))
		delay += kWinQ;
	return delay;
}


//-----------------------------------------------------------------------------
// One stretch of frames, i .. i + n - 1, with nothing changing in it: the
// event's stage is fixed (live or replaying, the gate open or shut) and so
// is each window's half. Inlined twice: with the shifter off, and on.
//-----------------------------------------------------------------------------

static inline __attribute__((always_inline)) void run_stretch(keywarp_state* st, const mp_fx_block* blk, unsigned i, unsigned n,
	const int* move, float shift_step, float mix_step, unsigned replay, float gate_step,
	const unsigned shifting)
{
	const float s16 = 1.0f / 32768.0f;
	short* const ring = st->ring;
	unsigned wpos = st->wpos, t = st->t, jump = st->jump;
	const unsigned src = st->src, slice = st->slice;
	float shift = st->shift, mix = st->mix, gate_gain = st->gate_gain;
	float off_l = st->off_l, off_r = st->off_r, last_l = st->last_l, last_r = st->last_r;

	// Each side's first head and the second head's distance from it
	int d_l = st->delay[0] + kMinQ, d_r = st->delay[1] + kMinQ;
	const int m_l = move[0], m_r = move[1];
	const unsigned near_l = near_half(st->delay[0], m_l), near_r = near_half(st->delay[1], m_r);
	const unsigned far_l = near_l ? (unsigned)(kWin / 2) : (unsigned)-(kWin / 2);
	const unsigned far_r = near_r ? (unsigned)(kWin / 2) : (unsigned)-(kWin / 2);

	// The two heads' levels (2.30 fixed point), at this stretch's start and
	// how far they move a frame. With g the first head's place in its fade
	// (0 where it jumps, 1 where the other does), they're g (2 - g) and the
	// same with 1 - g: close to an equal-power fade. The two heads read the
	// sound at different phases, so on anything with harmonics a straight
	// fade dips 3 dB in the middle and wobbles; this holds a synth's level
	// within about 1.5 dB (a pure sine can swell 2 dB instead). The curve is
	// taken as a straight line across the stretch.
	int a_l = 0, b_l = 0, as_l = 0, bs_l = 0, a_r = 0, b_r = 0, as_r = 0, bs_r = 0;
	if (shifting  &&  !replay)
	{
		const float to_g = 1.0f / (float)kHalfQ, q30 = 1073741824.0f, per = q30 / (float)n;
#define FADE(g)	((g) * (2.0f - (g)))
		float g0 = (float)(near_l ? st->delay[0] : kWinQ - st->delay[0]) * to_g;
		float g1 = tg_clamp(g0 + (float)(near_l ? m_l : -m_l) * (float)n * to_g, 0.0f, 1.0f);
		a_l = (int)(FADE(g0) * q30);
		b_l = (int)(FADE(1.0f - g0) * q30);
		as_l = (int)((FADE(g1) - FADE(g0)) * per);
		bs_l = (int)((FADE(1.0f - g1) - FADE(1.0f - g0)) * per);
		g0 = (float)(near_r ? st->delay[1] : kWinQ - st->delay[1]) * to_g;
		g1 = tg_clamp(g0 + (float)(near_r ? m_r : -m_r) * (float)n * to_g, 0.0f, 1.0f);
		a_r = (int)(FADE(g0) * q30);
		b_r = (int)(FADE(1.0f - g0) * q30);
		as_r = (int)((FADE(g1) - FADE(g0)) * per);
		bs_r = (int)((FADE(1.0f - g1) - FADE(1.0f - g0)) * per);
#undef FADE
	}

	// (With no jump to smooth and none still fading, the declick has nothing to do)
	const unsigned clicking = (jump  ||  off_l != 0.0f  ||  off_r != 0.0f);

	// (Open and staying open, the gate has nothing to do)
	const unsigned gating = (gate_gain != 1.0f  ||  gate_step != 0.0f);

	// Replaying: where in the ring this stretch starts, and which way it goes.
	// Stutter: the note's first slice again. Reverse: the first half, backwards.
	unsigned at = 0, at_step = 1u;
	if (replay == 1u)
		at = src + t % slice;
	else if (replay)
	{
		at = src + (slice - 1u - (t - slice));
		at_step = ~0u;			// (Minus one)
	}

	for (unsigned end = i + n; i < end; i++)
	{
		float in_l = blk->in_l[i], in_r = blk->in_r[i];

		// Record first, so a read can sit right behind the write head
		short* w = ring + 2u * (wpos & kMask);
		w[0] = tg_to_short(in_l);
		w[1] = tg_to_short(in_r);

		float y_l = in_l, y_r = in_r;
		if (replay)
		{
			const short* r = ring + 2u * (at & kMask);
			y_l = (float)r[0] * s16;
			y_r = (float)r[1] * s16;
			at += at_step;
		}
		else if (shifting)
		{
			// Left: both heads, each between its two frames, then the fade
			unsigned a = wpos - ((unsigned)d_l >> 16);
			int f = (int)(((unsigned)d_l & 0xFFFFu) >> 1);
			int p0 = ring[2u * (a & kMask)], q0 = ring[2u * ((a - 1u) & kMask)];
			int p1 = ring[2u * ((a - far_l) & kMask)], q1 = ring[2u * ((a - far_l - 1u) & kMask)];
			int x0 = p0 + (((q0 - p0) * f) >> 15), x1 = p1 + (((q1 - p1) * f) >> 15);
			float wet_l = (float)((x0 * (a_l >> 16) + x1 * (b_l >> 16)) >> 14) * s16;
			d_l += m_l;
			a_l += as_l;
			b_l += bs_l;

			// Right
			a = wpos - ((unsigned)d_r >> 16);
			f = (int)(((unsigned)d_r & 0xFFFFu) >> 1);
			p0 = ring[2u * (a & kMask) + 1u];
			q0 = ring[2u * ((a - 1u) & kMask) + 1u];
			p1 = ring[2u * ((a - far_r) & kMask) + 1u];
			q1 = ring[2u * ((a - far_r - 1u) & kMask) + 1u];
			x0 = p0 + (((q0 - p0) * f) >> 15);
			x1 = p1 + (((q1 - p1) * f) >> 15);
			float wet_r = (float)((x0 * (a_r >> 16) + x1 * (b_r >> 16)) >> 14) * s16;
			d_r += m_r;
			a_r += as_r;
			b_r += bs_r;

			y_l += (wet_l - in_l) * shift;
			y_r += (wet_r - in_r) * shift;
			shift += shift_step;
		}

		// The gate moves smoothly, so a chop doesn't click
		if (gating)
		{
			gate_gain += gate_step;
			y_l *= gate_gain;
			y_r *= gate_gain;
		}

		// Declick: start from where the last frame ended, then let it go
		if (clicking)
		{
			if (jump)
			{
				off_l = last_l - y_l;
				off_r = last_r - y_r;
				jump = 0;
			}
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

		blk->out_l[i] = in_l + (y_l - in_l) * mix;
		blk->out_r[i] = in_r + (y_r - in_r) * mix;
		mix += mix_step;
		t++;
		wpos++;
	}

	// The windows keep turning through a replay too, so the shifter picks up
	// where it would have been
	st->delay[0] = moved(st->delay[0], m_l, n);
	st->delay[1] = moved(st->delay[1], m_r, n);
	st->wpos = wpos; st->t = t; st->jump = jump;
	st->shift = shift; st->mix = mix; st->gate_gain = gate_gain;
	st->off_l = off_l; st->off_r = off_r; st->last_l = last_l; st->last_r = last_r;
}


//-----------------------------------------------------------------------------
// process
//-----------------------------------------------------------------------------

static void keywarp_part(keywarp_state* st, const mp_fx_block* blk, const float* p, unsigned i0, unsigned frames)
{
	const mp_transport* tr = blk->transport;
	float sr = st->sample_rate;

	// The step: Rate at the tempo, halved until it fits the ring with room
	// for the shifter's window
	float frames_per_tick = sr * 60.0f / (tg_tempo(tr) * (float)MP_TICKS_PER_BEAT);
	unsigned rate = tg_choice(p[kRate]);
	if (2u < rate)
		rate = 2u;
	unsigned ticks = k_rate_ticks[rate];
	while (30u < ticks  &&  (float)(kRing - 2048u) < (float)ticks * frames_per_tick)
		ticks /= 2u;
	unsigned step = (unsigned)tg_clamp((float)ticks * frames_per_tick, 256.0f, (float)(kRing - 2048u));

	// The tuning: glide to the key's cents, add the drift, split by Spread
	float detune = tg_clamp(p[kDetune], 0.0f, 1.0f);
	float want = st->cents_to * detune;
	float glide_frames = p[kGlide] * 0.001f * sr;
	st->cents += (want - st->cents) * ((glide_frames < 1.0f) ? 1.0f : 1.0f - tg_pow2(-1.4427f * (float)frames / glide_frames));
	float drift = 15.0f * tg_clamp(p[kDrift], 0.0f, 1.0f), spread = 12.0f * tg_clamp(p[kSpread], 0.0f, 1.0f);
	st->drift[0] = tg_wrap(st->drift[0] + 0.13f * (float)frames / sr);
	st->drift[1] = tg_wrap(st->drift[1] + 0.31f * (float)frames / sr);
	float wander = 0.6f * tg_sin1(st->drift[0]), wobble = 0.4f * tg_sin1(st->drift[1]);
	float cents_l = st->cents + drift * (wander + wobble) - spread;
	float cents_r = st->cents + drift * (wander - wobble) + spread;

	// Each side's pitch ratio: its read heads' delays move (1 - ratio) a frame
	float ratio_l = tg_pow2(cents_l * (1.0f / 1200.0f)), ratio_r = tg_pow2(cents_r * (1.0f / 1200.0f));

	// With nothing bending (no tuning, drift, spread or octave), the dry goes
	// straight through: two heads standing still would comb it
	unsigned bending = (0.5f < fabsf(cents_l)  ||  0.5f < fabsf(cents_r)  ||  st->ev == ev_octave  ||  st->ev == ev_dive);
	float shift_to = bending ? 1.0f : 0.0f;
	if (!st->primed)
		st->shift = shift_to;
	float shift_step = (shift_to - st->shift) / (float)frames;
	unsigned shifting = (0.0f < st->shift  ||  bending);

	float mix_to = tg_clamp(p[kMix], 0.0f, 1.0f);
	if (!st->primed)
		st->mix = mix_to;
	float mix_step = (mix_to - st->mix) / (float)frames;
	st->primed = 1;

	// Hits stand in for notes until a note arrives: a fast level jumping
	// well past a slow one, at most every 60 ms
	unsigned hit = 0;
	if (!st->heard_note)
	{
		float peak = 0.0f;
		for (unsigned i = i0; i < i0 + frames; i += 4u)		// (Every fourth frame is plenty to hear a hit)
			peak = fmaxf(peak, fmaxf(fabsf(blk->in_l[i]), fabsf(blk->in_r[i])));
		st->fast += (peak - st->fast) * ((st->fast < peak) ? 0.7f : 0.2f);
		st->slow += (peak - st->slow) * 0.02f;
		if (st->cool)
			st->cool--;
		else if (2.0f * st->slow + 0.02f < st->fast)
		{
			hit = 1;
			st->cool = (unsigned)(0.06f * sr / (float)frames) + 1u;
		}
	}

	// Work in stretches between the notes and the event's stages
	unsigned i = i0, end = i0 + frames, note = 0;
	while (i < end)
	{
		// A note-on at this frame starts a new key
		unsigned next_note = end;
		while (note < blk->note_count  &&  (blk->notes[note].type != MP_NOTE_ON  ||  blk->notes[note].offset < i))
			note++;
		if (note < blk->note_count  &&  blk->notes[note].offset < end)
		{
			next_note = blk->notes[note].offset;
			if (next_note == i)
			{
				new_note(st, p, blk->notes[note].note, tr, step);
				note++;
				continue;
			}
		}
		if (hit)
		{
			hit = 0;
			new_note(st, p, 36 + (int)(hash32(st->hits++ * 0x9E3779B9u + st->reroll) % 48u), tr, step);
		}

		// Where this stretch ends, and what plays in it
		unsigned n = end - i;
		if (next_note - i < n)
			n = next_note - i;
		unsigned replay = 0;
		float gate_target = 1.0f;
		if (st->ev != ev_none)
		{
			unsigned left = (st->t < st->step) ? st->step - st->t : 0u;
			if (left == 0u)
			{
				// The step is over: back to the live sound
				if (st->ev == ev_stutter  ||  st->ev == ev_reverse)
					st->jump = 1;
				st->ev = ev_none;
				st->ev_ratio = 1.0f;
				st->ev_slide = 0.0f;
				continue;
			}
			if (left < n)
				n = left;
			if (st->ev == ev_stutter)
			{
				// Live for the first slice, then that slice again and again
				unsigned into = st->t % st->slice;
				if (st->slice <= st->t)
				{
					replay = 1u;
					if (into == 0u)
						st->jump = 1;
				}
				if (st->slice - into < n)
					n = st->slice - into;
			}
			else if (st->ev == ev_reverse)
			{
				// Live for the first half, then that half backwards
				if (st->slice <= st->t  &&  st->t < 2u * st->slice)
				{
					replay = 2u;
					if (st->t == st->slice)
						st->jump = 1;
					if (2u * st->slice - st->t < n)
						n = 2u * st->slice - st->t;
				}
				else if (st->t < st->slice)
				{
					if (st->slice - st->t < n)
						n = st->slice - st->t;
				}
				else if (st->t == 2u * st->slice)
					st->jump = 1;
			}
			else if (st->ev == ev_gate)
			{
				unsigned slot_len = st->step / st->gate_slots;
				if (slot_len == 0u)
					slot_len = 1u;
				unsigned slot = st->t / slot_len;
				if (st->gate_slots <= slot)
					slot = st->gate_slots - 1u;
				gate_target = (float)((st->gate_mask >> slot) & 1u);
				unsigned to_next = (slot + 1u) * slot_len - st->t;
				if (slot + 1u < st->gate_slots  &&  to_next < n)
					n = to_next;
			}
		}
		// The gate fades in a straight line to where it's going (the stretch
		// ends where it gets there)
		float gate_step = 0.0f;
		unsigned fade = 0;
		if (st->gate_gain != gate_target)
		{
			fade = (unsigned)(fabsf(gate_target - st->gate_gain) * kGateFrames) + 1u;
			if (fade < n)
				n = fade;
			gate_step = (gate_target - st->gate_gain) / (float)fade;
		}

		// A dive's pitch moves in short steps
		if (st->ev_slide != 0.0f  &&  kDiveFrames < n)
			n = kDiveFrames;

		// How far each side's read heads move a frame, and how long until a
		// window turns (the stretch ends there)
		int move[2];
		move[0] = (int)(65536.0f * (1.0f - ratio_l * st->ev_ratio));
		move[1] = (int)(65536.0f * (1.0f - ratio_r * st->ev_ratio));
		if (shifting  &&  !replay)
		{
			unsigned turn_l = to_turn(st->delay[0], move[0]), turn_r = to_turn(st->delay[1], move[1]);
			if (turn_l < n)
				n = turn_l;
			if (turn_r < n)
				n = turn_r;
		}
		if (n == 0u)
			n = 1u;

		if (!shifting)
			run_stretch(st, blk, i, n, move, 0.0f, mix_step, replay, gate_step, 0u);
		else
			run_stretch(st, blk, i, n, move, shift_step, mix_step, replay, gate_step, 1u);
		i += n;
		if (fade  &&  n == fade)
			st->gate_gain = gate_target;		// (Exactly, so an open gate is skipped again)
		if (st->ev_slide != 0.0f)
		{
			st->ev_oct += st->ev_slide * (float)n;
			st->ev_ratio = tg_pow2(st->ev_oct);
		}
	}
	st->shift = shift_to;
	st->mix = mix_to;
}

static void keywarp_process(void* state, const mp_fx_block* blk)
{
	keywarp_state* st = (keywarp_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;

	if (tg_pressed(&st->reroll_was, p[kReroll]))
		st->reroll++;
	if (tg_note_on(blk))
		st->heard_note = 1;

	// Asleep: nothing coming in and no glitch playing out. The ring rests,
	// so it starts over when the sound comes back.
	float busy = (st->ev == ev_stutter  ||  st->ev == ev_reverse  ||  st->off_l != 0.0f  ||  st->off_r != 0.0f) ? 1.0f : 0.0f;
	if (tg_idle(&st->quiet, st->hold, busy, blk))
	{
		memmove(blk->out_l, blk->in_l, frames * sizeof(float));
		memmove(blk->out_r, blk->in_r, frames * sizeof(float));
		st->awake = 0;
		st->ev = ev_none;
		st->ev_ratio = 1.0f;
		st->ev_slide = 0.0f;
		st->gate_mask = ~0u;
		st->gate_gain = 1.0f;
		st->fast = st->slow = 0.0f;
		st->primed = 0;
		// Waking, the near read heads carry the sound (the far ones have
		// nothing to read yet), so the first attack comes through whole
		st->delay[0] = kHalfQ;
		st->delay[1] = kHalfQ - (72 << 16);
		// (A note that arrives in silence still sets the key)
		int last = tg_last_note(blk);
		if (0 <= last)
		{
			unsigned tuning = tg_choice(p[kTuning]);
			st->note = last;
			st->cents_to = key_cents(st, (tuning < tune_stretch) ? tuning : tune_stretch, last, blk->transport);
		}
		return;
	}

	// Waking: the read heads reach up to a window back, into audio from
	// before the sleep (or, the first time, whatever was in memory). That
	// stretch of the ring is cleared, so they read silence until the new
	// sound gets there.
	if (!st->awake)
	{
		const unsigned span = (unsigned)kWin + 8u;
		unsigned from = (st->wpos - span) & kMask;
		unsigned first = (span < kRing - from) ? span : kRing - from;
		memset(st->ring + 2u * from, 0, first * 2u * sizeof(short));
		memset(st->ring, 0, (span - first) * 2u * sizeof(short));
		st->awake = 1;
	}

	for (unsigned i0 = 0; i0 < frames; i0 += kMaxFrames)
		keywarp_part(st, blk, p, i0, (frames - i0 < kMaxFrames) ? frames - i0 : kMaxFrames);
}


//-----------------------------------------------------------------------------
// The descriptor
//-----------------------------------------------------------------------------

const mp_fx_desc mp_keywarp_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.keywarp", "Key Warp", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kDetune, kGlitch,
	sizeof(keywarp_state), kRing * 2u * sizeof(short),
	keywarp_init, keywarp_reset, keywarp_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_MULTI,
};

MP_FX_ENTRY(mp_keywarp_desc);
