//
//  echomemory.c
//  Echo Memory: a delay with a memory. Everything you play goes into the
//  last 2.7 seconds of memory, and the echoes come from anywhere in it:
//  fragments of what you played a moment ago, scattered, reversed, shifted.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  The memory keeps recording, always (mono, at 24 kHz, in 8-bit mu-law to
//  fit 2.7 s into 64 KB: the grain of an old sampler). Two readers, one for
//  each side, play fragments out of it: each fragment is Time long and
//  overlaps the next by half, so they join smoothly. Where in the past each
//  fragment starts:
//
//  - Scan: how far back. At 0 a fragment starts just Time ago, so it plays
//    exactly like a delay of Time. Up, it reaches further into the past,
//    up to the oldest moment the memory holds.
//  - Spread: how much each fragment's start wanders at random around that,
//    and how far the two sides drift apart.
//  - Drift: the Scan point wanders slowly on its own.
//
//  Collect writes the echoes back into the memory with what you play, so
//  they echo again, and the past keeps building on itself. Modify changes
//  how each fragment plays: reversed, an octave up or down, stuttered (each
//  start played twice), or a random one of those per fragment.
//
//  Tone darkens the echoes. As a Live FX it rings out after release, with no
//  new input and Collect capped so it ends.
//
//  1.3: Freeze, a latching button, stops the memory recording: the
//  fragments keep pulling from what it holds, for as long as it's on.
//

#include "../tg_dsp.h"

#define kMem		65536u			// Memory, bytes = samples (2.73 s at 24 kHz)

enum { kScan, kCollect, kTime, kSpread, kModify, kDrift, kTone, kMix, kMDest, kMDepth, kMRate, kMSync, kMShape, kFreeze, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "scan",   "Scan",    0.0f,   1.0f,     0.25f,   mp_unit_percent, mp_curve_linear },
	{ "coll",   "Collect", 0.0f,   1.0f,     0.5f,    mp_unit_percent, mp_curve_linear },
	{ "time",   "Time",    20.0f,  1000.0f,  300.0f,  mp_unit_ms,      mp_curve_exp },
	{ "spread", "Spread",  0.0f,   1.0f,     0.3f,    mp_unit_percent, mp_curve_linear },
	{ "modify", "Modify",  0.0f,   5.0f,     0.0f,    mp_unit_choice,  mp_curve_linear },
	{ "drift",  "Drift",   0.0f,   1.0f,     0.2f,    mp_unit_percent, mp_curve_linear },
	{ "tone",   "Tone",    800.0f, 11000.0f, 6000.0f, mp_unit_hz,      mp_curve_exp },
	{ "mix",    "Mix",     0.0f,   1.0f,     0.4f,    mp_unit_percent, mp_curve_linear },
	TG_MOD_PARAMS(7),
	TG_TOGGLE("freeze", "Freeze", 0.0f),	// The memory stops recording: what's in it stays
};

// The mod LFO's destinations (Dest 1, 2, ...)
static const unsigned char k_mod_to[] = { kTime, kScan, kSpread, kCollect, kDrift, kTone, kMix };
static const char* const k_mod_names[] = { "Off", "Time", "Scan", "Spread", "Collect", "Drift", "Tone", "Mix" };
static const char* const k_modify_names[] = { "Off", "Reverse", "Oct Up", "Oct Down", "Stutter", "Random" };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, 0, k_modify_names, 0, 0, 0, TG_MOD_CHOICES(k_mod_names), 0 };

