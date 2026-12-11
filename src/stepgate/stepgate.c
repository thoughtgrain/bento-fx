//
//  stepgate.c
//  Step Gate: a 16-step rhythmic gate (the classic trance gate). Pattern
//  picks the 16 step levels from a list of 16; Length, Attack and Release
//  shape every pulse.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  The steps follow the song's position while it plays, so the pattern stays
//  locked to the bar; stopped, it runs on its own at the tempo. Rotate shifts
//  the pattern; Random swaps steps for random levels, the same way every time
//  for a given bar of the song (a new set each bar, repeating every 8 bars).
//  Depth 0 is no gating at all, 100% is full silence between pulses.
//
//  1.2: Swing lengthens the even steps and shortens the odd ones (50% is
//  straight, up to 75/25), still locked to the bar. Shape sets each pulse's
//  outline inside Length: Square (as before), Down (a hit that decays: the
//  pumping, sidechain-style gate), Up (a swell), or Tri.
//
//  The next SDK allows 16 controls a plugin, so the 16 Step
//  knobs are gone and Pattern now holds 16 patterns. The first, Classic, is
//  what the Step knobs were set to by default, so a new Step Gate sounds as
//  it did.
//

#include "../tg_dsp.h"

#define kSteps	16

enum
{
	kDepth, kLength, kAttack, kRelease, kRate, kRotate, kRandom, kSwing, kPattern, kShape, kMRate, kMSync, kMShape, kMDepth, kMDest, kParamCount
};

static const mp_param_desc k_params[kParamCount] =
{
	{ "depth",  "Depth",   0.0f, 1.0f,   0.85f, mp_unit_percent, mp_curve_linear },
	{ "length", "Length",  0.05f, 1.0f,  0.6f,  mp_unit_percent, mp_curve_linear },	// Of a step
	{ "atk",    "Attack",  0.5f, 100.0f, 2.0f,  mp_unit_ms,      mp_curve_exp },
	{ "rel",    "Release", 1.0f, 500.0f, 25.0f, mp_unit_ms,      mp_curve_exp },
	{ "rate",   "Rate",    0.0f, 3.0f,   1.0f,  mp_unit_choice,  mp_curve_linear },
	{ "rotate", "Rotate",  0.0f, 15.0f,  0.0f,  mp_unit_int,     mp_curve_linear },
	{ "random", "Random",  0.0f, 1.0f,   0.0f,  mp_unit_percent, mp_curve_linear },
	{ "swing",  "Swing",   0.5f, 0.75f,  0.5f,  mp_unit_percent, mp_curve_linear },
	{ "pat",    "Pattern", 0.0f, 15.0f,  0.0f,  mp_unit_choice,  mp_curve_linear },
	{ "shape",  "Shape",   0.0f, 3.0f,   0.0f,  mp_unit_choice,  mp_curve_linear },
	TG_MOD_PARAMS(6),
};

// The mod LFO's destinations (Dest 1, 2, ...): Depth, Length, Attack, Release, Random, Swing
static const unsigned char k_mod_to[] = { kDepth, kLength, kAttack, kRelease, kRandom, kSwing };
static const char* const k_mod_names[] = { "Off", "Depth", "Length", "Attack", "Release", "Random", "Swing" };

