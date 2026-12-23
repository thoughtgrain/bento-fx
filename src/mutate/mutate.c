//
//  mutate.c
//  Mutate (MIDI FX): remembers the last notes you played, loops them, and
//  slowly changes them.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  It always listens: the last Length notes you played are the loop, one
//  note a step, in the order you played them. While the song plays (or with
//  Free on, all the time) it plays the loop at Rate. What you play still
//  goes through, so you can play over it, and each new note pushes the
//  oldest out of the loop.
//
//  Change is how often a step mutates as it plays: 0 never, so the loop
//  stays as you played it; a little and it drifts over minutes; all the way
//  up and every pass is different. Mode says how:
//
//    Notes   the step gets a new note from the project's key, within Range
//            semitones of the one you played there
//    Order   the step trades places with another
//    Both    one or the other
//
//  Chance is how likely each step is to play at all: under 100% some steps
//  rest, different ones every pass. The loop itself isn't touched.
//
//  Lock, a latching button, stops everything changing: no mutations, and
//  new notes don't go into the loop. Find a pass you like and lock it.
//  Clear, a button, empties the loop.
//

#include "../tg_midi.h"

enum { kChange, kLength, kRate, kMode, kRange, kGate, kChance, kLock, kFree, kClear, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "change", "Change", 0.0f, 1.0f,  0.2f, mp_unit_percent, mp_curve_linear },
	{ "length", "Length", 2.0f, 16.0f, 8.0f, mp_unit_int,     mp_curve_linear },
	{ "rate",   "Rate",   0.0f, 12.0f, 3.0f, mp_unit_choice,  mp_curve_linear },	// 1/16
	{ "mode",   "Mode",   0.0f, 2.0f,  0.0f, mp_unit_choice,  mp_curve_linear },
	{ "range",  "Range",  1.0f, 24.0f, 7.0f, mp_unit_int,     mp_curve_linear },
	{ "gate",   "Gate",   0.1f, 1.0f,  0.6f, mp_unit_percent, mp_curve_linear },
	{ "chance", "Chance", 0.0f, 1.0f,  1.0f, mp_unit_percent, mp_curve_linear },
	{ "lock",   "Lock",   0.0f, 1.0f,  0.0f, mp_unit_toggle,  mp_curve_linear },
	{ "free",   "Free",   0.0f, 1.0f,  0.0f, mp_unit_toggle,  mp_curve_linear },
	{ "clear",  "Clear",  0.0f, 1.0f,  0.0f, mp_unit_button,  mp_curve_linear },
};

static const char* const k_mode_names[] = { "Notes", "Order", "Both" };
static const char* const* const k_choices[kParamCount] = { 0, 0, k_tgm_div_names, k_mode_names, 0, 0, 0, 0, 0, 0 };

#define kSteps	16u

typedef struct
{
	tgm_pool		pool;
	tgm_keys		keys;
	mp_tick_counter	ticks;
	unsigned		seed;
	unsigned char	note[kSteps];		// What each step plays now
	unsigned char	home[kSteps];		// What you played there
	unsigned char	vel[kSteps];
	unsigned char	count;				// Steps filled
	unsigned char	chan;
	unsigned char	clear_was;
} mutate_state;

static void mutate_reset(void* state)
{
	mutate_state* st = (mutate_state*)state;
	memset(st, 0, sizeof(*st));
	st->seed = 0x2545F491u;
	mp_ticks_reset(&st->ticks);
}

static void mutate_init(void* state, const mp_init_info* info)
{
	mutate_reset(state);
}

