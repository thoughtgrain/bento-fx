// fuzz.c: run a plugin on random audio with everything changing under it,
// built with the address and undefined-behavior sanitizers, to catch a bad
// read or write, a hang, or a NaN before the bento does.
//
// Build (fx.py fuzz does this):
//   cc -O1 -g -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all
//      -I <sdk>/include -DPLUGIN='"src/x/x.c"' -DDESC=mp_x_desc fuzz.c -lm
// Run:   fuzz seed blocks
//
// Every so often, at random: every control jumps somewhere in its range, a
// button flips, the tempo changes (0 to 300 BPM), the song starts, stops,
// jumps or loops, the key changes, the pad is touched or let go, the input
// goes silent (so the sleep paths run) or loud. Blocks are 1 to 256 frames,
// and a third of them carry notes. The buffer starts as garbage, as on the
// device. A block that takes over 50 ms counts as a hang.
//
// It found Needle Drop's wow delay going negative (a read ahead of the
// write head, which clicked) at Wow over about 40%, and Bloom Field asking
// for a grain longer than its pad with Octave up, Detune and Error together.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include PLUGIN

static unsigned fz_seed = 1;
static unsigned fz_rnd(void) { fz_seed ^= fz_seed << 13; fz_seed ^= fz_seed >> 17; fz_seed ^= fz_seed << 5; return fz_seed; }
static float fz_rnd01(void) { return (float)(fz_rnd() >> 8) / 16777216.0f; }
static double fz_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec * 1e-9; }

int main(int argc, char** argv)
{
	if (argc < 3)
	{
		fprintf(stderr, "usage: fuzz seed blocks\n");
		return 2;
	}
	unsigned seed = (unsigned)atoi(argv[1]);
	long blocks = atol(argv[2]);
	fz_seed = seed * 2654435761u + 1u;

	const mp_fx_desc* d = &DESC;
	void* state = calloc(1, d->state_bytes);
	void* buf = malloc(d->buffer_bytes + 1);
	memset(buf, 0xA5, d->buffer_bytes);						// Garbage, like the device
	mp_init_info info = { 48000.0f, buf, d->buffer_bytes, NULL };
	d->init(state, &info);

	float p[MP_MAX_PARAMS], in_l[256], in_r[256], out_l[256], out_r[256];
	mp_note_evt notes[8];
	for (unsigned k = 0; k < d->param_count; k++)
		p[k] = d->params[k].def;
	mp_transport tr = { 48000.0f, 120.0f, 0, 1 };
	tr.scale_mask = 0xFFF;
	unsigned engaged = 1, quiet = 0;

	for (long b = 0; b < blocks; b++)
	{
		unsigned frames = (fz_rnd() % 8 == 0) ? 1 + fz_rnd() % 256 : 128;
		if (fz_rnd() % 500 == 0)
			for (unsigned k = 0; k < d->param_count; k++)
			{
				const mp_param_desc* q = &d->params[k];
				p[k] = q->min + (q->max - q->min) * fz_rnd01();
				if (q->unit == mp_unit_choice  ||  q->unit == mp_unit_button  ||  q->unit == mp_unit_toggle)
					p[k] = (float)(int)(p[k] + 0.5f);
			}
		if (fz_rnd() % 150 == 0)
		{
			unsigned k = fz_rnd() % d->param_count;
			if (d->params[k].unit == mp_unit_button  ||  d->params[k].unit == mp_unit_toggle)
				p[k] = (float)(fz_rnd() & 1);
		}
		if (fz_rnd() % 2000 == 0)
			tr.tempo_bpm = (fz_rnd() % 10 == 0) ? (float)(fz_rnd() % 3) : 20.0f + 280.0f * fz_rnd01();
		if (fz_rnd() % 3000 == 0)
			tr.playing ^= 1;
		if (fz_rnd() % 1500 == 0)
			tr.song_ticks = (fz_rnd() % 3 == 0) ? 0 : (unsigned long long)fz_rnd() * (fz_rnd() % 4);
		if (fz_rnd() % 900 == 0)
		{
			tr.key_root = fz_rnd() % 14;						// (Past 11 on purpose)
			tr.scale_mask = (fz_rnd() % 5 == 0) ? 0 : (fz_rnd() & 0xFFF);
		}
		if (fz_rnd() % 400 == 0)
			engaged ^= 1;
		if (fz_rnd() % 300 == 0)
			quiet = fz_rnd() % 2;
		for (unsigned i = 0; i < frames; i++)
		{
			in_l[i] = quiet ? 0.0f : (fz_rnd01() - 0.5f) * (fz_rnd() % 50 == 0 ? 4.0f : 0.5f);
			in_r[i] = in_l[i] * 0.7f;
		}
		unsigned note_count = 0;
		if (fz_rnd() % 3 == 0)
		{
			note_count = fz_rnd() % 6;
			unsigned at = 0;
			for (unsigned n = 0; n < note_count; n++)
			{
				at += fz_rnd() % (frames / (note_count + 1) + 1);
				if (frames <= at)
					at = frames - 1;
				notes[n] = (mp_note_evt){ (unsigned short)at, (unsigned char)(fz_rnd() % 2), 0, (unsigned char)(24 + fz_rnd() % 72), 100, 0, 0 };
			}
		}
		tr.beat_pos = (double)tr.song_ticks / MP_TICKS_PER_BEAT;
		tr.beats_per_sample = tr.tempo_bpm / (60.0 * 48000.0);
		mp_fx_block blk = { in_l, in_r, out_l, out_r, frames, p, 0xFFFFFFFFu, &tr, engaged, notes, note_count };

		double t0 = fz_now();
		d->process(state, &blk);
		double took = fz_now() - t0;
		if (0.05 < took)
		{
			printf("seed %u: block %ld took %.3f s (a hang?): tempo %.2f, %u frames\n", seed, b, took, tr.tempo_bpm, frames);
			return 1;
		}
		for (unsigned i = 0; i < frames; i++)
			if (!(out_l[i] == out_l[i])  ||  !(out_r[i] == out_r[i])  ||  100.0f < out_l[i]  ||  out_l[i] < -100.0f)
			{
				printf("seed %u: bad output %g at block %ld\n", seed, out_l[i], b);
				return 1;
			}
		if (tr.playing)
			tr.song_ticks += (unsigned long long)(frames * tr.tempo_bpm * (double)MP_TICKS_PER_BEAT / (60.0 * 48000.0));
	}
	printf("ok\n");
	return 0;
}
