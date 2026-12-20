//
//  warmstrip.c
//  Warm Strip: a channel strip for colour. Drive into a filter into a
//  compressor, each with one knob that matters and a button for its
//  character. Nothing wild: it's for making a sound fuller, rounder or
//  more controlled.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Drive pushes the sound into a soft saturator, and the level is brought
//  back down as it goes up, so the knob changes the colour more than the
//  volume. Two buttons choose the kind:
//
//    Tube off (tape)   one gentle stage, up to 20 dB of push, and the top
//                      end softens as you drive it, as tape does
//    Tube on           two stages, one into the next, up to 30 dB: a firmer
//                      edge that keeps its highs
//    Asym off          both halves of the wave are treated alike (odd
//                      harmonics: clean, a little hollow)
//    Asym on           one half is pushed harder (even harmonics too:
//                      thicker, warmer)
//
//  Tone tilts the result darker or brighter around 700 Hz.
//
//  The filter is 12 dB per octave, low-pass, or high-pass with HP on, with
//  Reso for a peak at the cutoff.
//
//  Compress is a whole compressor on one knob: as it goes up the threshold
//  comes down (to -30 dB), the ratio goes up (to 6:1), and the level it
//  takes away is added back. Fast off is 20 ms in and 250 ms out, which
//  lets the front of a note through and holds a mix together; Fast on is
//  1 ms and 60 ms, which grabs drums.
//
//  The saturator is worked out twice for every sample and averaged, which
//  takes away most of the hiss that hard drive on bright sounds would
//  otherwise fold back into the sound.
//

#include "../tg_dsp.h"

enum { kDrive, kTone, kCutoff, kReso, kComp, kMix, kOut, kTube, kAsym, kHP, kFast, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "drive", "Drive",    0.0f,   1.0f,     0.35f,    mp_unit_percent, mp_curve_linear },
	{ "tone",  "Tone",     -1.0f,  1.0f,     0.0f,     mp_unit_percent, mp_curve_linear },
	{ "freq",  "Cutoff",   20.0f,  20000.0f, 12000.0f, mp_unit_hz,      mp_curve_exp },
	{ "reso",  "Reso",     0.0f,   1.0f,     0.0f,     mp_unit_percent, mp_curve_linear },
	{ "comp",  "Compress", 0.0f,   1.0f,     0.3f,     mp_unit_percent, mp_curve_linear },
	{ "mix",   "Mix",      0.0f,   1.0f,     1.0f,     mp_unit_percent, mp_curve_linear },
	{ "out",   "Output",   -12.0f, 12.0f,    0.0f,     mp_unit_db,      mp_curve_linear },
	TG_TOGGLE("tube", "Tube", 0.0f),
	TG_TOGGLE("asym", "Asym", 0.0f),
	TG_TOGGLE("hp",   "HP",   0.0f),
	TG_TOGGLE("fast", "Fast", 0.0f),
};

#define kBias		0.35f		// Asym: how far off centre the wave sits in the saturator
#define kSecond		1.6f		// Tube: the push into the second stage
#define kTiltHz		700.0f
#define kChunk		16u			// Frames between the slow things' updates (a third of a millisecond)

// One channel's filters
typedef struct
{
	float		last;				// The saturator's last input
	float		dc;					// DC blocker (Asym leaves an offset)
	float		loss;				// Tape's softened top
	float		tilt;				// Tone's low half
	tg_svf		svf;
} strip_side;

typedef struct
{
	float		sample_rate;
	strip_side	side[2];
	float		g;					// The filter's frequency, as it glides
	float		gr, gain;			// The compressor: reduction (dB) and the gain it last reached
	tg_ramp		pre, post, tone, mix, out;
	unsigned	primed;
} warmstrip_state;

// What changes slowly: worked out once for each few frames
typedef struct
{
	float		pre, bias;
	float		high, low;			// Tone and the level back: what the highs and the lows are multiplied by
	float		dc_c, loss_c, tilt_c;
	tg_svf_coef	coef;
	unsigned	tube, hp;
} strip_set;

