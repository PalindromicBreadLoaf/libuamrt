#include "uam.h"
#include "abi.h"
#include "nir.h"
#include "nir_builder.h"
#include "nir_spirv.h"
#include "nak.h"
#include "nak_private.h"
#include "nir_xfb_info.h"
#include "nv_device_info.h"
#include "compiler/glsl_types.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct nak_compiler* s_nak;
static volatile uint32_t s_flags;
static unsigned s_unroll_limit;

void uam_set_flags(uint32_t flags)
{
	s_flags = flags;
}

static nir_def* fast_div(nir_builder* b, nir_def* num, nir_def* den, bool is_signed)
{
	nir_def* fnum = is_signed ? nir_i2f32(b, num) : nir_u2f32(b, num);
	nir_def* fden = is_signed ? nir_i2f32(b, den) : nir_u2f32(b, den);
	nir_def* q = nir_fmul(b, fnum, nir_frcp(b, fden));
	return is_signed ? nir_f2i32(b, q) : nir_f2u32(b, q);
}

static bool lower_fast_idiv(nir_builder* b, nir_alu_instr* alu, void* data)
{
	bool is_signed;
	switch (alu->op)
	{
		case nir_op_udiv: case nir_op_umod: is_signed = false; break;
		case nir_op_idiv: case nir_op_imod: case nir_op_irem: is_signed = true; break;
		default: return false;
	}
	if (alu->def.bit_size != 32 || nir_src_is_const(alu->src[1].src))
		return false;

	b->cursor = nir_before_instr(&alu->instr);
	nir_def* num = nir_ssa_for_alu_src(b, alu, 0);
	nir_def* den = nir_ssa_for_alu_src(b, alu, 1);
	nir_def* q = fast_div(b, num, den, is_signed);

	nir_def* res = q;
	if (alu->op == nir_op_umod || alu->op == nir_op_imod || alu->op == nir_op_irem)
	{
		res = nir_isub(b, num, nir_imul(b, q, den));
		if (alu->op == nir_op_imod)
		{
			nir_def* fix = nir_iand(b, nir_ine_imm(b, res, 0), nir_ilt_imm(b, nir_ixor(b, res, den), 0));
			res = nir_bcsel(b, fix, nir_iadd(b, res, den), res);
		}
	}
	nir_def_replace(&alu->def, res);
	return true;
}

void uam_init(void)
{
	glsl_type_singleton_init_or_ref();
	s_nak = nak_compiler_create(&uam_gm20b_device);
	s_unroll_limit = nak_nir_options(s_nak)->max_unroll_iterations;
}

void uam_exit(void)
{
	nak_compiler_destroy(s_nak);
	s_nak = NULL;
	glsl_type_singleton_decref();
}

static mesa_shader_stage to_mesa_stage(enum uam_stage stage)
{
	switch (stage)
	{
		default:
		case UamStage_Vertex:   return MESA_SHADER_VERTEX;
		case UamStage_TessCtrl: return MESA_SHADER_TESS_CTRL;
		case UamStage_TessEval: return MESA_SHADER_TESS_EVAL;
		case UamStage_Geometry: return MESA_SHADER_GEOMETRY;
		case UamStage_Fragment: return MESA_SHADER_FRAGMENT;
		case UamStage_Compute:  return MESA_SHADER_COMPUTE;
	}
}

static void shared_var_info(const struct glsl_type* type, unsigned* size, unsigned* align)
{
	uint32_t comp_size = glsl_type_is_boolean(type) ? 4 : glsl_get_bit_size(type) / 8;
	*size = comp_size * glsl_get_vector_elements(type);
	*align = comp_size;
}

