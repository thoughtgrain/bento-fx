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
//  1.2: the line and its taps run at half the sample rate (24 kHz), the way
//  bucket-brigade choruses did: a pair of input frames is averaged in, the
//  six taps are read once per pair, and the output is interpolated back up.
//  That halves the work, and a chorus's wet side wants a soft top anyway.
//  Age goes further down that road: the wet side darkens (10 kHz down to
//  2.5 kHz) and picks up a little hiss. Shape picks a sine or a triangle
//  LFO (the triangle's even sweep is the classic ensemble sound). With no
//  input, it sleeps.
//

#include "../tg_dsp.h"

#define kLineTicks	2048u		// 85 ms at 24 kHz
#define kVoices		3
#define kSub		8u			// Ticks between LFO updates (16 frames)

enum { kDepth, kSpeed, kWidth, kShape, kAge, kHPF, kMix, kMDest, kMDepth, kMRate, kMSync, kMShape, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "depth", "Depth", 0.0f,  1.0f,    0.5f,  mp_unit_percent, mp_curve_linear },
	{ "speed", "Speed", 0.05f, 8.0f,    0.6f,  mp_unit_hz,      mp_curve_exp },
	{ "width", "Width", 0.0f,  1.0f,    0.8f,  mp_unit_percent, mp_curve_linear },
	{ "shape", "Shape", 0.0f,  1.0f,    0.0f,  mp_unit_choice,  mp_curve_linear },
	{ "age",   "Age",   0.0f,  1.0f,    0.0f,  mp_unit_percent, mp_curve_linear },
	{ "hpf",   "HPF",   20.0f, 2000.0f, 150.0f, mp_unit_hz,     mp_curve_exp },
	{ "mix",   "Mix",   0.0f,  1.0f,    0.5f,  mp_unit_percent, mp_curve_linear },
	TG_MOD_PARAMS(6),
};

// The mod LFO's destinations (Dest 1, 2, ...): Depth, Speed, Width, HPF, Age, Mix
static const unsigned char k_mod_to[] = { kDepth, kSpeed, kWidth, kHPF, kAge, kMix };
static const char* const k_mod_names[] = { "Off", "Depth", "Speed", "Width", "HPF", "Age", "Mix" };

static const char* const k_shape_names[] = { "Sine", "Tri" };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, k_shape_names, 0, 0, 0, TG_MOD_CHOICES(k_mod_names) };

static const float k_centers[kVoices] = { 9.0f, 13.0f, 17.5f };		// ms
static const float k_rates[kVoices] = { 1.0f, 0.83f, 1.21f };		// Relative LFO speeds

typedef struct
{
	short*		line;
	float		sample_rate;
	unsigned	pos, filled;	// Ticks
	float		phase[kVoices];
	float		dl[kVoices], dr[kVoices];	// Each tap's delay now, ticks
	float		hp;
	float		pend;			// The first frame of a pair (high-passed mono)
	float		pend_low, pend_l, pend_r;
	unsigned	odd;
	float		cur_l, cur_r;	// The wet side's latest tick
	float		age_l, age_r;	// Age's low-pass
	unsigned	seed;
	tg_ramp		depth, width, mix;
	unsigned	primed;
	unsigned	quiet, hold;
	tg_mod		mod;			// The mod LFO
} vistachorus_state;


static void vistachorus_reset(void* state)
{
	vistachorus_state* st = (vistachorus_state*)state;
	short* line = st->line;
	float sr = st->sample_rate;
	unsigned hold = st->hold;
	memset(st, 0, sizeof(*st));
	st->line = line;
	st->sample_rate = sr;
	st->hold = hold;
	st->seed = 0x13579BDFu;
	for (unsigned v = 0; v < kVoices; v++)
		st->phase[v] = (float)v / (float)kVoices;
}

