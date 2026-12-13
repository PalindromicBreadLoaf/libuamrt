#include "uam.h"
#include "dksh.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

namespace
{
	constexpr uint32_t Align256(uint32_t x)
	{
		return (x + 0xFF) &~ 0xFF;
	}

	void Append(std::vector<uint8_t>& buf, const void* data, size_t size)
	{
		const uint8_t* p = (const uint8_t*)data;
		buf.insert(buf.end(), p, p + size);
	}

	void Pad256(std::vector<uint8_t>& buf)
	{
		buf.resize(Align256(buf.size()), 0);
	}

	constexpr uint32_t SphSize = 0x50;
	constexpr uint32_t ShaderCodeOffset = 0x80;

	// Ends the program with BRA $ and pads it to a multiple of 8 instructions
	std::vector<uint64_t> PadCode(const uam_program* prog)
	{
		uint32_t numInsns = prog->code_size / 8;
		uint32_t totalNumInsns = (numInsns + 8) &~ 7;
		std::vector<uint64_t> insns(totalNumInsns);
		memcpy(insns.data(), prog->code, prog->code_size);

		bool emittedBRA = false;
		for (uint32_t i = numInsns; i < totalNumInsns; i ++)
		{
			uint64_t& schedInsn = insns[i &~ 3];
			uint32_t ipos = i & 3;
			if (ipos == 0)
			{
				schedInsn = 0;
				continue;
			}
			uint64_t insn = UINT64_C(0x50b0000000070f00); // NOP
			uint32_t sched = 0x7e0;
			if (!emittedBRA)
			{
				emittedBRA = true;
				insn = ipos==1 ? UINT64_C(0xe2400fffff07000f) : UINT64_C(0xe2400fffff87000f); // BRA $
				sched = 0x7ff;
			}

			insns[i] = insn;
			schedInsn &= ~(((UINT64_C(1)<<21)-1) << (21*(ipos-1)));
			schedInsn |= uint64_t(sched) << (21*(ipos-1));
		}

		return insns;
	}

	constexpr uint32_t SphGsPassthroughBit = 1u << 24;
	constexpr uint32_t SphStreamOutMask = 0xFu << 28;
	constexpr unsigned SphThreadsWord = 2;
	constexpr unsigned SphTopologyWord = 3;
	constexpr unsigned SphMaxVerticesWord = 4;
	constexpr uint32_t SphPointList = 1;
	constexpr unsigned SphImapFirstBit = 5*32;
	constexpr unsigned SphOmapInterlockWord = 19;
	constexpr uint32_t SphOmapInterlockBit = 1u << 2;
	constexpr uint32_t SphDoesLoadOrStoreBit = 1u << 26;
	constexpr uint32_t SphDoesGlobalStoreBit = 1u << 16;

	constexpr unsigned SphImapPositionWWord = 5;
	constexpr uint32_t SphImapPositionWBit = 1u << 31;
	constexpr unsigned SphOmapTargetsWord = 18;

	unsigned NumColorTargets(const uint32_t* sph)
	{
		unsigned count = 0;
		for (unsigned i = 0; i < 8; i ++)
			if ((sph[SphOmapTargetsWord] >> (4*i)) & 0xF)
				count ++;
		return count;
	}

	enum
	{
		TessDomain_Isoline = 0,
		TessPrims_Points   = 0,
		TessPrims_Lines    = 1,
		TessPrims_TriCw    = 2,
		TessPrims_TriCcw   = 3,
	};

	// The clockwise output mode yields counterclockwise triangles under deko3d's origin
	uint32_t TessParams(const uam_program* prog)
	{
		uint32_t prims;
		if (prog->ts.point_mode)
			prims = TessPrims_Points;
		else if (prog->ts.domain == TessDomain_Isoline)
			prims = TessPrims_Lines;
		else
			prims = prog->ts.ccw ? TessPrims_TriCw : TessPrims_TriCcw;
		return prog->ts.domain | (prog->ts.spacing << 4) | (prims << 8);
	}

	uint32_t ProgramType(uam_stage stage)
	{
		switch (stage)
		{
			default:
			case UamStage_Vertex:   return DkshProgramType_Vertex;
			case UamStage_TessCtrl: return DkshProgramType_TessCtrl;
			case UamStage_TessEval: return DkshProgramType_TessEval;
			case UamStage_Geometry: return DkshProgramType_Geometry;
			case UamStage_Fragment: return DkshProgramType_Fragment;
			case UamStage_Compute:  return DkshProgramType_Compute;
		}
	}
}

