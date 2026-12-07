//
//  bandstack.c
//  Band Stack: eight bands, each with its own level. A low shelf at the
//  bottom, six bells, a high shelf on top. All at 100% is exactly the dry
//  sound; pull bands down to carve, or leave one or two up for telephone,
//  radio and vocoder-ish tones.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  The bands are filters in series, each cutting its part of the spectrum
//  by up to 40 dB as its level goes down (a level maps to dB, so 50% is
//  -6 dB). In series, rather than side by side, they can't cancel each
//  other where they overlap, so 100% everywhere is perfectly flat. They sit
//  about 0.9 octave apart (60 Hz .. 5 kHz) and Shift moves them all
//  together, an octave down or up. A band's coefficients are recomputed
//  only when its level or Shift moves; a band at 100% is skipped.
//

#include "../tg_dsp.h"

#define kBands	8

enum { kB1, kB2, kB3, kB4, kB5, kB6, kB7, kB8, kShift, kMix, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "b1",    "60",    0.0f, 1.0f, 1.0f, mp_unit_percent, mp_curve_linear },
	{ "b2",    "115",   0.0f, 1.0f, 1.0f, mp_unit_percent, mp_curve_linear },
	{ "b3",    "215",   0.0f, 1.0f, 1.0f, mp_unit_percent, mp_curve_linear },
	{ "b4",    "400",   0.0f, 1.0f, 1.0f, mp_unit_percent, mp_curve_linear },
	{ "b5",    "750",   0.0f, 1.0f, 1.0f, mp_unit_percent, mp_curve_linear },
	{ "b6",    "1.4k",  0.0f, 1.0f, 1.0f, mp_unit_percent, mp_curve_linear },
	{ "b7",    "2.6k",  0.0f, 1.0f, 1.0f, mp_unit_percent, mp_curve_linear },
	{ "b8",    "5k",    0.0f, 1.0f, 1.0f, mp_unit_percent, mp_curve_linear },
	{ "shift", "Shift", -1.0f, 1.0f, 0.0f, mp_unit_none,   mp_curve_linear },	// Octaves
	{ "mix",   "Mix",   0.0f, 1.0f, 1.0f, mp_unit_percent, mp_curve_linear },
};

// Centers in Hz; the first is a low-pass, the last a high-pass
static const float k_centers[kBands] = { 60.0f, 115.0f, 215.0f, 400.0f, 750.0f, 1400.0f, 2600.0f, 5000.0f };

typedef struct
{
	float		sample_rate;
	tg_bq		f[kBands];
	tg_bq_state	s[kBands][2];
	float		level[kBands];		// The levels the filters were set for
	unsigned	on[kBands];
	tg_ramp		mix;
	float		shift;
	unsigned	primed;
} bandstack_state;


static void set_band(bandstack_state* st, unsigned b, float level, float shift)
{
	float hz = k_centers[b] * tg_exp2(shift);
	float gain_db = 20.0f * log10f(tg_clamp(level, 0.01f, 1.0f));		// 0 dB .. -40 dB
	unsigned type = (b == 0) ? tg_bq_lowshelf : (b == kBands - 1u) ? tg_bq_highshelf : tg_bq_peak;
	float q = (b == 0  ||  b == kBands - 1u) ? 0.6f : 1.4f;
	tg_bq_set(&st->f[b], type, hz, q, gain_db, st->sample_rate);
	unsigned on = (level < 0.999f);
	if (on  &&  !st->on[b])
		st->s[b][0].z1 = st->s[b][0].z2 = st->s[b][1].z1 = st->s[b][1].z2 = 0.0f;
	st->on[b] = on;
	st->level[b] = level;
}

static void bandstack_reset(void* state)
{
	bandstack_state* st = (bandstack_state*)state;
	float sr = st->sample_rate;
	memset(st, 0, sizeof(*st));
	st->sample_rate = sr;
}

static void bandstack_init(void* state, const mp_init_info* info)
{
	((bandstack_state*)state)->sample_rate = info->sample_rate;
	bandstack_reset(state);
}

static void bandstack_process(void* state, const mp_fx_block* blk)
{
	bandstack_state* st = (bandstack_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;

	unsigned all = (!st->primed  ||  p[kShift] != st->shift);
	for (unsigned b = 0; b < kBands; b++)
		if (all  ||  p[kB1 + b] != st->level[b])
			set_band(st, b, p[kB1 + b], p[kShift]);
	st->shift = p[kShift];
	tg_ramp_begin(&st->mix, p[kMix], frames, st->primed);
	st->primed = 1;

	// In chunks of 32 frames: copy, run each active band over the chunk
	// (coefficients and state in registers), then mix with the dry signal
	float mix = st->mix.value, mix_step = st->mix.step;
	for (unsigned i0 = 0; i0 < frames; i0 += 32u)
	{
		unsigned n = (frames - i0 < 32u) ? frames - i0 : 32u;
		float wl[32], wr[32];
		memcpy(wl, blk->in_l + i0, n * sizeof(float));
		memcpy(wr, blk->in_r + i0, n * sizeof(float));
		tg_bq_bands(st->f, st->s, st->on, kBands, wl, wr, n);
		for (unsigned j = 0; j < n; j++)
		{
			float in_l = blk->in_l[i0 + j], in_r = blk->in_r[i0 + j];
			blk->out_l[i0 + j] = tg_safe(in_l + (wl[j] - in_l) * mix);
			blk->out_r[i0 + j] = tg_safe(in_r + (wr[j] - in_r) * mix);
			mix += mix_step;
		}
	}
	tg_ramp_end(&st->mix, p[kMix]);
}

const mp_fx_desc mp_bandstack_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.bandstack", "Band Stack", MP_VERSION(1, 1, 0),
	kParamCount, k_params,
	kShift, kMix,
	sizeof(bandstack_state), 0,
	bandstack_init, bandstack_reset, bandstack_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	0, "Thoughtgrain", MP_CATEGORY_FILTER,
};

MP_FX_ENTRY(mp_bandstack_desc);
