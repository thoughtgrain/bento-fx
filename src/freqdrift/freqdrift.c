//
//  freqdrift.c
//  Freq Drift: a frequency shifter. It moves every frequency by the same
//  number of Hz, so harmonics stop lining up: small shifts give slow
//  phasing and beating, large ones metallic, clangy tones.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  A pair of allpass chains splits the signal into two versions 90 degrees
//  apart (a Hilbert transformer). Multiplying them by a cosine and a sine
//  and adding gives the upshifted sound; subtracting gives the downshifted
//  one. Alt blends from the up output to the down output. Spread shifts the
//  two channels apart; the LFO moves the shift, with Lag offsetting the
//  right channel. Phase "Off" runs the LFO free; other values restart it on
//  each note (as a track insert).
//
//  1.2: Fdbk sends the shifted sound back in, so each pass shifts again:
//  the classic spiralling, endlessly climbing (or falling) frequency-shifter
//  sound. The chains run in 32-frame chunks, so the feedback comes back one
//  chunk late (0.67 ms), from a small buffer in the plugin's state; when a
//  chunk's feedback peaks past full scale, the next chunk's feedback gain
//  eases back (cheaper than a saturator on every sample, and it keeps the
//  spiral clean). With no input and the feedback died away, it sleeps.
//

#include "../tg_dsp.h"

#define kMaxShift	2500.0f		// Hz at full Shift
#define kChunk		32u

enum { kShift, kAlt, kFeedback, kSpread, kEnv, kSpeed, kDepth, kShape, kPhase, kLag, kMix, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "shift",  "Shift",  -1.0f, 1.0f,  0.1f,  mp_unit_percent, mp_curve_linear },	// Cubed, to +-2.5 kHz
	{ "alt",    "Alt",    0.0f,  1.0f,  0.0f,  mp_unit_percent, mp_curve_linear },
	{ "fdbk",   "Fdbk",   0.0f,  0.95f, 0.0f,  mp_unit_percent, mp_curve_linear },
	{ "spread", "Spread", -1.0f, 1.0f,  0.0f,  mp_unit_percent, mp_curve_linear },	// Up to 50 Hz apart
	{ "env",    "Env",    -1.0f,  1.0f,     0.0f,    mp_unit_percent, mp_curve_linear },	// The input's level moves it
	{ "speed",  "Speed",  0.02f, 20.0f, 0.3f,  mp_unit_hz,      mp_curve_exp },
	{ "depth",  "Depth",  0.0f,  1.0f,  0.0f,  mp_unit_percent, mp_curve_linear },	// Up to +-200 Hz
	{ "shape",  "Shape",  0.0f,   5.0f,     0.0f,    mp_unit_choice,  mp_curve_linear },
	{ "phase",  "Phase",  0.0f,  4.0f,  0.0f,  mp_unit_choice,  mp_curve_linear },
	{ "lag",    "Lag",    0.0f,  1.0f,  0.0f,  mp_unit_percent, mp_curve_linear },
	{ "mix",    "Mix",    0.0f,  1.0f,  1.0f,  mp_unit_percent, mp_curve_linear },
};


static const char* const* const k_choices[kParamCount] = { 0, 0, 0, 0, 0, 0, 0, k_tg_lfo_names, k_tg_phase_names, 0, 0 };

// Hilbert allpass pair (Olli Niemitalo's design), as squared coefficients
static const float k_ap_a[4] = { 0.47940086558884f, 0.87621849353931f, 0.976597589508199f, 0.997499255935139f };
static const float k_ap_b[4] = { 0.161758498367701f, 0.733028932341480f, 0.945349700329112f, 0.990599156684529f };

typedef struct
{
	float	x1[4], x2[4], y1[4], y2[4];
} chain;

