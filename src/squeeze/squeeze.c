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
//  1.2: Knee sets how gradually the compression starts (0 is a hard knee;
//  6 dB, the old fixed knee, is the default). Auto adds back about the gain
//  the compressor takes at its threshold, so the level holds as you push
//  Thresh down. Glue makes the release program-dependent, as bus
//  compressors do: after a quick peak it recovers at Release, but while
//  the reduction has been held for a while (a dense mix), it recovers up
//  to four times slower, so the mix holds together instead of pumping.
//

#include "../tg_dsp.h"

enum { kThresh, kRatio, kMakeup, kAttack, kRelease, kKnee, kAuto, kSCHPF, kGlue, kMix, kDetect, kLink, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "thr",  "Thresh",  -48.0f, 0.0f,    -18.0f, mp_unit_db,      mp_curve_linear },
	{ "rat",  "Ratio",   0.0f,   7.0f,    3.0f,   mp_unit_choice,  mp_curve_linear },
	{ "mup",  "Makeup",  0.0f,   24.0f,   0.0f,   mp_unit_db,      mp_curve_linear },
	{ "atk",  "Attack",  0.1f,   100.0f,  10.0f,  mp_unit_ms,      mp_curve_exp },
	{ "rel",  "Release", 10.0f,  2000.0f, 150.0f, mp_unit_ms,      mp_curve_exp },
	{ "knee", "Knee",    0.0f,   12.0f,   6.0f,   mp_unit_db,      mp_curve_linear },
	{ "auto", "Auto",    0.0f,   1.0f,    1.0f,   mp_unit_choice,  mp_curve_linear },
	{ "schp", "SC HPF",  20.0f,  500.0f,  20.0f,  mp_unit_hz,      mp_curve_exp },
	{ "glue", "Glue",    0.0f,   1.0f,    0.0f,   mp_unit_percent, mp_curve_linear },
	{ "mix",  "Mix",     0.0f,   1.0f,    1.0f,   mp_unit_percent, mp_curve_linear },
	{ "detect", "Detect", 0.0f,   1.0f,    0.0f,   mp_unit_choice,  mp_curve_linear },
	{ "link", "Link",    0.0f,   1.0f,    1.0f,   mp_unit_percent, mp_curve_linear },
};


static const char* const k_ratio_names[] = { "1.5:1", "2:1", "3:1", "4:1", "6:1", "8:1", "16:1", "20:1" };
static const float k_ratios[] = { 1.5f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f, 16.0f, 20.0f };
static const char* const k_off_on[] = { "Off", "On" };
static const char* const k_detect_names[] = { "Peak", "RMS" };
static const char* const* const k_choices[kParamCount] = { 0, k_ratio_names, 0, 0, 0, 0, k_off_on, 0, 0, 0, k_detect_names, 0 };

typedef struct
{
	float		sample_rate;
	float		sc[2];			// Sidechain high-pass states
	float		gr;				// Gain reduction, dB (>= 0)
	float		gain;			// The gain it last reached (linear)
	float		held;			// Glue: the reduction, averaged over about 300 ms
	tg_ramp		makeup, mix;
	unsigned	primed;
	float		gr_r, held_r, gain_r;	// The right side's gain computer (Link under 100%)
	float		ms[2];			// RMS detection's mean squares
} squeeze_state;


