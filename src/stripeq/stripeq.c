//
//  stripeq.c
//  Strip EQ: a quick mixing-desk EQ. Low and high shelves, a sweepable
//  mid, high- and low-cut filters, and an output trim.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Each band is a biquad; coefficients are recomputed only when a knob moves,
//  and gains ramp so moves don't zipper. A band at 0 dB is skipped. The cut
//  filters are 12 dB/octave and are off at their extremes (20 Hz, 20 kHz).
//
//  1.2: the knobs glide: each block, the band settings move toward the
//  knobs (about 30 ms; frequencies on an octave scale) and the coefficients
//  follow, so a fast sweep is smooth instead of stepping. Drive adds a
//  console channel's soft saturation before the trim: unity for quiet
//  signals, rounding the peaks as it goes up.
//

#include "../tg_dsp.h"

enum { kLowGain, kLowFreq, kMidGain, kMidFreq, kMidQ, kHighGain, kHighFreq, kHPF, kLPF, kGain, kDrive, kPreset, kAmount, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "lowg",  "Low",    -15.0f,  15.0f,    0.0f,     mp_unit_db,   mp_curve_linear },
	{ "lowf",  "Low Hz", 30.0f,   500.0f,   100.0f,   mp_unit_hz,   mp_curve_exp },
	{ "midg",  "Mid",    -15.0f,  15.0f,    0.0f,     mp_unit_db,   mp_curve_linear },
	{ "midf",  "Mid Hz", 150.0f,  8000.0f,  1000.0f,  mp_unit_hz,   mp_curve_exp },
	{ "midq",  "Mid Q",  0.3f,    4.0f,     0.8f,     mp_unit_none, mp_curve_exp },
	{ "highg", "High",   -15.0f,  15.0f,    0.0f,     mp_unit_db,   mp_curve_linear },
	{ "highf", "High Hz", 1500.0f, 16000.0f, 8000.0f, mp_unit_hz,   mp_curve_exp },
	{ "hpf",   "HPF",    20.0f,   1000.0f,  20.0f,    mp_unit_hz,   mp_curve_exp },
	{ "lpf",   "LPF",    1000.0f, 20000.0f, 20000.0f, mp_unit_hz,   mp_curve_exp },
	{ "gain",  "Gain",   -18.0f,  12.0f,    0.0f,     mp_unit_db,   mp_curve_linear },
	{ "drive", "Drive",  0.0f,    1.0f,     0.0f,     mp_unit_percent, mp_curve_linear },
	{ "preset", "Preset", 0.0f,   8.0f,     1.0f,     mp_unit_choice, mp_curve_linear },
	{ "pamt",  "Amount", 0.0f,    1.0f,     1.0f,     mp_unit_percent, mp_curve_linear },
};

// Presets: a curve laid on top of the knobs (the bento owns the knobs, so a
// preset can't move them). Its gains add to Low, Mid and High at the knobs'
// frequencies, and its high- and low-pass narrow the band (whichever of the
// preset's and the knob's is tighter wins). Amount scales it all: 0 is the
// knobs alone, 100% the full preset.
typedef struct { float low, mid, high, hpf, lpf, makeup; } eq_preset;
static const char* const k_preset_names[] =
	{ "Off", "Smile", "Warm", "Bright", "Air", "Loudness", "Clean", "Radio", "Telephone" };
static const eq_preset k_presets[] =
{
	// Low   Mid    High   HPF     LPF       Level (makes up most of the level the curve adds or takes)
	{  0.0f,  0.0f,  0.0f,  20.0f, 20000.0f,  0.0f },	// Off
	{  4.0f, -2.0f,  4.0f,  20.0f, 20000.0f, -2.0f },	// Smile: fuller lows and highs, a little less middle
	{  3.0f,  1.0f, -3.0f,  20.0f, 20000.0f, -1.5f },	// Warm
	{ -1.0f,  0.0f,  5.0f,  20.0f, 20000.0f,  0.0f },	// Bright
	{  0.0f,  0.0f,  6.0f,  20.0f, 20000.0f, -0.5f },	// Air
	{  6.0f,  0.0f,  4.0f,  20.0f, 20000.0f, -3.5f },	// Loudness: the old hi-fi button
	{  0.0f,  0.0f,  0.0f,  80.0f, 20000.0f,  0.0f },	// Clean: rumble out below 80 Hz
	{ -3.0f,  3.0f, -6.0f, 150.0f,  5000.0f,  3.5f },	// Radio
	{ -6.0f,  5.0f, -6.0f, 400.0f,  3400.0f,  3.5f },	// Telephone
};
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, k_preset_names, 0 };

// The knobs with the preset applied (into eff)
static void apply_preset(float* eff)
{
	unsigned i = tg_choice(eff[kPreset]);
	if (i == 0u  ||  8u < i)
		return;
	const eq_preset* pr = &k_presets[i];
	float a = tg_clamp(eff[kAmount], 0.0f, 1.0f);
	eff[kLowGain] = tg_clamp(eff[kLowGain] + a * pr->low, -15.0f, 15.0f);
	eff[kMidGain] = tg_clamp(eff[kMidGain] + a * pr->mid, -15.0f, 15.0f);
	eff[kHighGain] = tg_clamp(eff[kHighGain] + a * pr->high, -15.0f, 15.0f);
	// The filters slide from wide open toward the preset's corner, in octaves
	if (20.0f < pr->hpf)
		eff[kHPF] = fmaxf(eff[kHPF], 20.0f * tg_pow2(a * tg_log2(pr->hpf / 20.0f)));
	if (pr->lpf < 20000.0f)
		eff[kLPF] = fminf(eff[kLPF], 20000.0f * tg_pow2(a * tg_log2(pr->lpf / 20000.0f)));
	eff[kGain] += a * pr->makeup;
}