typedef struct
{
	float		sample_rate;
	chain		a[2], b[2];
	float		b_delay[2];		// Path A is one sample behind
	float		cos_[2], sin_[2];	// Each channel's oscillator
	float		lfo;
	tg_ramp		mix, alt;
	unsigned	primed;
	float		fb[2][kChunk];	// The last chunk's shifted output, for Fdbk
	float		fb_peak;
	float		fb_gain;		// Eases back when the feedback peaks past 1
	unsigned	quiet, hold;
	float		envf;			// Env's follower
	float		in_peak;		// Last block's input peak (|L| + |R|, near enough), for Env
	float		held;			// The LFO's S&H value
	unsigned	seed;
} freqdrift_state;


// Run one allpass chain over n samples, x to y. Each section is
// y[n] = k (x[n] + y[n-2]) - x[n-2], so samples go in pairs: a pair depends
// only on the pair before, and all four sections run together with their
// state in registers.
static void run_chain(chain* ch, const float* k, const float* x, float* y, unsigned n)
{
	float xm1[4], xm2[4], ym1[4], ym2[4], c[4];
#pragma GCC unroll 4
	for (unsigned s = 0; s < 4; s++)
	{
		xm1[s] = ch->x1[s]; xm2[s] = ch->x2[s]; ym1[s] = ch->y1[s]; ym2[s] = ch->y2[s]; c[s] = k[s];
	}
	// Four samples at a time: a section's output two samples on depends only
	// on what's two back, so within four the history needs no copying round
	// (the compiler can name each value once)
	unsigned j = 0;
	for (; j + 3u < n; j += 4u)
	{
		float a = x[j], b = x[j + 1u], d = x[j + 2u], e = x[j + 3u];
#pragma GCC unroll 4
		for (unsigned s = 0; s < 4; s++)
		{
			float ya = c[s] * (a + ym2[s]) - xm2[s];
			float yb = c[s] * (b + ym1[s]) - xm1[s];
			float yd = c[s] * (d + ya) - a;
			float ye = c[s] * (e + yb) - b;
			xm2[s] = d; xm1[s] = e; ym2[s] = yd; ym1[s] = ye;
			a = ya;
			b = yb;
			d = yd;
			e = ye;
		}
		y[j] = a;
		y[j + 1u] = b;
		y[j + 2u] = d;
		y[j + 3u] = e;
	}
	for (; j + 1u < n; j += 2u)
	{
		float a = x[j], b = x[j + 1u];
#pragma GCC unroll 4
		for (unsigned s = 0; s < 4; s++)
		{
			float ya = c[s] * (a + ym2[s]) - xm2[s];
			float yb = c[s] * (b + ym1[s]) - xm1[s];
			xm2[s] = a; xm1[s] = b; ym2[s] = ya; ym1[s] = yb;
			a = ya;
			b = yb;
		}
		y[j] = a;
		y[j + 1u] = b;
	}
	if (j < n)
	{
		float a = x[j];
#pragma GCC unroll 4
		for (unsigned s = 0; s < 4; s++)
		{
			float ya = c[s] * (a + ym2[s]) - xm2[s];
			xm2[s] = xm1[s]; xm1[s] = a; ym2[s] = ym1[s]; ym1[s] = ya;
			a = ya;
		}
		y[j] = a;
	}
#pragma GCC unroll 4
	for (unsigned s = 0; s < 4; s++)
	{
		ch->x1[s] = xm1[s]; ch->x2[s] = xm2[s]; ch->y1[s] = ym1[s]; ch->y2[s] = ym2[s];
	}
}

static void freqdrift_reset(void* state)
{
	freqdrift_state* st = (freqdrift_state*)state;
	float sr = st->sample_rate;
	unsigned hold = st->hold;
	memset(st, 0, sizeof(*st));
	st->sample_rate = sr;
	st->hold = hold;
	st->cos_[0] = st->cos_[1] = 1.0f;
	st->fb_gain = 1.0f;
}

static void freqdrift_init(void* state, const mp_init_info* info)
{
	TG_HELLO(info, "Freq Drift 1.2.0");
	((freqdrift_state*)state)->sample_rate = info->sample_rate;
	((freqdrift_state*)state)->hold = tg_hold_blocks(0.05f, info->sample_rate);
	freqdrift_reset(state);
}

