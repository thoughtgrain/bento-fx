//
//  crumble.c
//  Crumble: a lo-fi box. Bit reduction, sample-rate reduction, overdrive,
//  ring modulation, random drop-outs and random stutters.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Order: stutter (Freeze) -> overdrive -> sample-rate and bit reduction ->
//  ring modulation -> drop-outs. Freeze and Drop roll dice on the song's
//  grid: Freeze repeats the last slice (F.Time long, or a random length),
//  Drop mutes for one to four 32nds. Both fade in and out over 1.5 ms so
//  they cut cleanly without clicks.
//
//  1.2: Bits is continuous, so it sweeps smoothly. Curve picks the
//  quantizer: Linear steps, or mu-law, which spends its steps on quiet
//  sounds the way 8-bit samplers and phone lines did (quiet tails stay,
//  loud parts grit). Dither adds noise before the quantizer, trading the
//  buzzy edge of low bit depths for hiss. With Freeze at zero the stutter
//  memory isn't written at all; with no input the box sleeps.
//
//  1.3: Hold, a button, freezes every slot while it's held (Freeze at
//  100%), at F.Time's length.
//

#include "../tg_dsp.h"

#define kRingFrames		16384u			// 341 ms
#define kMaxSlice		8100u			// 169 ms: a slice and one repeat must fit in the ring
#define kFade			72u				// 1.5 ms

enum { kSRR, kBits, kDrive, kCurve, kDither, kRate, kRing, kDrop, kFreeze, kFTime, kMDest, kMDepth, kMRate, kMSync, kMShape, kHold, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "srr",  "SRR",    1.0f,   64.0f,   4.0f,   mp_unit_none,    mp_curve_exp },	// Hold each sample this many frames
	{ "br",   "Bits",   1.0f,   16.0f,   6.0f,  mp_unit_none,    mp_curve_linear },
	{ "over", "Drive",  0.0f,   1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },
	{ "curve", "Curve", 0.0f,   1.0f,    0.0f,   mp_unit_choice,  mp_curve_linear },
	{ "dith", "Dither", 0.0f,   1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },
	{ "rate", "Rate",   1.0f,   5000.0f, 220.0f, mp_unit_hz,      mp_curve_exp },
	{ "dep",  "Ring",   0.0f,   1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },
	{ "drop", "Drop",   0.0f,   1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },
	{ "frez", "Freeze", 0.0f,   1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },
	{ "ftim", "F.Time", 0.0f,   3.0f,    1.0f,   mp_unit_choice,  mp_curve_linear },
	TG_MOD_PARAMS(8),
	TG_BUTTON("hold", "Hold"),		// Held: every slot freezes (Freeze at 100%)
};

// The mod LFO's destinations (Dest 1, 2, ...): Bits, SRR, Drive, Ring, Rate, Drop, Freeze, Dither
static const unsigned char k_mod_to[] = { kBits, kSRR, kDrive, kRing, kRate, kDrop, kFreeze, kDither };
static const char* const k_mod_names[] = { "Off", "Bits", "SRR", "Drive", "Ring", "Rate", "Drop", "Freeze", "Dither" };

static const char* const k_ftime_names[] = { "1/32", "1/16", "1/8", "Rand" };
static const float k_ftime_steps[] = { 0.5f, 1.0f, 2.0f };
static const char* const k_curve_names[] = { "Linear", "mu-law" };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, k_curve_names, 0, 0, 0, 0, 0, k_ftime_names, TG_MOD_CHOICES(k_mod_names), 0 };

typedef struct
{
	tg_line		ring[2];
	float		sample_rate;
	unsigned	pos, filled;
	unsigned	seed;

	float		to_grid;		// Frames to the next 32nd (a grid point lands on the frame where it's <= 1)
	unsigned	slot;			// 32nds since start, for the Freeze grid
	unsigned	frz_left;		// Frames left in a stutter
	unsigned	frz_len, frz_src, frz_t;
	unsigned	drop_left;
	float		frz_gain, drop_gain;

	float		hold_left;
	float		held[2];
	float		osc;
	tg_ramp		drive, ring_depth;
	unsigned	primed;
	unsigned	quiet, hold_blocks;
	tg_mod		mod;			// The mod LFO
} crumble_state;


