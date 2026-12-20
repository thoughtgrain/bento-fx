//
//  precisioneq.c
//  Precision EQ: a four-band parametric EQ for detailed work. Every band
//  has frequency, gain and Q; the outer bands can also be shelves or cuts.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Band 1: Bell, Low Shelf or High-pass. Bands 2 and 3: Bell. Band 4: Bell,
//  High Shelf or Low-pass. For the cut types, Q shapes the corner (0.7 is
//  flat; higher adds a bump) and Gain is ignored. A bell or shelf at 0 dB is
//  skipped, so an unused band costs nothing.
//

#include "../tg_dsp.h"

#define kBands	4

enum { kPreset, kType1, kFreq1, kGain1, kQ1, kFreq2, kGain2, kQ2, kFreq3, kGain3, kQ3, kType4, kFreq4, kGain4, kQ4, kOutput, kAmount, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "preset", "Preset", 0.0f,   8.0f,     2.0f,     mp_unit_choice, mp_curve_linear },
	{ "type1", "1 Type", 0.0f,    2.0f,     0.0f,     mp_unit_choice, mp_curve_linear },
	{ "freq1", "1 Freq", 20.0f,   20000.0f, 80.0f,    mp_unit_hz,     mp_curve_exp },
	{ "gain1", "1 Gain", -18.0f,  18.0f,    0.0f,     mp_unit_db,     mp_curve_linear },
	{ "q1",    "1 Q",    0.2f,    16.0f,    0.7f,     mp_unit_none,   mp_curve_exp },
	{ "freq2", "2 Freq", 20.0f,   20000.0f, 400.0f,   mp_unit_hz,     mp_curve_exp },
	{ "gain2", "2 Gain", -18.0f,  18.0f,    0.0f,     mp_unit_db,     mp_curve_linear },
	{ "q2",    "2 Q",    0.2f,    16.0f,    1.0f,     mp_unit_none,   mp_curve_exp },
	{ "freq3", "3 Freq", 20.0f,   20000.0f, 2500.0f,  mp_unit_hz,     mp_curve_exp },
	{ "gain3", "3 Gain", -18.0f,  18.0f,    0.0f,     mp_unit_db,     mp_curve_linear },
	{ "q3",    "3 Q",    0.2f,    16.0f,    1.0f,     mp_unit_none,   mp_curve_exp },
	{ "type4", "4 Type", 0.0f,    2.0f,     0.0f,     mp_unit_choice, mp_curve_linear },
	{ "freq4", "4 Freq", 20.0f,   20000.0f, 9000.0f,  mp_unit_hz,     mp_curve_exp },
	{ "gain4", "4 Gain", -18.0f,  18.0f,    0.0f,     mp_unit_db,     mp_curve_linear },
	{ "q4",    "4 Q",    0.2f,    16.0f,    0.7f,     mp_unit_none,   mp_curve_exp },
	{ "out",   "Output", -18.0f,  12.0f,    0.0f,     mp_unit_db,     mp_curve_linear },
	{ "pamt",  "Amount", 0.0f,    1.0f,     1.0f,     mp_unit_percent, mp_curve_linear },	// How much of the preset
};

// Presets: a curve laid on top of the knobs (the bento owns the knobs, so a
// preset can't move them). Its four gains add to the four bands' gains, at
// whatever frequency each band is set to (80 Hz, 400 Hz, 2.5 kHz and 9 kHz
// by default, where these curves are aimed). Amount scales it: 0 is the
// knobs alone, 100% the full preset (it's back in 1.3, after the 16-control
// cap took it out).
static const char* const k_preset_names[] =
	{ "Off", "Smile", "Warm", "Bright", "Presence", "Mud Cut", "Air", "Bass Boost", "De-harsh" };
static const float k_presets[][4] =
{
	{  0.0f,  0.0f,  0.0f,  0.0f },		// Off
	{  4.0f, -2.0f,  0.0f,  4.0f },		// Smile
	{  3.0f,  1.0f, -2.0f, -3.0f },		// Warm
	{ -1.0f,  0.0f,  2.0f,  5.0f },		// Bright
	{  0.0f, -1.0f,  4.0f,  1.0f },		// Presence: forward, for vocals and leads
	{  0.0f, -5.0f,  0.0f,  0.0f },		// Mud Cut
	{  0.0f,  0.0f,  1.0f,  6.0f },		// Air
	{  6.0f,  0.0f,  0.0f,  0.0f },		// Bass Boost
	{  0.0f,  0.0f, -5.0f, -1.0f },		// De-harsh: takes the edge off
};

// The knobs with the preset applied (into eff)
static void apply_preset(float* eff)
{
	unsigned i = tg_choice(eff[kPreset]);
	if (i == 0u  ||  8u < i)
		return;
	float a = tg_clamp(eff[kAmount], 0.0f, 1.0f);
	static const unsigned char k_gains[4] = { kGain1, kGain2, kGain3, kGain4 };
	for (unsigned b = 0; b < 4; b++)
		eff[k_gains[b]] = tg_clamp(eff[k_gains[b]] + a * k_presets[i][b], -18.0f, 18.0f);
}

// How each param glides: 0 not at all (the types, and Output, which ramps
// on its own), 1 linearly (gains), 2 on an octave scale (frequencies, Q)
static const unsigned char k_glide[kParamCount] = { 0, 0, 2, 1, 2, 2, 1, 2, 2, 1, 2, 0, 2, 1, 2, 0, 0 };