// One channel's drive, tone and filter over a few frames. Returns their peak.
//
// The saturator runs twice a frame (on the point halfway from the last
// input, and on the input) and the two are averaged: its harmonics above
// half the sample rate would fold back down as hiss, and this takes most
// of that away for the cost of one more curve.
static inline float strip_run(strip_side* side, const strip_set* set, const float* in, float* wet, unsigned n)
{
	// (Everything in locals: the compiler can't tell that writing `wet`
	// leaves `set` alone, and would read it again for every frame)
	float last = side->last, dc = side->dc, loss = side->loss, tilt = side->tilt, peak = 0.0f;
	float ic1 = side->svf.ic1, ic2 = side->svf.ic2;
	const float pre = set->pre, bias = set->bias, high = set->high, low = set->low;
	const float dc_c = set->dc_c, loss_c = set->loss_c, tilt_c = set->tilt_c;
	const float a1 = set->coef.a1, a2 = set->coef.a2, a3 = set->coef.a3, k = set->coef.k;
	const unsigned tube = set->tube, hp = set->hp;
	for (unsigned i = 0; i < n; i++)
	{
		// Both points through the curve, their average and, for Tube, the second curve
		float x = in[i] * pre + bias;
		float a = tg_sat(0.5f * (last + x)), b = tg_sat(x);
		last = x;
		float s = 0.5f * (a + b);
		if (tube)
			s = tg_sat(kSecond * s);
		dc += (s - dc) * dc_c;
		loss += (s - dc - loss) * loss_c;
		tilt += (loss - tilt) * tilt_c;
		s = loss * high + tilt * low;

		// The filter (tg_svf_tick, written out)
		float v3 = s - ic2;
		float v1 = a1 * ic1 + a2 * v3;
		float v2 = ic2 + a2 * ic1 + a3 * v3;
		ic1 = 2.0f * v1 - ic1;
		ic2 = 2.0f * v2 - ic2;
		s = hp ? s - k * v1 - v2 : v2;
		wet[i] = s;
		peak = fmaxf(peak, fabsf(s));
	}
	side->svf.ic1 = ic1;
	side->svf.ic2 = ic2;
	side->last = last;
	side->dc = dc;
	side->loss = loss;
	side->tilt = tilt;
	return peak;
}

static void warmstrip_reset(void* state)
{
	warmstrip_state* st = (warmstrip_state*)state;
	float sr = st->sample_rate;
	memset(st, 0, sizeof(*st));
	st->sample_rate = sr;
	st->gain = 1.0f;
}

static void warmstrip_init(void* state, const mp_init_info* info)
{
	((warmstrip_state*)state)->sample_rate = info->sample_rate;
	warmstrip_reset(state);
}

