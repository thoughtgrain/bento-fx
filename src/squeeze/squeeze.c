//
//  squeeze.c
//  Squeeze: a stereo-linked compressor with a sidechain high-pass, so
//  heavy lows don't pump the whole mix.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  A peak detector (on a high-passed copy of the input) measures the level
//  in dB. Anything above Thresh is turned down by the Ratio; the gain change
//  moves at Attack and Release speeds. Makeup adds level back afterwards,
//  and Mix blends in the uncompressed sound (parallel compression).
//

#include "../tg_dsp.h"

enum { kThresh, kAttack, kRelease, kMakeup, kRatio, kSCHPF, kMix, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "thr",  "Thresh",  -48.0f, 0.0f,    -18.0f, mp_unit_db,      mp_curve_linear },
	{ "atk",  "Attack",  0.1f,   100.0f,  10.0f,  mp_unit_ms,      mp_curve_exp },
	{ "rel",  "Release", 10.0f,  2000.0f, 150.0f, mp_unit_ms,      mp_curve_exp },
	{ "mup",  "Makeup",  0.0f,   24.0f,   0.0f,   mp_unit_db,      mp_curve_linear },
	{ "rat",  "Ratio",   0.0f,   7.0f,    3.0f,   mp_unit_choice,  mp_curve_linear },
	{ "schp", "SC HPF",  20.0f,  500.0f,  20.0f,  mp_unit_hz,      mp_curve_exp },
	{ "mix",  "Mix",     0.0f,   1.0f,    1.0f,   mp_unit_percent, mp_curve_linear },
};

static const char* const k_ratio_names[] = { "1.5:1", "2:1", "3:1", "4:1", "6:1", "8:1", "16:1", "20:1" };
static const float k_ratios[] = { 1.5f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f, 16.0f, 20.0f };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, 0, k_ratio_names, 0, 0 };

typedef struct
{
	float		sample_rate;
	float		sc[2];			// Sidechain high-pass states
	float		gr;				// Gain reduction, dB (>= 0)
	tg_ramp		makeup, mix;
	unsigned	primed;
} squeeze_state;


static void squeeze_reset(void* state)
{
	squeeze_state* st = (squeeze_state*)state;
	float sr = st->sample_rate;
	memset(st, 0, sizeof(*st));
	st->sample_rate = sr;
}

static void squeeze_init(void* state, const mp_init_info* info)
{
	((squeeze_state*)state)->sample_rate = info->sample_rate;
	squeeze_reset(state);
}

static void squeeze_process(void* state, const mp_fx_block* blk)
{
	squeeze_state* st = (squeeze_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;

	unsigned r = tg_choice(p[kRatio]);
	if (7u < r)
		r = 7u;
	float slope = 1.0f - 1.0f / k_ratios[r];
	float thr = p[kThresh];
	float atk = tg_ms_coef(p[kAttack], st->sample_rate);
	float rel = tg_ms_coef(p[kRelease], st->sample_rate);
	float sc_coef = tg_onepole_coef(p[kSCHPF], st->sample_rate);
	tg_ramp_begin(&st->makeup, tg_db(p[kMakeup]), frames, st->primed);
	tg_ramp_begin(&st->mix, p[kMix], frames, st->primed);
	st->primed = 1;

	for (unsigned i = 0; i < frames; i++)
	{
		float in_l = blk->in_l[i];
		float in_r = blk->in_r[i];

		float dl = tg_hp1(&st->sc[0], in_l, sc_coef);
		float dr = tg_hp1(&st->sc[1], in_r, sc_coef);
		float level = fmaxf(fabsf(dl), fabsf(dr));
		float level_db = (level < 1e-5f) ? -100.0f : 8.6858896f * logf(level);		// 20 log10

		// Soft knee, 6 dB wide
		float over = level_db - thr;
		float want;
		if (over <= -3.0f)
			want = 0.0f;
		else if (over < 3.0f)
			want = slope * (over + 3.0f) * (over + 3.0f) / 12.0f;
		else
			want = slope * over;

		st->gr += (want - st->gr) * ((st->gr < want) ? atk : rel);
		float gain = tg_db(-st->gr) * tg_ramp_next(&st->makeup);
		float mix = tg_ramp_next(&st->mix);

		blk->out_l[i] = tg_safe(in_l + (in_l * gain - in_l) * mix);
		blk->out_r[i] = tg_safe(in_r + (in_r * gain - in_r) * mix);
	}

	tg_ramp_end(&st->makeup, tg_db(p[kMakeup]));
	tg_ramp_end(&st->mix, p[kMix]);
	st->sc[0] = tg_flush(st->sc[0]);
	st->sc[1] = tg_flush(st->sc[1]);
	st->gr = tg_flush(st->gr);
}

const mp_fx_desc mp_squeeze_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.squeeze", "Squeeze", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	kThresh, kMakeup,
	sizeof(squeeze_state), 0,
	squeeze_init, squeeze_reset, squeeze_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_COMPRESSOR,
};

MP_FX_ENTRY(mp_squeeze_desc);