static void add_attr_mask(uint32_t mask[8], const nir_variable* var, mesa_shader_stage stage)
{
	const struct glsl_type* type = var->type;
	if (nir_is_arrayed_io(var, stage))
		type = glsl_get_array_element(type);

	unsigned slots = 1, comps = 1;
	if (var->data.compact)
		comps = glsl_get_length(type);
	else
	{
		slots = glsl_count_attribute_slots(type, false);
		const struct glsl_type* elem = glsl_without_array_or_matrix(type);
		comps = glsl_type_is_vector_or_scalar(elem) ? glsl_get_components(elem) * (glsl_get_bit_size(elem) == 64 ? 2 : 1) : 4;
	}

	unsigned first = nak_varying_attr_addr(s_nak, var->data.location) / 4 + var->data.location_frac;
	for (unsigned i = 0; i < slots; i ++)
		for (unsigned j = 0; j < comps; j ++)
		{
			unsigned attr = first + 4*i + j;
			if (attr < 8*32)
				mask[attr / 32] |= 1u << (attr % 32);
		}
}

static void gather_passthrough(nir_shader* nir, struct uam_program* out)
{
	nir_foreach_variable_with_modes(var, nir, nir_var_shader_in | nir_var_shader_out)
	{
		if (var->data.mode == nir_var_shader_out)
			add_attr_mask(out->gs.written, var, nir->info.stage);
		else if (var->data.passthrough)
		{
			out->gs.passthrough = true;
			add_attr_mask(out->gs.passed, var, nir->info.stage);
		}
	}
}

static uint16_t interlock_mode(const nir_shader* nir)
{
	bool sample = nir->info.fs.uses_sample_shading;
	if (nir->info.fs.sample_interlock_ordered)
		return 1;
	if (nir->info.fs.sample_interlock_unordered)
		return 9;
	if (nir->info.fs.pixel_interlock_unordered)
		return sample ? 9 : 10;
	return sample ? 1 : 2;
}

static bool uses_interlock(nir_shader* nir)
{
	nir_foreach_function_impl(impl, nir)
		nir_foreach_block(block, impl)
			nir_foreach_instr(instr, block)
				if (instr->type == nir_instr_type_intrinsic &&
					nir_instr_as_intrinsic(instr)->intrinsic == nir_intrinsic_begin_invocation_interlock)
					return true;
	return false;
}

static bool keep_variable(nir_variable* var, void* data)
{
	(void)data;
	return !var->data.passthrough && !var->data.explicit_xfb_buffer;
}

static bool is_passthrough(nir_shader* nir)
{
	if (nir->info.stage != MESA_SHADER_GEOMETRY)
		return false;
	nir_foreach_shader_in_variable(var, nir)
		if (var->data.passthrough)
			return true;
	return false;
}

// This stands in until stores exist and is then immediately removed by the ABI lowering.
static void add_placeholder_emit(nir_shader* nir)
{
	nir_function_impl* impl = nir_shader_get_entrypoint(nir);
	nir_builder b = nir_builder_at(nir_after_impl(impl));
	nir_emit_vertex(&b, 0);
	nir_progress(true, impl, nir_metadata_control_flow);
}

static bool compile_nir(nir_shader* nir, enum uam_stage stage, bool dump_asm, struct uam_program* out,
	struct uam_log* log)
{
	if (is_passthrough(nir))
		add_placeholder_emit(nir);

	if (s_flags & UAM_FLAG_FAST_IDIV)
		NIR_PASS(_, nir, nir_shader_alu_pass, lower_fast_idiv, nir_metadata_control_flow, NULL);

	nak_preprocess_nir(nir, s_nak);

	const nir_lower_compute_system_values_options csv_opts =
	{
		.lower_local_invocation_index = true,
	};
	NIR_PASS(_, nir, nir_lower_compute_system_values, &csv_opts);

	NIR_PASS(_, nir, nir_opt_large_constants, NULL, 32);
	NIR_PASS(_, nir, nir_lower_load_const_to_scalar);

	uam_lower_descriptors(nir);
	NIR_PASS(_, nir, nir_lower_ssbo, NULL);
	NIR_PASS(_, nir, nir_lower_explicit_io, nir_var_mem_global, nir_address_format_64bit_global);

	if (!uam_lower_abi(nir, log))
	{
		ralloc_free(nir);
		return false;
	}