// mu-law decode, 8 bits to 16: sign in the top bit, then 7 bits along the curve
static const short k_mulaw[256] =
{
	0, 6, 12, 18, 25, 31, 38, 46, 54, 62, 70, 79, 88, 98, 108, 119,
	130, 141, 153, 166, 179, 193, 207, 222, 238, 254, 271, 289, 308, 327, 348, 369,
	391, 414, 439, 464, 490, 518, 547, 577, 608, 641, 676, 712, 749, 788, 829, 872,
	916, 963, 1012, 1063, 1116, 1171, 1229, 1290, 1353, 1419, 1489, 1561, 1636, 1715, 1797, 1883,
	1973, 2067, 2165, 2267, 2374, 2486, 2602, 2724, 2851, 2984, 3123, 3268, 3420, 3578, 3744, 3917,
	4097, 4286, 4483, 4689, 4904, 5128, 5363, 5608, 5864, 6131, 6411, 6703, 7007, 7326, 7659, 8006,
	8369, 8748, 9145, 9558, 9991, 10442, 10914, 11407, 11922, 12460, 13021, 13608, 14221, 14862, 15531, 16230,
	16960, 17722, 18519, 19351, 20221, 21129, 22078, 23069, 24104, 25186, 26315, 27495, 28728, 30016, 31362, 32767,
	0, -6, -12, -18, -25, -31, -38, -46, -54, -62, -70, -79, -88, -98, -108, -119,
	-130, -141, -153, -166, -179, -193, -207, -222, -238, -254, -271, -289, -308, -327, -348, -369,
	-391, -414, -439, -464, -490, -518, -547, -577, -608, -641, -676, -712, -749, -788, -829, -872,
	-916, -963, -1012, -1063, -1116, -1171, -1229, -1290, -1353, -1419, -1489, -1561, -1636, -1715, -1797, -1883,
	-1973, -2067, -2165, -2267, -2374, -2486, -2602, -2724, -2851, -2984, -3123, -3268, -3420, -3578, -3744, -3917,
	-4097, -4286, -4483, -4689, -4904, -5128, -5363, -5608, -5864, -6131, -6411, -6703, -7007, -7326, -7659, -8006,
	-8369, -8748, -9145, -9558, -9991, -10442, -10914, -11407, -11922, -12460, -13021, -13608, -14221, -14862, -15531, -16230,
	-16960, -17722, -18519, -19351, -20221, -21129, -22078, -23069, -24104, -25186, -26315, -27495, -28728, -30016, -31362, -32767,
};

// 16-bit-ish value (-1..1) to a mu-law byte
static inline unsigned char mu_encode(float x)
{
	float m = fminf(fabsf(x), 1.0f);
	float y = tg_log2(1.0f + 255.0f * m) * (127.0f / 8.0f);		// 0 .. 127
	unsigned c = (unsigned)(y + 0.5f);
	if (127u < c)
		c = 127u;
	return (unsigned char)(c | ((x < 0.0f) ? 128u : 0u));
}

typedef struct
{
	float		start;			// Where it starts in the memory, kMem .. 2 kMem (one memory up, so reversed reads stay positive)
	float		pos;			// Ticks played (0 .. len)
	float		rate;			// Ticks per tick (negative: reversed)
	unsigned	repeat;			// Stutter: play this start once more
	float		gain;			// 0 until the memory holds enough to play it
} grain;

typedef struct
{
	unsigned char*	mem;
	float		sample_rate;
	unsigned	w;				// The write head (ticks; wraps freely, the memory is a power of two)
	unsigned	heard;			// Ticks recorded since reset (stops counting at kMem)
	grain		g[2][2];		// Two readers (left, right), two grains each, half a fragment apart
	float		phase;			// 0..1 through a fragment (grain 1 is half a cycle behind)
	float		drift, drift_to;	// Drift's wander, -1..1
	float		lp[2];			// Tone
	float		acc_l, acc_r;	// The input pair being averaged
	unsigned	ph;				// 1 on the second frame of a pair
	float		prev[2], cur[2];	// The last two 24 kHz outputs
	float		tail;
	unsigned	seed;
	tg_ramp		mix;
	unsigned	primed;
	unsigned	quiet, hold;
	tg_mod		mod;			// The mod LFO
} echomemory_state;


static void echomemory_reset(void* state)
{
	echomemory_state* st = (echomemory_state*)state;
	unsigned char* mem = st->mem;
	float sr = st->sample_rate;
	unsigned hold = st->hold;
	memset(st, 0, sizeof(*st));
	st->mem = mem;
	st->sample_rate = sr;
	st->hold = hold;
	st->seed = 0xEC40u;
	for (unsigned r = 0; r < 2; r++)
		for (unsigned k = 0; k < 2; k++)
			st->g[r][k].rate = 1.0f;
}

