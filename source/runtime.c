#include "uamrt.h"
#include "uam.h"
#include <pthread.h>
#include <stdlib.h>

static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static unsigned s_refs;

bool uamrt_init(void)
{
	pthread_mutex_lock(&s_lock);
	if (s_refs++ == 0)
		uam_init();
	pthread_mutex_unlock(&s_lock);
	return true;
}

void uamrt_exit(void)
{
	pthread_mutex_lock(&s_lock);
	if (s_refs && --s_refs == 0)
		uam_exit();
	pthread_mutex_unlock(&s_lock);
}

void uamrt_set_flags(uint32_t flags)
{
	uam_set_flags(flags);
}

void* uamrt_compile_spirv(const uint32_t* words, size_t num_words, UamrtStage stage,
	const char* entrypoint, const UamrtSpecConst* spec, uint32_t num_spec,
	size_t* out_size, char** out_log)
{
	struct uam_log log = { 0 };
	struct uam_program prog;
	void* dksh = NULL;
	if (uam_compile_spirv(words, num_words, (enum uam_stage)stage, entrypoint ? entrypoint : "main",
		(const struct uam_spec_const*)spec, num_spec, false, &prog, &log))
	{
		dksh = uam_build_dksh(&prog, out_size);
		if (!dksh)
			uam_logf(&log, "error: out of memory\n");
		uam_program_free(&prog);
	}

	if (out_log)
		*out_log = log.buf;
	else
		free(log.buf);
	return dksh;
}
