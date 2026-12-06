//
//  petalecho.c
//  Petal Echo: a tempo-synced stereo delay with drive, ping-pong width,
//  wow, left/right skew and a tilt filter that darkens or thins each repeat.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  The echoes are stored at half the sample rate, which fits 680 ms in a
//  track insert's 64 KB; the tilt filter and drive suit that slightly soft
//  top end. A time too long for the tempo halves until it fits. Changing Time
//  glides the delay like a tape machine. As a Live FX the echoes ring out
//  after you let go of the pad (with feedback capped so they always fade).
//

#include "../tg_dsp.h"

#define kHalfFrames		16384u						// Per channel: 341 ms of half-rate samples
#define kMaxDelay		(2.0f * (float)kHalfFrames - 64.0f)

enum { kDrive, kTime, kFeedback, kWidth, kMod, kSkew, kFilter, kMix, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "drv",   "Drive",  0.0f,  1.0f,  0.1f,  mp_unit_percent, mp_curve_linear },
	{ "time",  "Time",   0.0f,  12.0f, 8.0f,  mp_unit_choice,  mp_curve_linear },	// 1/8d
	{ "fdbk",  "Fdbk",   0.0f,  1.0f,  0.45f, mp_unit_percent, mp_curve_linear },
	{ "width", "Width",  0.0f,  1.0f,  0.6f,  mp_unit_percent, mp_curve_linear },	// 100% = ping-pong
	{ "mod",   "Mod",    0.0f,  1.0f,  0.15f, mp_unit_percent, mp_curve_linear },
	{ "skew",  "Skew",   -1.0f, 1.0f,  0.0f,  mp_unit_percent, mp_curve_linear },
	{ "filt",  "Filter", -1.0f, 1.0f,  -0.2f, mp_unit_percent, mp_curve_linear },	// - darker, + thinner
	{ "mix",   "Mix",    0.0f,  1.0f,  0.35f, mp_unit_percent, mp_curve_linear },
};

static const char* const* const k_choices[kParamCount] = { 0, k_tg_div_names, 0, 0, 0, 0, 0, 0 };

typedef struct
{
	tg_half			line[2];
	tg_half_clock	clk;
	float			sample_rate;
	float			delay[2];		// Gliding delay times, frames
	float			lp[2], hp[2];
	float			lfo;
	float			tail_peak;
	tg_ramp			mix, drive;
	unsigned		primed;
} petalecho_state;


static void petalecho_reset(void* state)
{
	petalecho_state* st = (petalecho_state*)state;
	tg_half l0 = st->line[0], l1 = st->line[1];
	float sr = st->sample_rate;
	memset(st, 0, sizeof(*st));
	st->line[0] = l0;
	st->line[1] = l1;
	st->line[0].acc = st->line[1].acc = 0.0f;
	st->sample_rate = sr;
}

static void petalecho_init(void* state, const mp_init_info* info)
{
	petalecho_state* st = (petalecho_state*)state;
	short* at = tg_line_init(&st->line[0].line, (short*)info->buffer, kHalfFrames);
	tg_line_init(&st->line[1].line, at, kHalfFrames);
	st->sample_rate = info->sample_rate;
	petalecho_reset(state);
}

