//
//  hotecho.c
//  Hot Echo: a warm, saturated tempo-synced delay. Push the feedback past
//  100% and the repeats swell into the saturator instead of fading.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Ping Pong Off: a single echo placed in the stereo field by Width (left to
//  right). On: the echoes bounce between the sides, and Width sets how far.
//  The saturator sits in the feedback loop, with high- and low-pass filters,
//  so each repeat gets grittier and narrower. Stored at half rate (up to
//  680 ms in an insert's 64 KB). As a Live FX the echoes ring out after you
//  let go, with feedback capped so they fade.
//

#include "../tg_dsp.h"

#define kHalfFrames		16384u
#define kMaxDelay		(2.0f * (float)kHalfFrames - 64.0f)

enum { kTime, kPingPong, kWidth, kFeedback, kHPF, kLPF, kMix, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "time",  "Time",  0.0f,   12.0f,    6.0f,    mp_unit_choice,  mp_curve_linear },	// 1/8
	{ "pp",    "Ping",  0.0f,   1.0f,     1.0f,    mp_unit_choice,  mp_curve_linear },
	{ "width", "Width", -1.0f,  1.0f,     0.7f,    mp_unit_percent, mp_curve_linear },
	{ "fdbk",  "Fdbk",  0.0f,   1.2f,     0.5f,    mp_unit_percent, mp_curve_linear },
	{ "hpf",   "HPF",   20.0f,  2000.0f,  120.0f,  mp_unit_hz,      mp_curve_exp },
	{ "lpf",   "LPF",   500.0f, 20000.0f, 6000.0f, mp_unit_hz,      mp_curve_exp },
	{ "mix",   "Mix",   0.0f,   1.0f,     0.35f,   mp_unit_percent, mp_curve_linear },
};

static const char* const k_onoff[] = { "Off", "On" };
static const char* const* const k_choices[kParamCount] = { k_tg_div_names, k_onoff, 0, 0, 0, 0, 0 };

typedef struct
{
	tg_half			line[2];
	tg_half_clock	clk;
	float			sample_rate;
	float			delay;
	float			lp[2], hp[2];
	float			tail_peak;
	tg_ramp			mix, width;
	unsigned		primed;
} hotecho_state;


static void hotecho_reset(void* state)
{
	hotecho_state* st = (hotecho_state*)state;
	tg_half l0 = st->line[0], l1 = st->line[1];
	float sr = st->sample_rate;
	memset(st, 0, sizeof(*st));
	st->line[0] = l0;
	st->line[1] = l1;
	st->line[0].acc = st->line[1].acc = 0.0f;
	st->sample_rate = sr;
}

static void hotecho_init(void* state, const mp_init_info* info)
{
	hotecho_state* st = (hotecho_state*)state;
	short* at = tg_line_init(&st->line[0].line, (short*)info->buffer, kHalfFrames);
	tg_line_init(&st->line[1].line, at, kHalfFrames);
	st->sample_rate = info->sample_rate;
	hotecho_reset(state);
}

static void hotecho_process(void* state, const mp_fx_block* blk)
{
	hotecho_state* st = (hotecho_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;

	unsigned div = tg_choice(p[kTime]);
	if (TG_DIV_COUNT <= div)
		div = TG_DIV_COUNT - 1u;
	float target = tg_fit_time(k_tg_div_steps[div], tg_step_frames(blk->transport, st->sample_rate), kMaxDelay * 0.97f);
	if (!st->primed)
		st->delay = target;
	float glide = 1.0f - expf(-1.0f / (0.05f * st->sample_rate));

	unsigned ping = tg_choice(p[kPingPong]);
	float fb = p[kFeedback];
	if (!blk->engaged  &&  0.85f < fb)
		fb = 0.85f;
	float feed_in = blk->engaged ? 1.0f : 0.0f;
	float lp_coef = tg_onepole_coef(p[kLPF], st->sample_rate);
	float hp_coef = tg_onepole_coef(p[kHPF], st->sample_rate);

	tg_ramp_begin(&st->mix, p[kMix], frames, st->primed);
	tg_ramp_begin(&st->width, p[kWidth], frames, st->primed);
	st->primed = 1;

	float peak = 0.0f;
	for (unsigned i = 0; i < frames; i++)
	{
		float in_l = blk->in_l[i];
		float in_r = blk->in_r[i];
		float mix = tg_ramp_next(&st->mix);
		float width = tg_ramp_next(&st->width);
		st->delay += (target - st->delay) * glide;
		float d = tg_clamp(st->delay, 4.0f, kMaxDelay);

		float y[2];
		for (unsigned c = 0; c < 2; c++)
		{
			y[c] = tg_half_read(&st->line[c], &st->clk, d);
			y[c] = tg_lp1(&st->lp[c], y[c], lp_coef);
			y[c] = tg_hp1(&st->hp[c], y[c], hp_coef);
		}

		float mono = 0.5f * (in_l + in_r) * feed_in;
		float out_l, out_r;
		if (ping)
		{
			// Bounce: the input enters on one side, each repeat crosses over
			tg_half_write(&st->line[0], &st->clk, tg_sat(1.2f * (mono + fb * y[1])) * 0.8333f);
			tg_half_write(&st->line[1], &st->clk, tg_sat(1.2f * (fb * y[0])) * 0.8333f);
			float mid = 0.5f * (y[0] + y[1]);
			float side = 0.5f * (y[0] - y[1]) * width;
			out_l = mid + side;
			out_r = mid - side;
		}
		else
		{
			// One echo, panned by Width (-100% left .. +100% right)
			tg_half_write(&st->line[0], &st->clk, tg_sat(1.2f * (mono + fb * y[0])) * 0.8333f);
			tg_half_write(&st->line[1], &st->clk, 0.0f);
			out_l = y[0] * tg_clamp(1.0f - width, 0.0f, 1.0f);
			out_r = y[0] * tg_clamp(1.0f + width, 0.0f, 1.0f);
		}
		tg_half_tick(&st->clk, kHalfFrames);

		float dry = tg_clamp(2.0f - 2.0f * mix, 0.0f, 1.0f);
		float wet = tg_clamp(2.0f * mix, 0.0f, 1.0f);
		blk->out_l[i] = tg_safe(in_l * dry + out_l * wet);
		blk->out_r[i] = tg_safe(in_r * dry + out_r * wet);
		peak = fmaxf(peak, fmaxf(fabsf(y[0]), fabsf(y[1])));
	}
	st->tail_peak = peak;

	tg_ramp_end(&st->mix, p[kMix]);
	tg_ramp_end(&st->width, p[kWidth]);
	for (unsigned c = 0; c < 2; c++)
	{
		st->lp[c] = tg_flush(st->lp[c]);
		st->hp[c] = tg_flush(st->hp[c]);
	}
}

static unsigned hotecho_tail(void* state)
{
	return 0.0003f < ((hotecho_state*)state)->tail_peak;
}

const mp_fx_desc mp_hotecho_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.hotecho", "Hot Echo", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	kFeedback, kTime,
	sizeof(hotecho_state), 2u * kHalfFrames * sizeof(short),
	hotecho_init, hotecho_reset, hotecho_process, hotecho_tail,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_DELAY_LOOP,
};

MP_FX_ENTRY(mp_hotecho_desc);
