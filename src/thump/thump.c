//
//  thump.c
//  Thump: puts a low, tuned drop under every hit. It hears a hit (or is
//  told of one) and plays a sine that starts high and falls fast to its
//  note, like the body of a kick drum. Weight for a thin kick, or a tom
//  under anything that hits.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Level is how much of it is added. Pitch is the note it lands on, and
//  with Key on it's moved to the nearest of the project's root note, so
//  the thump is in tune with the song. Drop is how far above that it
//  starts (in octaves) and Snap how quickly it falls: together they're the
//  click and punch at the front. Decay is how long it rings. Drive pushes
//  it into a soft clip, which adds harmonics so it's heard on small
//  speakers.
//
//  Trig is what sets it off: Hits listens to the sound (Sens is how much
//  of a jump in level counts as a hit), Notes takes the track's notes (as
//  an insert: exact, and it won't fire on anything else), and Touch fires
//  it on each press of the pad. Fire, a button, sets it off by hand.
//
//  Your sound passes through untouched; the thump is added to it.
//

#include "../tg_dsp.h"

enum { kLevel, kPitch, kDrop, kSnap, kDecay, kDrive, kSens, kTrig, kKey, kFire, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "level", "Amount", 0.0f,  1.0f,   0.5f,   mp_unit_percent, mp_curve_linear },
	{ "pitch", "Pitch", 30.0f, 150.0f, 50.0f,  mp_unit_hz,      mp_curve_exp },
	{ "drop",  "Drop",  0.0f,  4.0f,   2.0f,   mp_unit_none,    mp_curve_linear },	// Octaves
	{ "snap",  "Snap",  0.0f,  1.0f,   0.6f,   mp_unit_percent, mp_curve_linear },
	{ "decay", "Decay", 40.0f, 1000.0f, 250.0f, mp_unit_ms,     mp_curve_exp },
	{ "drive", "Drive", 0.0f,  1.0f,   0.2f,   mp_unit_percent, mp_curve_linear },
	{ "sens",  "Sens",  0.0f,  1.0f,   0.5f,   mp_unit_percent, mp_curve_linear },
	{ "trig",  "Trig",  0.0f,  2.0f,   0.0f,   mp_unit_choice,  mp_curve_linear },
	TG_TOGGLE("key", "In Key", 1.0f),
	TG_BUTTON("fire", "Fire"),
};

static const char* const k_trig_names[] = { "Hits", "Notes", "Touch" };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, 0, 0, 0, 0, k_trig_names, 0, 0 };
enum { trig_hits, trig_notes, trig_touch };

#define kHoldOff	0.06f		// Seconds after a hit before it listens for the next

typedef struct
{
	float		sample_rate;
	float		fast, slow;		// The input's level, followed quickly and slowly
	unsigned	wait;			// Frames until it listens again
	float		phase;			// The sine's, 0..1
	float		amp;			// Its level now, falling
	float		sweep;			// How far above its note it is now, in octaves, falling
	float		attack;			// Its fade in, 0..1 (1 ms)
	float		level;
	unsigned	engaged, fire_was, primed;
} thump_state;

static void thump_reset(void* state)
{
	thump_state* st = (thump_state*)state;
	float sr = st->sample_rate;
	memset(st, 0, sizeof(*st));
	st->sample_rate = sr;
}

static void thump_init(void* state, const mp_init_info* info)
{
	((thump_state*)state)->sample_rate = info->sample_rate;
	thump_reset(state);
}

