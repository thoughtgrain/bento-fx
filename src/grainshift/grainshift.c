//
//  grainshift.c
//  Grain Shift: a granular pitch shifter with an LFO on the pitch,
//  feedback for climbing or falling cascades, and filters on the wet sound.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Two read heads move through a delay line at the new speed, half a grain
//  apart. Each one fades in and out over its grain (a Hann window), and the
//  two windows add up to one, so a head always jumps back while it's silent.
//  Window sets the grain length: short is tight and buzzy, long is smooth
//  and smeared. Feedback sends the shifted sound back in, so each pass
//  shifts again.
//

#include "../tg_dsp.h"

#define kLineFrames		16384u		// 341 ms: room for a 200 ms grain at up to two octaves up

enum { kTune, kWindow, kFeedback, kModDepth, kHPF, kLPF, kModSpeed, kMix, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "tune",  "Tune",  -24.0f, 24.0f,    7.0f,     mp_unit_int,     mp_curve_linear },	// Semitones
	{ "win",   "Window", 10.0f, 200.0f,   60.0f,    mp_unit_ms,      mp_curve_exp },
	{ "fdbk",  "Fdbk",  0.0f,   0.95f,    0.0f,     mp_unit_percent, mp_curve_linear },
	{ "dep",   "Mod",   0.0f,   1.0f,     0.0f,     mp_unit_percent, mp_curve_linear },	// Up to +-1 semitone
	{ "hpf",   "HPF",   20.0f,  4000.0f,  20.0f,    mp_unit_hz,      mp_curve_exp },
	{ "lpf",   "LPF",   200.0f, 20000.0f, 20000.0f, mp_unit_hz,      mp_curve_exp },
	{ "spd",   "Speed", 0.05f,  10.0f,    0.5f,     mp_unit_hz,      mp_curve_exp },
	{ "mix",   "Mix",   0.0f,   1.0f,     0.5f,     mp_unit_percent, mp_curve_linear },
};

typedef struct
{
	short*		ring;			// Interleaved stereo, kLineFrames frames
	float		sample_rate;
	unsigned	pos, filled;
	float		grain;			// Grain phase, 0..1
	float		lfo;
	float		ratio;			// Smoothed playback speed
	float		hp[2], lp[2];
	float		fb[2];
	tg_ramp		mix;
	unsigned	primed;
} grainshift_state;


static void grainshift_reset(void* state)
{
	grainshift_state* st = (grainshift_state*)state;
	st->pos = st->filled = 0;
	st->grain = st->lfo = 0.0f;
	st->ratio = 1.0f;
	st->hp[0] = st->hp[1] = st->lp[0] = st->lp[1] = st->fb[0] = st->fb[1] = 0.0f;
	st->mix.value = st->mix.step = 0.0f;
	st->primed = 0;
}

static void grainshift_init(void* state, const mp_init_info* info)
{
	grainshift_state* st = (grainshift_state*)state;
	st->ring = (short*)info->buffer;
	st->sample_rate = info->sample_rate;
	grainshift_reset(state);
}

