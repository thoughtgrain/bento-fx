//
//  probemidi.c
//  TG Probe MIDI: TG Probe's twin for a track's MIDI FX slot. Notes pass
//  through untouched, and it keeps count of what the bento hands a MIDI FX:
//  the block size, the transport and key, the notes it gets (flags 01:
//  played live; 00: from the sequencer), and its own controls. Press its
//  Mark button and it writes them to the Plugins screen's Developer tab. By
//  itself it only writes when it's loaded and when it's reset. See
//  tg_probe.h for the lines.
//
//  Copyright (c) 2026 Thoughtgrain
//
//  The question it's for: does stopping the transport reset a MIDI FX? Load
//  it, start and stop the song, and look for a "reset" line. (If it does,
//  Recall's and Mutate's loops are cleared by a stop.)
//

#include "../tg_midi.h"
#include "../tg_probe.h"

enum { kX, kY, kSwitch, kMark, kParamCount };

static const mp_param_desc k_params[kParamCount] = { TG_PROBE_PARAMS };
static const char* const* const k_choices[kParamCount] = { 0, 0, 0, 0 };

static void probemidi_init(void* state, const mp_init_info* info)
{
	tg_probe_init((tg_probe*)state, info);
}

static void probemidi_reset(void* state)
{
	tg_probe_reset((tg_probe*)state);
}

static void probemidi_process(void* state, mp_note_block* blk)
{
	for (unsigned n = 0; n < blk->in_count; n++)
		tgm_pass(blk, &blk->in[n]);
	tg_probe_run((tg_probe*)state, "PROBE midi", blk->transport, blk->frames, blk->in, blk->in_count, blk->params, 1);
}

const mp_note_desc mp_probemidi_desc =
{
	MP_ABI_VERSION, "com.thoughtgrain.probemidi", "TG Probe MIDI", MP_VERSION(1, 0, 0),
	kParamCount, k_params,
	sizeof(tg_probe),
	probemidi_init, probemidi_reset, probemidi_process,
	k_choices, "Thoughtgrain", MP_CATEGORY_OTHER,
	{ 0, 0, 0, 0 }, MP_CC_PASS, 0, MP_MIDI_PASS,
};

MP_NOTE_ENTRY(mp_probemidi_desc);
