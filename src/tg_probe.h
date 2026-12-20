//
//  tg_probe.h
//  The two probe plugins' shared part: it watches what the bento hands a
//  plugin, and writes it to the Plugins screen's Developer tab when you
//  press its Mark button.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  The lines (`who` is "PROBE fx" or "PROBE midi"):
//
//  By itself it writes two things, both rare:
//
//    who start sr48000 buf1024 build 2026.12.20     when it's loaded
//    who reset #2 at block 5120                     each time reset() is called
//
//  On a press of Mark, four lines:
//
//    who block128 min32 max256 engaged1             block sizes seen, and the pad
//    who play1 state1 bpm120 key2 mask0AB5 jumps3   the transport and key
//    who notes on3 off3 last60 vel100 ch0 flags01   notes since the last Mark
//    who x50 y50 switch0 mark1                      its own controls
//
//  state is MP_TRANSPORT_* (0 stopped, 1 playing, 2 count-in, 3 recording).
//  jumps counts the times the clock jumped (a start, a locate, a loop).
//  flags 01 is a note played live; 00 came from the sequencer.
//
//  Otherwise it's silent, however long it runs. The four lines go out a
//  tenth of a second apart (the host drops messages past two a block).
//

#ifndef TG_PROBE_H
#define TG_PROBE_H

#include "tg_log.h"

enum { probe_start = 1, probe_reset = 2, probe_block = 4, probe_transport = 8, probe_notes = 16, probe_params = 32 };

#define kProbeGap		4800u		// Frames between lines

typedef struct
{
	const mp_host_api*	host;
	float		sample_rate;
	unsigned	buffer_bytes;
	unsigned	pending;
	unsigned	blocks, resets;
	unsigned	since;						// Frames since the last line
	unsigned	frames, min_frames, max_frames, engaged;
	unsigned	playing, state, key, mask, jumps;
	int			bpm;
	unsigned	ons, offs, last_note, last_vel, last_chan, last_flags;
	unsigned	mark_was;
} tg_probe;

static inline void tg_probe_init(tg_probe* pr, const mp_init_info* info)
{
	memset(pr, 0, sizeof(*pr));
	pr->host = info->host;
	pr->sample_rate = info->sample_rate;
	pr->buffer_bytes = info->buffer_bytes;
	pr->pending = probe_start;
	pr->since = kProbeGap;
	pr->min_frames = ~0u;
}

// reset() keeps what it has seen: it only notes that it was called
static inline void tg_probe_reset(tg_probe* pr)
{
	pr->resets++;
	pr->pending |= probe_reset;
}

static inline void tg_probe_run(tg_probe* pr, const char* who, const mp_transport* tr, unsigned frames,
	const mp_note_evt* notes, unsigned note_count, const float* params, unsigned engaged)
{
	pr->blocks++;

	// It only keeps count. What it has seen is written when Mark is pressed.
	pr->frames = frames;
	pr->engaged = engaged;
	if (frames < pr->min_frames)
		pr->min_frames = frames;
	if (pr->max_frames < frames)
		pr->max_frames = frames;
	pr->playing = tr->playing;
	pr->state = tr->state;
	pr->key = tr->key_root;
	pr->mask = tr->scale_mask;
	pr->bpm = (int)(tr->tempo_bpm + 0.5f);
	pr->jumps += (tr->clock_jumped != 0);
	for (unsigned n = 0; n < note_count; n++)
	{
		if (notes[n].type == MP_NOTE_ON)
		{
			pr->ons++;
			pr->last_note = notes[n].note;
			pr->last_vel = notes[n].velocity;
			pr->last_chan = notes[n].channel;
			pr->last_flags = notes[n].flags;
		}
		else
			pr->offs++;
	}

	// Mark, pressed: the four lines, over the next few blocks
	unsigned mark = (0.5f < params[3]);
	if (mark  &&  !pr->mark_was)
		pr->pending |= probe_block | probe_transport | probe_notes | probe_params;
	pr->mark_was = mark;
	int bpm = pr->bpm;

	// One line, if one's due
	pr->since += frames;
	if (!pr->pending  ||  pr->since < kProbeGap)
		return;
	pr->since = 0;
	tg_msg line;
	tg_msg_start(&line, who);
	if (pr->pending & probe_start)
	{
		pr->pending &= ~(unsigned)probe_start;
		tg_msg_item(&line, " start sr", (int)pr->sample_rate);
		tg_msg_item(&line, " buf", (int)pr->buffer_bytes);
		tg_msg_text(&line, " build " TG_BUILD);
	}
	else if (pr->pending & probe_reset)
	{
		pr->pending &= ~(unsigned)probe_reset;
		tg_msg_item(&line, " reset #", (int)pr->resets);
		tg_msg_item(&line, " at block ", (int)pr->blocks);
	}
	else if (pr->pending & probe_block)
	{
		pr->pending &= ~(unsigned)probe_block;
		tg_msg_item(&line, " block", (int)frames);
		tg_msg_item(&line, " min", (int)pr->min_frames);
		tg_msg_item(&line, " max", (int)pr->max_frames);
		tg_msg_item(&line, " engaged", (int)engaged);
	}
	else if (pr->pending & probe_transport)
	{
		pr->pending &= ~(unsigned)probe_transport;
		tg_msg_item(&line, " play", (int)pr->playing);
		tg_msg_item(&line, " state", (int)pr->state);
		tg_msg_item(&line, " bpm", bpm);
		tg_msg_item(&line, " key", (int)pr->key);
		tg_msg_text(&line, " mask");
		tg_msg_hex(&line, pr->mask, 4);
		tg_msg_item(&line, " jumps", (int)pr->jumps);
	}
	else if (pr->pending & probe_notes)
	{
		pr->pending &= ~(unsigned)probe_notes;
		tg_msg_item(&line, " notes on", (int)pr->ons);
		tg_msg_item(&line, " off", (int)pr->offs);
		tg_msg_item(&line, " last", (int)pr->last_note);
		tg_msg_item(&line, " vel", (int)pr->last_vel);
		tg_msg_item(&line, " ch", (int)pr->last_chan);
		tg_msg_text(&line, " flags");
		tg_msg_hex(&line, pr->last_flags, 2);
		pr->ons = pr->offs = 0;				// (Counted from here until the next Mark)
	}
	else
	{
		pr->pending &= ~(unsigned)probe_params;
		tg_msg_item(&line, " x", (int)(params[0] * 100.0f + 0.5f));
		tg_msg_item(&line, " y", (int)(params[1] * 100.0f + 0.5f));
		tg_msg_item(&line, " switch", (int)(params[2] + 0.5f));
		tg_msg_item(&line, " mark", (int)(params[3] + 0.5f));
	}
	tg_log(pr->host, line.text);
}

// The probes' controls: two knobs (X and Y on the pad) and a latching
// button, which do nothing but get reported, and Mark, which reports.
#define TG_PROBE_PARAMS \
	{ "x",      "X",      0.0f, 1.0f, 0.5f, mp_unit_percent, mp_curve_linear }, \
	{ "y",      "Y",      0.0f, 1.0f, 0.5f, mp_unit_percent, mp_curve_linear }, \
	{ "switch", "Switch", 0.0f, 1.0f, 0.0f, mp_unit_toggle,  mp_curve_linear }, \
	{ "mark",   "Mark",   0.0f, 1.0f, 0.0f, mp_unit_button,  mp_curve_linear }

#endif // TG_PROBE_H
