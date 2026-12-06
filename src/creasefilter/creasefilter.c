//
//  creasefilter.c
//  Crease Filter: a wavefolder between a high-pass and a resonant
//  multimode filter, with distortion after it.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Signal path: In level -> high-pass -> sine wavefolder (Fold) -> Out level
//  -> filter (Type, Freq, Reso) -> distortion (Dist). The folder bends peaks
//  back on themselves, adding bright overtones that the filter then shapes.
//

#include "../tg_dsp.h"

enum { kInLevel, kHPF, kFold, kOutLevel, kFreq, kReso, kType, kDist, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "inlev",  "In Lvl",  -12.0f, 18.0f,    0.0f,    mp_unit_db,      mp_curve_linear },
	{ "hp",     "HP",      20.0f,  2000.0f,  20.0f,   mp_unit_hz,      mp_curve_exp },
	{ "fold",   "Fold",    0.0f,   1.0f,     0.3f,    mp_unit_percent, mp_curve_linear },
	{ "outlev", "Out Lvl", -24.0f, 6.0f,     -3.0f,   mp_unit_db,      mp_curve_linear },
	{ "freq",   "Freq",    20.0f,  20000.0f, 3000.0f, mp_unit_hz,      mp_curve_exp },
	{ "reso",   "Reso",    0.0f,   1.0f,     0.2f,    mp_unit_percent, mp_curve_linear },
	{ "type",   "Type",    0.0f,   7.0f,     0.0f,    mp_unit_choice,  mp_curve_linear },
	{ "dist",   "Dist",    0.0f,   1.0f,     0.0f,    mp_unit_percent, mp_curve_linear },
};

static const char* const k_type_names[] = { "LP 4", "LP 2", "BP 2", "HP 2", "LP Notch", "Notch", "Two Notch", "Off" };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, 0, 0, 0, k_type_names, 0 };

enum { type_lp4, type_lp2, type_bp2, type_hp2, type_lpnotch, type_notch, type_twonotch, type_off };

typedef struct
{
	float		sample_rate;
	float		hp[2];
	tg_svf		a[2], b[2];
	tg_ramp		in_gain, out_gain, fold, dist;
	unsigned	primed;
} creasefilter_state;


static void creasefilter_reset(void* state)
{
	creasefilter_state* st = (creasefilter_state*)state;
	float sr = st->sample_rate;
	memset(st, 0, sizeof(*st));
	st->sample_rate = sr;
}

static void creasefilter_init(void* state, const mp_init_info* info)
{
	((creasefilter_state*)state)->sample_rate = info->sample_rate;
	creasefilter_reset(state);
}

// Sine folder: sin(pi/2 * x * drive), which folds back past +-1
static float fold(float x, float amount)
{
	float drive = 1.0f + 7.0f * amount;
	float ph = 0.25f * x * drive;			// sin(2 pi ph) = sin(pi/2 * x * drive)
	ph = tg_wrap(ph);
	float folded = tg_sin1(ph);
	// Blend in, so Fold 0 is clean,
	// and turned down as it folds harder, since folding pushes toward full scale
	float blend = (amount < 0.1f) ? amount * 10.0f : 1.0f;
	return (x + (folded - x) * blend) / (1.0f + 2.0f * amount);
}

static void creasefilter_process(void* state, const mp_fx_block* blk)
{
	creasefilter_state* st = (creasefilter_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;

	tg_ramp_begin(&st->in_gain, tg_db(p[kInLevel]), frames, st->primed);
	tg_ramp_begin(&st->out_gain, tg_db(p[kOutLevel]), frames, st->primed);
	tg_ramp_begin(&st->fold, p[kFold], frames, st->primed);
	tg_ramp_begin(&st->dist, p[kDist], frames, st->primed);
	st->primed = 1;

	float hp_coef = tg_onepole_coef(p[kHPF], st->sample_rate);
	unsigned type = tg_choice(p[kType]);
	float g = tg_svf_g(p[kFreq], st->sample_rate);
	float g2 = tg_svf_g(p[kFreq] * 2.0f, st->sample_rate);
	float k = 2.0f - 1.9f * p[kReso];

	for (unsigned i = 0; i < frames; i++)
	{
		float in[2] = { blk->in_l[i], blk->in_r[i] };
		float out[2];
		float ig = tg_ramp_next(&st->in_gain);
		float og = tg_ramp_next(&st->out_gain);
		float fd = tg_ramp_next(&st->fold);
		float ds = tg_ramp_next(&st->dist);
		for (unsigned c = 0; c < 2; c++)
		{
			float x = tg_hp1(&st->hp[c], in[c] * ig, hp_coef);
			x = fold(x, fd) * og;

			tg_svf_out o, o2;
			switch (type)
			{
				case type_lp4:
					o = tg_svf_run(&st->a[c], x, g, 1.414f);
					x = tg_svf_run(&st->b[c], o.lp, g, k).lp;
					break;
				case type_lp2:
					x = tg_svf_run(&st->a[c], x, g, k).lp;
					break;
				case type_bp2:
					x = k * tg_svf_run(&st->a[c], x, g, k).bp;
					break;
				case type_hp2:
					x = tg_svf_run(&st->a[c], x, g, k).hp;
					break;
				case type_lpnotch:		// Low-pass with a notch an octave above
					o = tg_svf_run(&st->a[c], x, g, k);
					o2 = tg_svf_run(&st->b[c], o.lp, g2, 1.0f);
					x = o2.lp + o2.hp;
					break;
				case type_notch:
					o = tg_svf_run(&st->a[c], x, g, k + 0.3f);
					x = o.lp + o.hp;
					break;
				case type_twonotch:		// Notches at Freq and an octave up
					o = tg_svf_run(&st->a[c], x, g, k + 0.3f);
					o2 = tg_svf_run(&st->b[c], o.lp + o.hp, g2, k + 0.3f);
					x = o2.lp + o2.hp;
					break;
				default:
					break;
			}

			// Distortion: blend toward a hard-driven saturator
			float driven = tg_sat(x * (1.0f + 9.0f * ds));
			out[c] = tg_safe(x + (driven - x) * ds);
		}
		blk->out_l[i] = out[0];
		blk->out_r[i] = out[1];
	}

	tg_ramp_end(&st->in_gain, tg_db(p[kInLevel]));
	tg_ramp_end(&st->out_gain, tg_db(p[kOutLevel]));
	tg_ramp_end(&st->fold, p[kFold]);
	tg_ramp_end(&st->dist, p[kDist]);
	for (unsigned c = 0; c < 2; c++)
	{
		st->hp[c] = tg_flush(st->hp[c]);
		tg_svf_flush(&st->a[c]);
		tg_svf_flush(&st->b[c]);
	}
}

const mp_fx_desc mp_creasefilter_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.creasefilter", "Crease Filter", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	kFold, kFreq,
	sizeof(creasefilter_state), 0,
	creasefilter_init, creasefilter_reset, creasefilter_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_FILTER,
};

MP_FX_ENTRY(mp_creasefilter_desc);
