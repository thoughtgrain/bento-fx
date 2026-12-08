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

#include "../tg_dsp.h"

#define kRingFrames		16384u			// 341 ms
#define kMaxSlice		8100u			// 169 ms: a slice and one repeat must fit in the ring
#define kFade			72u				// 1.5 ms

enum { kBits, kDrive, kSRR, kDrop, kRate, kRing, kFreeze, kFTime, kCurve, kDither, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "br",   "Bits",   1.0f,   16.0f,   16.0f,  mp_unit_none,    mp_curve_linear },
	{ "over", "Drive",  0.0f,   1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },
	{ "srr",  "SRR",    1.0f,   64.0f,   1.0f,   mp_unit_none,    mp_curve_exp },	// Hold each sample this many frames
	{ "drop", "Drop",   0.0f,   1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },
	{ "rate", "Rate",   1.0f,   5000.0f, 220.0f, mp_unit_hz,      mp_curve_exp },
	{ "dep",  "Ring",   0.0f,   1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },
	{ "frez", "Freeze", 0.0f,   1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },
	{ "ftim", "F.Time", 0.0f,   3.0f,    1.0f,   mp_unit_choice,  mp_curve_linear },
	{ "curve", "Curve", 0.0f,   1.0f,    0.0f,   mp_unit_choice,  mp_curve_linear },
	{ "dith", "Dither", 0.0f,   1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },
};

static const char* const k_ftime_names[] = { "1/32", "1/16", "1/8", "Rand" };
static const float k_ftime_steps[] = { 0.5f, 1.0f, 2.0f };
static const char* const k_curve_names[] = { "Linear", "mu-law" };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, 0, 0, 0, 0, k_ftime_names, k_curve_names, 0 };

// mu-law, mu = 255, the way the G.711 phone codec does it: log2(1 + 255 |x|)
// in straight segments between powers of two. A float's exponent and
// mantissa bits are exactly that, so it's a few integer steps each way.
static inline float mu_encode(float x)
{
	union { float f; int i; } u = { 1.0f + 255.0f * fminf(fabsf(x), 1.0f) };
	float y = (float)(u.i - 0x3F800000) * (1.0f / (8.0f * 8388608.0f));	// 0..1
	return (x < 0.0f) ? -y : y;
}

static inline float mu_decode(float y)
{
	union { float f; int i; } u;
	u.i = (int)(fminf(fabsf(y), 1.0f) * (8.0f * 8388608.0f)) + 0x3F800000;
	float x = (u.f - 1.0f) * (1.0f / 255.0f);
	return (y < 0.0f) ? -x : x;
}

