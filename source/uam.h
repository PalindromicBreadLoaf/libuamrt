#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

struct nv_device_info;
struct nir_shader;

enum uam_stage
{
	UamStage_Vertex,
	UamStage_TessCtrl,
	UamStage_TessEval,
	UamStage_Geometry,
	UamStage_Fragment,
	UamStage_Compute,
};

struct uam_spec_const
{
	uint32_t id;
	uint32_t value;
};

struct uam_program
{
	enum uam_stage stage;
	void* code;
	uint32_t code_size;
	void* data;
	uint32_t data_size;
	uint32_t num_gprs;
	uint32_t num_instrs;
	uint32_t slm_size;
	uint32_t crs_size;
	uint32_t num_barriers;
	uint32_t block_dims[3];
	uint32_t shared_mem_size;
	struct
	{
		bool present;
		uint32_t stream[4];
		uint32_t count[4];
		uint32_t stride[4];
		uint8_t varyings[4][128];
	} xfb;
	// Attribute masks
	struct
	{
		bool passthrough;
		bool viewport_relative;
		uint32_t passed[8];
		uint32_t written[8];
	} gs;
	struct
	{
		uint16_t interlock_mode; // DKSH param_489, zero without interlock
		bool writes_depth;
		bool early_fragment_tests;
		bool post_depth_coverage;
		bool uses_sample_shading;
	} fs;
	struct
	{
		uint8_t domain;
		uint8_t spacing;
		bool ccw;
		bool point_mode;
	} ts;
	uint32_t hdr[32];
	char* asm_str;
};

struct uam_log
{
	char* buf;
	size_t len;
	size_t cap;
};

void uam_logf(struct uam_log* log, const char* fmt, ...) __attribute__((format(printf, 2, 3)));

extern const struct nv_device_info uam_gm20b_device;

void uam_init(void);
void uam_exit(void);
#define UAM_FLAG_FAST_IDIV 1 // must match UamrtFlag_FastIntDiv
#define UAM_FLAG_FAST_COMPILE 2 // must match UamrtFlag_FastCompile
void uam_set_flags(uint32_t flags);

bool uam_check_abi(struct nir_shader* nir, struct uam_log* log);
bool uam_lower_descriptors(struct nir_shader* nir);
bool uam_lower_abi(struct nir_shader* nir, struct uam_log* log);

bool uam_link_interlock(struct uam_program* prog);

bool uam_compile_spirv(const uint32_t* words, size_t num_words, enum uam_stage stage,
	const char* entrypoint, const struct uam_spec_const* spec, unsigned num_spec, bool dump_asm,
	struct uam_program* out, struct uam_log* log);

void uam_program_free(struct uam_program* prog);

void* uam_build_dksh(const struct uam_program* prog, size_t* out_size);
bool uam_write_dksh(const char* path, const struct uam_program* prog);

#ifdef __cplusplus
}
#endif
