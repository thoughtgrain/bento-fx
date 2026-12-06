//
//  greathall.c
//  Great Hall: a reverb for big spaces, with early reflections, pre-delay
//  and long, smooth tails.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  How it fits in 64 KB: the reverb runs at half the sample rate (24 kHz),
//  in 16-bit lines. The input is low-passed and averaged in pairs; the
//  output is interpolated back up. The top octave of a hall's tail is mostly
//  absorbed anyway, so it isn't missed.
//
//  The core is an 8-line feedback delay network: eight delay lines whose
//  outputs are mixed together (a Hadamard matrix) and fed back, each through
//  a damping low-pass. Each line's gain is set so the tail falls 60 dB in
//  Size seconds. Early reflections are taps on the pre-delay line. As a Live
//  FX the tail rings out after release (shortened to at most 3 s then).
//

#include "../tg_dsp.h"

#define kLines		8
#define kPreSize	4096u		// 170 ms at 24 kHz

enum { kPre, kEarly, kDamp, kSize, kLPF, kHPF, kMix, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "pre",   "Pre",   0.0f,   100.0f,   20.0f,    mp_unit_ms,      mp_curve_linear },
	{ "early", "Early", 0.0f,   1.0f,     0.4f,     mp_unit_percent, mp_curve_linear },
	{ "damp",  "Damp",  0.0f,   1.0f,     0.45f,    mp_unit_percent, mp_curve_linear },
	{ "size",  "Size",  0.5f,   20.0f,    4.0f,     mp_unit_none,    mp_curve_exp },	// Decay, seconds
	{ "lpf",   "LPF",   1000.0f, 20000.0f, 9000.0f, mp_unit_hz,      mp_curve_exp },
	{ "hpf",   "HPF",   20.0f,  1000.0f,  80.0f,    mp_unit_hz,      mp_curve_exp },
	{ "mix",   "Mix",   0.0f,   1.0f,     0.3f,     mp_unit_percent, mp_curve_linear },
};

// Line lengths at 24 kHz, and the power-of-two rings that hold them
static const unsigned k_len[kLines] = { 1531, 1787, 2011, 2311, 2633, 2903, 3187, 3511 };
static const unsigned k_ring[kLines] = { 2048, 2048, 2048, 4096, 4096, 4096, 4096, 4096 };

// Early reflections: times (ms after pre-delay), gains, and side (-1 left, 1 right)
static const float k_er_ms[6] = { 7.0f, 13.0f, 19.0f, 27.0f, 37.0f, 49.0f };
static const float k_er_gain[6] = { 0.6f, 0.5f, 0.45f, 0.38f, 0.3f, 0.24f };
static const float k_er_side[6] = { -1.0f, 1.0f, -0.6f, 0.7f, -0.3f, 0.4f };

typedef struct
{
	tg_line		line[kLines];
	tg_line		pre;
	tg_line		diff[2];		// Input diffusers
	float		sample_rate;
	float		core_rate;
	unsigned	pos, filled;	// Core-rate counters
	unsigned	odd;
	float		acc_l, acc_r;
	float		damp[kLines];
	float		gain[kLines];
	float		cur_l, cur_r, prev_l, prev_r;
	tg_bq		aa;				// Anti-alias low-pass before the core
	tg_bq_state	aa_s[2];
	float		lp[2], hp[2], up[2];
	float		tail_peak;
	float		decay;			// The decay the gains were set for
	tg_ramp		mix;
	unsigned	primed;
} greathall_state;


static void hadamard8(float* x)
{
	for (unsigned h = 1; h < 8u; h <<= 1)
		for (unsigned i = 0; i < 8u; i += 2u * h)
			for (unsigned j = i; j < i + h; j++)
			{
				float a = x[j], b = x[j + h];
				x[j] = a + b;
				x[j + h] = a - b;
			}
	for (unsigned i = 0; i < 8u; i++)
		x[i] *= 0.35355339f;
}