#define kSmoothed	kGain			// Params before Gain are smoothed (Gain ramps on its own)
// Which of them are frequencies (smoothed on an octave scale)
static const unsigned char k_is_freq[kSmoothed] = { 0, 1, 0, 1, 1, 0, 1, 1, 1 };

enum { band_low, band_mid, band_high, band_hpf, band_lpf, kBands };

typedef struct
{
	float		sample_rate;
	tg_bq		f[kBands];
	tg_bq_state	s[kBands][2];
	unsigned	on[kBands];
	tg_ramp		gain;
	unsigned	primed;
	float		sm[kSmoothed];	// The settings the bands are at (log2 for frequencies and Q)
} stripeq_state;


static void set_bands(stripeq_state* st, const float* p)
{
	float sr = st->sample_rate;
	tg_bq_set(&st->f[band_low], tg_bq_lowshelf, p[kLowFreq], 0.707f, p[kLowGain], sr);
	tg_bq_set(&st->f[band_mid], tg_bq_peak, p[kMidFreq], p[kMidQ], p[kMidGain], sr);
	tg_bq_set(&st->f[band_high], tg_bq_highshelf, p[kHighFreq], 0.707f, p[kHighGain], sr);
	tg_bq_set(&st->f[band_hpf], tg_bq_highpass, p[kHPF], 0.707f, 0.0f, sr);
	tg_bq_set(&st->f[band_lpf], tg_bq_lowpass, p[kLPF], 0.707f, 0.0f, sr);

	unsigned on[kBands] =
	{
		fabsf(p[kLowGain]) > 0.05f, fabsf(p[kMidGain]) > 0.05f, fabsf(p[kHighGain]) > 0.05f,
		p[kHPF] > 20.5f, p[kLPF] < 19900.0f
	};
	for (unsigned b = 0; b < kBands; b++)
	{
		if (on[b]  &&  !st->on[b])
			st->s[b][0].z1 = st->s[b][0].z2 = st->s[b][1].z1 = st->s[b][1].z2 = 0.0f;
		st->on[b] = on[b];
	}
}

static void stripeq_reset(void* state)
{
	stripeq_state* st = (stripeq_state*)state;
	float sr = st->sample_rate;
	memset(st, 0, sizeof(*st));
	st->sample_rate = sr;
}

static void stripeq_init(void* state, const mp_init_info* info)
{
	((stripeq_state*)state)->sample_rate = info->sample_rate;
	stripeq_reset(state);
}

static void stripeq_process(void* state, const mp_fx_block* blk)
{
	stripeq_state* st = (stripeq_state*)state;
	float eff[kParamCount];
	memcpy(eff, blk->params, sizeof(eff));
	apply_preset(eff);
	const float* p = eff;
	unsigned frames = blk->frames;

	// Glide the settings toward the knobs (about 30 ms) and recompute while
	// they move; frequencies and Q glide in octaves
	float k = 1.0f - expf(-(float)frames / (0.03f * st->sample_rate));
	unsigned moving = !st->primed;
	float now[kParamCount];
	for (unsigned i = 0; i < kSmoothed; i++)
	{
		float target = k_is_freq[i] ? tg_log2(p[i]) : p[i];
		if (!st->primed)
			st->sm[i] = target;
		float d = target - st->sm[i];
		if (fabsf(d) > 1e-4f)
		{
			st->sm[i] += (fabsf(d) < 2e-3f) ? d : d * k;
			moving = 1;
		}
		now[i] = k_is_freq[i] ? tg_pow2(st->sm[i]) : st->sm[i];
	}
	if (moving)
		set_bands(st, now);
	tg_ramp_begin(&st->gain, tg_db(p[kGain]), frames, st->primed);
	st->primed = 1;

	// Band by band over the whole block (in place in the output), then the trim
	float* out_l = blk->out_l;
	float* out_r = blk->out_r;
	if (out_l != blk->in_l)
		memcpy(out_l, blk->in_l, frames * sizeof(float));
	if (out_r != blk->in_r)
		memcpy(out_r, blk->in_r, frames * sizeof(float));
	tg_bq_bands(st->f, st->s, st->on, kBands, out_l, out_r, frames);
	float g = st->gain.value, g_step = st->gain.step;
	float drive = p[kDrive];
	if (0.0f < drive)
	{
		// Unity for small signals: tg_sat_soft(x d) / d
		float dg = 1.0f + 2.0f * drive, inv = 1.0f / dg;
		for (unsigned i = 0; i < frames; i++)
		{
			out_l[i] = tg_safe(tg_sat_soft(out_l[i] * dg) * inv * g);
			out_r[i] = tg_safe(tg_sat_soft(out_r[i] * dg) * inv * g);
			g += g_step;
		}
	}
	else
		for (unsigned i = 0; i < frames; i++)
		{
			out_l[i] = tg_safe(out_l[i] * g);
			out_r[i] = tg_safe(out_r[i] * g);
			g += g_step;
		}
	tg_ramp_end(&st->gain, tg_db(p[kGain]));
}

const mp_fx_desc mp_stripeq_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.stripeq", "Strip EQ", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kMidFreq, kMidGain,
	sizeof(stripeq_state), 0,
	stripeq_init, stripeq_reset, stripeq_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_EQ,
};

MP_FX_ENTRY(mp_stripeq_desc);
