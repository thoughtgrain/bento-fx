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

#include "../tg_dsp.h"

#define kRingFrames		16384u			// 341 ms
#define kMaxSlice		8100u			// 169 ms: a slice and one repeat must fit in the ring
#define kFade			72u				// 1.5 ms

enum { kBits, kDrive, kSRR, kDrop, kRate, kRing, kFreeze, kFTime, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "br",   "Bits",   1.0f,   16.0f,   16.0f,  mp_unit_int,     mp_curve_linear },
	{ "over", "Drive",  0.0f,   1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },
	{ "srr",  "SRR",    1.0f,   64.0f,   1.0f,   mp_unit_none,    mp_curve_exp },	// Hold each sample this many frames
	{ "drop", "Drop",   0.0f,   1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },
	{ "rate", "Rate",   1.0f,   5000.0f, 220.0f, mp_unit_hz,      mp_curve_exp },
	{ "dep",  "Ring",   0.0f,   1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },
	{ "frez", "Freeze", 0.0f,   1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },
	{ "ftim", "F.Time", 0.0f,   3.0f,    1.0f,   mp_unit_choice,  mp_curve_linear },
};

static const char* const k_ftime_names[] = { "1/32", "1/16", "1/8", "Rand" };
static const float k_ftime_steps[] = { 0.5f, 1.0f, 2.0f };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, 0, 0, 0, 0, k_ftime_names };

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
} crumble_state;


static void crumble_reset(void* state)
{
	crumble_state* st = (crumble_state*)state;
	tg_line r0 = st->ring[0], r1 = st->ring[1];
	float sr = st->sample_rate;
	memset(st, 0, sizeof(*st));
	st->ring[0] = r0;
	st->ring[1] = r1;
	st->sample_rate = sr;
	st->seed = 0x5EED1234u;
	st->drop_gain = 1.0f;
}

static void crumble_init(void* state, const mp_init_info* info)
{
	crumble_state* st = (crumble_state*)state;
	short* at = tg_line_init(&st->ring[0], (short*)info->buffer, kRingFrames);
	tg_line_init(&st->ring[1], at, kRingFrames);
	st->sample_rate = info->sample_rate;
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

	float bits = (float)(int)(p[kBits] + 0.5f);
	float scale = tg_exp2(bits - 1.0f);							// Quantizer steps per unit
	float hold = p[kSRR];
	float osc_inc = p[kRate] / st->sample_rate;
	float fade = 1.0f / (float)kFade;

	tg_ramp_begin(&st->drive, p[kDrive], frames, st->primed);
	tg_ramp_begin(&st->ring_depth, p[kRing], frames, st->primed);
	st->primed = 1;

	for (unsigned i = 0; i < frames; i++)
	{
		float in[2] = { blk->in_l[i], blk->in_r[i] };

		// The grid: maybe start a stutter or a drop-out
		st->to_grid -= 1.0f;
		if (st->to_grid <= 0.0f)
		{
			st->to_grid += grid;
			st->slot++;

			unsigned ft = tg_choice(p[kFTime]);
			float slice_steps = (3u <= ft) ? k_ftime_steps[(unsigned)(roll(st) * 2.999f)] : k_ftime_steps[ft];
			unsigned slots = (unsigned)(slice_steps * 2.0f + 0.5f);		// 32nds per slice
			if (st->frz_left == 0  &&  (st->slot % slots) == 0u  &&  roll(st) < p[kFreeze])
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
				if (0u < reps  &&  len <= st->filled  &&  kFade * 4u < len)
				{
					st->frz_len = len;
					st->frz_src = st->pos - len;
					st->frz_t = 0;
					st->frz_left = len * reps;
				}
			}
			if (st->drop_left == 0  &&  roll(st) < 0.4f * p[kDrop])
				st->drop_left = (unsigned)(grid * (1.0f + (float)(int)(roll(st) * 4.0f * p[kDrop])));
		}

		for (unsigned c = 0; c < 2; c++)
			tg_line_write(&st->ring[c], st->pos, in[c]);

		// Stutter, faded in and out
		float x[2] = { in[0], in[1] };
		float frz_target = (0u < st->frz_left) ? 1.0f : 0.0f;
		st->frz_gain += tg_clamp(frz_target - st->frz_gain, -fade, fade);
		if (0.0f < st->frz_gain)
		{
			unsigned d = st->pos - (st->frz_src + st->frz_t % st->frz_len);
			for (unsigned c = 0; c < 2; c++)
			{
				float rep = tg_line_tap(&st->ring[c], st->pos, d, st->filled);
				x[c] += (rep - x[c]) * st->frz_gain;
			}
		}
		if (0u < st->frz_left)
		{
			st->frz_left--;
			st->frz_t++;
		}

		// Sample-rate reduction: hold a value for SRR frames
		st->hold_left -= 1.0f;
		unsigned take = (st->hold_left <= 0.0f);
		if (take)
			st->hold_left += hold;

		float drv = tg_ramp_next(&st->drive);
		float ring = tg_ramp_next(&st->ring_depth);
		float gain = 1.0f + 20.0f * drv * drv;
		float mod = 1.0f + ring * (tg_sin1(st->osc) - 1.0f);
		st->osc = tg_wrap(st->osc + osc_inc);

		float drop_target = (0u < st->drop_left) ? 0.0f : 1.0f;
		st->drop_gain += tg_clamp(drop_target - st->drop_gain, -fade, fade);
		if (0u < st->drop_left)
			st->drop_left--;

		float out[2];
		for (unsigned c = 0; c < 2; c++)
		{
			float y = (0.0f < drv) ? tg_sat(x[c] * gain) / (1.0f + 0.8f * drv) : x[c];
			if (take)
				st->held[c] = (bits < 15.5f) ? floorf(y * scale + 0.5f) / scale : y;
			y = st->held[c] * mod * st->drop_gain;
			out[c] = tg_safe(y);
		}
		blk->out_l[i] = out[0];
		blk->out_r[i] = out[1];

		st->pos++;
		if (st->filled < kRingFrames)
			st->filled++;
	}

	tg_ramp_end(&st->drive, p[kDrive]);
	tg_ramp_end(&st->ring_depth, p[kRing]);
}

const mp_fx_desc mp_crumble_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.crumble", "Crumble", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	kSRR, kBits,
	sizeof(crumble_state), 2u * kRingFrames * sizeof(short),
	crumble_init, crumble_reset, crumble_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_MULTI,
};

MP_FX_ENTRY(mp_crumble_desc);
