//
//  greathall.c
//  Great Hall: a reverb for big spaces, with early reflections, pre-delay
//  and long, smooth tails.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  How it stays light: the reverb runs at a third of the sample rate
//  (16 kHz), in 16-bit lines. The input is low-passed and averaged in
//  threes; the output is interpolated back up. A hall's tail above about
//  7 kHz is mostly absorbed in a real room anyway, so it isn't missed, and
//  the network does a third of the work it would at full rate.
//
//  The core is an 8-line feedback delay network: eight delay lines whose
//  outputs are mixed together (a Hadamard matrix) and fed back, each through
//  a damping low-pass. Each line's gain is set so the tail falls 60 dB in
//  Size seconds. Early reflections are taps on the pre-delay line. As a Live
//  FX the tail rings out after release (shortened to at most 3 s then).
//

#include "../tg_dsp.h"

#define kLines		8
#define kPreSize	4096u		// 256 ms at 16 kHz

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

// Line lengths at 16 kHz, and the power-of-two rings that hold them. All the
// rings sit in the buffer at fixed offsets, so every read and write below
// works with constants.
static const unsigned k_len[kLines] = { 1021, 1193, 1327, 1543, 1753, 1933, 2129, 2341 };	// At 16 kHz
static const unsigned k_ring[kLines] = { 2048, 2048, 2048, 2048, 2048, 2048, 4096, 4096 };
static const unsigned k_off[kLines] = { 0, 2048, 4096, 6144, 8192, 10240, 12288, 16384 };
#define kPreOff		20480u
#define kDiff0Off	(kPreOff + kPreSize)
#define kDiff1Off	(kDiff0Off + 128u)
#define kBufShorts	(kDiff1Off + 256u)

// Early reflections: times (ms after pre-delay), gains, and side (-1 left, 1 right)
static const float k_er_ms[6] = { 7.0f, 13.0f, 19.0f, 27.0f, 37.0f, 49.0f };
static const float k_er_gain[6] = { 0.6f, 0.5f, 0.45f, 0.38f, 0.3f, 0.24f };
static const float k_er_side[6] = { -1.0f, 1.0f, -0.6f, 0.7f, -0.3f, 0.4f };

typedef struct
{
	short*		buf;			// Every ring, at the offsets above
	float		sample_rate;
	float		core_rate;
	unsigned	pos, filled;	// Core-rate counters
	unsigned	odd;
	float		acc_l, acc_r;
	float		damp[kLines];
	float		gain[kLines];
	float		cur_l, cur_r, prev_l, prev_r;
	float		aa_coef;		// Anti-alias low-pass before the core
	tg_bq_state	aa_s[2];
	float		lp[2], hp[2], up[2];
	float		tail_peak;
	float		decay;			// The decay the gains were set for
	tg_ramp		mix;
	unsigned	primed;
} greathall_state;


static inline __attribute__((always_inline)) void hadamard8(float* x)
{
	// Three butterfly stages, written out
	float a0 = x[0] + x[1], a1 = x[0] - x[1], a2 = x[2] + x[3], a3 = x[2] - x[3];
	float a4 = x[4] + x[5], a5 = x[4] - x[5], a6 = x[6] + x[7], a7 = x[6] - x[7];
	float b0 = a0 + a2, b1 = a1 + a3, b2 = a0 - a2, b3 = a1 - a3;
	float b4 = a4 + a6, b5 = a5 + a7, b6 = a4 - a6, b7 = a5 - a7;
	const float k = 0.35355339f;
	x[0] = (b0 + b4) * k; x[1] = (b1 + b5) * k; x[2] = (b2 + b6) * k; x[3] = (b3 + b7) * k;
	x[4] = (b0 - b4) * k; x[5] = (b1 - b5) * k; x[6] = (b2 - b6) * k; x[7] = (b3 - b7) * k;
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
	st->buf = (short*)info->buffer;
	st->sample_rate = info->sample_rate;
	st->core_rate = info->sample_rate / 3.0f;
	st->aa_coef = tg_onepole_coef(6000.0f, info->sample_rate);
	greathall_reset(state);
}

// The ring at offset off (size mask + 1): read d ticks back, or write now.
// While the rings fill (checked), frames not written yet read as silence.
// The network runs in short units (x 32767), so reads and writes need no scaling
#define RD(off, mask, d)	((checked && filled <= (d)) ? 0.0f : (float)buf[(off) + ((pos - (d)) & (mask))])
#define WR(off, mask, v)	(buf[(off) + (pos & (mask))] = tg_short_raw(v))