#define kPatterns	16
static const char* const k_pattern_names[kPatterns] =
{
	"Classic", "Trance", "Pulse", "Offbeat", "Gallop", "Dotted", "Build", "16ths",
	"8ths", "Stutter", "Tresillo", "Clave", "Accent", "Fade", "Half", "Broken"
};
static const float k_patterns[kPatterns][kSteps] =
{
	{ 1, 0, 0.6f, 1, 0, 1, 0.6f, 0, 1, 0, 0.6f, 1, 0, 1, 0, 0.8f },		// Classic: the old Step knobs' defaults
	{ 1, 0, 1, 1, 0, 1, 1, 0, 1, 0, 1, 1, 0, 1, 1, 0 },					// Trance
	{ 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 },					// Pulse: quarter notes
	{ 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0 },					// Offbeat 8ths
	{ 1, 0, 1, 1, 1, 0, 1, 1, 1, 0, 1, 1, 1, 0, 1, 1 },					// Gallop
	{ 1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 1, 0 },					// Dotted 8ths
	{ 0.2f, 0, 0.3f, 0, 0.4f, 0, 0.5f, 0, 0.6f, 0.3f, 0.7f, 0.4f, 0.8f, 0.6f, 0.9f, 1 },	// Build
	{ 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 },					// 16ths: every step (Length chops)
	{ 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0 },					// 8ths
	{ 1, 1, 1, 1, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0 },					// Stutter: bursts and gaps
	{ 1, 0, 0, 1, 0, 0, 1, 0, 1, 0, 0, 1, 0, 0, 1, 0 },					// Tresillo: 3-3-2, twice
	{ 1, 0, 0, 1, 0, 0, 1, 0, 0, 0, 1, 0, 1, 0, 0, 0 },					// Clave: son 3-2
	{ 1, 0.35f, 0.35f, 0.35f, 1, 0.35f, 0.35f, 0.35f, 1, 0.35f, 0.35f, 0.35f, 1, 0.35f, 0.35f, 0.35f },	// Accent: every 16th, beats loud
	{ 1, 0.95f, 0.9f, 0.85f, 0.8f, 0.75f, 0.7f, 0.65f, 0.6f, 0.5f, 0.45f, 0.4f, 0.3f, 0.25f, 0.2f, 0.1f },	// Fade: down over the bar
	{ 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0 },					// Half: half notes
	{ 1, 0, 1, 0, 0, 1, 0, 1, 1, 0, 0, 1, 0, 1, 0, 0 },					// Broken: a broken-beat figure
};
static const char* const k_shape_names[] = { "Square", "Down", "Up", "Tri" };

static const char* const k_rate_names[] = { "1/32", "1/16", "1/8", "1/4" };
static const float k_rate_steps[] = { 0.5f, 1.0f, 2.0f, 4.0f };		// In 16ths
static const char* const* const k_choices[kParamCount] =
{
	0, 0, 0, 0, k_rate_names, 0, 0, 0, k_pattern_names, k_shape_names, TG_MOD_CHOICES(k_mod_names) };

typedef struct
{
	float		sample_rate;
	float		to_next;		// Frames until the next step
	float		t;				// Frames into this step
	unsigned	step;			// 0..15
	unsigned	cycle;			// Pattern repeats, for Random
	float		level;			// This step's level
	float		env;
	tg_ramp		depth;
	unsigned	primed;
	tg_mod		mod;			// The mod LFO
} stepgate_state;


static unsigned hash32(unsigned x)
{
	x ^= x >> 16;
	x *= 0x7feb352du;
	x ^= x >> 15;
	x *= 0x846ca68bu;
	x ^= x >> 16;
	return x;
}

static float step_level(const stepgate_state* st, const float* p, unsigned step)
{
	unsigned rot = tg_choice(p[kRotate]) % kSteps;
	unsigned s = (step + kSteps - rot) % kSteps;
	unsigned pat = tg_choice(p[kPattern]);
	if (kPatterns <= pat)
		pat = kPatterns - 1u;
	float level = k_patterns[pat][s];
	unsigned h = hash32((st->cycle % 8u) * 977u + s * 131u + 7u);
	if ((float)(h >> 8) * (1.0f / 16777216.0f) < p[kRandom])
		level = (float)((h >> 4) & 15u) / 15.0f;
	return level;
}

static void stepgate_reset(void* state)
{
	stepgate_state* st = (stepgate_state*)state;
	float sr = st->sample_rate;
	memset(st, 0, sizeof(*st));
	st->sample_rate = sr;
	st->step = kSteps - 1u;
}

static void stepgate_init(void* state, const mp_init_info* info)
{
	((stepgate_state*)state)->sample_rate = info->sample_rate;
	stepgate_reset(state);
}