static void mutate_process(void* state, mp_note_block* blk)
{
	mutate_state* st = (mutate_state*)state;
	const float* p = blk->params;
	const mp_transport* tr = blk->transport;
	float bps = tgm_bps(tr);
	unsigned length = tgm_choice(p[kLength], kSteps), lock = tgm_on(p[kLock]);
	if (length < 2u)
		length = 2u;
	if (tgm_pressed(&st->clear_was, p[kClear]))
		st->count = 0;

	// The loop: a step on every tick, while it's running. (Delays are from
	// the block's start; the segments below count them down.)
	float rate = tgm_div(p[kRate]);
	unsigned short offsets[16];
	int index[16];
	unsigned ticks = mp_clock_ticks(tr, blk->frames, (double)rate, &st->ticks, offsets, index, 16);
	unsigned steps = (st->count < length) ? st->count : length;
	if (steps  &&  (tr->playing  ||  tgm_on(p[kFree])))
		for (unsigned k = 0; k < ticks; k++)
		{
			unsigned s = (unsigned)(((index[k] % (int)steps) + (int)steps) % (int)steps);
			if (!lock  &&  tgm_rnd(&st->seed) < 0.35f * p[kChange] * p[kChange] + 0.05f * p[kChange])
			{
				unsigned mode = tgm_choice(p[kMode], 2u);
				if (mode == 2u)
					mode = (tgm_rnd(&st->seed) < 0.5f) ? 0u : 1u;
				if (mode == 0u)
				{
					int range = (int)tgm_choice(p[kRange], 24u);
					int move = (int)(tgm_rnd(&st->seed) * (float)(2 * range + 1)) - range;
					st->note[s] = (unsigned char)tgm_note(tgm_snap(tr, (int)st->home[s] + move));
				}
				else
				{
					unsigned other = (unsigned)(tgm_rnd(&st->seed) * (float)steps) % steps;
					unsigned char note = st->note[s], home = st->home[s], vel = st->vel[s];
					st->note[s] = st->note[other]; st->home[s] = st->home[other]; st->vel[s] = st->vel[other];
					st->note[other] = note; st->home[other] = home; st->vel[other] = vel;
				}
			}
			// (At 100% no number is drawn, so the loop mutates just as it did before Chance)
			if (1.0f <= p[kChance]  ||  tgm_rnd(&st->seed) < p[kChance])
				tgm_add(&st->pool, (float)offsets[k] * bps, p[kGate] * rate, st->note[s], st->vel[s], st->chan, 0, 0);
		}

	unsigned at = 0;
	for (unsigned n = 0; n < blk->in_count; n++)
	{
		const mp_note_evt* evt = &blk->in[n];
		unsigned offset = tgm_offset(blk, evt);
		tgm_step(&st->pool, &st->keys, blk, at, offset, bps);
		at = (at < offset) ? offset : at;

		float played = 0.0f;
		unsigned up = tgm_key_up(&st->keys, evt->note, evt->channel, &played);
		tgm_release(&st->pool, up, played);
		if (evt->type != MP_NOTE_ON)
			continue;

		// What you play goes through, and into the loop (the oldest step out)
		unsigned src = tgm_key_down(&st->keys, evt->note, evt->channel);
		tgm_add(&st->pool, 0.0f, src ? TGM_HELD : 0.25f, evt->note, evt->velocity, evt->channel, evt->flags, src);
		if (lock)
			continue;
		st->chan = evt->channel;
		if (length <= st->count)
		{
			memmove(st->note, st->note + 1, length - 1u);
			memmove(st->home, st->home + 1, length - 1u);
			memmove(st->vel, st->vel + 1, length - 1u);
			st->count = (unsigned char)(length - 1u);
		}
		st->note[st->count] = st->home[st->count] = evt->note;
		st->vel[st->count] = evt->velocity;
		st->count++;
	}
	tgm_step(&st->pool, &st->keys, blk, at, blk->frames, bps);
}

const mp_note_desc mp_mutate_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.mutate", "Mutate", MP_VERSION(1, 1, 0),
	kParamCount, k_params,
	sizeof(mutate_state),
	mutate_init, mutate_reset, mutate_process,
	k_choices, "Thoughtgrain", MP_CATEGORY_GENERATOR,
	{ 0, 0, 0, 0 }, MP_CC_PASS, 0, MP_MIDI_PASS,
};

MP_NOTE_ENTRY(mp_mutate_desc);
