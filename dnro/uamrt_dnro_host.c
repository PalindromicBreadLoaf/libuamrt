// Host-side loader for uamrt.dnro.
#include <stdio.h>
#include <stdlib.h>
#include <switch.h>

#include <dlink/dlink.h>

#include "uamrt_dnro.h"

void uamrt_dnro_provide_imports(void);

extern void* uamrt_dnro_slots[];
extern const char* const uamrt_dnro_names[];
extern const unsigned uamrt_dnro_count;

static void* g_mod;
static Mutex g_lock;

void uamrt_dnro_unload(void)
{
	mutexLock(&g_lock);
	if (g_mod)
		dlink_close(g_mod);
	g_mod = NULL;
	for (unsigned i = 0; i < uamrt_dnro_count; i++)
		uamrt_dnro_slots[i] = NULL;
	mutexUnlock(&g_lock);
}

__attribute__((constructor(101))) static void uamrt_dnro_register_unload(void)
{
	atexit(uamrt_dnro_unload);
}

int uamrt_dnro_load(const char* dir)
{
	int ret = 0;
	mutexLock(&g_lock);
	if (g_mod)
		goto done;

	if (dir)
		dlink_set_library_dir(dir);
	uamrt_dnro_provide_imports();

	void* mod = dlink_open("uamrt", DLINK_RTLD_LOCAL);
	if (!mod)
	{
		const char* e = dlink_error();
		fprintf(stderr, "uamrt.dnro: load failed: %s\n", e ? e : "?");
		ret = -1;
		goto done;
	}
	for (unsigned i = 0; i < uamrt_dnro_count; i++)
	{
		void* sym = dlink_symbol(mod, uamrt_dnro_names[i]);
		if (!sym)
		{
			fprintf(stderr, "uamrt.dnro: missing %s\n", uamrt_dnro_names[i]);
			dlink_close(mod);
			ret = -1;
			goto done;
		}
		uamrt_dnro_slots[i] = sym;
	}
	g_mod = mod;

done:
	mutexUnlock(&g_lock);
	return ret;
}

// Call before the module is loaded
void uamrt_dnro_load_or_die(void)
{
	if (uamrt_dnro_load(NULL) != 0)
		abort();
}

__asm__(
	".text\n"
	".global uamrt_dnro_tramp\n"
	".type uamrt_dnro_tramp, %function\n"
	"uamrt_dnro_tramp:\n"
	"	adrp x16, uamrt_dnro_slots\n"
	"	add  x16, x16, :lo12:uamrt_dnro_slots\n"
	"	ldr  x16, [x16, x17, lsl #3]\n"
	"	cbz  x16, 1f\n"
	"	br   x16\n"
	"1:	stp  x29, x30, [sp, #-224]!\n"
	"	mov  x29, sp\n"
	"	stp  x0, x1, [sp, #16]\n"
	"	stp  x2, x3, [sp, #32]\n"
	"	stp  x4, x5, [sp, #48]\n"
	"	stp  x6, x7, [sp, #64]\n"
	"	stp  x8, x17, [sp, #80]\n"
	"	stp  q0, q1, [sp, #96]\n"
	"	stp  q2, q3, [sp, #128]\n"
	"	stp  q4, q5, [sp, #160]\n"
	"	stp  q6, q7, [sp, #192]\n"
	"	bl   uamrt_dnro_load_or_die\n"
	"	ldp  q6, q7, [sp, #192]\n"
	"	ldp  q4, q5, [sp, #160]\n"
	"	ldp  q2, q3, [sp, #128]\n"
	"	ldp  q0, q1, [sp, #96]\n"
	"	ldp  x8, x17, [sp, #80]\n"
	"	ldp  x6, x7, [sp, #64]\n"
	"	ldp  x4, x5, [sp, #48]\n"
	"	ldp  x2, x3, [sp, #32]\n"
	"	ldp  x0, x1, [sp, #16]\n"
	"	ldp  x29, x30, [sp], #224\n"
	"	b    uamrt_dnro_tramp\n"
	".size uamrt_dnro_tramp, . - uamrt_dnro_tramp\n");
