//
//  noteecho.c
//  Note Echo (MIDI FX): a delay for notes. The instrument plays the echoes,
//  so each one is a fresh note with its own attack.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Each note comes back Repeats times, Time apart, each as long as you held
//  the first. Decay takes that share off the velocity every repeat. Pitch
//  moves each repeat up or down by semitones, kept in the project's key, so
//  one key becomes a run.
//
//  Bounce shortens each gap (to 55% of the last at the top), so the echoes
//  speed up like a ball coming to rest. Chance drops echoes at random.
//
//  Dry off plays only the echoes. Freeze, a latching button, keeps the last
//  echo coming round for as long as it's on, at the same level.
//
//  Echoes play out after you let go; that's what an echo is.
//

#include "../tg_midi.h"

enum { kTime, kRepeats, kDecay, kPitch, kBounce, kChance, kDry, kFreeze, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "time",    "Time",    0.0f,   12.0f, 6.0f,  mp_unit_choice,  mp_curve_linear },	// 1/8
	{ "repeats", "Repeats", 1.0f,   8.0f,  3.0f,  mp_unit_int,     mp_curve_linear },
	{ "decay",   "Decay",   0.0f,   0.9f,  0.3f,  mp_unit_percent, mp_curve_linear },
	{ "pitch",   "Pitch",   -12.0f, 12.0f, 0.0f,  mp_unit_int,     mp_curve_linear },
	{ "bounce",  "Bounce",  0.0f,   1.0f,  0.0f,  mp_unit_percent, mp_curve_linear },
	{ "chance",  "Chance",  0.0f,   1.0f,  1.0f,  mp_unit_percent, mp_curve_linear },
	{ "dry",     "Dry",     0.0f,   1.0f,  1.0f,  mp_unit_toggle,  mp_curve_linear },
	{ "freeze",  "Freeze",  0.0f,   1.0f,  0.0f,  mp_unit_toggle,  mp_curve_linear },
};

static const char* const* const k_choices[kParamCount] = { k_tgm_div_names, 0, 0, 0, 0, 0, 0, 0 };

#define kLast	0x40u		// gen: this voice is a note's last echo
#define kSpun	0x80u		// gen: Freeze has already sent it round again

typedef struct
{
	tgm_pool	pool;
	tgm_keys	keys;
	unsigned	seed;
} noteecho_state;

static void noteecho_reset(void* state)
{
	noteecho_state* st = (noteecho_state*)state;
	memset(st, 0, sizeof(*st));
	st->seed = 0x2545F491u;
}

static void noteecho_init(void* state, const mp_init_info* info)
{
	TG_HELLO(info, "Note Echo 1.0.0");
	noteecho_reset(state);
}

static void noteecho_process(void* state, mp_note_block* blk)
{
	noteecho_state* st = (noteecho_state*)state;
	const float* p = blk->params;
	float bps = tgm_bps(blk->transport);
	float time = tgm_div(p[kTime]);
	unsigned repeats = tgm_choice(p[kRepeats], 8u);
	float keep = 1.0f - tgm_clampf(p[kDecay], 0.0f, 0.9f), shrink = 1.0f - 0.45f * tgm_clampf(p[kBounce], 0.0f, 1.0f);
	int pitch = tgm_int(p[kPitch]);
	unsigned at = 0;

	// Freeze: a note's last echo, once it's sounding, is sent round again
	if (tgm_on(p[kFreeze]))
		for (unsigned i = 0; i < TGM_VOICES; i++)
		{
			tgm_voice* v = &st->pool.v[i];
			if (v->state != tgm_sounding  ||  !(v->gen & kLast)  ||  (v->gen & kSpun))
				continue;
			v->gen |= kSpun;
			tgm_voice* again = tgm_add(&st->pool, time - v->t, (v->len < 0.0f) ? 0.5f * time : v->len, v->note, v->vel, v->chan, v->flags, 0);
			if (again)
				again->gen = kLast;
		}

	for (unsigned n = 0; n < blk->in_count; n++)
	{
		const mp_note_evt* evt = &blk->in[n];
		unsigned offset = tgm_offset(blk, evt);
		tgm_step(&st->pool, &st->keys, blk, at, offset, bps);
		at = (at < offset) ? offset : at;

		// The key's last press ends: its note and its echoes get their length
		float played = 0.0f;
		unsigned up = tgm_key_up(&st->keys, evt->note, evt->channel, &played);
		tgm_release(&st->pool, up, played);
		if (evt->type != MP_NOTE_ON)
			continue;

		// With no room to follow the key, the notes get half a Time each
		unsigned src = tgm_key_down(&st->keys, evt->note, evt->channel);
		float len = src ? TGM_HELD : 0.5f * time;
		if (tgm_on(p[kDry]))
			tgm_add(&st->pool, 0.0f, len, evt->note, evt->velocity, evt->channel, evt->flags, src);

		float when = 0.0f, gap = time, vel = (float)evt->velocity;
		tgm_voice* last = 0;
		for (unsigned r = 1; r <= repeats; r++)
		{
			when += gap;
			gap *= shrink;
			vel *= keep;
			if (vel < 1.0f)
				break;
			if (p[kChance] <= tgm_rnd(&st->seed))
				continue;
			int note = (int)evt->note + pitch * (int)r;
			if (pitch != 0)
				note = tgm_snap(blk->transport, note);
			tgm_voice* v = tgm_add(&st->pool, when, len, note, vel, evt->channel, 0, src);
			if (v)
				last = v;
		}
		if (last)
			last->gen = kLast;
	}
	tgm_step(&st->pool, &st->keys, blk, at, blk->frames, bps);
}

const mp_note_desc mp_noteecho_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.noteecho", "Note Echo", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	sizeof(noteecho_state),
	noteecho_init, noteecho_reset, noteecho_process,
	k_choices, "Thoughtgrain", MP_CATEGORY_DELAY_LOOP,
	{ 0, 0, 0, 0 }, MP_CC_PASS, 0, MP_MIDI_PASS,
};

MP_NOTE_ENTRY(mp_noteecho_desc);