static void crumble_reset(void* state)
{
	crumble_state* st = (crumble_state*)state;
	tg_line r0 = st->ring[0], r1 = st->ring[1];
	float sr = st->sample_rate;
	unsigned hb = st->hold_blocks;
	memset(st, 0, sizeof(*st));
	st->ring[0] = r0;
	st->ring[1] = r1;
	st->sample_rate = sr;
	st->hold_blocks = hb;
	st->seed = 0x5EED1234u;
	st->drop_gain = 1.0f;
}

static void crumble_init(void* state, const mp_init_info* info)
{
	TG_HELLO(info, "Crumble 1.2.0");
	crumble_state* st = (crumble_state*)state;
	short* at = tg_line_init(&st->ring[0], (short*)info->buffer, kRingFrames);
	tg_line_init(&st->ring[1], at, kRingFrames);
	st->sample_rate = info->sample_rate;
	st->hold_blocks = tg_hold_blocks(0.36f, info->sample_rate);	// A stutter still playing out
	crumble_reset(state);
}

static float roll(crumble_state* st)
{
	return 0.5f + 0.5f * tg_noise(&st->seed);
}

// The grid: maybe start a stutter or a drop-out (dice on st->seed)
static void grid_event(crumble_state* st, const float* p, float step, float grid, unsigned pos, unsigned filled)
{
	st->slot++;
	unsigned ft = tg_choice(p[kFTime]);
	float slice_steps = (3u <= ft) ? k_ftime_steps[(unsigned)(roll(st) * 2.999f)] : k_ftime_steps[ft];
	unsigned slots = (unsigned)(slice_steps * 2.0f + 0.5f);		// 32nds per slice
	if (st->frz_left == 0  &&  (st->slot % slots) == 0u  &&  roll(st) < p[kFreeze])
	{
		unsigned len = (unsigned)(slice_steps * step);
		if (kMaxSlice < len)
			len = kMaxSlice;
		// Repeat once or twice, but only as often as the ring still holds the
		// slice: it's overwritten kRingFrames frames later
		unsigned reps = 1u + (unsigned)(roll(st) * 2.0f);
		unsigned fit = (kRingFrames - 64u) / (len ? len : 1u) - 1u;
		if (fit < reps)
			reps = fit;
		if (0u < reps  &&  len <= filled  &&  kFade * 4u < len)
		{
			st->frz_len = len;
			st->frz_src = pos - len;
			st->frz_t = 0;
			st->frz_left = len * reps;
		}
	}
	if (st->drop_left == 0  &&  roll(st) < 0.4f * p[kDrop])
		st->drop_left = (unsigned)(grid * (1.0f + (float)(int)(roll(st) * 4.0f * p[kDrop])));
}

// mu-law and the quantizer in one, in integers. 1 + 255|x| as a float is
// log2 in straight segments (its exponent and mantissa bits), the G.711
// curve; c, its bit pattern above 1.0, runs 0 .. 2^26 for |x| 0 .. 1. That's
// rounded to a multiple of `step` (dn is the dither, in the same units) by a
// multiply with the step's reciprocal and one correction, and turned
// straight back into a value: no float conversions of the code at all.
static inline float mu_crush(float x, unsigned step, unsigned half, unsigned recip, int dn)
{
	union { float f; unsigned u; } v = { 1.0f + 255.0f * fminf(fabsf(x), 1.0f) };
	int t = (int)(v.u - 0x3F800000u + half) + dn;
	unsigned ut = (0 < t) ? (unsigned)t : 0u;
	unsigned q = (unsigned)(((unsigned long long)ut * recip) >> 32);
	if (step <= ut - q * step)			// The reciprocal can come up one short
		q++;
	unsigned c = q * step;
	if (0x4000000u < c)
		c = 0x4000000u;
	v.u = c + 0x3F800000u;
	union { float f; unsigned u; } y = { (v.f - 1.0f) * (1.0f / 255.0f) }, sx = { x };
	y.u |= sx.u & 0x80000000u;			// x's sign
	return y.f;
}