	if (mesa_shader_stage_uses_workgroup(nir->info.stage))
	{
		NIR_PASS(_, nir, nir_lower_vars_to_explicit_types, nir_var_mem_shared, shared_var_info);
		NIR_PASS(_, nir, nir_lower_explicit_io, nir_var_mem_shared, nir_address_format_32bit_offset);
	}

	nak_lower_nir_before_linking(nir, s_nak);
	nir->info.io_lowered = true;

	uint16_t param_489 = 0;
	if (stage == UamStage_Fragment && uses_interlock(nir))
		param_489 = interlock_mode(nir);
	if (stage == UamStage_Geometry)
	{
		gather_passthrough(nir, out);
		out->gs.viewport_relative = nir->info.layer_viewport_relative;
	}
	else if (nir->info.layer_viewport_relative)
	{
		uam_logf(log, "error: viewport_relative layer is only supported in geometry shaders\n");
		ralloc_free(nir);
		return false;
	}

	if (nir->constant_data_size)
	{
		out->data = malloc(nir->constant_data_size);
		memcpy(out->data, nir->constant_data, nir->constant_data_size);
		out->data_size = nir->constant_data_size;
	}

	struct nak_shader_bin* bin = nak_compile_shader(nir, dump_asm, s_nak, 0, NULL, false);
	if (bin && (stage == UamStage_Vertex || stage == UamStage_TessEval || stage == UamStage_Geometry))
	{
		const struct nak_xfb_info* xfb = &bin->info.vtg.xfb;
		for (unsigned i = 0; i < 4; i ++)
		{
			out->xfb.present |= xfb->attr_count[i] != 0;
			out->xfb.stream[i] = xfb->stream[i];
			out->xfb.count[i] = xfb->attr_count[i];
			out->xfb.stride[i] = xfb->stride[i];
		}
		memcpy(out->xfb.varyings, xfb->attr_index, sizeof(out->xfb.varyings));
	}
	ralloc_free(nir);
	if (!bin)
	{
		uam_logf(log, "error: NAK compilation failed\n");
		uam_program_free(out);
		return false;
	}

	out->stage = stage;
	out->code = malloc(bin->code_size);
	memcpy(out->code, bin->code, bin->code_size);
	out->code_size = bin->code_size;
	out->num_gprs = bin->info.num_gprs;
	out->num_instrs = bin->info.num_instrs;
	out->slm_size = bin->info.slm_size;
	out->crs_size = bin->info.crs_size;
	out->num_barriers = bin->info.num_control_barriers;
	if (stage == UamStage_Compute)
	{
		for (unsigned i = 0; i < 3; i ++)
			out->block_dims[i] = bin->info.cs.local_size[i];
		out->shared_mem_size = bin->info.cs.smem_size;
	}
	else if (stage == UamStage_TessCtrl || stage == UamStage_TessEval)
	{
		out->ts.domain = bin->info.ts.domain;
		out->ts.spacing = bin->info.ts.spacing;
		out->ts.ccw = bin->info.ts.ccw;
		out->ts.point_mode = bin->info.ts.point_mode;
	}
	else if (stage == UamStage_Fragment)
	{
		out->fs.interlock_mode = param_489;
		out->fs.writes_depth = bin->info.fs.writes_depth;
		out->fs.early_fragment_tests = bin->info.fs.early_fragment_tests;
		out->fs.post_depth_coverage = bin->info.fs.post_depth_coverage;
		out->fs.uses_sample_shading = bin->info.fs.uses_sample_shading;
	}
	memcpy(out->hdr, bin->info.hdr, sizeof(out->hdr));
	if (bin->asm_str)
		out->asm_str = strdup(bin->asm_str);

	nak_shader_bin_destroy(bin);
	if (out->fs.interlock_mode && !uam_link_interlock(out))
	{
		uam_logf(log, "error: out of memory\n");
		uam_program_free(out);
		return false;
	}
	return true;
}