typedef struct
{
	tg_line		ring[2];
	float		sample_rate;
	unsigned	pos, filled;
	unsigned	seed;

	float		to_grid;		// Frames to the next 32nd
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

static void crumble_process(void* state, const mp_fx_block* blk)
{
	crumble_state* st = (crumble_state*)state;
	const float* p = blk->params;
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
	unsigned mulaw = tg_choice(p[kCurve]);
	float dither = p[kDither];
	float hold = p[kSRR];
	float osc_inc = p[kRate] / st->sample_rate;
	float fade = 1.0f / (float)kFade;

	float inv_scale = 1.0f / scale;
	unsigned crush = (bits < 15.95f)  ||  mulaw;
	unsigned record = (0.0f < p[kFreeze]  ||  0.0f < st->frz_gain);	// Write the stutter memory?
	if (!record)
		st->filled = 0;

	// Ramps in locals; the drive's level compensation 1 / (1 + 0.8 Drive) ramps too
	float drv = st->primed ? st->drive.value : p[kDrive];
	float ring = st->primed ? st->ring_depth.value : p[kRing];
	float drv_step = (p[kDrive] - drv) / (float)frames;
	float ring_step = (p[kRing] - ring) / (float)frames;
	float dnorm = 1.0f / (1.0f + 0.8f * drv);
	float dnorm_step = (1.0f / (1.0f + 0.8f * p[kDrive]) - dnorm) / (float)frames;
	unsigned use_drive = (0.0f < drv  ||  0.0f < p[kDrive]);
	unsigned use_ring = (0.0f < ring  ||  0.0f < p[kRing]);
	st->drive.value = p[kDrive];
	st->ring_depth.value = p[kRing];
	st->primed = 1;
	// The ring modulator's oscillator, as a rotating pair (sin, cos), set
	// exactly from its phase at the start of each block
	float osc = tg_wrap(st->osc + osc_inc * (float)frames);
	float osc_s = tg_sin1(st->osc), osc_c = tg_sin1(tg_wrap(st->osc + 0.25f));
	float ang = TG_TWO_PI * osc_inc;
	float rot_c = 1.0f - 0.5f * ang * ang, rot_s = ang * (1.0f - ang * ang * (1.0f / 6.0f));

	// The hot state in locals, so it stays in registers (written back below)
	short* const rl = st->ring[0].data;
	short* const rr = st->ring[1].data;
	unsigned pos = st->pos, filled = st->filled;
	float to_grid = st->to_grid, hold_left = st->hold_left;
	unsigned frz_left = st->frz_left, frz_len = st->frz_len, frz_src = st->frz_src, frz_t = st->frz_t;
	unsigned drop_left = st->drop_left;
	float frz_gain = st->frz_gain, drop_gain = st->drop_gain;
	float held_l = st->held[0], held_r = st->held[1];
	const float s16 = 1.0f / 32767.0f;

	for (unsigned i = 0; i < frames; i++)
	{
		float in_l = blk->in_l[i], in_r = blk->in_r[i];

		// The grid: maybe start a stutter or a drop-out
		to_grid -= 1.0f;
		if (to_grid <= 0.0f)
		{
			to_grid += grid;
			st->slot++;

			unsigned ft = tg_choice(p[kFTime]);
			float slice_steps = (3u <= ft) ? k_ftime_steps[(unsigned)(roll(st) * 2.999f)] : k_ftime_steps[ft];
			unsigned slots = (unsigned)(slice_steps * 2.0f + 0.5f);		// 32nds per slice
			if (frz_left == 0  &&  (st->slot % slots) == 0u  &&  roll(st) < p[kFreeze])
			{
				unsigned len = (unsigned)(slice_steps * step);
				if (kMaxSlice < len)
					len = kMaxSlice;
				// Repeat once or twice, but only as often as the ring still
				// holds the slice: it's overwritten kRingFrames frames later
				unsigned reps = 1u + (unsigned)(roll(st) * 2.0f);
				unsigned fit = (kRingFrames - 64u) / (len ? len : 1u) - 1u;
				if (fit < reps)
					reps = fit;
				if (0u < reps  &&  len <= filled  &&  kFade * 4u < len)
				{
					frz_len = len;
					frz_src = pos - len;
					frz_t = 0;
					frz_left = len * reps;
				}
			}
			if (drop_left == 0  &&  roll(st) < 0.4f * p[kDrop])
				drop_left = (unsigned)(grid * (1.0f + (float)(int)(roll(st) * 4.0f * p[kDrop])));
		}

		if (record)
		{
			rl[pos & (kRingFrames - 1u)] = tg_to_short(in_l);
			rr[pos & (kRingFrames - 1u)] = tg_to_short(in_r);
		}

		// Stutter, faded in and out
		float xl = in_l, xr = in_r;
		frz_gain += tg_clamp(((0u < frz_left) ? 1.0f : 0.0f) - frz_gain, -fade, fade);
		if (0.0f < frz_gain)
		{
			unsigned d = pos - (frz_src + frz_t);		// frz_t wraps within the slice below
			float rep_l = 0.0f, rep_r = 0.0f;
			if (d < filled)
			{
				unsigned k = (pos - d) & (kRingFrames - 1u);
				rep_l = (float)rl[k] * s16;
				rep_r = (float)rr[k] * s16;
			}
			xl += (rep_l - xl) * frz_gain;
			xr += (rep_r - xr) * frz_gain;
		}
		if (0u < frz_left)
		{
			frz_left--;
			if (++frz_t == frz_len)
				frz_t = 0;
		}

		// Sample-rate reduction: hold a value for SRR frames
		hold_left -= 1.0f;
		unsigned take = (hold_left <= 0.0f);
		if (take)
			hold_left += hold;

		float gain = 1.0f + 20.0f * drv * drv;
		float mod = 1.0f;
		if (use_ring)
		{
			mod += ring * (osc_s - 1.0f);
			float t = osc_c * rot_c - osc_s * rot_s;		// Turn the oscillator one frame
			osc_s = osc_s * rot_c + osc_c * rot_s;
			osc_c = t;
		}

		drop_gain += tg_clamp(((0u < drop_left) ? 0.0f : 1.0f) - drop_gain, -fade, fade);
		if (0u < drop_left)
			drop_left--;

		if (take)
		{
			float yl = use_drive ? tg_sat(xl * gain) * dnorm : xl;
			float yr = use_drive ? tg_sat(xr * gain) * dnorm : xr;
			if (crush)
			{
				// Round to the nearest step, after dither (up to a step's width of
				// noise), on a mu-law curve or straight
				float nl = 0.0f, nr = 0.0f;
				if (0.0f < dither)
				{
					nl = 0.5f * dither * tg_noise(&st->seed);
					nr = 0.5f * dither * tg_noise(&st->seed);
				}
				if (mulaw)
				{
					yl = mu_decode((float)tg_round_int(mu_encode(yl) * scale + nl) * inv_scale);
					yr = mu_decode((float)tg_round_int(mu_encode(yr) * scale + nr) * inv_scale);
				}
				else
				{
					yl = (float)tg_round_int(yl * scale + nl) * inv_scale;
					yr = (float)tg_round_int(yr * scale + nr) * inv_scale;
				}
			}
			held_l = yl;
			held_r = yr;
		}
		// No safety limiter: the drive saturates, and every gain after it
		// (ring mod, drop-out) is at most 1, so nothing here rises past the
		// input's own level or full scale
		float g = mod * drop_gain;
		blk->out_l[i] = held_l * g;
		blk->out_r[i] = held_r * g;
		drv += drv_step;
		ring += ring_step;
		dnorm += dnorm_step;

		pos++;
		filled += (filled < kRingFrames);
	}

	st->pos = pos;
	st->filled = filled;
	st->to_grid = to_grid;
	st->hold_left = hold_left;
	st->frz_left = frz_left; st->frz_len = frz_len; st->frz_src = frz_src; st->frz_t = frz_t;
	st->drop_left = drop_left;
	st->frz_gain = frz_gain;
	st->drop_gain = drop_gain;
	st->held[0] = held_l;
	st->held[1] = held_r;
	st->osc = osc;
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