static void echomemory_init(void* state, const mp_init_info* info)
{
	TG_HELLO(info, "Echo Memory 1.2.0");
	echomemory_state* st = (echomemory_state*)state;
	st->mem = (unsigned char*)info->buffer;
	st->sample_rate = info->sample_rate;
	st->hold = tg_hold_blocks(2.8f, info->sample_rate);
	echomemory_reset(state);
}

static inline float rnd01(unsigned* seed)
{
	return 0.5f * (tg_noise(seed) + 1.0f);
}

// A new fragment for a grain: where it starts and how it plays
static void new_grain(grain* gr, unsigned* seed, float len, float scan_d, float spread_d, unsigned modify, unsigned w, unsigned heard)
{
	unsigned m = modify;
	if (gr->repeat)
	{
		gr->repeat = 0;					// Stutter: the same start again
		gr->pos = 0.0f;
		return;
	}
	if (m == 5u)
		m = 1u + (unsigned)(rnd01(seed) * 3.999f);		// Random: one of the four
	float rate = (m == 1u) ? -1.0f : (m == 2u) ? 2.0f : (m == 3u) ? 0.5f : 1.0f;
	// How far back it starts: Time at least (it plays forward toward now),
	// plus Scan, plus Spread's scatter, all inside what the memory holds
	float span = fabsf(rate) * len;
	float d = len + scan_d + spread_d * rnd01(seed);
	// Never closer than 40 ticks (more than a chunk, so it only reads what's
	// recorded), and up an octave it catches up with now, so further back
	float lo = (0.0f < rate) ? (rate - 1.0f) * len + 40.0f : 40.0f;
	float hi = (float)kMem - 8.0f - ((rate < 0.0f) ? span : 0.0f);
	if (d < lo)
		d = lo;
	// Not heard that far back yet (just after a reset): this fragment stays
	// silent rather than playing a shorter echo than asked for
	gr->gain = (d <= (float)heard - 8.0f) ? 1.0f : 0.0f;
	if (d < lo)
		d = lo;
	if (hi < d)
		d = hi;
	if (d < lo)
		d = lo;
	gr->start = (float)((w - (unsigned)d) & (kMem - 1u)) + (float)kMem;
	gr->pos = 0.0f;
	gr->rate = rate;
	gr->repeat = (m == 4u);
}

// One grain's sample: start + pos x rate, between two bytes
static inline float tap(const unsigned char* mem, const grain* gr)
{
	float at = gr->start + gr->pos * gr->rate;		// (Always positive: see w)
	unsigned i = (unsigned)at;
	float f = at - (float)i;
	float a = (float)k_mulaw[mem[i & (kMem - 1u)]], b = (float)k_mulaw[mem[(i + 1u) & (kMem - 1u)]];
	return (a + (b - a) * f) * gr->gain;
}

