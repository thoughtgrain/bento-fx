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

#include "../tg_dsp.h"

#define kMaxShift	2500.0f		// Hz at full Shift

enum { kSpeed, kDepth, kPhase, kLag, kShift, kSpread, kAlt, kMix, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "speed",  "Speed",  0.02f, 20.0f, 0.3f,  mp_unit_hz,      mp_curve_exp },
	{ "depth",  "Depth",  0.0f,  1.0f,  0.0f,  mp_unit_percent, mp_curve_linear },	// Up to +-200 Hz
	{ "phase",  "Phase",  0.0f,  4.0f,  0.0f,  mp_unit_choice,  mp_curve_linear },
	{ "lag",    "Lag",    0.0f,  1.0f,  0.0f,  mp_unit_percent, mp_curve_linear },
	{ "shift",  "Shift",  -1.0f, 1.0f,  0.1f,  mp_unit_percent, mp_curve_linear },	// Cubed, to +-2.5 kHz
	{ "spread", "Spread", -1.0f, 1.0f,  0.0f,  mp_unit_percent, mp_curve_linear },	// Up to 50 Hz apart
	{ "alt",    "Alt",    0.0f,  1.0f,  0.0f,  mp_unit_percent, mp_curve_linear },
	{ "mix",    "Mix",    0.0f,  1.0f,  1.0f,  mp_unit_percent, mp_curve_linear },
};

static const char* const* const k_choices[kParamCount] = { 0, 0, k_tg_phase_names, 0, 0, 0, 0, 0 };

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
} freqdrift_state;


static float run_chain(chain* ch, const float* k, float x)
{
	for (unsigned s = 0; s < 4; s++)
	{
		// y[n] = k (x[n] + y[n-2]) - x[n-2]
		float y = k[s] * (x + ch->y2[s]) - ch->x2[s];
		ch->x2[s] = ch->x1[s];
		ch->x1[s] = x;
		ch->y2[s] = ch->y1[s];
		ch->y1[s] = y;
		x = y;
	}
	return x;
}

static void freqdrift_reset(void* state)
{
	freqdrift_state* st = (freqdrift_state*)state;
	float sr = st->sample_rate;
	memset(st, 0, sizeof(*st));
	st->sample_rate = sr;
	st->cos_[0] = st->cos_[1] = 1.0f;
}

static void freqdrift_init(void* state, const mp_init_info* info)
{
	((freqdrift_state*)state)->sample_rate = info->sample_rate;
	freqdrift_reset(state);
}

static void freqdrift_process(void* state, const mp_fx_block* blk)
{
	freqdrift_state* st = (freqdrift_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;

	float start = tg_start_phase(p[kPhase]);
	if (0.0f <= start  &&  tg_note_on(blk))
		st->lfo = start;
	st->lfo = tg_wrap(st->lfo + (float)frames * p[kSpeed] / st->sample_rate);

	// Each channel's shift for this block, and the rotation that makes it
	float rot_c[2], rot_s[2];
	float s = p[kShift];
	for (unsigned c = 0; c < 2; c++)
	{
		float lfo = tg_sin1(tg_wrap(st->lfo + (c ? 0.5f * p[kLag] : 0.0f)));
		float hz = s * s * s * kMaxShift + 200.0f * p[kDepth] * lfo + (c ? 25.0f : -25.0f) * p[kSpread];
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

	for (unsigned i = 0; i < frames; i++)
	{
		float in[2] = { blk->in_l[i], blk->in_r[i] };
		float out[2];
		float mix = tg_ramp_next(&st->mix);
		float alt = tg_ramp_next(&st->alt);
		for (unsigned c = 0; c < 2; c++)
		{
			float re = st->b_delay[c];			// Path A, one sample late
			st->b_delay[c] = run_chain(&st->a[c], k_ap_a, in[c]);
			float im = run_chain(&st->b[c], k_ap_b, in[c]);

			float up = re * st->cos_[c] + im * st->sin_[c];
			float down = re * st->cos_[c] - im * st->sin_[c];
			float wet = up + (down - up) * alt;
			out[c] = tg_safe(in[c] + (wet - in[c]) * mix);

			float nc = st->cos_[c] * rot_c[c] - st->sin_[c] * rot_s[c];
			st->sin_[c] = st->sin_[c] * rot_c[c] + st->cos_[c] * rot_s[c];
			st->cos_[c] = nc;
		}
		blk->out_l[i] = out[0];
		blk->out_r[i] = out[1];
	}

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
}

const mp_fx_desc mp_freqdrift_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.freqdrift", "Freq Drift", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	kShift, kAlt,
	sizeof(freqdrift_state), 0,
	freqdrift_init, freqdrift_reset, freqdrift_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_MULTI,
};

MP_FX_ENTRY(mp_freqdrift_desc);
