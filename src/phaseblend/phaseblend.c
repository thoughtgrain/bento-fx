//
//  phaseblend.c
//  Phase Blend: a phaser that blends between four and six stages, with an
//  LFO that morphs from a falling ramp through a triangle to a rising ramp.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Six first-order allpass stages per channel. The output after stage four
//  and after stage six are mixed by Stages, then mixed with the dry signal:
//  four stages give two notches, six give three. Lag offsets the right
//  channel's LFO for stereo motion. The allpass coefficients are updated
//  every 16 frames, which is smooth at any LFO speed here.
//

#include "../tg_dsp.h"

#define kStages		6
#define kSubBlock	16u

enum { kSpeed, kDepth, kShape, kLag, kFreq, kFeedback, kStageMix, kMix, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "speed",  "Speed",  0.02f,  10.0f,   0.4f,   mp_unit_hz,      mp_curve_exp },
	{ "depth",  "Depth",  0.0f,   1.0f,    0.6f,   mp_unit_percent, mp_curve_linear },
	{ "shape",  "Shape",  -1.0f,  1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },	// -100% falling, 0 triangle, +100% rising
	{ "lag",    "Lag",    0.0f,   1.0f,    0.25f,  mp_unit_percent, mp_curve_linear },
	{ "freq",   "Freq",   80.0f,  8000.0f, 700.0f, mp_unit_hz,      mp_curve_exp },
	{ "fdbk",   "Fdbk",   -0.9f,  0.9f,    0.4f,   mp_unit_percent, mp_curve_linear },
	{ "stages", "Stages", 0.0f,   1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },	// 0 = four, 100% = six
	{ "mix",    "Mix",    0.0f,   1.0f,    0.5f,   mp_unit_percent, mp_curve_linear },
};

typedef struct
{
	float		sample_rate;
	float		phase;
	float		z[2][kStages];		// Allpass states
	float		fb[2];
	float		a[2];				// Allpass coefficient per channel
	tg_ramp		mix;
	unsigned	primed;
} phaseblend_state;


static void phaseblend_reset(void* state)
{
	phaseblend_state* st = (phaseblend_state*)state;
	float sr = st->sample_rate;
	memset(st, 0, sizeof(*st));
	st->sample_rate = sr;
}

static void phaseblend_init(void* state, const mp_init_info* info)
{
	((phaseblend_state*)state)->sample_rate = info->sample_rate;
	phaseblend_reset(state);
}

// The LFO: 0..1, a ramp down (skew -1), triangle (0) or ramp up (+1)
static float shaped_lfo(float ph, float shape)
{
	float peak = 0.5f + 0.5f * shape;		// Where the wave tops out
	if (peak < 0.001f)
		return 1.0f - ph;
	if (0.999f < peak)
		return ph;
	return (ph < peak) ? ph / peak : (1.0f - ph) / (1.0f - peak);
}

static float coef(float hz, float sample_rate)
{
	float t = tanf(TG_PI * tg_clamp(hz, 20.0f, 0.45f * sample_rate) / sample_rate);
	return (t - 1.0f) / (t + 1.0f);
}

static void phaseblend_process(void* state, const mp_fx_block* blk)
{
	phaseblend_state* st = (phaseblend_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;
	float inc = p[kSpeed] / st->sample_rate;
	float fbk = p[kFeedback];
	float six = p[kStageMix];
	tg_ramp_begin(&st->mix, p[kMix], frames, st->primed);
	st->primed = 1;

	for (unsigned i = 0; i < frames; i++)
	{
		if (i % kSubBlock == 0u)
		{
			for (unsigned c = 0; c < 2; c++)
			{
				float ph = tg_wrap(st->phase + (c ? 0.5f * p[kLag] : 0.0f));
				float lfo = shaped_lfo(ph, p[kShape]) - 0.5f;		// -0.5..0.5
				st->a[c] = coef(p[kFreq] * tg_exp2(4.0f * p[kDepth] * lfo), st->sample_rate);
			}
		}

		float in[2] = { blk->in_l[i], blk->in_r[i] };
		float out[2];
		float mix = tg_ramp_next(&st->mix);
		for (unsigned c = 0; c < 2; c++)
		{
			float a = st->a[c];
			float x = in[c] + fbk * st->fb[c];
			float four = 0.0f;
			for (unsigned s = 0; s < kStages; s++)
			{
				// First-order allpass: y = a x + z; z = x - a y
				float y = a * x + st->z[c][s];
				st->z[c][s] = x - a * y;
				x = y;
				if (s == 3u)
					four = x;
			}
			float wet = four + (x - four) * six;
			st->fb[c] = tg_sat(wet);
			// Mix 50% is the classic phaser: equal dry and phased
			out[c] = tg_safe(in[c] + (wet - in[c]) * mix);
		}
		blk->out_l[i] = out[0];
		blk->out_r[i] = out[1];
		st->phase = tg_wrap(st->phase + inc);
	}

	tg_ramp_end(&st->mix, p[kMix]);
	for (unsigned c = 0; c < 2; c++)
	{
		st->fb[c] = tg_flush(st->fb[c]);
		for (unsigned s = 0; s < kStages; s++)
			st->z[c][s] = tg_flush(st->z[c][s]);
	}
}

const mp_fx_desc mp_phaseblend_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.phaseblend", "Phase Blend", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	kSpeed, kFeedback,
	sizeof(phaseblend_state), 0,
	phaseblend_init, phaseblend_reset, phaseblend_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	0, "Thoughtgrain", MP_CATEGORY_MULTI,
};

MP_FX_ENTRY(mp_phaseblend_desc);
