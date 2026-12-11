#include "uam.h"
#include "nv_device_info.h"
#include "nak.h"

const struct nv_device_info uam_gm20b_device =
{
	.type = NV_DEVICE_TYPE_SOC,
	.device_name = "Tegra X1",
	.chipset_name = "GM20B",
	.sm = 53,
	.gpc_count = 1,
	.tpc_count = 2,
	.mp_per_tpc = 1,
	.max_warps_per_mp = 64,
	.cls_copy = 0xB0B5,
	.cls_eng2d = 0x902D,
	.cls_eng3d = 0xB197,
	.cls_m2mf = 0xA140,
	.cls_compute = 0xB1C0,
	.cls_gpfifo = 0xB06F,
};

const struct nak_constant_offset_info nak_const_offsets_base = { 0 };
const struct nak_constant_offset_info nak_const_offsets_turing_graphics = { 0 };