static void petalecho_process(void* state, const mp_fx_block* blk)
{
	petalecho_state* st = (petalecho_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;

	unsigned div = tg_choice(p[kTime]);
	if (TG_DIV_COUNT <= div)
		div = TG_DIV_COUNT - 1u;
	float base = tg_fit_time(k_tg_div_steps[div], tg_step_frames(blk->transport, st->sample_rate), kMaxDelay * 0.97f);

	// Skew shortens one side
	float sk = p[kSkew];
	float target[2] = { base * (1.0f - 0.5f * (0.0f < sk ? sk : 0.0f)), base * (1.0f + 0.5f * (sk < 0.0f ? sk : 0.0f)) };
	if (!st->primed)
	{
		st->delay[0] = target[0];
		st->delay[1] = target[1];
	}
	float glide = 1.0f - expf(-1.0f / (0.08f * st->sample_rate));		// 80 ms tape glide

	// Feedback; when the pad is released, capped so the echoes fade out
	float fb = p[kFeedback];
	if (!blk->engaged  &&  0.85f < fb)
		fb = 0.85f;
	float feed_in = blk->engaged ? 1.0f : 0.0f;

	// Tilt: below zero a low-pass closing from 20 kHz to 800 Hz, above zero a high-pass up to 2 kHz
	float tilt = p[kFilter];
	float lp_coef = tg_onepole_coef((tilt < 0.0f) ? 20000.0f * tg_exp2(4.6f * tilt) : 20000.0f, st->sample_rate);
	float hp_coef = tg_onepole_coef((0.0f < tilt) ? 20.0f * tg_exp2(6.6f * tilt) : 5.0f, st->sample_rate);

	float w = p[kWidth];
	float drive_gain = 1.0f + 8.0f * p[kDrive];
	float wob_depth = p[kMod] * 0.006f;			// Up to 0.6% of the time
	float lfo_inc = 0.6f / st->sample_rate;
	tg_ramp_begin(&st->mix, p[kMix], frames, st->primed);
	st->primed = 1;

	float peak = 0.0f;
	for (unsigned i = 0; i < frames; i++)
	{
		float in_l = blk->in_l[i];
		float in_r = blk->in_r[i];
		float mix = tg_ramp_next(&st->mix);

		float wob = 1.0f + wob_depth * tg_sin1(st->lfo);
		st->lfo = tg_wrap(st->lfo + lfo_inc);

		float y[2];
		for (unsigned c = 0; c < 2; c++)
		{
			st->delay[c] += (target[c] - st->delay[c]) * glide;
			float d = tg_clamp(st->delay[c] * (c ? 2.0f - wob : wob), 4.0f, kMaxDelay);
			y[c] = tg_half_read(&st->line[c], &st->clk, d);
			y[c] = tg_lp1(&st->lp[c], y[c], lp_coef);
			y[c] = tg_hp1(&st->hp[c], y[c], hp_coef);
		}

		// Input: driven, and at full Width all of it enters on the left
		float xl = tg_sat(in_l * drive_gain) / tg_sat(drive_gain) * feed_in;
		float xr = tg_sat(in_r * drive_gain) / tg_sat(drive_gain) * feed_in;
		float mono = 0.5f * (xl + xr);
		float to_l = xl + (mono - xl) * w + fb * (y[0] + (y[1] - y[0]) * w);
		float to_r = xr * (1.0f - w) + fb * (y[1] + (y[0] - y[1]) * w);
		tg_half_write(&st->line[0], &st->clk, tg_sat(to_l));
		tg_half_write(&st->line[1], &st->clk, tg_sat(to_r));
		tg_half_tick(&st->clk, kHalfFrames);

		// Mix: dry stays full up to 50%, the echoes reach full at 50%
		float dry = tg_clamp(2.0f - 2.0f * mix, 0.0f, 1.0f);
		float wet = tg_clamp(2.0f * mix, 0.0f, 1.0f);
		blk->out_l[i] = tg_safe(in_l * dry + y[0] * wet);
		blk->out_r[i] = tg_safe(in_r * dry + y[1] * wet);
		peak = fmaxf(peak, fmaxf(fabsf(y[0]), fabsf(y[1])));
	}
	st->tail_peak = peak;

	tg_ramp_end(&st->mix, p[kMix]);
	for (unsigned c = 0; c < 2; c++)
	{
		st->lp[c] = tg_flush(st->lp[c]);
		st->hp[c] = tg_flush(st->hp[c]);
	}
}

static unsigned petalecho_tail(void* state)
{
	return 0.0003f < ((petalecho_state*)state)->tail_peak;
}

const mp_fx_desc mp_petalecho_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.petalecho", "Petal Echo", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	kFeedback, kTime,
	sizeof(petalecho_state), 2u * kHalfFrames * sizeof(short),
	petalecho_init, petalecho_reset, petalecho_process, petalecho_tail,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_DELAY_LOOP,
};

MP_FX_ENTRY(mp_petalecho_desc);