static void freqdrift_process(void* state, const mp_fx_block* blk)
{
	freqdrift_state* st = (freqdrift_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;

	// Asleep: no input, the feedback died away
	if (tg_idle(&st->quiet, st->hold, st->fb_peak, blk))
	{
		memcpy(blk->out_l, blk->in_l, frames * sizeof(float));
		memcpy(blk->out_r, blk->in_r, frames * sizeof(float));
		st->mix.value = p[kMix];
		st->alt.value = p[kAlt];
		return;
	}

	float start = tg_start_phase(p[kPhase]);
	if (0.0f <= start  &&  tg_note_on(blk))
		st->lfo = start;
	float next = st->lfo + (float)frames * p[kSpeed] / st->sample_rate;
	if (1.0f <= next)
		st->held = tg_noise(&st->seed);
	st->lfo = tg_wrap(next);
	unsigned shape = tg_choice(p[kShape]);
	if (TG_LFO_SH < shape)
		shape = TG_LFO_SH;
	// Env: the input's level moves the shift, up to 500 Hz either way
	float env_hz = (p[kEnv] != 0.0f) ? 500.0f * p[kEnv] * tg_env_run(&st->envf, st->in_peak, frames, st->sample_rate) : 0.0f;

	// Each channel's shift for this block, and the rotation that makes it
	float rot_c[2], rot_s[2];
	float s = p[kShift];
	for (unsigned c = 0; c < 2; c++)
	{
		float lfo = tg_lfo(tg_wrap(st->lfo + (c ? 0.5f * p[kLag] : 0.0f)), shape, st->held);
		float hz = s * s * s * kMaxShift + 200.0f * p[kDepth] * lfo + (c ? 25.0f : -25.0f) * p[kSpread] + env_hz;
		float w = TG_TWO_PI * hz / st->sample_rate;
		rot_c[c] = cosf(w);
		rot_s[c] = sinf(w);

		// Keep the oscillator on the unit circle
		float mag = st->cos_[c] * st->cos_[c] + st->sin_[c] * st->sin_[c];
		float fix = 1.5f - 0.5f * mag;
		st->cos_[c] *= fix;
		st->sin_[c] *= fix;
	}

	tg_ramp_begin(&st->mix, p[kMix], frames, st->primed);
	tg_ramp_begin(&st->alt, p[kAlt], frames, st->primed);
	st->primed = 1;

	// In chunks of up to 32 frames: each allpass chain runs over the chunk
	// in one tight loop, then the shift is applied
	float mix = st->mix.value, mix_step = st->mix.step;
	float blend = 1.0f - 2.0f * st->alt.value, blend_step = -2.0f * st->alt.step;	// Alt as the sign of the sine term
	float fbk = p[kFeedback];
	unsigned feeding = (0.0f < fbk);
	float peak = 0.0f;
	float in_pk = 0.0f;
	for (unsigned i0 = 0; i0 < frames; i0 += kChunk)
	{
		unsigned n = (frames - i0 < kChunk) ? frames - i0 : kChunk;
		float re[2][kChunk + 1u], im[2][kChunk];
		float fed[2][kChunk];
		for (unsigned c = 0; c < 2; c++)
		{
			const float* in = c ? blk->in_r + i0 : blk->in_l + i0;
			if (feeding)
			{
				// The input plus the last chunk's shifted sound
				// Scaled by 0.7: where the two paths drift out of quadrature
				// (the very bottom and the very top) the shifter can gain up to
				// 3 dB, so 0.95 x 0.7 x 1.41 keeps the loop below 1 everywhere
				float g = 0.7f * fbk * st->fb_gain;
				for (unsigned j = 0; j < n; j++)
					fed[c][j] = in[j] + g * st->fb[c][j];
				in = fed[c];
			}
			// Path A, one sample late: written one slot along, after the
			// last chunk's final sample
			re[c][0] = st->b_delay[c];
			run_chain(&st->a[c], k_ap_a, in, re[c] + 1, n);
			st->b_delay[c] = re[c][n];
			run_chain(&st->b[c], k_ap_b, in, im[c], n);
		}

		float cl = st->cos_[0], sl = st->sin_[0], cr = st->cos_[1], sr = st->sin_[1];
		float m = mix, bl = blend;
		float pk = 0.0f;
#define OUT_LOOP(WET_ONLY) \
		for (unsigned j = 0; j < n; j++) \
		{ \
			/* Up = re cos + im sin, down = re cos - im sin; Alt blends from one to the other */ \
			float wl = re[0][j] * cl + bl * im[0][j] * sl; \
			float wr = re[1][j] * cr + bl * im[1][j] * sr; \
			if (feeding) \
			{ \
				st->fb[0][j] = wl; \
				st->fb[1][j] = wr; \
				pk = fmaxf(pk, fmaxf(fabsf(wl), fabsf(wr))); \
			} \
			if (WET_ONLY) \
			{ \
				blk->out_l[i0 + j] = tg_safe(wl); \
				blk->out_r[i0 + j] = tg_safe(wr); \
			} \
			else \
			{ \
				float xl = blk->in_l[i0 + j], xr = blk->in_r[i0 + j]; \
				in_pk = fmaxf(in_pk, fabsf(xl) + fabsf(xr)); \
				blk->out_l[i0 + j] = tg_safe(xl + (wl - xl) * m); \
				blk->out_r[i0 + j] = tg_safe(xr + (wr - xr) * m); \
				m += mix_step; \
			} \
			float t = cl * rot_c[0] - sl * rot_s[0]; \
			sl = sl * rot_c[0] + cl * rot_s[0]; \
			cl = t; \
			t = cr * rot_c[1] - sr * rot_s[1]; \
			sr = sr * rot_c[1] + cr * rot_s[1]; \
			cr = t; \
			bl += blend_step; \
		}
		if (mix_step == 0.0f  &&  1.0f <= m)
		{
			OUT_LOOP(1)
		}
		else
		{
			OUT_LOOP(0)
		}
#undef OUT_LOOP
		// Feedback past full scale: ease the gain back for the next chunk
		st->fb_gain = (1.0f < pk * st->fb_gain) ? st->fb_gain / pk : fminf(1.0f, st->fb_gain * 1.05f);
		st->cos_[0] = cl; st->sin_[0] = sl; st->cos_[1] = cr; st->sin_[1] = sr;
		mix = m;
		blend = bl;
		peak = fmaxf(peak, pk);
	}
	if (!feeding)
		memset(st->fb, 0, sizeof(st->fb));
	st->fb_peak = peak + fabsf(st->a[0].y1[3]) + fabsf(st->a[1].y1[3]);
	tg_ramp_end(&st->mix, p[kMix]);
	tg_ramp_end(&st->alt, p[kAlt]);
	for (unsigned c = 0; c < 2; c++)
	{
		st->b_delay[c] = tg_flush(st->b_delay[c]);
		for (unsigned k = 0; k < 4; k++)
		{
			st->a[c].x1[k] = tg_flush(st->a[c].x1[k]); st->a[c].x2[k] = tg_flush(st->a[c].x2[k]);
			st->a[c].y1[k] = tg_flush(st->a[c].y1[k]); st->a[c].y2[k] = tg_flush(st->a[c].y2[k]);
			st->b[c].x1[k] = tg_flush(st->b[c].x1[k]); st->b[c].x2[k] = tg_flush(st->b[c].x2[k]);
			st->b[c].y1[k] = tg_flush(st->b[c].y1[k]); st->b[c].y2[k] = tg_flush(st->b[c].y2[k]);
		}
	}
	st->in_peak = 0.5f * in_pk;
}

const mp_fx_desc mp_freqdrift_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.freqdrift", "Freq Drift", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kShift, kAlt,
	sizeof(freqdrift_state), 0,
	freqdrift_init, freqdrift_reset, freqdrift_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_MULTI,
};

MP_FX_ENTRY(mp_freqdrift_desc);