// Per-block settings for the core
typedef struct
{
	unsigned	pre;			// Pre-delay, ticks
	unsigned	er[6];			// Early reflection taps, ticks
	float		er_l[6], er_r[6];	// Their gains into each side
	float		damp;			// Damping coefficient
} core_set;

// One tick of the reverb at 16 kHz. Inlined twice: with checked reads while
// the rings fill, and without once they have.
static inline __attribute__((always_inline)) void core_tick(greathall_state* st, float x, const core_set* cs, unsigned checked)
{
	short* const buf = st->buf;
	unsigned pos = st->pos;
	unsigned filled = st->filled;
	x *= 32767.0f;

	WR(kPreOff, kPreSize - 1u, x);
	if (cs->pre != 0u)
	{
		filled++;
		x = RD(kPreOff, kPreSize - 1u, cs->pre);
		filled--;
	}

	// Diffuse the input a little before it enters the network
	float d0 = RD(kDiff0Off, 127u, 73u);
	float v0 = x + 0.6f * d0;
	WR(kDiff0Off, 127u, v0);
	x = d0 - 0.6f * v0;
	float d1 = RD(kDiff1Off, 255u, 223u);
	float v1 = x + 0.6f * d1;
	WR(kDiff1Off, 255u, v1);
	x = d1 - 0.6f * v1;

	float o[kLines], m[kLines];
	float damp = cs->damp;
#pragma GCC unroll 8
	for (unsigned i = 0; i < kLines; i++)
	{
		float t = RD(k_off[i], k_ring[i] - 1u, k_len[i]);
		float z = st->damp[i];
		z += (t - z) * damp;
		st->damp[i] = z;
		o[i] = z;
		m[i] = z * st->gain[i];
	}
	float y_l = o[0] - o[2] + o[4] - o[6] + 0.5f * (o[1] - o[5]);
	float y_r = o[1] - o[3] + o[5] - o[7] + 0.5f * (o[2] - o[6]);

	hadamard8(m);
	float xin = 0.35f * x;
#pragma GCC unroll 8
	for (unsigned i = 0; i < kLines; i++)
		WR(k_off[i], k_ring[i] - 1u, m[i] + ((i & 1u) ? -xin : xin));

	// Early reflections, panned (whole-tick taps; their times needn't be finer)
	float er_l = 0.0f, er_r = 0.0f;
	filled++;
#pragma GCC unroll 6
	for (unsigned e = 0; e < 6u; e++)
	{
		float v = RD(kPreOff, kPreSize - 1u, cs->er[e]);
		er_l += v * cs->er_l[e];
		er_r += v * cs->er_r[e];
	}

	st->prev_l = st->cur_l;
	st->prev_r = st->cur_r;
	st->cur_l = (0.5f * y_l + er_l) * (1.0f / 32767.0f);
	st->cur_r = (0.5f * y_r + er_r) * (1.0f / 32767.0f);

	st->pos = pos + 1u;
	if (filled <= kPreSize)
		st->filled = filled;
}

#undef RD
#undef WR

// The two versions, as functions: called once per pair of frames, so the
// call costs little, and the code exists only twice
static __attribute__((noinline)) void tick_checked(greathall_state* st, float x, const core_set* cs)
{
	core_tick(st, x, cs, 1u);
}