static void thump_process(void* state, const mp_fx_block* blk)
{
	thump_state* st = (thump_state*)state;
	const float* p = blk->params;
	unsigned frames = blk->frames;
	float sr = st->sample_rate;

	// The note it lands on: Pitch, or with Key on, the nearest root to it
	float hz = tg_clamp(p[kPitch], 30.0f, 150.0f);
	if (tg_on(p[kKey]))
	{
		float pitch = tg_hz_to_pitch(hz), root = (float)(blk->transport->key_root % 12u);
		float below = root + 12.0f * floorf((pitch - root) / 12.0f);
		hz = tg_pitch_to_hz((pitch - below < 6.0f) ? below : below + 12.0f);
	}
	float base = hz / sr;										// Turns a frame, at its note
	float drop = tg_clamp(p[kDrop], 0.0f, 4.0f);
	float snap_c = tg_ms_coef(60.0f - 52.0f * tg_clamp(p[kSnap], 0.0f, 1.0f), sr);		// The fall: 60 ms to 8 ms
	float decay_c = tg_ms_coef(tg_clamp(p[kDecay], 40.0f, 1000.0f) * 0.33f, sr);
	float drive = 1.0f + 5.0f * tg_clamp(p[kDrive], 0.0f, 1.0f);
	float back = 1.0f / tg_sat(drive);							// A full-level sine comes out at full level

	// Hits: a jump of this many times over the level just before
	float jump = 4.5f - 3.3f * tg_clamp(p[kSens], 0.0f, 1.0f);
	float fast_c = tg_ms_coef(1.0f, sr), slow_c = tg_ms_coef(40.0f, sr), fast_fall = tg_ms_coef(15.0f, sr);
	unsigned trig = tg_choice(p[kTrig]);
	if (trig_touch < trig)
		trig = trig_touch;

	// Told of a hit: the button, a press of the pad, or a note
	int told = -1;
	if (tg_pressed(&st->fire_was, p[kFire])  ||  (trig == trig_touch  &&  blk->engaged  &&  !st->engaged))
		told = 0;
	st->engaged = blk->engaged;
	for (unsigned n = 0; trig == trig_notes  &&  told < 0  &&  n < blk->note_count; n++)
		if (blk->notes[n].type == MP_NOTE_ON)
			told = (int)blk->notes[n].offset;

	float level_to = tg_clamp(p[kLevel], 0.0f, 1.0f);
	if (!st->primed)
		st->level = level_to;
	float level = st->level, level_step = (level_to - level) / (float)frames;
	st->primed = 1;

	float fast = st->fast, slow = st->slow, phase = st->phase, amp = st->amp, sweep = st->sweep, attack = st->attack;
	unsigned wait = st->wait;
	const float attack_step = 1.0f / (0.001f * sr);

	float turn = base * tg_exp2(sweep);			// Turns a frame now: worked out every 8 frames, and on a hit
	for (unsigned i = 0; i < frames; i++)
	{
		float in_l = blk->in_l[i], in_r = blk->in_r[i];
		if ((i & 7u) == 0u)
			turn = base * tg_exp2(sweep);
		unsigned hit = ((int)i == told);
		if (trig == trig_hits)
		{
			float a = fmaxf(fabsf(in_l), fabsf(in_r));
			fast += (a - fast) * ((fast < a) ? fast_c : fast_fall);
			// (The slow follower is read before this frame moves it: the level just before)
			hit |= (wait == 0u  &&  0.02f < fast  &&  jump * slow < fast);
			slow += (fast - slow) * slow_c;
		}
		wait -= (0u < wait);
		if (hit)
		{
			amp = 1.0f;
			sweep = drop;
			attack = 0.0f;
			phase = 0.0f;
			wait = (unsigned)(kHoldOff * sr);
			turn = base * tg_exp2(sweep);
		}

		// The sine: its pitch falls to its note, and its level away
		float y = tg_sat(drive * tg_sin1(phase)) * back * amp * attack;
		phase += turn;
		phase -= (float)(1.0f <= phase);
		sweep -= sweep * snap_c;
		amp -= amp * decay_c;
		attack = fminf(attack + attack_step, 1.0f);

		level += level_step;
		y *= level;
		blk->out_l[i] = tg_safe(in_l + y);
		blk->out_r[i] = tg_safe(in_r + y);
	}

	st->fast = tg_flush(fast);
	st->slow = tg_flush(slow);
	st->phase = phase;
	st->amp = tg_flush(amp);
	st->sweep = tg_flush(sweep);
	st->attack = attack;
	st->wait = wait;
	st->level = level_to;
}

const mp_fx_desc mp_thump_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.thump", "Thump", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	kLevel, kPitch,
	sizeof(thump_state), 0,
	thump_init, thump_reset, thump_process, 0,
	MP_FX_CONTEXT_LIVE | MP_FX_CONTEXT_INSERT,
	k_choices, "Thoughtgrain", MP_CATEGORY_OTHER,
};

MP_FX_ENTRY(mp_thump_desc);
