//
//  euclid.c
//  Euclid (MIDI FX): a rhythm generator. Hits pulses spread as evenly as
//  they'll go over Steps steps: the patterns behind a great many of the
//  world's rhythms (3 over 8 is the tresillo, 5 over 8 the cinquillo, 5 over
//  16 a bossa).
//
//  Copyright (c) 2026 Thoughtgrain
//
//  What it plays: the keys you hold, like an arpeggiator. With no key held
//  it plays Note, while the song plays (or with Free on, all the time), so
//  on a drum track it's a pattern with no programming.
//
//  Voicing says how held keys are used: Chord plays them all on every pulse;
//  Up and Down step through them, a note a pulse, over Range extra octaves;
//  Random picks one.
//
//  Repeats adds that many extra hits after each pulse, evenly inside the
//  step and each a little quieter, and in Up or Down each one moves on a
//  note, so pulses become runs.
//
//  Rotate turns the pattern round. Accent is how much quieter the other
//  pulses are than the first of each cycle. Chance drops pulses at random.
//
//  The input notes themselves aren't played: they're what it plays with.
//

#include "../tg_midi.h"

enum { kHits, kSteps, kRotate, kRate, kRepeats, kVoicing, kRange, kNote, kVel, kAccent, kGate, kChance, kFree, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "hits",    "Hits",    0.0f, 16.0f,  5.0f,   mp_unit_int,     mp_curve_linear },
	{ "steps",   "Steps",   1.0f, 16.0f,  16.0f,  mp_unit_int,     mp_curve_linear },
	{ "rotate",  "Rotate",  0.0f, 15.0f,  0.0f,   mp_unit_int,     mp_curve_linear },
	{ "rate",    "Rate",    0.0f, 12.0f,  3.0f,   mp_unit_choice,  mp_curve_linear },	// 1/16
	{ "repeats", "Repeats", 0.0f, 4.0f,   0.0f,   mp_unit_int,     mp_curve_linear },
	{ "voicing", "Voicing", 0.0f, 3.0f,   0.0f,   mp_unit_choice,  mp_curve_linear },
	{ "range",   "Range",   0.0f, 3.0f,   0.0f,   mp_unit_int,     mp_curve_linear },	// Extra octaves
	{ "note",    "Note",    0.0f, 127.0f, 60.0f,  mp_unit_int,     mp_curve_linear },
	{ "vel",     "Velocity", 1.0f, 127.0f, 100.0f, mp_unit_int,    mp_curve_linear },
	{ "accent",  "Accent",  0.0f, 1.0f,   0.3f,   mp_unit_percent, mp_curve_linear },
	{ "gate",    "Gate",    0.1f, 1.0f,   0.5f,   mp_unit_percent, mp_curve_linear },
	{ "chance",  "Chance",  0.0f, 1.0f,   1.0f,   mp_unit_percent, mp_curve_linear },
	{ "free",    "Free",    0.0f, 1.0f,   0.0f,   mp_unit_toggle,  mp_curve_linear },
};

static const char* const k_voicing_names[] = { "Chord", "Up", "Down", "Random" };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, k_tgm_div_names, 0, k_voicing_names, 0, 0, 0, 0, 0, 0, 0 };
enum { voice_chord, voice_up, voice_down, voice_random };

typedef struct
{
	tgm_pool		pool;
	mp_held_notes	held;
	mp_tick_counter	ticks;
	unsigned		seed;
	unsigned		turn;			// Notes played so far, for Up and Down
} euclid_state;

static void euclid_reset(void* state)
{
	euclid_state* st = (euclid_state*)state;
	memset(st, 0, sizeof(*st));
	st->seed = 0x2545F491u;
	mp_held_clear(&st->held);
	mp_ticks_reset(&st->ticks);
}

static void euclid_init(void* state, const mp_init_info* info)
{
	TG_HELLO(info, "Euclid 1.0.0");
	euclid_reset(state);
}

static void euclid_process(void* state, mp_note_block* blk)
{
	euclid_state* st = (euclid_state*)state;
	const float* p = blk->params;
	const mp_transport* tr = blk->transport;
	float bps = tgm_bps(tr);

	mp_held_update(&st->held, blk);
	unsigned char order[MP_MAX_HELD];
	unsigned held = mp_held_sorted(&st->held, order);
	if (held == 0u)
		st->turn = 0;				// Up and Down start over with the next keys

	unsigned steps = tgm_choice(p[kSteps], 16u), hits = tgm_choice(p[kHits], 16u);
	if (steps == 0u)
		steps = 1u;
	if (steps < hits)
		hits = steps;
	unsigned rotate = tgm_choice(p[kRotate], 15u) % steps;
	unsigned repeats = tgm_choice(p[kRepeats], 4u), voicing = tgm_choice(p[kVoicing], 3u);
	unsigned octaves = tgm_choice(p[kRange], 3u) + 1u;
	float rate = tgm_div(p[kRate]), gap = rate / (float)(repeats + 1u);
	float len = tgm_clampf(p[kGate], 0.1f, 1.0f) * gap;

	unsigned short offsets[16];
	int index[16];
	unsigned ticks = mp_clock_ticks(tr, blk->frames, (double)rate, &st->ticks, offsets, index, 16);
	unsigned running = held  ||  tr->playing  ||  tgm_on(p[kFree]);

	for (unsigned k = 0; running  &&  k < ticks; k++)
	{
		unsigned s = (unsigned)(((index[k] % (int)steps) + (int)steps) % (int)steps);
		unsigned turned = (s + steps - rotate) % steps;
		if (hits <= (turned * hits) % steps  ||  p[kChance] <= tgm_rnd(&st->seed))
			continue;
		float level = (turned == 0u) ? 1.0f : 1.0f - 0.6f * tgm_clampf(p[kAccent], 0.0f, 1.0f);

		for (unsigned r = 0; r <= repeats; r++)
		{
			float when = (float)offsets[k] * bps + (float)r * gap;
			float soft = level * (1.0f - 0.18f * (float)r);
			if (held == 0u)
				tgm_add(&st->pool, when, len, tgm_int(p[kNote]), p[kVel] * soft, 0, 0, 0);
			else if (voicing == voice_chord)
				for (unsigned h = 0; h < held; h++)
					tgm_add(&st->pool, when, len, st->held.note[order[h]], (float)st->held.velocity[order[h]] * soft, st->held.channel[order[h]], 0, 0);
			else
			{
				// One note: the next up or down the held keys and octaves, or any
				unsigned span = held * octaves;
				unsigned pick = (voicing == voice_random) ? (unsigned)(tgm_rnd(&st->seed) * (float)span) % span : st->turn % span;
				if (voicing == voice_down)
					pick = span - 1u - pick;
				unsigned h = order[pick % held];
				tgm_add(&st->pool, when, len, (int)st->held.note[h] + 12 * (int)(pick / held), (float)st->held.velocity[h] * soft, st->held.channel[h], 0, 0);
				st->turn++;
			}
		}
	}
	tgm_run(&st->pool, blk, 0, blk->frames, bps);
}

const mp_note_desc mp_euclid_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.euclid", "Euclid", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	sizeof(euclid_state),
	euclid_init, euclid_reset, euclid_process,
	k_choices, "Thoughtgrain", MP_CATEGORY_GENERATOR,
	{ 0, 0, 0, 0 }, MP_CC_PASS, 0, MP_MIDI_PASS,
};

MP_NOTE_ENTRY(mp_euclid_desc);
