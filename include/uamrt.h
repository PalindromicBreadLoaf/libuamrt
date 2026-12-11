#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum
{
	UamrtStage_Vertex,
	UamrtStage_TessCtrl,
	UamrtStage_TessEval,
	UamrtStage_Geometry,
	UamrtStage_Fragment,
	UamrtStage_Compute,
} UamrtStage;

typedef struct
{
	uint32_t id;
	uint32_t value;
} UamrtSpecConst;

bool uamrt_init(void);
void uamrt_exit(void);

// Returns a malloced DKSH image
void* uamrt_compile_spirv(const uint32_t* words, size_t num_words, UamrtStage stage,
	const char* entrypoint, const UamrtSpecConst* spec, uint32_t num_spec,
	size_t* out_size, char** out_log);

#ifdef __cplusplus
}
#endif
