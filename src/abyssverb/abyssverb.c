//
//  abyssverb.c
//  Abyss Verb: one reverb from small rooms to vast halls. Decay sets both
//  how long it rings and how big the space is.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  An 8-line feedback delay network at 24 kHz (16-bit lines, to fit an
//  insert's 64 KB). Short decays shrink the line lengths too, so small
//  settings sound like a room rather than a short hall. In the loop, a high
//  shelf (Freq, Gain) sets how fast the treble dies: Gain at 100% keeps it,
//  lower values darken the tail. HPF and LPF shape what goes in. As a Live
//  FX it rings out after release, shortened to at most 3 s.
//

#include "../tg_dsp.h"

#define kLines		8
#define kPreSize	4096u

enum { kPre, kDecay, kFreq, kGain, kHPF, kLPF, kMix, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "pre",  "Pre",   0.0f,   150.0f,   15.0f,    mp_unit_ms,      mp_curve_linear },
	{ "dec",  "Decay", 0.2f,   30.0f,    2.5f,     mp_unit_none,    mp_curve_exp },	// Seconds
	{ "freq", "Freq",  500.0f, 16000.0f, 4000.0f,  mp_unit_hz,      mp_curve_exp },
	{ "gain", "Gain",  0.0f,   1.0f,     0.5f,     mp_unit_percent, mp_curve_linear },
	{ "hpf",  "HPF",   20.0f,  2000.0f,  60.0f,    mp_unit_hz,      mp_curve_exp },
	{ "lpf",  "LPF",   500.0f, 20000.0f, 12000.0f, mp_unit_hz,      mp_curve_exp },
	{ "mix",  "Mix",   0.0f,   1.0f,     0.3f,     mp_unit_percent, mp_curve_linear },
};

static const unsigned k_len[kLines] = { 1201, 1453, 1693, 1931, 2203, 2477, 2713, 3001 };
static const unsigned k_ring[kLines] = { 2048, 2048, 2048, 2048, 4096, 4096, 4096, 4096 };

typedef struct
{
	tg_line		line[kLines];
	tg_line		pre;
	tg_line		diff[2];
	float		sample_rate, core_rate;
	unsigned	pos, filled, odd;
	float		acc_l, acc_r;
	float		shelf[kLines];
	unsigned	len[kLines];
	float		gain[kLines];
	float		decay;
	float		cur_l, cur_r, prev_l, prev_r;
	float		in_hp[2], up[2];
	tg_svf		in_lp[2];
	float		tail_peak;
	tg_ramp		mix;
	unsigned	primed;
} abyssverb_state;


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

static void abyssverb_reset(void* state)
{
	abyssverb_state* st = (abyssverb_state*)state;
	st->pos = st->filled = st->odd = 0;
	st->acc_l = st->acc_r = 0.0f;
	for (unsigned i = 0; i < kLines; i++)
	{
		st->shelf[i] = st->gain[i] = 0.0f;
		st->len[i] = k_len[i];
	}
	st->decay = 0.0f;
	st->cur_l = st->cur_r = st->prev_l = st->prev_r = 0.0f;
	st->in_hp[0] = st->in_hp[1] = st->up[0] = st->up[1] = 0.0f;
	memset(st->in_lp, 0, sizeof(st->in_lp));
	st->tail_peak = 0.0f;
	st->mix.value = st->mix.step = 0.0f;
	st->primed = 0;
}

static void abyssverb_init(void* state, const mp_init_info* info)
{
	abyssverb_state* st = (abyssverb_state*)state;
	short* at = (short*)info->buffer;
	for (unsigned i = 0; i < kLines; i++)
		at = tg_line_init(&st->line[i], at, k_ring[i]);
	at = tg_line_init(&st->pre, at, kPreSize);
	at = tg_line_init(&st->diff[0], at, 256u);
	tg_line_init(&st->diff[1], at, 512u);
	st->sample_rate = info->sample_rate;
	st->core_rate = 0.5f * info->sample_rate;
	abyssverb_reset(state);
}

// Line lengths and gains for a decay time
static void set_decay(abyssverb_state* st, float decay)
{
	// 0.2 s: 45% of full length (a small room); 3 s and up: full length
	float scale = tg_clamp(0.45f + 0.55f * logf(decay / 0.2f) / logf(15.0f), 0.45f, 1.0f);
	for (unsigned i = 0; i < kLines; i++)
	{
		st->len[i] = (unsigned)((float)k_len[i] * scale);
		st->gain[i] = expf(-6.9077553f * (float)st->len[i] / (decay * st->core_rate));
	}
	st->decay = decay;
}