static void greathall_reset(void* state)
{
	greathall_state* st = (greathall_state*)state;
	st->pos = st->filled = st->odd = 0;
	st->acc_l = st->acc_r = 0.0f;
	for (unsigned i = 0; i < kLines; i++)
		st->damp[i] = st->gain[i] = 0.0f;
	st->cur_l = st->cur_r = st->prev_l = st->prev_r = 0.0f;
	memset(st->aa_s, 0, sizeof(st->aa_s));
	st->lp[0] = st->lp[1] = st->hp[0] = st->hp[1] = st->up[0] = st->up[1] = 0.0f;
	st->tail_peak = 0.0f;
	st->decay = 0.0f;
	st->mix.value = st->mix.step = 0.0f;
	st->primed = 0;
}

static void greathall_init(void* state, const mp_init_info* info)
{
	greathall_state* st = (greathall_state*)state;
	short* at = (short*)info->buffer;
	for (unsigned i = 0; i < kLines; i++)
		at = tg_line_init(&st->line[i], at, k_ring[i]);
	at = tg_line_init(&st->pre, at, kPreSize);
	at = tg_line_init(&st->diff[0], at, 256u);
	tg_line_init(&st->diff[1], at, 512u);
	st->sample_rate = info->sample_rate;
	st->core_rate = 0.5f * info->sample_rate;
	tg_bq_set(&st->aa, tg_bq_lowpass, 0.22f * info->sample_rate, 0.707f, 0.0f, info->sample_rate);
	greathall_reset(state);
}

// One tick of the reverb at 24 kHz
static void core_tick(greathall_state* st, float in_l, float in_r, float pre_frames, float early, float damp_coef)
{
	unsigned pos = st->pos;
	unsigned filled = st->filled;

	tg_line_write(&st->pre, pos, 0.5f * (in_l + in_r));
	float x = tg_line_read(&st->pre, pos, pre_frames, filled + 1u);

	// Diffuse the input a little before it enters the network
	x = tg_allpass(&st->diff[0], pos, 113u, 0.6f, x, filled);
	x = tg_allpass(&st->diff[1], pos, 337u, 0.6f, x, filled);

	float o[kLines];
	for (unsigned i = 0; i < kLines; i++)
	{
		o[i] = tg_line_tap(&st->line[i], pos, k_len[i], filled);
		o[i] = tg_lp1(&st->damp[i], o[i], damp_coef);
	}
	float y_l = o[0] - o[2] + o[4] - o[6] + 0.5f * (o[1] - o[5]);
	float y_r = o[1] - o[3] + o[5] - o[7] + 0.5f * (o[2] - o[6]);

	float m[kLines];
	for (unsigned i = 0; i < kLines; i++)
		m[i] = o[i] * st->gain[i];
	hadamard8(m);
	for (unsigned i = 0; i < kLines; i++)
		tg_line_write(&st->line[i], pos, m[i] + ((i & 1u) ? -0.35f : 0.35f) * x);

	// Early reflections, panned
	float er_l = 0.0f, er_r = 0.0f;
	for (unsigned e = 0; e < 6u; e++)
	{
		float v = k_er_gain[e] * tg_line_read(&st->pre, pos, pre_frames + k_er_ms[e] * 0.001f * st->core_rate, filled + 1u);
		er_l += v * (1.0f - k_er_side[e]) * 0.5f;
		er_r += v * (1.0f + k_er_side[e]) * 0.5f;
	}

	st->prev_l = st->cur_l;
	st->prev_r = st->cur_r;
	st->cur_l = 0.5f * y_l + early * er_l;
	st->cur_r = 0.5f * y_r + early * er_r;

	st->pos++;
	if (st->filled < kPreSize)
		st->filled++;
}