static void warmstrip_process(void* state, const mp_fx_block* blk)
{
	warmstrip_state* st = (warmstrip_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;
	float sr = st->sample_rate;

	// Drive: the push in, and about as much taken back out
	unsigned tube = tg_on(p[kTube]), hp = tg_on(p[kHP]);
	float drive = tg_clamp(p[kDrive], 0.0f, 1.0f);
	float push_db = drive * (tube ? 30.0f : 20.0f);
	float bias = tg_on(p[kAsym]) ? kBias : 0.0f;
	float back_db = -push_db * (tube ? 0.58f : 0.72f) + (tg_on(p[kAsym]) ? 0.9f * drive : 0.0f);
	float loss_c = tube ? 1.0f : tg_onepole_coef(18000.0f - 11000.0f * drive, sr);
	float dc_c = tg_onepole_coef(12.0f, sr), tilt_c = tg_onepole_coef(kTiltHz, sr);

	// The filter: its frequency glides across the block, and its
	// coefficients are worked out for every kChunk frames
	float g_to = tg_svf_g(p[kCutoff], sr);
	if (!st->primed)
		st->g = g_to;
	float g = st->g, g_step = (g_to - g) / (float)frames;
	float k = 1.414f - 1.314f * tg_clamp(p[kReso], 0.0f, 1.0f);

	// The compressor, from its one knob
	float amount = tg_clamp(p[kComp], 0.0f, 1.0f);
	float thr = -30.0f * amount, slope = amount * (1.0f - 1.0f / 6.0f);
	unsigned fast = tg_on(p[kFast]);
	float atk = tg_ms_coef(fast ? 1.0f : 20.0f, sr), rel = tg_ms_coef(fast ? 60.0f : 250.0f, sr);
	// (The gain is worked out once for every kChunk frames, and glides between)
	float atk_n = 1.0f - tg_exp2(-(float)kChunk * atk * 1.4427f), rel_n = 1.0f - tg_exp2(-(float)kChunk * rel * 1.4427f);
	if (fast)
		atk_n = fmaxf(atk_n, 0.5f);
	float makeup_db = (fast ? 0.82f : 0.66f) * slope * fmaxf(-6.0f - thr, 0.0f);
	const float half = 3.0f, inv_knee2 = 0.5f / 6.0f;			// A 6 dB soft knee

	tg_ramp_begin(&st->pre, tg_db(push_db), frames, st->primed);
	tg_ramp_begin(&st->post, tg_db(back_db + makeup_db), frames, st->primed);
	tg_ramp_begin(&st->tone, 0.45f * tg_clamp(p[kTone], -1.0f, 1.0f), frames, st->primed);
	tg_ramp_begin(&st->mix, tg_clamp(p[kMix], 0.0f, 1.0f), frames, st->primed);
	tg_ramp_begin(&st->out, tg_db(p[kOut]), frames, st->primed);
	st->primed = 1;

	float gr = st->gr, gain = st->gain;
	strip_set set;
	set.bias = bias;
	set.dc_c = dc_c;
	set.loss_c = loss_c;
	set.tilt_c = tilt_c;
	set.tube = tube;
	set.hp = hp;
	for (unsigned i0 = 0; i0 < frames; i0 += kChunk)
	{
		unsigned n = (frames - i0 < kChunk) ? frames - i0 : kChunk;
		g += g_step * (float)n;
		set.coef = tg_svf_make(g, k);

		// The slow things, as they are for these frames. Tone and the
		// level back in one: highs * (1 + tone), lows * (1 - tone).
		float tone = st->tone.value, post = st->post.value, mix = st->mix.value, out = st->out.value;
		set.pre = st->pre.value;
		set.high = (1.0f + tone) * post;
		set.low = -2.0f * tone * post;
		st->pre.value += st->pre.step * (float)n;
		st->post.value += st->post.step * (float)n;
		st->tone.value += st->tone.step * (float)n;
		st->mix.value += st->mix.step * (float)n;
		st->out.value += st->out.step * (float)n;

		float wet_l[kChunk], wet_r[kChunk];
		float peak = fmaxf(strip_run(&st->side[0], &set, blk->in_l + i0, wet_l, n),
						   strip_run(&st->side[1], &set, blk->in_r + i0, wet_r, n));

		// The compressor: once for these frames, on their peak (the level
		// was already made up in `post`, so the threshold is moved to match)
		float over = tg_gain_db(fmaxf(peak, 1e-5f)) - makeup_db - thr, want;
		if (over <= -half)
			want = 0.0f;
		else if (over < half)
			want = slope * (over + half) * (over + half) * inv_knee2;
		else
			want = slope * over;
		gr += (want - gr) * ((gr < want) ? atk_n : rel_n);
		float target = tg_db_fast(-gr), gain_step = (target - gain) / (float)n;

		float dry = (1.0f - mix) * out, wet = mix * out;
		for (unsigned i = 0; i < n; i++)
		{
			gain += gain_step;
			blk->out_l[i0 + i] = tg_safe(blk->in_l[i0 + i] * dry + wet_l[i] * gain * wet);
			blk->out_r[i0 + i] = tg_safe(blk->in_r[i0 + i] * dry + wet_r[i] * gain * wet);
		}
	}

	st->g = g_to;
	st->gr = tg_flush(gr);
	st->gain = gain;
	for (unsigned ch = 0; ch < 2u; ch++)
	{
		st->side[ch].dc = tg_flush(st->side[ch].dc);
		st->side[ch].loss = tg_flush(st->side[ch].loss);
		st->side[ch].tilt = tg_flush(st->side[ch].tilt);
		tg_svf_flush(&st->side[ch].svf);
	}
	tg_ramp_end(&st->pre, tg_db(push_db));
	tg_ramp_end(&st->post, tg_db(back_db + makeup_db));
	tg_ramp_end(&st->tone, 0.45f * tg_clamp(p[kTone], -1.0f, 1.0f));
	tg_ramp_end(&st->mix, tg_clamp(p[kMix], 0.0f, 1.0f));
	tg_ramp_end(&st->out, tg_db(p[kOut]));
}

const mp_fx_desc mp_warmstrip_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.warmstrip", "Warm Strip", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	kDrive, kCutoff,
	sizeof(warmstrip_state), 0,
	warmstrip_init, warmstrip_reset, warmstrip_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	0, "Thoughtgrain", MP_CATEGORY_AMP_CABINET,
};

MP_FX_ENTRY(mp_warmstrip_desc);