static void core_tick(abyssverb_state* st, float in_l, float in_r, float pre_frames, float shelf_coef, float shelf_gain)
{
	unsigned pos = st->pos, f = st->filled;

	tg_line_write(&st->pre, pos, 0.5f * (in_l + in_r));
	float x = tg_line_read(&st->pre, pos, pre_frames, f + 1u);
	x = tg_allpass(&st->diff[0], pos, 142u, 0.65f, x, f);
	x = tg_allpass(&st->diff[1], pos, 379u, 0.6f, x, f);

	float o[kLines], m[kLines];
	for (unsigned i = 0; i < kLines; i++)
	{
		o[i] = tg_line_tap(&st->line[i], pos, st->len[i], f);
		// High shelf: keep the lows, scale what's above Freq by Gain
		float low = tg_lp1(&st->shelf[i], o[i], shelf_coef);
		m[i] = (low + (o[i] - low) * shelf_gain) * st->gain[i];
	}
	hadamard8(m);
	for (unsigned i = 0; i < kLines; i++)
		tg_line_write(&st->line[i], pos, m[i] + ((i & 2u) ? -0.35f : 0.35f) * x);

	st->prev_l = st->cur_l;
	st->prev_r = st->cur_r;
	st->cur_l = 0.5f * (o[0] + o[2] - o[4] + o[6] + 0.5f * o[1]);
	st->cur_r = 0.5f * (o[1] + o[3] - o[5] + o[7] + 0.5f * o[2]);
	st->pos++;
	if (st->filled < kPreSize)
		st->filled++;
}

static void abyssverb_process(void* state, const mp_fx_block* blk)
{
	abyssverb_state* st = (abyssverb_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;

	float decay = p[kDecay];
	if (!blk->engaged  &&  3.0f < decay)
		decay = 3.0f;
	if (decay != st->decay)
		set_decay(st, decay);

	float pre_frames = p[kPre] * 0.001f * st->core_rate;
	float shelf_coef = tg_onepole_coef(fminf(p[kFreq], 0.4f * st->core_rate), st->core_rate);
	float shelf_gain = 0.3f + 0.7f * p[kGain];			// Never fully dark: the tail stays a reverb
	float hp_coef = tg_onepole_coef(p[kHPF], st->sample_rate);
	float g_lp = tg_svf_g(fminf(p[kLPF], 0.22f * st->sample_rate), st->sample_rate);
	float up_coef = tg_onepole_coef(11000.0f, st->sample_rate);
	float feed = blk->engaged ? 1.0f : 0.0f;
	tg_ramp_begin(&st->mix, p[kMix], frames, st->primed);
	st->primed = 1;

	float peak = 0.0f;
	for (unsigned i = 0; i < frames; i++)
	{
		float in_l = blk->in_l[i];
		float in_r = blk->in_r[i];

		// Input filters (the low-pass also guards the half-rate core)
		float x_l = tg_hp1(&st->in_hp[0], in_l * feed, hp_coef);
		float x_r = tg_hp1(&st->in_hp[1], in_r * feed, hp_coef);
		st->acc_l += tg_svf_run(&st->in_lp[0], x_l, g_lp, 1.414f).lp;
		st->acc_r += tg_svf_run(&st->in_lp[1], x_r, g_lp, 1.414f).lp;

		float w_l, w_r;
		if (st->odd)
		{
			core_tick(st, 0.5f * st->acc_l, 0.5f * st->acc_r, pre_frames, shelf_coef, shelf_gain);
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
		w_l = tg_lp1(&st->up[0], w_l, up_coef);
		w_r = tg_lp1(&st->up[1], w_r, up_coef);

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
		st->shelf[i] = tg_flush(st->shelf[i]);
	for (unsigned c = 0; c < 2; c++)
	{
		st->in_hp[c] = tg_flush(st->in_hp[c]);
		st->up[c] = tg_flush(st->up[c]);
		tg_svf_flush(&st->in_lp[c]);
	}
}

static unsigned abyssverb_tail(void* state)
{
	return 0.0002f < ((abyssverb_state*)state)->tail_peak;
}

const mp_fx_desc mp_abyssverb_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.abyssverb", "Abyss Verb", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	kDecay, kMix,
	sizeof(abyssverb_state), (4u * 2048u + 4u * 4096u + kPreSize + 256u + 512u) * sizeof(short),
	abyssverb_init, abyssverb_reset, abyssverb_process, abyssverb_tail,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	0, "Thoughtgrain", MP_CATEGORY_REVERB,
};

MP_FX_ENTRY(mp_abyssverb_desc);