static void greathall_process(void* state, const mp_fx_block* blk)
{
	greathall_state* st = (greathall_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;

	// Line gains for the decay time; shortened while ringing out as a Live FX
	float decay = p[kSize];
	if (!blk->engaged  &&  3.0f < decay)
		decay = 3.0f;
	if (decay != st->decay)
	{
		for (unsigned i = 0; i < kLines; i++)
			st->gain[i] = expf(-6.9077553f * (float)k_len[i] / (decay * st->core_rate));
		st->decay = decay;
	}

	float pre_frames = p[kPre] * 0.001f * st->core_rate;
	float damp_coef = tg_onepole_coef(18000.0f * tg_exp2(-3.6f * p[kDamp]), st->core_rate);	// 18 kHz .. 1.5 kHz
	float lp_coef = tg_onepole_coef(p[kLPF], st->sample_rate);
	float hp_coef = tg_onepole_coef(p[kHPF], st->sample_rate);
	float up_coef = tg_onepole_coef(11000.0f, st->sample_rate);
	float feed = blk->engaged ? 1.0f : 0.0f;
	tg_ramp_begin(&st->mix, p[kMix], frames, st->primed);
	st->primed = 1;

	float peak = 0.0f;
	for (unsigned i = 0; i < frames; i++)
	{
		float in_l = blk->in_l[i];
		float in_r = blk->in_r[i];

		st->acc_l += tg_bq_run(&st->aa, &st->aa_s[0], in_l * feed);
		st->acc_r += tg_bq_run(&st->aa, &st->aa_s[1], in_r * feed);
		float w_l, w_r;
		if (st->odd)
		{
			core_tick(st, 0.5f * st->acc_l, 0.5f * st->acc_r, pre_frames, p[kEarly], damp_coef);
			st->acc_l = st->acc_r = 0.0f;
			w_l = 0.5f * (st->prev_l + st->cur_l);
			w_r = 0.5f * (st->prev_r + st->cur_r);
		}
		else
		{
			w_l = st->cur_l;
			w_r = st->cur_r;
		}
		st->odd ^= 1u;

		// Smooth the steps, then shape the tone
		w_l = tg_lp1(&st->up[0], w_l, up_coef);
		w_r = tg_lp1(&st->up[1], w_r, up_coef);
		w_l = tg_hp1(&st->hp[0], tg_lp1(&st->lp[0], w_l, lp_coef), hp_coef);
		w_r = tg_hp1(&st->hp[1], tg_lp1(&st->lp[1], w_r, lp_coef), hp_coef);

		float mix = tg_ramp_next(&st->mix);
		float dry = tg_clamp(2.0f - 2.0f * mix, 0.0f, 1.0f);
		float wet = tg_clamp(2.0f * mix, 0.0f, 1.0f);
		blk->out_l[i] = tg_safe(in_l * dry + w_l * wet);
		blk->out_r[i] = tg_safe(in_r * dry + w_r * wet);
		peak = fmaxf(peak, fmaxf(fabsf(w_l), fabsf(w_r)));
	}
	st->tail_peak = peak;

	tg_ramp_end(&st->mix, p[kMix]);
	for (unsigned i = 0; i < kLines; i++)
		st->damp[i] = tg_flush(st->damp[i]);
	for (unsigned c = 0; c < 2; c++)
	{
		st->lp[c] = tg_flush(st->lp[c]);
		st->hp[c] = tg_flush(st->hp[c]);
		st->up[c] = tg_flush(st->up[c]);
		tg_bq_flush(&st->aa_s[c]);
	}
}

static unsigned greathall_tail(void* state)
{
	return 0.0002f < ((greathall_state*)state)->tail_peak;
}

const mp_fx_desc mp_greathall_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.greathall", "Great Hall", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	kSize, kMix,
	sizeof(greathall_state), (3u * 2048u + 5u * 4096u + kPreSize + 256u + 512u) * sizeof(short),
	greathall_init, greathall_reset, greathall_process, greathall_tail,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	0, "Thoughtgrain", MP_CATEGORY_REVERB,
};

MP_FX_ENTRY(mp_greathall_desc);
