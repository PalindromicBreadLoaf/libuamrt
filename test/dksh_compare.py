#!/usr/bin/env python3
import argparse, os, struct, subprocess, sys, tempfile

STAGES = { '.vert': 'vert', '.tesc': 'tess_ctrl', '.tese': 'tess_eval', '.geom': 'geom', '.frag': 'frag', '.comp': 'comp' }
GLSLANG_STAGES = { 'vert': 'vert', 'tess_ctrl': 'tesc', 'tess_eval': 'tese', 'geom': 'geom', 'frag': 'frag', 'comp': 'comp' }
COMMON = ['type', 'entrypoint', 'num_gprs', 'constbuf1_off', 'constbuf1_sz', 'per_warp_scratch_sz']

def stage_of(path):
	name = os.path.basename(path)
	for ext, stage in STAGES.items():
		if name.endswith(ext) or name.endswith(ext[1:] + '.glsl') or ('_' + ext[1:] + '.') in name or name.endswith('_' + ext[1:] + '.glsl'):
			return stage
	for key, stage in (('vsh', 'vert'), ('fsh', 'frag'), ('gsh', 'geom'), ('tcsh', 'tess_ctrl'), ('tesh', 'tess_eval'), ('csh', 'comp')):
		if '_' + key in name:
			return stage
	if 'local_size' in open(path).read():
		return 'comp'
	return None

def parse(path):
	data = open(path, 'rb').read()
	magic, header_sz, control_sz, code_sz, programs_off, num_programs = struct.unpack_from('<6I', data, 0)
	assert magic == 0x48534B44 and num_programs == 1
	ph = data[programs_off:programs_off + 64]
	common = dict(zip(COMMON, struct.unpack_from('<6I', ph, 0)))
	stage_words = struct.unpack_from('<10I', ph, 24)
	code = data[control_sz:control_sz + code_sz]
	sph = struct.unpack_from('<20I', code, common['entrypoint']) if common['type'] != 5 else None
	return common, stage_words, sph, code, data

def stage_fields(stage, w):
	if stage == 'frag':
		b = struct.pack('<10I', *w)
		return { 'has_table_3d1': b[0], 'early_fragment_tests': b[1], 'post_depth_coverage': b[2],
			'persample_invocation': b[3], 'param_d8': hex(w[5]), 'param_65b': hex(w[6] & 0xFFFF), 'param_489': hex(w[6] >> 16) }
	if stage == 'geom':
		return { 'flag_47c': w[0] & 0xFF, 'has_table_490': (w[0] >> 8) & 0xFF }
	if stage == 'tess_eval':
		return { 'param_c8': hex(w[0]) }
	if stage == 'comp':
		return dict(zip(['block_x', 'block_y', 'block_z', 'shared_mem_sz', 'local_pos_mem_sz', 'local_neg_mem_sz', 'crs_sz', 'num_barriers'], w[:8]))
	return {}

def run(cmd):
	r = subprocess.run(cmd, capture_output=True, text=True)
	return r.returncode == 0, (r.stdout + r.stderr).strip()

def main():
	ap = argparse.ArgumentParser()
	ap.add_argument('shaders', nargs='+')
	ap.add_argument('--uam', default='uam')
	ap.add_argument('--uamrt', default=os.path.join(os.path.dirname(__file__), '../build/source/uamrt'))
	ap.add_argument('--keep', help='directory to keep the outputs in')
	args = ap.parse_args()

	out = args.keep or tempfile.mkdtemp(prefix='dksh-compare-')
	os.makedirs(out, exist_ok=True)
	fails = 0
	for src in args.shaders:
		stage = stage_of(src)
		base = os.path.join(out, os.path.basename(src))
		print(f'== {src} ({stage})')
		if not stage:
			print('   unknown stage'); fails += 1; continue
		ok, msg = run([args.uam, '-s', stage, '-o', base + '.uam.dksh', src])
		if not ok:
			print('   uam failed: ' + msg); fails += 1; continue
		vk_src = base + '.vk.glsl'
		open(vk_src, 'w').write(open(src).read().replace('gl_VertexID', 'gl_VertexIndex').replace('gl_InstanceID', 'gl_InstanceIndex'))
		ok, msg = run(['glslangValidator', '-V', '--target-env', 'vulkan1.1', '-S', GLSLANG_STAGES[stage], '-DDEKO3D=100', '-o', base + '.spv', vk_src])
		if not ok:
			print('   glslang failed: ' + msg); fails += 1; continue
		ok, msg = run([args.uamrt, '-s', stage, '-o', base + '.uamrt.dksh', '-a', base + '.uamrt.asm', base + '.spv'])
		if msg:
			print('   ' + msg.replace('\n', '\n   '))
		if not ok:
			print('   uamrt failed'); fails += 1; continue

		a = parse(base + '.uam.dksh')
		b = parse(base + '.uamrt.dksh')
		for k in COMMON:
			mark = '' if a[0][k] == b[0][k] else '  *'
			print(f'   {k:22} uam {a[0][k]:#8x}  uamrt {b[0][k]:#8x}{mark}')
		fa, fb = stage_fields(stage, a[1]), stage_fields(stage, b[1])
		for k in fa:
			mark = '' if fa[k] == fb[k] else '  *'
			print(f'   {k:22} uam {str(fa[k]):>8}  uamrt {str(fb[k]):>8}{mark}')
		if a[2]:
			for i, (x, y) in enumerate(zip(a[2], b[2])):
				if x != y:
					print(f'   sph[{i:2}]                uam {x:#010x}  uamrt {y:#010x}  *')
		for tag, p in (('uam', a), ('uamrt', b)):
			entry = p[0]['entrypoint']
			end = p[0]['constbuf1_off'] or len(p[3])
			open(f'{base}.{tag}.bin', 'wb').write(p[3][entry:end])
	print(f'outputs in {out}; {fails} failed')
	return 1 if fails else 0

sys.exit(main())