static void spirv_log(void* data, enum nir_spirv_debug_level level, size_t spirv_offset, const char* message)
{
	(void)spirv_offset;
	if (level >= NIR_SPIRV_DEBUG_LEVEL_WARNING)
		uam_logf((struct uam_log*)data, "%s\n", message);
}

bool uam_compile_spirv(const uint32_t* words, size_t num_words, enum uam_stage stage,
	const char* entrypoint, const struct uam_spec_const* spec, unsigned num_spec, bool dump_asm,
	struct uam_program* out, struct uam_log* log)
{
	memset(out, 0, sizeof(*out));

	struct nir_spirv_specialization* spec_info = NULL;
	if (num_spec)
	{
		spec_info = vtn_alloc_specialization(num_spec);
		if (!spec_info)
			return false;
		for (unsigned i = 0; i < num_spec; i ++)
			if (!vtn_add_specialization_entry(spec_info, i, spec[i].id, sizeof(spec[i].value), &spec[i].value, false))
			{
				vtn_free_specialization(spec_info);
				return false;
			}
	}

	((struct nir_shader_compiler_options*)nak_nir_options(s_nak))->max_unroll_iterations =
		(s_flags & UAM_FLAG_FAST_COMPILE) ? 16 : s_unroll_limit;

	const struct spirv_to_nir_options spirv_opts =
	{
		.ssbo_addr_format = nir_address_format_32bit_index_offset,
		.phys_ssbo_addr_format = nir_address_format_64bit_global,
		.ubo_addr_format = nir_address_format_32bit_index_offset,
		.shared_addr_format = nir_address_format_32bit_offset,
		.min_ubo_alignment = DK_UNIFORM_BUF_ALIGNMENT,
		.min_ssbo_alignment = UAM_STORAGE_BUF_ALIGNMENT,
		.skip_os_break_in_debug_build = true,
		.debug = { .func = spirv_log, .private_data = log },
	};

	nir_shader* nir = spirv_to_nir(words, num_words, spec_info, to_mesa_stage(stage), entrypoint,
		&spirv_opts, nak_nir_options(s_nak));
	vtn_free_specialization(spec_info);
	if (!nir)
	{
		uam_logf(log, "error: SPIR-V to NIR translation failed\n");
		return false;
	}

	NIR_PASS(_, nir, nir_lower_variable_initializers, nir_var_function_temp);
	NIR_PASS(_, nir, nir_lower_returns);
	NIR_PASS(_, nir, nir_inline_functions);
	NIR_PASS(_, nir, nir_opt_copy_prop);
	NIR_PASS(_, nir, nir_opt_deref);
	nir_remove_non_entrypoints(nir);

	// Borrowed from Mesa's vk_spirv_to_nir
	NIR_PASS(_, nir, nir_lower_variable_initializers, ~0);
	NIR_PASS(_, nir, nir_split_var_copies);
	NIR_PASS(_, nir, nir_split_per_member_structs);
	const nir_remove_dead_variables_options dead_vars_opts = { .can_remove_var = keep_variable };
	NIR_PASS(_, nir, nir_remove_dead_variables,
		nir_var_shader_in | nir_var_shader_out | nir_var_system_value, &dead_vars_opts);
	nir_gather_clip_cull_distance_sizes_from_vars(nir);
	NIR_PASS(_, nir, nir_merge_clip_cull_distance_vars);
	if (stage == UamStage_Vertex || stage == UamStage_TessEval || stage == UamStage_Geometry)
		nir_shader_gather_xfb_info(nir);

	const nir_opt_access_options access_opts = { .is_vulkan = true };
	NIR_PASS(_, nir, nir_opt_access, &access_opts);

	if (!uam_check_abi(nir, log))
	{
		ralloc_free(nir);
		return false;
	}

	return compile_nir(nir, stage, dump_asm, out, log);
}

void uam_program_free(struct uam_program* prog)
{
	free(prog->code);
	free(prog->data);
	free(prog->asm_str);
	memset(prog, 0, sizeof(*prog));
}