static void grainshift_process(void* state, const mp_fx_block* blk)
{
	grainshift_state* st = (grainshift_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;

	float window = p[kWindow] * 0.001f * st->sample_rate;
	float hp_coef = tg_onepole_coef(p[kHPF], st->sample_rate);
	float lp_coef = tg_onepole_coef(p[kLPF], st->sample_rate);
	float fbk = p[kFeedback];

	// Pitch for this block: Tune plus the LFO
	st->lfo = tg_wrap(st->lfo + (float)frames * p[kModSpeed] / st->sample_rate);
	float semis = (float)(int)(p[kTune] + (p[kTune] < 0.0f ? -0.5f : 0.5f)) + p[kModDepth] * tg_sin1(st->lfo);
	float ratio = tg_exp2(semis / 12.0f);
	if (!st->primed)
		st->ratio = ratio;
	float ratio_step = (ratio - st->ratio) / (float)frames;
	float mix = st->primed ? st->mix.value : p[kMix];
	float mix_step = (p[kMix] - mix) / (float)frames;
	st->mix.value = p[kMix];
	st->primed = 1;

	// Locals, so they stay in registers
	short* const ring = st->ring;
	unsigned pos = st->pos, filled = st->filled;
	float grain = st->grain, r = st->ratio;
	float hp_l = st->hp[0], hp_r = st->hp[1], lp_l = st->lp[0], lp_r = st->lp[1];
	float fb_l = st->fb[0], fb_r = st->fb[1];
	unsigned down = (st->ratio <= 1.0f);
	float inv_window = 1.0f / window;
	const float scale = 1.0f / 32767.0f;

	for (unsigned i = 0; i < frames; i++)
	{
		float xl = blk->in_l[i], xr = blk->in_r[i];
		short* w = ring + 2u * (pos & (kLineFrames - 1u));
		w[0] = tg_to_short(tg_sat(xl + fbk * fb_l));
		w[1] = tg_to_short(tg_sat(xr + fbk * fb_r));
		filled += (filled < kLineFrames);

		// The delay grows (pitch down) or shrinks (pitch up) across a grain;
		// the second head is half a grain behind
		float h2 = (grain < 0.5f) ? grain + 0.5f : grain - 0.5f;
		float d1 = 1.0f + (down ? grain : 1.0f - grain) * window;
		float d2 = 1.0f + (down ? h2 : 1.0f - h2) * window;
		float sw = tg_sin1(0.5f * grain);			// sin(pi grain)
		float w1 = sw * sw;							// Hann; the other head's is 1 - w1
		float w2 = 1.0f - w1;

		// Both heads, both channels (silent where nothing's written yet)
		unsigned i1 = (unsigned)d1, i2 = (unsigned)d2;
		float f1 = d1 - (float)i1, f2 = d2 - (float)i2;
		if (filled < kLineFrames)				// Only in the first third of a second
		{
			if (filled <= i1 + 1u) w1 = 0.0f;
			if (filled <= i2 + 1u) w2 = 0.0f;
		}
		const short* a1 = ring + 2u * ((pos - i1) & (kLineFrames - 1u));
		const short* b1 = ring + 2u * ((pos - i1 - 1u) & (kLineFrames - 1u));
		const short* a2 = ring + 2u * ((pos - i2) & (kLineFrames - 1u));
		const short* b2 = ring + 2u * ((pos - i2 - 1u) & (kLineFrames - 1u));
		w1 *= scale;
		w2 *= scale;
		float wl = w1 * ((float)a1[0] + ((float)b1[0] - (float)a1[0]) * f1) + w2 * ((float)a2[0] + ((float)b2[0] - (float)a2[0]) * f2);
		float wr = w1 * ((float)a1[1] + ((float)b1[1] - (float)a1[1]) * f1) + w2 * ((float)a2[1] + ((float)b2[1] - (float)a2[1]) * f2);

		hp_l += (wl - hp_l) * hp_coef;
		hp_r += (wr - hp_r) * hp_coef;
		wl -= hp_l;
		wr -= hp_r;
		lp_l += (wl - lp_l) * lp_coef;
		lp_r += (wr - lp_r) * lp_coef;
		fb_l = lp_l;
		fb_r = lp_r;

		blk->out_l[i] = tg_safe(xl + (lp_l - xl) * mix);
		blk->out_r[i] = tg_safe(xr + (lp_r - xr) * mix);
		mix += mix_step;

		// The grain moves by |1 - ratio| / window per frame
		grain += fabsf(1.0f - r) * inv_window;
		if (1.0f <= grain)
			grain -= 1.0f;
		r += ratio_step;
		down = (r <= 1.0f);
		pos++;
	}

	st->pos = pos;
	st->filled = filled;
	st->grain = grain;
	st->ratio = ratio;
	st->hp[0] = tg_flush(hp_l);
	st->hp[1] = tg_flush(hp_r);
	st->lp[0] = tg_flush(lp_l);
	st->lp[1] = tg_flush(lp_r);
	st->fb[0] = tg_flush(fb_l);
	st->fb[1] = tg_flush(fb_r);
}

const mp_fx_desc mp_grainshift_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.grainshift", "Grain Shift", MP_VERSION(1, 1, 0),
	kParamCount, k_params,
	kTune, kFeedback,
	sizeof(grainshift_state), 2u * kLineFrames * sizeof(short),
	grainshift_init, grainshift_reset, grainshift_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	0, "Thoughtgrain", MP_CATEGORY_MULTI,
};

MP_FX_ENTRY(mp_grainshift_desc);