static __attribute__((noinline)) void tick_fast(greathall_state* st, float x, const core_set* cs)
{
	core_tick(st, x, cs, 0u);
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

	core_set cs;
	float ms = 0.001f * st->core_rate;
	cs.pre = (unsigned)(p[kPre] * ms + 0.5f);
	float early = p[kEarly];
	for (unsigned e = 0; e < 6u; e++)
	{
		cs.er[e] = cs.pre + (unsigned)(k_er_ms[e] * ms + 0.5f);
		cs.er_l[e] = early * k_er_gain[e] * (1.0f - k_er_side[e]) * 0.5f;
		cs.er_r[e] = early * k_er_gain[e] * (1.0f + k_er_side[e]) * 0.5f;
	}
	cs.damp = tg_onepole_coef(fminf(18000.0f * tg_exp2(-3.6f * p[kDamp]), 0.45f * st->core_rate), st->core_rate);	// 18 kHz .. 1.5 kHz

	// One low-pass on the way out does both jobs: smoothing the core's steps
	// (7 kHz at most) and the LPF knob
	float lp_coef = tg_onepole_coef(fminf(p[kLPF], 7000.0f), st->sample_rate);
	float hp_coef = tg_onepole_coef(p[kHPF], st->sample_rate);
	float aa_coef = st->aa_coef;
	float feed = blk->engaged ? (0.5f / 3.0f) : 0.0f;		// Mono (L + R) / 2, averaged over three frames

	// Mix: dry full up to 50%, wet full from 50%; ramped
	float mix0 = st->primed ? st->mix.value : p[kMix];
	float dry = tg_clamp(2.0f - 2.0f * mix0, 0.0f, 1.0f), wet = tg_clamp(2.0f * mix0, 0.0f, 1.0f);
	float dry_step = (tg_clamp(2.0f - 2.0f * p[kMix], 0.0f, 1.0f) - dry) / (float)frames;
	float wet_step = (tg_clamp(2.0f * p[kMix], 0.0f, 1.0f) - wet) / (float)frames;
	st->mix.value = p[kMix];
	st->primed = 1;

	float aa = st->aa_s[0].z1, acc = st->acc_l;
	float lp_l = st->lp[0], lp_r = st->lp[1], hp_l = st->hp[0], hp_r = st->hp[1];
	unsigned phase = st->odd;				// 0..2: where we are in the three frames of a tick
	unsigned checked = (st->filled < kPreSize);
	const float* in_l = blk->in_l;
	const float* in_r = blk->in_r;
	float* out_l = blk->out_l;
	float* out_r = blk->out_r;
	float peak = 0.0f;

	// The core ticks once every three frames (16 kHz). Each frame's output
	// steps from the tick before last toward the last one, so the output is
	// a straight line between ticks, three frames behind.
	for (unsigned i = 0; i < frames; i++)
	{
		float xl = in_l[i], xr = in_r[i];
		aa += ((xl + xr) - aa) * aa_coef;		// Anti-alias: one pole at 6 kHz, plus averaging three
		acc += aa;

		float t = (float)(phase + 1u) * (1.0f / 3.0f);
		float wl = st->prev_l + (st->cur_l - st->prev_l) * t;
		float wr = st->prev_r + (st->cur_r - st->prev_r) * t;
		if (++phase == 3u)
		{
			if (checked)
			{
				tick_checked(st, acc * feed, &cs);
				checked = (st->filled < kPreSize);
			}
			else
				tick_fast(st, acc * feed, &cs);
			peak = fmaxf(peak, fmaxf(fabsf(st->cur_l), fabsf(st->cur_r)));
			acc = 0.0f;
			phase = 0;
		}

		lp_l += (wl - lp_l) * lp_coef;
		lp_r += (wr - lp_r) * lp_coef;
		hp_l += (lp_l - hp_l) * hp_coef;
		hp_r += (lp_r - hp_r) * hp_coef;
		out_l[i] = tg_safe(xl * dry + (lp_l - hp_l) * wet);
		out_r[i] = tg_safe(xr * dry + (lp_r - hp_r) * wet);
		dry += dry_step;
		wet += wet_step;
	}
	st->odd = phase;
	st->acc_l = acc;
	st->aa_s[0].z1 = tg_flush(aa);
	st->tail_peak = peak;
	st->lp[0] = tg_flush(lp_l);
	st->lp[1] = tg_flush(lp_r);
	st->hp[0] = tg_flush(hp_l);
	st->hp[1] = tg_flush(hp_r);
	for (unsigned i = 0; i < kLines; i++)
		st->damp[i] = tg_flush(st->damp[i]);
}

static unsigned greathall_tail(void* state)
{
	return 0.0002f < ((greathall_state*)state)->tail_peak;
}

const mp_fx_desc mp_greathall_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.greathall", "Great Hall", MP_VERSION(1, 1, 0),
	kParamCount, k_params,
	kSize, kMix,
	sizeof(greathall_state), kBufShorts * sizeof(short),
	greathall_init, greathall_reset, greathall_process, greathall_tail,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	0, "Thoughtgrain", MP_CATEGORY_REVERB,
};

MP_FX_ENTRY(mp_greathall_desc);
