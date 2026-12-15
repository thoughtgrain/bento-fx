// Count instructions per 128-frame block on an emulated Cortex-M7.
// With QEMU -icount shift=0, one instruction = 1 ns of virtual time; SysTick
// runs at 25 MHz, so each tick is 40 instructions.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include PLUGIN

#define SYST_CSR (*(volatile unsigned*)0xE000E010)
#define SYST_RVR (*(volatile unsigned*)0xE000E014)
#define SYST_CVR (*(volatile unsigned*)0xE000E018)

static unsigned char state[1024] __attribute__((aligned(8)));
static unsigned char buffer[256 * 1024] __attribute__((aligned(8)));	// MP_MAX_BUFFER_BYTES (a Live FX can ask for it all)
static float l[128], r[128];

int main(void)
{
	const mp_fx_desc* d = &DESC;
	memset(buffer, 0xFF, sizeof(buffer));
	mp_init_info info = { 48000.0f, buffer, d->buffer_bytes, NULL };
	d->init(state, &info);
	float pr[32];
	for (unsigned i = 0; i < d->param_count; i++)
		pr[i] = d->params[i].def;
#ifdef SETS
	struct { const char* k; float v; } sets[] = { SETS };
	for (unsigned s = 0; s < sizeof(sets) / sizeof(sets[0]); s++)
		for (unsigned i = 0; i < d->param_count; i++)
			if (!strcmp(d->params[i].key, sets[s].k))
				pr[i] = sets[s].v;
#endif
	mp_transport tr = { 48000.0f, 120.0f, 0, 1 };
	unsigned seed = 1;
	SYST_RVR = 0xFFFFFF; SYST_CVR = 0; SYST_CSR = 5;	// Processor clock, no interrupt
	unsigned long long ticks = 0;
	const int warm = 400, blocks = 400;				// Warm up past start-up (reverbs fill)
	double beats = 0;
	for (int b = 0; b < warm + blocks; b++)
	{
		for (int i = 0; i < 128; i++)
		{
			seed = seed * 1664525u + 1013904223u;
			float n = (float)((int)(seed >> 9) - 4194304) * (0.4f / 4194304.0f);
			l[i] = n; r[i] = -0.7f * n;
		}
		tr.song_ticks = (unsigned long long)(beats * 960.0);
#ifdef XSWEEP
		if (0 <= d->x_param)	// A slide across the pad, back and forth
		{
			int ph = b % (2 * XSWEEP);
			float t = (float)(ph < XSWEEP ? ph : 2 * XSWEEP - ph) / (float)XSWEEP;
			pr[d->x_param] = mp_param_from_normalized(&d->params[d->x_param], t);
		}
#endif
		mp_fx_block blk = { l, r, l, r, 128, pr, 0, &tr, 1, NULL, 0 };
		unsigned t0 = SYST_CVR;
		d->process(state, &blk);
		unsigned t1 = SYST_CVR;
		if (b >= warm)
			ticks += (t0 - t1) & 0xFFFFFF;
		beats += 128.0 * 2.0 / 48000.0;
	}
	printf("%s %llu\n", d->name, ticks * 40ull / blocks);
	return 0;
}
