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

enum
{
	// Lowers non-constant 32-bit integer division and modulo to float math.
	// This is significantly smaller and faster, but isn't perfect for non-<=24 bit operands.
	UamrtFlag_FastIntDiv = 1 << 0,
	// Unrolls fewer loops. Compiles several times faster for shaders with long loops but the code can run slower.
	UamrtFlag_FastCompile = 1 << 1,
};

bool uamrt_init(void);
void uamrt_exit(void);

void uamrt_set_flags(uint32_t flags);

// Returns a malloced DKSH image
void* uamrt_compile_spirv(const uint32_t* words, size_t num_words, UamrtStage stage,
	const char* entrypoint, const UamrtSpecConst* spec, uint32_t num_spec,
	size_t* out_size, char** out_log);

#ifdef __cplusplus
}
#endif