static void echomemory_process(void* state, const mp_fx_block* blk)
{
	echomemory_state* st = (echomemory_state*)state;
	float mod_copy[kParamCount];
	const float* p = tg_mod_run(&st->mod, blk, st->sample_rate, k_params, kParamCount, kMDest, k_mod_to, sizeof(k_mod_to), mod_copy);
	unsigned frames = blk->frames;
	float hr = 0.5f * st->sample_rate;

	// Asleep: no input, no echoes for as long as the memory lasts
	if (tg_idle(&st->quiet, st->hold, tg_on(p[kFreeze]) ? 1.0f : st->tail, blk))
	{
		memcpy(blk->out_l, blk->in_l, frames * sizeof(float));
		memcpy(blk->out_r, blk->in_r, frames * sizeof(float));
		st->heard = 0;
		st->primed = 0;
		return;
	}

	float len = tg_clamp(p[kTime], 20.0f, 1000.0f) * 0.001f * hr;		// A fragment, in ticks
	float room = (float)kMem - 3.0f * len - 16.0f;						// What Scan and Spread can reach
	if (room < 0.0f)
		room = 0.0f;
	// Drift: a new wander target every 2 s or so, approached slowly
	if (rnd01(&st->seed) < (float)frames / (2.0f * st->sample_rate))
		st->drift_to = tg_noise(&st->seed);
	st->drift += (st->drift_to - st->drift) * tg_clamp((float)frames / st->sample_rate, 0.0f, 1.0f);
	float scan = tg_clamp(p[kScan] + 0.5f * p[kDrift] * st->drift, 0.0f, 1.0f);
	float scan_d = scan * room * 0.7f;
	float spread_d = p[kSpread] * room * 0.3f;
	unsigned modify = tg_choice(p[kModify]);
	if (5u < modify)
		modify = 0u;
	float coll = tg_clamp(p[kCollect], 0.0f, 1.0f) * 0.95f;
	unsigned frozen = tg_on(p[kFreeze]);
	float in_gain = blk->engaged ? 1.0f : 0.0f;
	if (!blk->engaged  &&  0.3f < coll)
		coll = 0.3f;						// Ringing out as a Live FX: it ends within the memory's length
	float tone_c = tg_onepole_coef(p[kTone], hr);
	tg_ramp_begin(&st->mix, p[kMix], frames, st->primed);
	if (!st->primed)
	{
		for (unsigned r = 0; r < 2; r++)
			for (unsigned k = 0; k < 2; k++)
				new_grain(&st->g[r][k], &st->seed, len, 0.0f, 0.0f, 0u, st->w, st->heard);
		st->phase = 0.0f;
	}
	st->primed = 1;
	float inc = 1.0f / fmaxf(len, 1.0f);
	const float s16 = 1.0f / 32767.0f;

	float mix = st->mix.value, mix_step = st->mix.step;
	float tail = 0.0f;
	unsigned char* const mem = st->mem;
	float acc_l = st->acc_l, acc_r = st->acc_r;
	float prev_l = st->prev[0], prev_r = st->prev[1], cur_l = st->cur[0], cur_r = st->cur[1];
	float lp_l = st->lp[0], lp_r = st->lp[1];
	unsigned ph = st->ph;

	// Chunks of up to 64 frames (32 ticks), a stage per pass
	float xin[33], ey[2][33];
	for (unsigned i0 = 0; i0 < frames; i0 += 64u)
	{
		unsigned n = (frames - i0 < 64u) ? frames - i0 : 64u;
		const float* in_l = blk->in_l + i0;
		const float* in_r = blk->in_r + i0;

		// Pass 1: the ticks (pairs of frames, both sides, averaged)
		unsigned nt = 0, ph0 = ph, j = 0;
		if (ph  &&  0u < n)
		{
			xin[nt++] = 0.25f * (acc_l + in_l[0] + acc_r + in_r[0]);
			j = 1;
		}
		for (; j + 1u < n; j += 2u)
			xin[nt++] = 0.25f * (in_l[j] + in_l[j + 1u] + in_r[j] + in_r[j + 1u]);
		if (j < n)
		{
			acc_l = in_l[j];
			acc_r = in_r[j];
			ph = 1;
		}
		else
			ph = 0;

		// Pass 2: the fragments. Grain 0 starts anew at phase 0, grain 1
		// at phase 0.5; their triangle windows always sum to 1.
		for (unsigned r = 0; r < 2u; r++)
		{
			grain* g0 = &st->g[r][0];
			grain* g1 = &st->g[r][1];
			float phs = st->phase;
			float spread_r = spread_d * (r ? 1.0f : 0.6f);		// The sides scatter differently
			for (unsigned t = 0; t < nt; t++)
			{
				float before = phs;
				phs += inc;
				if (1.0f <= phs)
				{
					phs -= 1.0f;
					new_grain(g0, &st->seed, len, scan_d, spread_r, modify, st->w + t, st->heard);
				}
				else if (before < 0.5f  &&  0.5f <= phs)
					new_grain(g1, &st->seed, len, scan_d, spread_r, modify, st->w + t, st->heard);
				float wa = 1.0f - fabsf(2.0f * phs - 1.0f);
				float a = tap(mem, g0), b = tap(mem, g1);
				g0->pos += 1.0f;
				g1->pos += 1.0f;
				ey[r][t] = (b + (a - b) * wa) * s16;
			}
			if (r == 1u)
				st->phase = phs;
		}

		// Pass 3: tone, record (what's played and the echoes collected),
		// and out with the frames between ticks interpolated
		unsigned w = st->w;
		for (unsigned t = 0; t < nt; t++)
		{
			lp_l += (ey[0][t] - lp_l) * tone_c;
			lp_r += (ey[1][t] - lp_r) * tone_c;
			ey[0][t] = lp_l;
			ey[1][t] = lp_r;
			if (!frozen)
				mem[(w + t) & (kMem - 1u)] = mu_encode(xin[t] * in_gain + tg_sat(0.5f * (lp_l + lp_r) * coll));
			tail = fmaxf(tail, fabsf(lp_l) + fabsf(lp_r));
		}
		if (!frozen)
		{
			// Frozen, the write head stands still too, so the fragments keep
			// their places in what the memory holds
			st->w = w + nt;
			st->heard = (st->heard + nt < kMem) ? st->heard + nt : kMem;
		}

		float* out_l = blk->out_l + i0;
		float* out_r = blk->out_r + i0;
		unsigned t = 0;
		j = 0;
		// Mix: the dry stays whole up to halfway, the echoes reach full by
		// halfway (each gain stepped across the chunk; Mix ramps smoothly)
		float mix_end = mix + mix_step * (float)n;
		float dg = tg_clamp(2.0f - 2.0f * mix, 0.0f, 1.0f), wg = tg_clamp(2.0f * mix, 0.0f, 1.0f);
		float dg_step = (tg_clamp(2.0f - 2.0f * mix_end, 0.0f, 1.0f) - dg) / (float)n;
		float wg_step = (tg_clamp(2.0f * mix_end, 0.0f, 1.0f) - wg) / (float)n;
		mix = mix_end;
#define OUT(j, wl, wr) \
		{ \
			float il = in_l[j], ir = in_r[j]; \
			out_l[j] = il * dg + (wl) * wg; \
			out_r[j] = ir * dg + (wr) * wg; \
			dg += dg_step; \
			wg += wg_step; \
		}
		if (ph0  &&  0u < n)
		{
			prev_l = cur_l;
			prev_r = cur_r;
			cur_l = ey[0][0];
			cur_r = ey[1][0];
			t = 1;
			OUT(0, 0.5f * (prev_l + cur_l), 0.5f * (prev_r + cur_r))
			j = 1;
		}
		for (; j + 1u < n; j += 2u)
		{
			OUT(j, cur_l, cur_r)
			prev_l = cur_l;
			prev_r = cur_r;
			cur_l = ey[0][t];
			cur_r = ey[1][t];
			t++;
			OUT(j + 1u, 0.5f * (prev_l + cur_l), 0.5f * (prev_r + cur_r))
		}
		if (j < n)
			OUT(j, cur_l, cur_r)
#undef OUT
	}
	st->acc_l = acc_l;
	st->acc_r = acc_r;
	st->prev[0] = prev_l;
	st->prev[1] = prev_r;
	st->cur[0] = cur_l;
	st->cur[1] = cur_r;
	st->lp[0] = lp_l;
	st->lp[1] = lp_r;
	st->ph = ph;
	st->lp[0] = tg_flush(st->lp[0]);
	st->lp[1] = tg_flush(st->lp[1]);
	st->tail = tail;

	tg_ramp_end(&st->mix, p[kMix]);
}

static unsigned echomemory_tail(void* state)
{
	return 0.0002f < ((echomemory_state*)state)->tail;
}

const mp_fx_desc mp_echomemory_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.echomemory", "Echo Memory", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kScan, kCollect,
	sizeof(echomemory_state), kMem,
	echomemory_init, echomemory_reset, echomemory_process, echomemory_tail,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_DELAY_LOOP,
};

MP_FX_ENTRY(mp_echomemory_desc);
