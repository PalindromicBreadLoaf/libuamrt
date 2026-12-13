uam_sources = files(
	'compile.c',
	'dksh_writer.cpp',
	'gm20b.c',
	'interlock.c',
	'log.c',
	'lower_abi.c',
)

if runtime
	uamrt_api = ['uamrt_init', 'uamrt_exit', 'uamrt_compile_spirv']

	uamrt_link_args = ['-nostdlib', '-r', '-Wl,--force-group-allocation', '-Wl,--gc-sections']
	foreach sym : uamrt_api
		uamrt_link_args += '-Wl,--undefined=' + sym
	endforeach

	uamrt_obj = executable('uamrt.o',
		uam_sources + files('horizon.c', 'runtime.c'),
		c_args: mesa_args + '-DUAM_RUNTIME',
		cpp_args: mesa_args + '-DUAM_RUNTIME',
		include_directories: include_directories('../include'),
		dependencies: mesa_deps,
		link_args: uamrt_link_args,
	)

	objcopy = find_program('objcopy')
	ar = find_program('ar')
	keep_args = ['--strip-debug']
	foreach sym : uamrt_api
		keep_args += '--keep-global-symbol=' + sym
	endforeach

	uamrt = custom_target('libuamrt.a',
		input: uamrt_obj,
		output: 'libuamrt.a',
		command: [find_program('package_runtime.sh'), objcopy, ar, '@INPUT@', '@OUTPUT@', keep_args],
		install: true,
		install_dir: get_option('libdir'),
	)
	install_headers('../include/uamrt.h')

	configure_file(
		input: 'uamrt.pc.in',
		output: 'uamrt.pc',
		configuration: { 'VERSION': meson.project_version() },
		install_dir: get_option('libdir') / 'pkgconfig',
	)
else
	uamrt = executable('uamrt',
		uam_sources + files('main.cpp'),
		c_args: mesa_args,
		cpp_args: mesa_args,
		dependencies: mesa_deps,
		install: true,
	)
endif
