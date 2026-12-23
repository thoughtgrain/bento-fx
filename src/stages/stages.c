//
//  stages.c
//  Stages (MIDI FX): a sequencer of eight stages, where each stage is a
//  pitch and a count. A few sliders turn one note into a long line.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  Each stage has a Pitch (semitones above or below the note it starts
//  from, kept in the project's key) and a Count: how many steps it lasts.
//  At 1 it plays once; at 2 to 4 it repeats; at 0 it's a rest, one step
//  long. So eight stages can be anything from 8 to 32 steps, and changing
//  one Count moves everything after it, which is where the surprises come
//  from. Stages is how many of the eight are used.
//
//  Mode says what a count above 1 does: Repeat plays the note that many
//  times, and Tie holds one long note for that many steps. Dir runs the
//  stages forwards, backwards, or there and back.
//
//  Chance is how likely each note is to play: under 100% some are left
//  out, different ones every time round. A tied note plays or rests whole.
//
//  What it starts from: the lowest key you hold, like an arpeggiator. With
//  no key held it starts from Note, while the song plays (or with Free on,
//  all the time). It's locked to the song, so it's in the same place every
//  time the song comes round.
//
//  The input notes themselves aren't played: they're what it plays from.
//

#include "../tg_midi.h"

#define kMaxStages	8u
enum { kPitch1, kCount1 = kMaxStages, kStages = 2 * kMaxStages, kRate, kGate, kMode, kDir, kNote, kVel, kChance, kFree, kParamCount };

#define PITCH(n, def)	{ "p" #n, "Pitch " #n, -12.0f, 12.0f, def, mp_unit_int, mp_curve_linear }
#define COUNT(n, def)	{ "c" #n, "Count " #n, 0.0f,   4.0f,  def, mp_unit_int, mp_curve_linear }

static const mp_param_desc k_params[kParamCount] =
{
	PITCH(1, 0.0f), PITCH(2, 0.0f), PITCH(3, 7.0f), PITCH(4, 3.0f), PITCH(5, 0.0f), PITCH(6, 10.0f), PITCH(7, 5.0f), PITCH(8, 12.0f),
	COUNT(1, 1.0f), COUNT(2, 2.0f), COUNT(3, 1.0f), COUNT(4, 1.0f), COUNT(5, 0.0f), COUNT(6, 1.0f),  COUNT(7, 2.0f), COUNT(8, 1.0f),
	{ "stages", "Stages",   1.0f, 8.0f,   8.0f,   mp_unit_int,     mp_curve_linear },
	{ "rate",   "Rate",     0.0f, 12.0f,  3.0f,   mp_unit_choice,  mp_curve_linear },	// 1/16
	{ "gate",   "Gate",     0.1f, 1.0f,   0.6f,   mp_unit_percent, mp_curve_linear },
	{ "mode",   "Count As",     0.0f, 1.0f,   0.0f,   mp_unit_choice,  mp_curve_linear },
	{ "dir",    "Dir",      0.0f, 2.0f,   0.0f,   mp_unit_choice,  mp_curve_linear },
	{ "note",   "Note",     0.0f, 127.0f, 48.0f,  mp_unit_int,     mp_curve_linear },
	{ "vel",    "Velocity", 1.0f, 127.0f, 100.0f, mp_unit_int,     mp_curve_linear },
	{ "chance", "Chance",   0.0f, 1.0f,   1.0f,   mp_unit_percent, mp_curve_linear },
	{ "free",   "Free",     0.0f, 1.0f,   0.0f,   mp_unit_toggle,  mp_curve_linear },
};

static const char* const k_mode_names[] = { "Repeat", "Tie" };
static const char* const k_dir_names[] = { "Forward", "Backward", "Pendulum" };
static const char* const* const k_choices[kParamCount] = { [kRate] = k_tgm_div_names, [kMode] = k_mode_names, [kDir] = k_dir_names };

typedef struct
{
	tgm_pool		pool;
	mp_held_notes	held;
	mp_tick_counter	ticks;
	unsigned		seed;
} stages_state;

static void stages_reset(void* state)
{
	stages_state* st = (stages_state*)state;
	memset(st, 0, sizeof(*st));
	st->seed = 0x2545F491u;
	mp_held_clear(&st->held);
	mp_ticks_reset(&st->ticks);
}

static void stages_init(void* state, const mp_init_info* info)
{
	stages_reset(state);
}

static void stages_process(void* state, mp_note_block* blk)
{
	stages_state* st = (stages_state*)state;
	const float* p = blk->params;
	const mp_transport* tr = blk->transport;
	float bps = tgm_bps(tr);

	mp_held_update(&st->held, blk);
	unsigned char order[MP_MAX_HELD];
	unsigned held = mp_held_sorted(&st->held, order);

	// How long each stage is, and all of them together
	unsigned stages = tgm_choice(p[kStages], kMaxStages), total = 0;
	if (stages == 0u)
		stages = 1u;
	unsigned char count[kMaxStages], steps[kMaxStages];
	for (unsigned i = 0; i < stages; i++)
	{
		count[i] = (unsigned char)tgm_choice(p[kCount1 + i], 4u);
		steps[i] = count[i] ? count[i] : 1;
		total += steps[i];
	}

	float rate = tgm_div(p[kRate]), gate = tgm_clampf(p[kGate], 0.1f, 1.0f);
	unsigned tie = tgm_choice(p[kMode], 1u), dir = tgm_choice(p[kDir], 2u);
	unsigned short offsets[16];
	int index[16];
	unsigned ticks = mp_clock_ticks(tr, blk->frames, (double)rate, &st->ticks, offsets, index, 16);
	unsigned running = held  ||  tr->playing  ||  tgm_on(p[kFree]);

	for (unsigned k = 0; running  &&  k < ticks; k++)
	{
		// Where this step is: which lap, which stage, and how far into it
		int lap = mp_floor_int((double)index[k] / (double)total);
		unsigned step = (unsigned)(index[k] - lap * (int)total);
		unsigned back = (dir == 1u)  ||  (dir == 2u  &&  (lap & 1));
		if (back)
			step = total - 1u - step;
		unsigned stage = 0;
		while (stage + 1u < stages  &&  steps[stage] <= step)
			step -= steps[stage++];
		if (count[stage] == 0u)
			continue;								// A rest
		unsigned first = back ? (step + 1u == steps[stage]) : (step == 0u);
		if (tie  &&  !first)
			continue;
		if (p[kChance] < 1.0f  &&  p[kChance] <= tgm_rnd(&st->seed))
			continue;								// Left out this time

		int base = held ? (int)st->held.note[order[0]] : tgm_int(p[kNote]);
		int pitch = tgm_int(p[kPitch1 + stage]);
		int note = pitch ? tgm_snap(tr, base + pitch) : base;
		float len = (tie ? (float)(steps[stage] - 1u) + gate : gate) * rate;
		tgm_add(&st->pool, (float)offsets[k] * bps, len, note,
				held ? (float)st->held.velocity[order[0]] : p[kVel], held ? st->held.channel[order[0]] : 0u, 0, 0);
	}
	tgm_run(&st->pool, blk, 0, blk->frames, bps);
}

const mp_note_desc mp_stages_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.stages", "Stages", MP_VERSION(1, 1, 0),
	kParamCount, k_params,
	sizeof(stages_state),
	stages_init, stages_reset, stages_process,
	k_choices, "Thoughtgrain", MP_CATEGORY_GENERATOR,
	{ 0, 0, 0, 0 }, MP_CC_PASS, 0, MP_MIDI_PASS,
};

MP_NOTE_ENTRY(mp_stages_desc);
