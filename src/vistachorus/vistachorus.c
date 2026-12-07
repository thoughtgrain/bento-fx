//
//  vistachorus.c
//  Vista Chorus: a wide stereo chorus for subtle movement or a big
//  stereo image.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  The input (high-passed first, so the low end stays centered and tight)
//  feeds one delay line. Three taps per side, 7 to 25 ms long, drift on
//  slow LFOs; the right side's LFOs run opposite to the left's. Width scales
//  the difference between the sides.
//

#include "../tg_dsp.h"

#define kLineFrames	2048u		// 42 ms
#define kVoices		3
#define kSub		16u			// Frames between LFO updates

enum { kDepth, kSpeed, kHPF, kWidth, kMix, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "depth", "Depth", 0.0f,  1.0f,    0.5f,  mp_unit_percent, mp_curve_linear },
	{ "speed", "Speed", 0.05f, 8.0f,    0.6f,  mp_unit_hz,      mp_curve_exp },
	{ "hpf",   "HPF",   20.0f, 2000.0f, 150.0f, mp_unit_hz,     mp_curve_exp },
	{ "width", "Width", 0.0f,  1.0f,    0.8f,  mp_unit_percent, mp_curve_linear },
	{ "mix",   "Mix",   0.0f,  1.0f,    0.5f,  mp_unit_percent, mp_curve_linear },
};

static const float k_centers[kVoices] = { 9.0f, 13.0f, 17.5f };		// ms
static const float k_rates[kVoices] = { 1.0f, 0.83f, 1.21f };		// Relative LFO speeds

typedef struct
{
	tg_line		line;
	float		sample_rate;
	unsigned	pos, filled;
	float		phase[kVoices];
	float		hp;
	tg_ramp		depth, width, mix;
	unsigned	primed;
} vistachorus_state;


static void vistachorus_reset(void* state)
{
	vistachorus_state* st = (vistachorus_state*)state;
	st->pos = st->filled = 0;
	for (unsigned v = 0; v < kVoices; v++)
		st->phase[v] = (float)v / (float)kVoices;
	st->hp = 0.0f;
	st->primed = 0;
}

static void vistachorus_init(void* state, const mp_init_info* info)
{
	vistachorus_state* st = (vistachorus_state*)state;
	tg_line_init(&st->line, (short*)info->buffer, kLineFrames);
	st->sample_rate = info->sample_rate;
	vistachorus_reset(state);
}

static void vistachorus_process(void* state, const mp_fx_block* blk)
{
	vistachorus_state* st = (vistachorus_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;
	float ms = 0.001f * st->sample_rate;
	float hp_coef = tg_onepole_coef(p[kHPF], st->sample_rate);
	float inc = p[kSpeed] / st->sample_rate;

	// Ramps for depth, width and mix
	float depth0 = st->primed ? st->depth.value : p[kDepth];
	float width = st->primed ? st->width.value : p[kWidth];
	float mix = st->primed ? st->mix.value : p[kMix];
	float depth_step = (p[kDepth] - depth0) / (float)frames;
	float width_step = (p[kWidth] - width) / (float)frames;
	float mix_step = (p[kMix] - mix) / (float)frames;
	st->depth.value = p[kDepth];
	st->width.value = p[kWidth];
	st->mix.value = p[kMix];
	st->primed = 1;

	// Locals, so they stay in registers
	const short* data = st->line.data;
	short* wdata = st->line.data;
	unsigned pos = st->pos, filled = st->filled;
	float hp = st->hp;
	const float scale = 1.0f / (32767.0f * 1.7320508f);	// Short to float, and the three voices add in power (1/sqrt 3)

	// The LFOs are slow (8 Hz at most): each voice's two delays are worked out
	// every 16 frames and stepped evenly in between
	float dl[kVoices], dr[kVoices];
	for (unsigned v = 0; v < kVoices; v++)
	{
		float lfo = tg_sin1(st->phase[v]);
		float swing = depth0 * 6.0f * ms * lfo;
		dl[v] = k_centers[v] * ms + swing;
		dr[v] = k_centers[v] * ms - swing;
	}

	// Frames i0 .. i0 + n, with (full = 1) or without the check for memory not written yet
#define SPAN(FULL) do { \
		for (unsigned i = i0; i < i0 + n; i++) \
		{ \
			float in_l = blk->in_l[i], in_r = blk->in_r[i]; \
			float mono = 0.5f * (in_l + in_r); \
			hp += (mono - hp) * hp_coef; \
			float low = hp; /* The lows bypass the chorus */ \
			wdata[pos & (kLineFrames - 1u)] = tg_to_short(mono - low); \
			if (!(FULL)) filled++; \
			float wl = 0.0f, wr = 0.0f; \
			_Pragma("GCC unroll 3") \
			for (unsigned v = 0; v < kVoices; v++) \
			{ \
				unsigned a = (unsigned)dl[v], b = (unsigned)dr[v]; \
				float fa = dl[v] - (float)a, fb = dr[v] - (float)b; \
				float a0 = (float)data[(pos - a) & (kLineFrames - 1u)], a1 = (float)data[(pos - a - 1u) & (kLineFrames - 1u)]; \
				float b0 = (float)data[(pos - b) & (kLineFrames - 1u)], b1 = (float)data[(pos - b - 1u) & (kLineFrames - 1u)]; \
				if (!(FULL)  &&  filled <= a + 1u) a0 = a1 = 0.0f; \
				if (!(FULL)  &&  filled <= b + 1u) b0 = b1 = 0.0f; \
				wl += a0 + (a1 - a0) * fa; \
				wr += b0 + (b1 - b0) * fb; \
				dl[v] += sl[v]; \
				dr[v] += sr[v]; \
			} \
			wl *= scale; \
			wr *= scale; \
			float mid = 0.5f * (wl + wr); \
			float side = 0.5f * (wl - wr) * width; /* Width: 0 both sides the same, 1 fully apart */ \
			blk->out_l[i] = in_l + (low + mid + side - in_l) * mix; \
			blk->out_r[i] = in_r + (low + mid - side - in_r) * mix; \
			width += width_step; \
			mix += mix_step; \
			pos++; \
		} \
	} while (0)

	for (unsigned i0 = 0; i0 < frames; i0 += kSub)
	{
		unsigned n = (frames - i0 < kSub) ? frames - i0 : kSub;
		float depth_end = depth0 + depth_step * (float)(i0 + n);
		float sl[kVoices], sr[kVoices];
		for (unsigned v = 0; v < kVoices; v++)
		{
			st->phase[v] = tg_wrap(st->phase[v] + inc * k_rates[v] * (float)n);
			float swing = depth_end * 6.0f * ms * tg_sin1(st->phase[v]);
			sl[v] = (k_centers[v] * ms + swing - dl[v]) / (float)n;
			sr[v] = (k_centers[v] * ms - swing - dr[v]) / (float)n;
		}
		unsigned full = (kLineFrames <= filled);
		if (full)
			SPAN(1u);
		else
			SPAN(0u);
	}
#undef SPAN

	st->pos = pos;
	st->filled = filled;
	st->hp = tg_flush(hp);
}

const mp_fx_desc mp_vistachorus_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.vistachorus", "Vista Chorus", MP_VERSION(1, 1, 0),
	kParamCount, k_params,
	kDepth, kSpeed,
	sizeof(vistachorus_state), kLineFrames * sizeof(short),
	vistachorus_init, vistachorus_reset, vistachorus_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	0, "Thoughtgrain", MP_CATEGORY_MULTI,
};

MP_FX_ENTRY(mp_vistachorus_desc);