static void vistachorus_init(void* state, const mp_init_info* info)
{
	vistachorus_state* st = (vistachorus_state*)state;
	st->line = (short*)info->buffer;
	st->sample_rate = info->sample_rate;
	st->hold = tg_hold_blocks(0.06f, info->sample_rate);	// The longest tap
	vistachorus_reset(state);
}

static inline float lfo_of(float phase, unsigned tri)
{
	return tri ? tg_lfo(phase, TG_LFO_TRI, 0.0f) : tg_sin1(phase);
}

static void vistachorus_process(void* state, const mp_fx_block* blk)
{
	vistachorus_state* st = (vistachorus_state*)state;
	float mod_copy[kParamCount];
	const float* p = tg_mod_run(&st->mod, blk, st->sample_rate, k_params, kParamCount, kMDest, k_mod_to, sizeof(k_mod_to), mod_copy);
	unsigned frames = blk->frames;
	const float* in_l = blk->in_l;
	const float* in_r = blk->in_r;
	float* out_l = blk->out_l;
	float* out_r = blk->out_r;

	// Asleep: nothing coming in for longer than the longest tap
	if (tg_idle(&st->quiet, st->hold, fabsf(st->cur_l) + fabsf(st->cur_r), blk))
	{
		memcpy(out_l, in_l, frames * sizeof(float));
		memcpy(out_r, in_r, frames * sizeof(float));
		st->mix.value = p[kMix];
		return;
	}

	float tick_rate = 0.5f * st->sample_rate;
	float ms = 0.001f * tick_rate;
	float hp_coef = tg_onepole_coef(p[kHPF], st->sample_rate);
	float inc = p[kSpeed] / tick_rate;
	unsigned tri = tg_choice(p[kShape]);
	float age = p[kAge];
	float age_coef = tg_onepole_coef(10000.0f * tg_exp2(-2.0f * age), tick_rate);	// 10 kHz .. 2.5 kHz
	float hiss = 0.004f * age * 32767.0f;
	unsigned aged = (0.0f < age);

	// Ramps for depth, width and mix
	float depth0 = st->primed ? st->depth.value : p[kDepth];
	float width = st->primed ? st->width.value : p[kWidth];
	float mix = st->primed ? st->mix.value : p[kMix];
	float depth_step = (p[kDepth] - depth0) / (float)frames;
	float width_step = (p[kWidth] - width) / (float)frames;
	float mix_step = (p[kMix] - mix) / (float)frames;
	if (!st->primed)
		for (unsigned v = 0; v < kVoices; v++)
		{
			float swing = depth0 * 6.0f * ms * lfo_of(st->phase[v], tri);
			st->dl[v] = k_centers[v] * ms + swing;
			st->dr[v] = k_centers[v] * ms - swing;
		}
	st->depth.value = p[kDepth];
	st->width.value = p[kWidth];
	st->mix.value = p[kMix];
	st->primed = 1;

	// Locals, so they stay in registers
	short* const data = st->line;
	unsigned pos = st->pos, filled = st->filled, odd = st->odd;
	float hp = st->hp, pend = st->pend, pend_low = st->pend_low;
	float cur_l = st->cur_l, cur_r = st->cur_r, age_l = st->age_l, age_r = st->age_r;
	float dl[kVoices], dr[kVoices], sl[kVoices], sr[kVoices];
	for (unsigned v = 0; v < kVoices; v++)
	{
		dl[v] = st->dl[v];
		dr[v] = st->dr[v];
		sl[v] = sr[v] = 0.0f;
	}
	const float scale = 1.0f / (32767.0f * 1.7320508f);	// Short to float, and the three voices add in power (1/sqrt 3)
	unsigned ticks_to_update = 0;
	float depth = depth0;

	for (unsigned i = 0; i < frames; i++)
	{
		float xl = in_l[i], xr = in_r[i];
		float mono = 0.5f * (xl + xr);
		hp += (mono - hp) * hp_coef;
		float low = hp;							// The lows bypass the chorus
		float wl, wr;
		if (!odd)
		{
			pend = mono - low;
			pend_low = low;
			// The first frame of a pair: halfway from the last tick's output
			wl = cur_l;
			wr = cur_r;
			odd = 1;
		}
		else
		{
			// A tick at 24 kHz: the LFOs move every 8 ticks, and each tap's
			// delay steps evenly in between
			if (ticks_to_update == 0)
			{
				ticks_to_update = kSub;
				depth += depth_step * (float)(2u * kSub);
				for (unsigned v = 0; v < kVoices; v++)
				{
					st->phase[v] = tg_wrap(st->phase[v] + inc * k_rates[v] * (float)kSub);
					float swing = fminf(depth, 1.0f) * 6.0f * ms * lfo_of(st->phase[v], tri);
					sl[v] = (k_centers[v] * ms + swing - dl[v]) * (1.0f / (float)kSub);
					sr[v] = (k_centers[v] * ms - swing - dr[v]) * (1.0f / (float)kSub);
				}
			}
			ticks_to_update--;

			float x = 0.5f * (pend + mono - low) * 32767.0f;
			if (aged)
				x += hiss * tg_noise(&st->seed);
			data[pos & (kLineTicks - 1u)] = tg_short_raw(x);
			filled += (filled < kLineTicks);
			float tl = 0.0f, tr = 0.0f;
			unsigned full = (kLineTicks <= filled);
#pragma GCC unroll 3
			for (unsigned v = 0; v < kVoices; v++)
			{
				unsigned a = (unsigned)dl[v], b = (unsigned)dr[v];
				float fa = dl[v] - (float)a, fb = dr[v] - (float)b;
				float a0 = (float)data[(pos - a) & (kLineTicks - 1u)], a1 = (float)data[(pos - a - 1u) & (kLineTicks - 1u)];
				float b0 = (float)data[(pos - b) & (kLineTicks - 1u)], b1 = (float)data[(pos - b - 1u) & (kLineTicks - 1u)];
				if (!full  &&  filled <= a + 1u)
					a0 = a1 = 0.0f;
				if (!full  &&  filled <= b + 1u)
					b0 = b1 = 0.0f;
				tl += a0 + (a1 - a0) * fa;
				tr += b0 + (b1 - b0) * fb;
				dl[v] += sl[v];
				dr[v] += sr[v];
			}
			pos++;
			tl *= scale;
			tr *= scale;
			if (aged)
			{
				age_l += (tl - age_l) * age_coef;
				age_r += (tr - age_r) * age_coef;
				tl = age_l;
				tr = age_r;
			}
			// The second frame lands on this tick; the first got the last one
			wl = 0.5f * (cur_l + tl);
			wr = 0.5f * (cur_r + tr);
			cur_l = tl;
			cur_r = tr;
			odd = 0;
		}

		float mid = 0.5f * (wl + wr);
		float side = 0.5f * (wl - wr) * width;		// Width: 0 both sides the same, 1 fully apart
		out_l[i] = xl + (low + mid + side - xl) * mix;
		out_r[i] = xr + (low + mid - side - xr) * mix;
		width += width_step;
		mix += mix_step;
	}

	st->pos = pos;
	st->filled = filled;
	st->odd = odd;
	st->pend = pend;
	st->pend_low = pend_low;
	st->cur_l = cur_l;
	st->cur_r = cur_r;
	st->age_l = tg_flush(age_l);
	st->age_r = tg_flush(age_r);
	st->hp = tg_flush(hp);
	for (unsigned v = 0; v < kVoices; v++)
	{
		st->dl[v] = dl[v];
		st->dr[v] = dr[v];
	}
}

const mp_fx_desc mp_vistachorus_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.vistachorus", "Vista Chorus", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kDepth, kSpeed,
	sizeof(vistachorus_state), kLineTicks * sizeof(short),
	vistachorus_init, vistachorus_reset, vistachorus_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_MULTI,
};

MP_FX_ENTRY(mp_vistachorus_desc);
