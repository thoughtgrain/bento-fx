//
//  notegate.c
//  Note Gate (MIDI FX): decides which notes get through. It thins a busy
//  part along a rhythm, lets a part play only on some bars, and opens or
//  shuts by hand.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  The sieve: Hits open steps spread as evenly as they'll go over Steps
//  steps, each Rate long, turned round by Rotate (the same patterns as
//  Euclid makes, but here they choose among the notes that are already
//  there). A note gets through if it lands on an open step. Hits equal to
//  Steps lets everything through; Hits at 0, nothing.
//
//  The bars: a note also has to fall in the first Play bars of every Of
//  Bars, counting from From Bar. Play 1 of 4 from bar 4 is "only on the
//  fourth bar"; with a one-bar pattern, that's every fourth time round.
//
//  Invert swaps it: what was let through is held back, and what was held
//  back plays. Open, a button, lets everything through while it's down (a
//  fill, when the gate is otherwise shut), and Mute, a button, nothing.
//
//  Notes says what it applies to: everything, only what you play, or only
//  what the sequencer plays. The rest goes straight through.
//
//  A note that gets through keeps its length.
//

#define TGM_KEYS	16
#include "../tg_midi.h"

enum { kHits, kSteps, kRotate, kRate, kPlay, kOf, kFrom, kOnly, kInvert, kOpen, kMute, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "hits",   "Hits",     0.0f, 16.0f, 5.0f, mp_unit_int,    mp_curve_linear },
	{ "steps",  "Steps",    1.0f, 16.0f, 8.0f, mp_unit_int,    mp_curve_linear },
	{ "rotate", "Rotate",   0.0f, 15.0f, 0.0f, mp_unit_int,    mp_curve_linear },
	{ "rate",   "Rate",     0.0f, 12.0f, 3.0f, mp_unit_choice, mp_curve_linear },	// 1/16
	{ "play",   "Play",     1.0f, 8.0f,  1.0f, mp_unit_int,    mp_curve_linear },
	{ "of",     "Of Bars",  1.0f, 8.0f,  1.0f, mp_unit_int,    mp_curve_linear },
	{ "from",   "From Bar", 1.0f, 8.0f,  1.0f, mp_unit_int,    mp_curve_linear },
	{ "only",   "Notes",    0.0f, 2.0f,  0.0f, mp_unit_choice, mp_curve_linear },
	{ "invert", "Invert",   0.0f, 1.0f,  0.0f, mp_unit_toggle, mp_curve_linear },
	{ "open",   "Open",     0.0f, 1.0f,  0.0f, mp_unit_button, mp_curve_linear },
	{ "mute",   "Mute",     0.0f, 1.0f,  0.0f, mp_unit_button, mp_curve_linear },
};

static const char* const k_only_names[] = { "All", "Played", "Sequenced" };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, k_tgm_div_names, 0, 0, 0, k_only_names, 0, 0, 0 };

#define kEarly	0.25		// A note up to a quarter of a step early belongs to the step it's nearly on

typedef struct
{
	tgm_keys	keys;		// The notes that got through, so their note-offs do too
} notegate_state;

static void notegate_reset(void* state)
{
	memset(state, 0, sizeof(notegate_state));
}

static void notegate_init(void* state, const mp_init_info* info)
{
	notegate_reset(state);
}

static void notegate_process(void* state, mp_note_block* blk)
{
	notegate_state* st = (notegate_state*)state;
	const float* p = blk->params;
	const mp_transport* tr = blk->transport;
	double bps = (0.0 < tr->beats_per_sample) ? tr->beats_per_sample : 120.0 / (60.0 * 48000.0);

	unsigned steps = tgm_choice(p[kSteps], 16u), hits = tgm_choice(p[kHits], 16u);
	if (steps == 0u)
		steps = 1u;
	if (steps < hits)
		hits = steps;
	unsigned rotate = tgm_choice(p[kRotate], 15u) % steps;
	double rate = (double)tgm_div(p[kRate]);
	unsigned of = tgm_choice(p[kOf], 8u), play = tgm_choice(p[kPlay], 8u), first = tgm_choice(p[kFrom], 8u);
	if (of == 0u)
		of = 1u;
	first = (first ? first - 1u : 0u) % of;
	unsigned per_bar = tr->beats_per_bar ? tr->beats_per_bar : 4u;
	unsigned only = tgm_choice(p[kOnly], 2u);

	for (unsigned n = 0; n < blk->in_count; n++)
	{
		const mp_note_evt* evt = &blk->in[n];
		unsigned known = tgm_key_find(&st->keys, evt->note, evt->channel);
		if (evt->type != MP_NOTE_ON)
		{
			// A note-off gets through if its note did
			float played;
			if (known)
			{
				tgm_key_up(&st->keys, evt->note, evt->channel, &played);
				tgm_pass(blk, evt);
			}
			continue;
		}
		if (known)
			continue;				// Already sounding: one note-on is enough

		unsigned performed = (evt->flags & MP_NOTE_PERFORMED) != 0;
		unsigned through = 1;
		if (only == 0u  ||  (only == 1u) == performed)
		{
			double pos = tr->beat_pos + (double)tgm_offset(blk, evt) * bps + kEarly * rate;
			int step = mp_floor_int(pos / rate);
			unsigned s = (unsigned)(((step % (int)steps) + (int)steps) % (int)steps);
			unsigned sieve = (((s + steps - rotate) % steps) * hits) % steps < hits;
			int bar = mp_floor_int(pos / (double)per_bar);
			unsigned b = (unsigned)(((bar % (int)of) + (int)of) % (int)of);
			unsigned bars = (b + of - first) % of < play;
			through = (sieve  &&  bars) != tgm_on(p[kInvert]);
			if (tgm_on(p[kOpen]))
				through = 1;
			if (tgm_on(p[kMute]))
				through = 0;
		}
		// (With no room to remember it, it can't be let through: its note-off would be lost)
		if (through  &&  tgm_key_down(&st->keys, evt->note, evt->channel))
			tgm_pass(blk, evt);
	}
}

const mp_note_desc mp_notegate_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.notegate", "Note Gate", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	sizeof(notegate_state),
	notegate_init, notegate_reset, notegate_process,
	k_choices, "Thoughtgrain", MP_CATEGORY_OTHER,
	{ 0, 0, 0, 0 }, MP_CC_PASS, 0, MP_MIDI_PASS,
};

MP_NOTE_ENTRY(mp_notegate_desc);
