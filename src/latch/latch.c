//
//  latch.c
//  Latch (MIDI FX): notes keep sounding after you let go, until the next
//  ones take their place. For drones, for holding a chord while your hands
//  do something else, and for feeding an arpeggiator.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Mode says what the next notes do:
//
//    Chord    the first key of a new chord (pressed with no other key down)
//             lets the old notes go; keys added while one is down join in
//    Toggle   each key turns its own note on, and off the next time
//    Add      everything stays until Clear
//
//  Latch, a latching button, is the whole thing on or off: off, the held
//  notes are let go and it plays as normal. Clear, a button, lets
//  everything go at once.
//
//  Notes says what it applies to: everything, only what you play, or only
//  what the sequencer plays. The rest plays as normal.
//

#include "../tg_midi.h"

enum { kLatch, kMode, kOnly, kClear, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "latch", "Latch", 0.0f, 1.0f, 1.0f, mp_unit_toggle, mp_curve_linear },
	{ "mode",  "Mode",  0.0f, 2.0f, 0.0f, mp_unit_choice, mp_curve_linear },
	{ "only",  "Notes", 0.0f, 2.0f, 1.0f, mp_unit_choice, mp_curve_linear },	// Played
	{ "clear", "Clear", 0.0f, 1.0f, 0.0f, mp_unit_button, mp_curve_linear },
};

static const char* const k_mode_names[] = { "Chord", "Toggle", "Add" };
static const char* const k_only_names[] = { "All", "Played", "Sequenced" };
static const char* const* const k_choices[kParamCount] = { 0, k_mode_names, k_only_names, 0 };
enum { mode_chord, mode_toggle, mode_add };

// (A voice's gen is 1 if it's one of the latch's; a key's spare, 1 if it is)

typedef struct
{
	tgm_pool		pool;
	tgm_keys		keys;
	unsigned char	latch_was, clear_was;
} latch_state;

static void latch_reset(void* state)
{
	memset(state, 0, sizeof(latch_state));
}

static void latch_init(void* state, const mp_init_info* info)
{
	latch_reset(state);
}

// A latched voice ends now
static void let_go(tgm_voice* v)
{
	if (v->state == tgm_waiting)
		v->state = tgm_free;
	else if (v->state == tgm_sounding  &&  v->len < 0.0f)
		v->len = v->t;
}

// Every latched voice for a note ends (any note: 255). Returns how many.
static unsigned let_go_note(latch_state* st, unsigned note, unsigned chan)
{
	unsigned count = 0;
	for (unsigned i = 0; i < TGM_VOICES; i++)
	{
		tgm_voice* v = &st->pool.v[i];
		if (v->state == tgm_free  ||  !v->gen  ||  0.0f <= v->len)
			continue;
		if (note == 255u  ||  (v->note == note  &&  v->chan == chan))
		{
			let_go(v);
			count++;
		}
	}
	return count;
}

static void latch_process(void* state, mp_note_block* blk)
{
	latch_state* st = (latch_state*)state;
	const float* p = blk->params;
	float bps = tgm_bps(blk->transport);
	unsigned latch = tgm_on(p[kLatch]), mode = tgm_choice(p[kMode], 2u), only = tgm_choice(p[kOnly], 2u);
	unsigned at = 0;

	if (tgm_pressed(&st->clear_was, p[kClear]))
		let_go_note(st, 255u, 0);
	if (st->latch_was  &&  !latch)
		// Latch off: what's held only by the latch goes; keys still down keep their notes
		for (unsigned i = 0; i < TGM_VOICES; i++)
		{
			tgm_voice* v = &st->pool.v[i];
			unsigned id = tgm_key_find(&st->keys, v->note, v->chan);
			if (v->state != tgm_free  &&  v->gen  &&  v->len < 0.0f  &&  !(id  &&  st->keys.k[id - 1u].spare))
				let_go(v);
		}
	st->latch_was = (unsigned char)latch;

	for (unsigned n = 0; n < blk->in_count; n++)
	{
		const mp_note_evt* evt = &blk->in[n];
		unsigned offset = tgm_offset(blk, evt);
		tgm_step(&st->pool, &st->keys, blk, at, offset, bps);
		at = (at < offset) ? offset : at;

		// A key up. One of the latch's: its note stays (or, with Latch off,
		// ends). Any other: its note ends.
		unsigned id = tgm_key_find(&st->keys, evt->note, evt->channel);
		unsigned was_latched = id  &&  st->keys.k[id - 1u].spare;
		float played = 0.0f;
		unsigned up = tgm_key_up(&st->keys, evt->note, evt->channel, &played);
		if (was_latched)
		{
			if (!latch)
				let_go_note(st, evt->note, evt->channel);
		}
		else
			tgm_release(&st->pool, up, played);
		if (evt->type != MP_NOTE_ON)
			continue;

		unsigned performed = (evt->flags & MP_NOTE_PERFORMED) != 0;
		if (!(only == 0u  ||  (only == 1u) == performed))
		{
			// Not the latch's: it plays as it was
			unsigned src = tgm_key_down(&st->keys, evt->note, evt->channel);
			if (src)
				st->keys.k[src - 1u].spare = 0;
			tgm_add(&st->pool, 0.0f, src ? TGM_HELD : 0.25f, evt->note, evt->velocity, evt->channel, evt->flags, src);
			continue;
		}

		// How many of the latch's keys are down already
		unsigned down = 0;
		for (unsigned i = 0; i < TGM_KEYS; i++)
			down += (st->keys.k[i].on  &&  st->keys.k[i].spare);
		unsigned src = tgm_key_down(&st->keys, evt->note, evt->channel);
		if (src)
			st->keys.k[src - 1u].spare = 1;
		if (latch  &&  mode == mode_chord  &&  down == 0u)
			let_go_note(st, 255u, 0);
		if (latch  &&  mode == mode_toggle  &&  let_go_note(st, evt->note, evt->channel))
			continue;				// It was on: this press turns it off
		// (With no room to remember the key, it can't be held: a short note instead)
		tgm_voice* v = tgm_add(&st->pool, 0.0f, (latch  ||  src) ? TGM_HELD : 0.25f, evt->note, evt->velocity, evt->channel, evt->flags, 0);
		if (v)
			v->gen = 1;
	}
	tgm_step(&st->pool, &st->keys, blk, at, blk->frames, bps);
}

const mp_note_desc mp_latch_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.latch", "Latch", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	sizeof(latch_state),
	latch_init, latch_reset, latch_process,
	k_choices, "Thoughtgrain", MP_CATEGORY_OTHER,
	{ 0, 0, 0, 0 }, MP_CC_PASS, 0, MP_MIDI_PASS,
};

MP_NOTE_ENTRY(mp_latch_desc);
