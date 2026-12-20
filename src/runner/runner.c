//
//  runner.c
//  Runner (MIDI FX): fills the gap between one note and the next with a
//  quick run up or down the scale, so two notes become a flourish.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  When a note comes, it plays the notes of the project's key that lie
//  between the last note and this one, one every Speed, and then the note
//  itself. Steps is the most it'll play: with a wide leap it plays the last
//  few before the note, so the run always arrives. Reach is the widest leap
//  it runs at all; past that, the note plays as it was.
//
//  Run Vel is how loud the run is next to the note, and Gate how long its
//  notes are. Dir limits it to leaps upward or downward. Chance is how
//  many leaps get a run.
//
//  The note itself is later by the length of its run (a live effect can't
//  play the run before it knows where it's going), so keep Speed quick
//  and Steps low for parts that have to stay on the beat. Notes that come
//  together are a chord: they share one delay, and only the first gets a
//  run. A note keeps its length.
//

#include "../tg_midi.h"

enum { kSpeed, kSteps, kReach, kRunVel, kGate, kDir, kChance, kParamCount };

static const mp_param_desc k_params[kParamCount] =
{
	{ "speed",  "Speed",   0.0f, 12.0f, 1.0f,  mp_unit_choice,  mp_curve_linear },	// 1/32
	{ "steps",  "Steps",   1.0f, 8.0f,  4.0f,  mp_unit_int,     mp_curve_linear },
	{ "reach",  "Reach",   2.0f, 24.0f, 12.0f, mp_unit_int,     mp_curve_linear },	// Semitones
	{ "runvel", "Run Vel", 0.1f, 1.0f,  0.6f,  mp_unit_percent, mp_curve_linear },
	{ "gate",   "Gate",    0.1f, 1.0f,  0.8f,  mp_unit_percent, mp_curve_linear },
	{ "dir",    "Dir",     0.0f, 2.0f,  0.0f,  mp_unit_choice,  mp_curve_linear },
	{ "chance", "Chance",  0.0f, 1.0f,  1.0f,  mp_unit_percent, mp_curve_linear },
};

static const char* const k_dir_names[] = { "Both", "Up", "Down" };
static const char* const* const k_choices[kParamCount] = { k_tgm_div_names, 0, 0, 0, 0, k_dir_names, 0 };

#define kMaxRun		8
#define kTogether	0.03f		// Beats: notes this close are a chord

typedef struct
{
	tgm_pool	pool;
	tgm_keys	keys;
	int			last;			// The last note played, -1 for none
	float		since;			// Beats since it came
	float		delay;			// How late it was (a chord's other notes are as late)
	unsigned	seed;
} runner_state;

static void runner_reset(void* state)
{
	runner_state* st = (runner_state*)state;
	memset(st, 0, sizeof(*st));
	st->seed = 0x2545F491u;
	st->last = -1;
	st->since = 1000.0f;
}

static void runner_init(void* state, const mp_init_info* info)
{
	runner_reset(state);
}

static void runner_process(void* state, mp_note_block* blk)
{
	runner_state* st = (runner_state*)state;
	const float* p = blk->params;
	const mp_transport* tr = blk->transport;
	float bps = tgm_bps(tr);
	unsigned at = 0;

	for (unsigned n = 0; n < blk->in_count; n++)
	{
		const mp_note_evt* evt = &blk->in[n];
		unsigned offset = tgm_offset(blk, evt);
		tgm_step(&st->pool, &st->keys, blk, at, offset, bps);
		st->since += (float)((at < offset) ? offset - at : 0u) * bps;
		at = (at < offset) ? offset : at;

		float played = 0.0f;
		unsigned up = tgm_key_up(&st->keys, evt->note, evt->channel, &played);
		tgm_release(&st->pool, up, played);
		if (evt->type != MP_NOTE_ON)
			continue;

		int to = evt->note, from = st->last;
		float delay = 0.0f;
		if (0 <= from  &&  st->since < kTogether)
			delay = st->delay;				// One of a chord: as late as its first note, and no run
		else if (0 <= from  &&  from != to)
		{
			int leap = to - from, up_leap = 0 < leap;
			unsigned dir = tgm_choice(p[kDir], 2u);
			unsigned wanted = (dir == 0u  ||  (dir == 1u) == (unsigned)up_leap)
							&&  (up_leap ? leap : -leap) <= tgm_int(p[kReach])  &&  tgm_rnd(&st->seed) < p[kChance];

			// The scale's notes on the way, nearest the new note first
			int run[kMaxRun];
			unsigned count = 0, most = tgm_choice(p[kSteps], kMaxRun);
			for (int note = to + (up_leap ? -1 : 1); wanted  &&  note != from  &&  count < most; note += up_leap ? -1 : 1)
				if (tgm_in_key(tr, note))
					run[count++] = note;

			float speed = tgm_div(p[kSpeed]);
			float vel = (float)evt->velocity * tgm_clampf(p[kRunVel], 0.1f, 1.0f);
			float len = speed * tgm_clampf(p[kGate], 0.1f, 1.0f);
			for (unsigned i = 0; i < count; i++)
				tgm_add(&st->pool, (float)i * speed, len, run[count - 1u - i], vel, evt->channel, evt->flags, 0);
			delay = (float)count * speed;
		}

		unsigned src = tgm_key_down(&st->keys, evt->note, evt->channel);
		tgm_add(&st->pool, delay, src ? TGM_HELD : 0.25f, to, evt->velocity, evt->channel, evt->flags, src);
		st->last = to;
		st->since = 0.0f;
		st->delay = delay;
	}
	tgm_step(&st->pool, &st->keys, blk, at, blk->frames, bps);
	if (st->since < 1000.0f)
		st->since += (float)(blk->frames - at) * bps;
}

const mp_note_desc mp_runner_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.runner", "Runner", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	sizeof(runner_state),
	runner_init, runner_reset, runner_process,
	k_choices, "Thoughtgrain", MP_CATEGORY_OTHER,
	{ 0, 0, 0, 0 }, MP_CC_PASS, 0, MP_MIDI_PASS,
};

MP_NOTE_ENTRY(mp_runner_desc);