static void crumble_process(void* state, const mp_fx_block* blk)
{
	crumble_state* st = (crumble_state*)state;
	float mod_copy[kParamCount];
	const float* p = tg_mod_run(&st->mod, blk, st->sample_rate, k_params, kParamCount, kMDest, k_mod_to, sizeof(k_mod_to), mod_copy);
	float btn_copy[kParamCount];
	if (tg_on(p[kHold]))
		p = tg_override(p, btn_copy, kParamCount, kFreeze, 1.0f);
	unsigned frames = blk->frames;
	float step = tg_step_frames(blk->transport, st->sample_rate);
	float grid = 0.5f * step;									// A 32nd

	// Asleep: no input for longer than a stutter can last; silence out
	if (tg_idle(&st->quiet, st->hold_blocks, st->frz_left ? 1.0f : 0.0f, blk))
	{
		memset(blk->out_l, 0, frames * sizeof(float));
		memset(blk->out_r, 0, frames * sizeof(float));
		st->held[0] = st->held[1] = 0.0f;
		return;
	}

	float bits = tg_clamp(p[kBits], 1.0f, 16.0f);
	float scale = tg_pow2(bits - 1.0f);							// Quantizer steps per unit
	float inv_scale = 1.0f / scale;
	unsigned mulaw = tg_choice(p[kCurve]);
	unsigned crush = (bits < 15.95f)  ||  mulaw;
	float dither = crush ? p[kDither] : 0.0f;
	unsigned dith = (0.0f < dither);
	// mu-law costs about twice the linear crusher, so it holds every value at
	// least two frames (SRR 2): the steps it leaves alias anyway
	float hold = mulaw ? fmaxf(p[kSRR], 2.0f) : p[kSRR];
	unsigned every = (hold <= 1.0f);							// SRR 1: a new value every frame
	float fade = 1.0f / (float)kFade;

	// mu-law in the curve's integer units (0 .. 2^26 for 0 .. full scale)
	unsigned mu_step = (unsigned)(67108864.0f * inv_scale + 0.5f);
	if (mu_step < 1u)
		mu_step = 1u;
	unsigned mu_half = mu_step >> 1;
	unsigned mu_recip = (unsigned)(4294967295.0f / (float)mu_step);
	// Dither: half a step either way at 100%, from 16-bit random numbers, so
	// in the mu-law units it's (r16 * mu_dq) >> 15, and in linear steps r16 * lin_dq
	int mu_dq = (int)(0.5f * dither * (float)mu_step);
	float lin_dq = 0.5f * dither * (1.0f / 32768.0f);

	unsigned record = (0.0f < p[kFreeze]  ||  0.0f < st->frz_gain);	// Write the stutter memory?
	if (!record)
		st->filled = 0;

	// Ramps; the drive's level compensation 1 / (1 + 0.8 Drive) ramps too
	float drv = st->primed ? st->drive.value : p[kDrive];
	float ring = st->primed ? st->ring_depth.value : p[kRing];
	float ring_step = (p[kRing] - ring) / (float)frames;
	float gain = 1.0f + 20.0f * drv * drv;
	float gain_step = (1.0f + 20.0f * p[kDrive] * p[kDrive] - gain) / (float)frames;
	float dnorm = 1.0f / (1.0f + 0.8f * drv);
	float dnorm_step = (1.0f / (1.0f + 0.8f * p[kDrive]) - dnorm) / (float)frames;
	unsigned use_drive = (0.0f < drv  ||  0.0f < p[kDrive]);
	unsigned use_ring = (0.0f < ring  ||  0.0f < p[kRing]);
	st->drive.value = p[kDrive];
	st->ring_depth.value = p[kRing];
	st->primed = 1;

	// The ring modulator's oscillator, a rotating pair set exactly each block
	float osc_inc = p[kRate] / st->sample_rate;
	float osc = tg_wrap(st->osc + osc_inc * (float)frames);
	float osc_s = tg_sin1(st->osc), osc_c = tg_sin1(tg_wrap(st->osc + 0.25f));
	float ang = TG_TWO_PI * osc_inc;
	float rot_c = 1.0f - 0.5f * ang * ang, rot_s = ang * (1.0f - ang * ang * (1.0f / 6.0f));

	short* const rl = st->ring[0].data;
	short* const rr = st->ring[1].data;
	unsigned pos = st->pos, filled = st->filled;
	float hold_left = st->hold_left;
	float held_l = st->held[0], held_r = st->held[1];
	unsigned seed = st->seed;
	const float s16 = 1.0f / 32767.0f;

	// Stretches: split at every grid point, at a stutter's or a drop-out's
	// end, and at 32 frames (the scratch size). Inside one nothing starts or
	// stops, so each stage runs a loop of its own, and only if it's active.
	float xs_l[32], xs_r[32], gs[32];
	unsigned i = 0;
	while (i < frames)
	{
		// A grid point at this frame?
		if (st->to_grid <= 1.0f)
		{
			st->to_grid += grid;
			st->seed = seed;					// The dice share the seed with the dither
			grid_event(st, p, step, grid, pos, filled);
			seed = st->seed;
		}
		unsigned n = frames - i;
		if (32u < n)
			n = 32u;
		float to_next = st->to_grid - 1.0f;		// Frames until the next grid point
		if (to_next < (float)n)
			n = (unsigned)to_next + (((float)(unsigned)to_next < to_next) ? 1u : 0u);
		if (n == 0u)
			n = 1u;
		if (st->frz_left  &&  st->frz_left < n)
			n = st->frz_left;
		if (st->drop_left  &&  st->drop_left < n)
			n = st->drop_left;
		const float* in_l = blk->in_l + i;
		const float* in_r = blk->in_r + i;

		// Record (only while Freeze might use it)
		if (record)
		{
			// (In two runs when it wraps, so the loop has no mask)
			unsigned k0 = pos & (kRingFrames - 1u), j = 0;
			unsigned first = (n < kRingFrames - k0) ? n : kRingFrames - k0;
			for (; j < first; j++)
			{
				rl[k0 + j] = tg_to_short(in_l[j]);
				rr[k0 + j] = tg_to_short(in_r[j]);
			}
			for (; j < n; j++)
			{
				rl[j - first] = tg_to_short(in_l[j]);
				rr[j - first] = tg_to_short(in_r[j]);
			}
		}

		// Stutter, faded in and out; with none playing or fading, the input
		// goes straight on
		const float* xl = in_l;
		const float* xr = in_r;
		unsigned frz_on = (0u < st->frz_left);
		if (frz_on  ||  0.0f < st->frz_gain)
		{
			// (The fade only goes one way in a run: up to 1 or down to 0)
			float fg = st->frz_gain, fstep = frz_on ? fade : -fade;
			unsigned t = st->frz_t, len = st->frz_len, src = st->frz_src;
			// The slice is all recorded (the usual case: it's checked against
			// the furthest back this run can read): no check per frame
			if (pos + n - src < filled)
			{
				for (unsigned j = 0; j < n; j++)
				{
					fg = tg_clamp(fg + fstep, 0.0f, 1.0f);
					unsigned k = (src + t) & (kRingFrames - 1u);
					float rep_l = (float)rl[k] * s16, rep_r = (float)rr[k] * s16;
					xs_l[j] = in_l[j] + (rep_l - in_l[j]) * fg;
					xs_r[j] = in_r[j] + (rep_r - in_r[j]) * fg;
					if (frz_on  &&  ++t == len)
						t = 0;
				}
			}
			else
			for (unsigned j = 0; j < n; j++)
			{
				unsigned at = pos + j;
				fg = tg_clamp(fg + fstep, 0.0f, 1.0f);
				unsigned d = at - (src + t);
				float rep_l = 0.0f, rep_r = 0.0f;
				if (d < filled + j)
				{
					unsigned k = (src + t) & (kRingFrames - 1u);
					rep_l = (float)rl[k] * s16;
					rep_r = (float)rr[k] * s16;
				}
				xs_l[j] = in_l[j] + (rep_l - in_l[j]) * fg;
				xs_r[j] = in_r[j] + (rep_r - in_r[j]) * fg;
				if (frz_on  &&  ++t == len)
					t = 0;
			}
			st->frz_gain = fg;
			st->frz_t = t;
			if (frz_on)
				st->frz_left -= n;
			xl = xs_l;
			xr = xs_r;
		}

		// The gain after the crusher: ring mod times drop-out
		unsigned drop_on = (0u < st->drop_left);
		float dg = st->drop_gain, dtarget = drop_on ? 0.0f : 1.0f;
		unsigned const_gain = !use_ring  &&  dg == dtarget;
		if (!const_gain)
		{
			if (use_ring)
				for (unsigned j = 0; j < n; j++)
				{
					dg += tg_clamp(dtarget - dg, -fade, fade);
					float m = 1.0f + ring * (osc_s - 1.0f);
					float tt = osc_c * rot_c - osc_s * rot_s;		// Turn the oscillator one frame
					osc_s = osc_s * rot_c + osc_c * rot_s;
					osc_c = tt;
					ring += ring_step;
					gs[j] = m * dg;
				}
			else
				for (unsigned j = 0; j < n; j++)
				{
					dg += tg_clamp(dtarget - dg, -fade, fade);
					gs[j] = dg;
				}
			st->drop_gain = dg;
		}
		else
			ring += ring_step * (float)n;
		if (drop_on)
			st->drop_left -= n;

		// Drive, sample-rate hold and the crusher, then the gain. (No safety
		// limiter: the drive saturates and every gain after it is at most 1.)
		float* ol = blk->out_l + i;
		float* orr = blk->out_r + i;
#define CRUSH(KIND) \
		for (unsigned j = 0; j < n; j++) \
		{ \
			unsigned take = every; \
			if (!every) \
			{ \
				hold_left -= 1.0f; \
				take = (hold_left <= 0.0f); \
				if (take) \
					hold_left += hold; \
			} \
			if (take) \
			{ \
				float yl = xl[j], yr = xr[j]; \
				if (use_drive) \
				{ \
					yl = tg_sat(yl * gain) * dnorm; \
					yr = tg_sat(yr * gain) * dnorm; \
				} \
				int rl16 = 0, rr16 = 0; \
				if (dith) \
				{ \
					/* One random step a frame: left from its top 16 bits, right */ \
					/* from the top 16 of a multiplicative hash of it */ \
					seed = seed * 1664525u + 1013904223u; \
					rl16 = (int)seed >> 16; \
					rr16 = (int)(seed * 0x9E3779B1u) >> 16; \
				} \
				if (KIND == 2) \
				{ \
					int nl = (int)(((long long)rl16 * mu_dq) >> 15); \
					int nr = (int)(((long long)rr16 * mu_dq) >> 15); \
					yl = mu_crush(yl, mu_step, mu_half, mu_recip, nl); \
					yr = mu_crush(yr, mu_step, mu_half, mu_recip, nr); \
				} \
				else if (KIND == 1) \
				{ \
					float nl = (float)rl16 * lin_dq, nr = (float)rr16 * lin_dq; \
					yl = (float)tg_round_int(yl * scale + nl) * inv_scale; \
					yr = (float)tg_round_int(yr * scale + nr) * inv_scale; \
				} \
				held_l = yl; \
				held_r = yr; \
			} \
			float g = const_gain ? dg : gs[j]; \
			ol[j] = held_l * g; \
			orr[j] = held_r * g; \
			gain += gain_step; \
			dnorm += dnorm_step; \
		}
		if (mulaw)
		{
			CRUSH(2)
		}
		else if (crush)
		{
			CRUSH(1)
		}
		else
		{
			CRUSH(0)
		}
#undef CRUSH

		st->to_grid -= (float)n;
		pos += n;
		filled = (filled + n < kRingFrames) ? filled + n : kRingFrames;
		i += n;
	}

	st->pos = pos;
	st->filled = filled;
	st->hold_left = hold_left;
	st->held[0] = held_l;
	st->held[1] = held_r;
	st->osc = osc;
	st->seed = seed;
}

const mp_fx_desc mp_crumble_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.crumble", "Crumble", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kSRR, kBits,
	sizeof(crumble_state), 2u * kRingFrames * sizeof(short),
	crumble_init, crumble_reset, crumble_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_MULTI,
};

MP_FX_ENTRY(mp_crumble_desc);