static const char* const k_low_types[] = { "Bell", "Low Shelf", "High-pass" };
static const char* const k_high_types[] = { "Bell", "High Shelf", "Low-pass" };
static const char* const* const k_choices[kParamCount] =
{ k_preset_names, k_low_types, 0, 0, 0, 0, 0, 0, 0, 0, 0, k_high_types, 0, 0, 0, 0, 0 };

typedef struct
{
	float		sample_rate;
	tg_bq		f[kBands];
	tg_bq_state	s[kBands][2];
	unsigned	on[kBands];
	tg_ramp		out;
	unsigned	primed;
	float		sm[kParamCount];	// The settings the bands are at (log2 for frequencies and Q)
} precisioneq_state;


static void set_band(precisioneq_state* st, unsigned b, unsigned type, float freq, float gain, float q)
{
	unsigned on = (type == tg_bq_highpass  ||  type == tg_bq_lowpass  ||  0.05f < fabsf(gain));
	// Shelves sound best with a gentle slope; map Q to the shelf's
	if (type == tg_bq_lowshelf  ||  type == tg_bq_highshelf)
		q = tg_clamp(q, 0.3f, 2.0f);
	tg_bq_set(&st->f[b], type, freq, q, gain, st->sample_rate);
	if (on  &&  !st->on[b])
		st->s[b][0].z1 = st->s[b][0].z2 = st->s[b][1].z1 = st->s[b][1].z2 = 0.0f;
	st->on[b] = on;
}

static void set_bands(precisioneq_state* st, const float* p)
{
	static const unsigned low_map[3] = { tg_bq_peak, tg_bq_lowshelf, tg_bq_highpass };
	static const unsigned high_map[3] = { tg_bq_peak, tg_bq_highshelf, tg_bq_lowpass };
	unsigned t1 = tg_choice(p[kType1]);
	unsigned t4 = tg_choice(p[kType4]);
	set_band(st, 0, low_map[t1 < 3u ? t1 : 0u], p[kFreq1], p[kGain1], p[kQ1]);
	set_band(st, 1, tg_bq_peak, p[kFreq2], p[kGain2], p[kQ2]);
	set_band(st, 2, tg_bq_peak, p[kFreq3], p[kGain3], p[kQ3]);
	set_band(st, 3, high_map[t4 < 3u ? t4 : 0u], p[kFreq4], p[kGain4], p[kQ4]);
}

static void precisioneq_reset(void* state)
{
	precisioneq_state* st = (precisioneq_state*)state;
	float sr = st->sample_rate;
	memset(st, 0, sizeof(*st));
	st->sample_rate = sr;
}

static void precisioneq_init(void* state, const mp_init_info* info)
{
	TG_HELLO(info, "Precision EQ 1.2.0");
	((precisioneq_state*)state)->sample_rate = info->sample_rate;
	precisioneq_reset(state);
}

static void precisioneq_process(void* state, const mp_fx_block* blk)
{
	precisioneq_state* st = (precisioneq_state*)state;
	float eff[kParamCount];
	memcpy(eff, blk->params, sizeof(eff));
	apply_preset(eff);
	const float* p = eff;
	unsigned frames = blk->frames;

	// Glide the settings toward the knobs (about 30 ms) and recompute while
	// they move, so a fast sweep is smooth instead of stepping
	float k = 1.0f - expf(-(float)frames / (0.03f * st->sample_rate));
	unsigned moving = !st->primed;
	float now[kParamCount];
	for (unsigned i = 0; i < kParamCount; i++)
	{
		if (k_glide[i] == 0u)
		{
			if (st->primed  &&  p[i] != st->sm[i])
				moving = 1;
			now[i] = st->sm[i] = p[i];
			continue;
		}
		float target = (k_glide[i] == 2u) ? tg_log2(p[i]) : p[i];
		if (!st->primed)
			st->sm[i] = target;
		float d = target - st->sm[i];
		if (fabsf(d) > 1e-4f)
		{
			st->sm[i] += (fabsf(d) < 2e-3f) ? d : d * k;
			moving = 1;
		}
		now[i] = (k_glide[i] == 2u) ? tg_pow2(st->sm[i]) : st->sm[i];
	}
	if (moving)
		set_bands(st, now);
	tg_ramp_begin(&st->out, tg_db(p[kOutput]), frames, st->primed);
	st->primed = 1;

	// Band by band over the whole block (in place in the output), then the trim
	float* out_l = blk->out_l;
	float* out_r = blk->out_r;
	if (out_l != blk->in_l)
		memcpy(out_l, blk->in_l, frames * sizeof(float));
	if (out_r != blk->in_r)
		memcpy(out_r, blk->in_r, frames * sizeof(float));
	tg_bq_bands(st->f, st->s, st->on, kBands, out_l, out_r, frames);
	float g = st->out.value, g_step = st->out.step;
	for (unsigned i = 0; i < frames; i++)
	{
		out_l[i] = tg_safe(out_l[i] * g);
		out_r[i] = tg_safe(out_r[i] * g);
		g += g_step;
	}
	tg_ramp_end(&st->out, tg_db(p[kOutput]));
}

const mp_fx_desc mp_precisioneq_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.precisioneq", "Precision EQ", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kFreq2, kGain2,
	sizeof(precisioneq_state), 0,
	precisioneq_init, precisioneq_reset, precisioneq_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_EQ,
};

MP_FX_ENTRY(mp_precisioneq_desc);