static void squeeze_reset(void* state)
{
	squeeze_state* st = (squeeze_state*)state;
	float sr = st->sample_rate;
	memset(st, 0, sizeof(*st));
	st->sample_rate = sr;
	st->gain = st->gain_r = 1.0f;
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
	// Auto: the reduction a signal at -12 dB would get, which is about what
	// a mix's loud parts lose, so the level holds as Thresh comes down
	float makeup_db = p[kMakeup] + (tg_choice(p[kAuto]) ? slope * fmaxf(-12.0f - thr, 0.0f) : 0.0f);
	tg_ramp_begin(&st->makeup, tg_db(makeup_db), frames, st->primed);
	tg_ramp_begin(&st->mix, p[kMix], frames, st->primed);
	st->primed = 1;

	// The gain computer runs once every 4 frames, on their peak, and the gain
	// glides across them: the fastest attack (0.1 ms) is still 5 frames long
	float atk4 = 1.0f - (1.0f - atk) * (1.0f - atk) * (1.0f - atk) * (1.0f - atk);
	float rel4 = 1.0f - (1.0f - rel) * (1.0f - rel) * (1.0f - rel) * (1.0f - rel);
	float rel4_slow = 0.25f * rel4;				// Four times slower (for small coefficients)
	float glue = p[kGlue];
	float held = st->held;
	float held4 = 1.0f - expf(-4.0f / (0.3f * st->sample_rate));	// 300 ms average, per 4 frames
	float knee = fmaxf(p[kKnee], 0.01f), half = 0.5f * knee, inv_knee2 = 0.5f / knee;

	// Detect: Peak (the louder sample of each 4) or RMS (a mean square over
	// about 10 ms, +3 dB so a sine reads the same as with Peak). Link: at
	// 100% one gain follows the louder side; lower, each side's level leans
	// less on the other's, down to two compressors at 0.
	unsigned rms = (tg_choice(p[kDetect]) == 1u);
	float ms_c = 1.0f - expf(-4.0f / (0.01f * st->sample_rate));
	float link = tg_clamp(p[kLink], 0.0f, 1.0f);
	unsigned dual = (link < 1.0f);

	// Locals, so they stay in registers
	float sc_l = st->sc[0], sc_r = st->sc[1], gr = st->gr, gr_r = st->gr_r, held_r = st->held_r;
	float ms_l = st->ms[0], ms_r = st->ms[1];
	float gain = st->gain, gain_r = st->gain_r;
	float makeup = st->makeup.value, makeup_step = st->makeup.step;
	float mix = st->mix.value, mix_step = st->mix.step;

// The gain computer on one level (dB): soft knee, then Glue's release
#define COMPUTE(level_db, gr, held) \
	{ \
		float over = (level_db) - thr; \
		float want; \
		if (over <= -half) \
			want = 0.0f; \
		else if (over < half) \
			want = slope * (over + half) * (over + half) * inv_knee2; \
		else \
			want = slope * over; \
		held += (gr - held) * held4; \
		float hold = glue * fminf(held * (1.0f / 6.0f), 1.0f); \
		float rel_now = rel4 + (rel4_slow - rel4) * hold; \
		gr += (want - gr) * ((gr < want) ? atk4 : rel_now); \
	}

	for (unsigned i0 = 0; i0 < frames; i0 += 4u)
	{
		unsigned n = (frames - i0 < 4u) ? frames - i0 : 4u;
		float lv_l = 0.0f, lv_r = 0.0f, sq_l = 0.0f, sq_r = 0.0f;
		for (unsigned i = i0; i < i0 + n; i++)
		{
			sc_l += (blk->in_l[i] - sc_l) * sc_coef;
			sc_r += (blk->in_r[i] - sc_r) * sc_coef;
			float dl = blk->in_l[i] - sc_l, dr = blk->in_r[i] - sc_r;
			lv_l = fmaxf(lv_l, fabsf(dl));
			lv_r = fmaxf(lv_r, fabsf(dr));
			sq_l += dl * dl;
			sq_r += dr * dr;
		}
		float db_l, db_r;
		if (rms)
		{
			float inv_n = 1.0f / (float)n;
			ms_l += (sq_l * inv_n - ms_l) * ms_c;
			ms_r += (sq_r * inv_n - ms_r) * ms_c;
			db_l = 3.0103f * tg_log2(fmaxf(ms_l, 1e-10f)) + 3.0f;	// 10 log10, plus 3 dB
			db_r = 3.0103f * tg_log2(fmaxf(ms_r, 1e-10f)) + 3.0f;
		}
		else
		{
			db_l = tg_gain_db(fmaxf(lv_l, 1e-5f));				// Fast 20 log10
			db_r = tg_gain_db(fmaxf(lv_r, 1e-5f));
		}
		float db_max = fmaxf(db_l, db_r);
		if (dual)
		{
			COMPUTE(db_l + (db_max - db_l) * link, gr, held)
			COMPUTE(db_r + (db_max - db_r) * link, gr_r, held_r)
		}
		else
		{
			COMPUTE(db_max, gr, held)
			gr_r = gr;
			held_r = held;
		}

		float target = tg_db_fast(-gr), target_r = dual ? tg_db_fast(-gr_r) : target;
		float g_step = (target - gain) / (float)n, g_step_r = (target_r - gain_r) / (float)n;
		for (unsigned i = i0; i < i0 + n; i++)
		{
			gain += g_step;
			gain_r += g_step_r;
			float in_l = blk->in_l[i], in_r = blk->in_r[i];
			blk->out_l[i] = tg_safe(in_l + (in_l * gain * makeup - in_l) * mix);
			blk->out_r[i] = tg_safe(in_r + (in_r * gain_r * makeup - in_r) * mix);
			makeup += makeup_step;
			mix += mix_step;
		}
	}
#undef COMPUTE
	st->gain_r = gain_r;
	st->gr_r = tg_flush(gr_r);
	st->held_r = tg_flush(held_r);
	st->ms[0] = tg_flush(ms_l);
	st->ms[1] = tg_flush(ms_r);
	st->gain = gain;

	tg_ramp_end(&st->makeup, tg_db(makeup_db));
	st->held = tg_flush(held);
	tg_ramp_end(&st->mix, p[kMix]);
	st->sc[0] = tg_flush(sc_l);
	st->sc[1] = tg_flush(sc_r);
	st->gr = tg_flush(gr);
}

const mp_fx_desc mp_squeeze_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.squeeze", "Squeeze", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kThresh, kRatio,
	sizeof(squeeze_state), 0,
	squeeze_init, squeeze_reset, squeeze_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_COMPRESSOR,
};

MP_FX_ENTRY(mp_squeeze_desc);