void* uam_build_dksh(const uam_program* prog, size_t* out_size)
{
	bool isCompute = prog->stage == UamStage_Compute;
	uint32_t codeOffset = isCompute ? 0 : ShaderCodeOffset;
	uint32_t localPosSize = (prog->slm_size + 0xF) &~ 0xF;
	std::vector<uint64_t> insns = PadCode(prog);
	uint32_t codeSize = insns.size() * sizeof(uint64_t);

	DkshProgramHeader dkph = {};
	dkph.type = ProgramType(prog->stage);
	dkph.entrypoint = isCompute ? 0 : ShaderCodeOffset - SphSize;
	dkph.num_gprs = prog->num_gprs;
	if (prog->data_size)
	{
		dkph.constbuf1_off = Align256(codeOffset + codeSize);
		dkph.constbuf1_sz = prog->data_size;
	}
	dkph.per_warp_scratch_sz = localPosSize * 32 + prog->crs_size;

	if (isCompute)
	{
		for (unsigned i = 0; i < 3; i ++)
			dkph.comp.block_dims[i] = prog->block_dims[i];
		dkph.comp.shared_mem_sz = Align256(prog->shared_mem_size);
		dkph.comp.local_pos_mem_sz = localPosSize;
		dkph.comp.local_neg_mem_sz = 0;
		dkph.comp.crs_sz = prog->crs_size;
		dkph.comp.num_barriers = prog->num_barriers;
	}

	if (prog->stage == UamStage_TessEval)
		dkph.tess_eval.param_c8 = TessParams(prog);

	uint32_t sph[SphSize / 4];
	memcpy(sph, prog->hdr, sizeof(sph));

	if (prog->stage == UamStage_Fragment)
	{
		sph[SphImapPositionWWord] |= SphImapPositionWBit;
		if (!NumColorTargets(sph) && !prog->fs.writes_depth)
			sph[SphOmapTargetsWord] |= 0xF;

		dkph.frag.early_fragment_tests  = prog->fs.early_fragment_tests;
		dkph.frag.post_depth_coverage   = prog->fs.post_depth_coverage;
		dkph.frag.persample_invocation = prog->fs.uses_sample_shading;
		dkph.frag.param_65b             = prog->fs.writes_depth ? 0x11 : 0x00;
		dkph.frag.param_489             = prog->fs.interlock_mode;
		dkph.frag.param_d8              = !prog->fs.writes_depth && NumColorTargets(sph) >= 3 ? 0x20806080 : 0x087F6080;

		if (prog->fs.interlock_mode)
		{
			sph[0] |= SphDoesLoadOrStoreBit | SphDoesGlobalStoreBit;
			sph[SphOmapInterlockWord] |= SphOmapInterlockBit;
		}
	}

	if (prog->gs.viewport_relative)
		dkph.geom.flag_47c = true;

	if (prog->gs.passthrough)
	{
		sph[0] = (sph[0] | SphGsPassthroughBit) &~ SphStreamOutMask;
		sph[SphThreadsWord] = (sph[SphThreadsWord] & 0x00FFFFFF) | (1u << 24);
		sph[SphTopologyWord] = (sph[SphTopologyWord] & 0x00FFFFFF) | (SphPointList << 24);
		sph[SphMaxVerticesWord] = (sph[SphMaxVerticesWord] &~ 0xFFFu) | 1;

		dkph.geom.has_table_490 = true;
		for (unsigned i = 0; i < 8; i ++)
			dkph.geom.table_490[i] = ~prog->gs.passed[i] &~ prog->gs.written[i];

		for (unsigned i = 0; i < 8*32; i ++)
			if (prog->gs.passed[i/32] & (1u << (i%32)))
				sph[(SphImapFirstBit + i)/32] |= 1u << ((SphImapFirstBit + i)%32);
	}

	std::vector<uint8_t> code;
	if (!isCompute)
	{
		code.resize(ShaderCodeOffset - SphSize, 0);
		Append(code, sph, SphSize);
	}
	Append(code, insns.data(), codeSize);
	Pad256(code);
	if (prog->data_size)
	{
		Append(code, prog->data, prog->data_size);
		Pad256(code);
	}

	if (prog->xfb.present)
	{
		DkshXfbInfo xfb;
		memcpy(xfb.stream, prog->xfb.stream, sizeof(xfb.stream));
		memcpy(xfb.count, prog->xfb.count, sizeof(xfb.count));
		memcpy(xfb.stride, prog->xfb.stride, sizeof(xfb.stride));
		memcpy(xfb.varyings, prog->xfb.varyings, sizeof(xfb.varyings));
		dkph.xfb_off = code.size();
		Append(code, &xfb, sizeof(xfb));
		Pad256(code);
	}

	DkshHeader hdr = {};
	hdr.magic        = DKSH_MAGIC;
	hdr.header_sz    = sizeof(DkshHeader);
	hdr.control_sz   = Align256(sizeof(DkshHeader) + sizeof(DkshProgramHeader));
	hdr.code_sz      = code.size();
	hdr.programs_off = sizeof(DkshHeader);
	hdr.num_programs = 1;

	std::vector<uint8_t> file;
	Append(file, &hdr, sizeof(hdr));
	Append(file, &dkph, sizeof(dkph));
	Pad256(file);
	file.insert(file.end(), code.begin(), code.end());

	void* out = malloc(file.size());
	if (!out)
		return nullptr;
	memcpy(out, file.data(), file.size());
	*out_size = file.size();
	return out;
}

bool uam_write_dksh(const char* path, const uam_program* prog)
{
	size_t size;
	void* data = uam_build_dksh(prog, &size);
	if (!data)
	{
		fprintf(stderr, "Out of memory\n");
		return false;
	}

	FILE* f = fopen(path, "wb");
	if (!f)
	{
		fprintf(stderr, "Could not open output file: %s\n", path);
		free(data);
		return false;
	}

	bool ok = fwrite(data, 1, size, f) == size;
	fclose(f);
	free(data);
	if (!ok)
		fprintf(stderr, "Could not write output file: %s\n", path);
	return ok;
}