static void stepgate_process(void* state, const mp_fx_block* blk)
{
	stepgate_state* st = (stepgate_state*)state;
	float mod_copy[kParamCount];
	const float* p = tg_mod_run(&st->mod, blk, st->sample_rate, k_params, kParamCount, kMRate, k_mod_to, sizeof(k_mod_to), mod_copy);
	const mp_transport* tr = blk->transport;
	unsigned frames = blk->frames;

	unsigned rate = tg_choice(p[kRate]);
	if (3u < rate)
		rate = 3u;
	float step_frames = k_rate_steps[rate] * tg_step_frames(tr, st->sample_rate);
	unsigned step_ticks = (unsigned)(k_rate_steps[rate] * (float)(MP_TICKS_PER_BEAT / 4));

	// Swing: in each pair of steps the first is (2 Swing) long and the second
	// (2 - 2 Swing), in steps
	float swing = tg_clamp(p[kSwing], 0.5f, 0.75f);
	float long_frames = 2.0f * swing * step_frames, short_frames = 2.0f * step_frames - long_frames;

	// Locked to the song while it plays
	if (tr->playing)
	{
		unsigned in_pattern = mp_ticks_mod(tr->song_ticks, kSteps * step_ticks);
		unsigned pair = in_pattern / (2u * step_ticks);
		float in_pair = (float)(in_pattern % (2u * step_ticks)) * step_frames / (float)step_ticks;	// Frames
		unsigned second = (long_frames <= in_pair);
		unsigned step = 2u * pair + second;
		float into = second ? in_pair - long_frames : in_pair;
		unsigned cycle = mp_ticks_mod(tr->song_ticks, 8u * kSteps * step_ticks) / (kSteps * step_ticks);
		// Compare where we are with where the song is, around the pattern
		float pattern = (float)kSteps * step_frames;
		float ours = (float)(st->step / 2u) * 2.0f * step_frames + ((st->step & 1u) ? long_frames : 0.0f) + st->t;
		float theirs = (float)pair * 2.0f * step_frames + (second ? long_frames : 0.0f) + into;
		float diff = fabsf(ours - theirs);
		if (pattern - diff < diff)
			diff = pattern - diff;
		if (64.0f < diff  ||  !st->primed)
		{
			st->step = step;
			st->cycle = cycle;
			st->t = into;
			st->to_next = (second ? short_frames : long_frames) - into;
			st->level = step_level(st, p, step);
		}
	}
	else if (!st->primed)
		st->to_next = 0.0f;

	float atk = tg_ms_coef(p[kAttack], st->sample_rate);
	float rel = tg_ms_coef(p[kRelease], st->sample_rate);
	float open_frames = p[kLength] * step_frames;
	float inv_open = 1.0f / open_frames;
	unsigned shape = tg_choice(p[kShape]);
	float depth = st->primed ? st->depth.value : p[kDepth];
	float depth_step = (p[kDepth] - depth) / (float)frames;
	st->depth.value = p[kDepth];
	st->primed = 1;

	// Locals, so they stay in registers; a new step (rare) goes through the struct
	float to_next = st->to_next, t = st->t, env = st->env, level = st->level;

	for (unsigned i = 0; i < frames; i++)
	{
		if (to_next <= 0.0f)
		{
			st->step = (st->step + 1u) % kSteps;
			to_next += (st->step & 1u) ? short_frames : long_frames;
			t = 0.0f;
			if (st->step == 0u)
				st->cycle++;
			level = step_level(st, p, st->step);
		}

		float target = 0.0f;
		if (t < open_frames)
		{
			float u = t * inv_open;			// 0..1 through the pulse
			target = (shape == 0u) ? level : (shape == 1u) ? level * (1.0f - u) : (shape == 2u) ? level * u
				: level * (1.0f - fabsf(2.0f * u - 1.0f));
		}
		env += (target - env) * ((env < target) ? atk : rel);
		float g = 1.0f - depth * (1.0f - env);

		blk->out_l[i] = blk->in_l[i] * g;
		blk->out_r[i] = blk->in_r[i] * g;
		depth += depth_step;
		t += 1.0f;
		to_next -= 1.0f;
	}
	st->to_next = to_next;
	st->t = t;
	st->level = level;
	st->env = tg_flush(env);
}

const mp_fx_desc mp_stepgate_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.stepgate", "Step Gate", MP_VERSION(1, 2, 0),
	kParamCount, k_params,
	kDepth, kLength,
	sizeof(stepgate_state), 0,
	stepgate_init, stepgate_reset, stepgate_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_OTHER,
};

MP_FX_ENTRY(mp_stepgate_desc);
