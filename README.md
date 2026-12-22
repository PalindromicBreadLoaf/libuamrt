# libuamrt

libuamrt is a runtime SPIR-V to DKSH compiler for [deko3d-ex](https://github.com/PalindromicBreadLoaf/deko3d-ex) (see [libuamrt2](https://github.com/ouncebrew/uam2) for the general idea). It compiles with Mesa's NAK backend and emits the same shader ABI as devkitPro's [uam](https://github.com/PalindromicBreadLoaf/uam-ex).

If you wish to use libuamrt on regular deko3d, please use commit 4f9e0e80c4352a2e09a0998245ccf13c9f27069e.

libuamrt only accepts SPIR-V, so GLSL must be converted before being sent to libuamrt.

The library exports four functions: `uamrt_init`, `uamrt_exit`, `uamrt_compile_spirv`, and `uamrt_set_flags`.

## Usage

```c
#include <uamrt.h>

uamrt_init();

size_t size;
char* log;
void* dksh = uamrt_compile_spirv(words, num_words, UamrtStage_Fragment,
	"main", NULL, 0, &size, &log);
if (log) { if (log[0]) puts(log); free(log); }
if (!dksh) { /* see log for why compilation failed */ }

DkshHeader* hdr = dksh;
code = pool.allocate(hdr->code_sz, DK_SHADER_CODE_ALIGNMENT);
memcpy(code.getCpuAddr(), (char*)dksh + hdr->control_sz, hdr->code_sz);
dk::ShaderMaker{code.getMemBlock(), code.getOffset()}.setControl(dksh).setProgramId(0).initialize(shader);
free(dksh);

uamrt_exit();
```

`uamrt_set_flags` allows for you to change how compilation works (usually to trade accuracy/performance/storage in some way).The available options currently are:
- `UamrtFlag_FastIntDiv`: lowers non-constant 32-bit integer division and modulo to float math. This is about 3.8x faster than not, and produces significantly smaller output, but results can be slightly off. UAM (and NIR in general) does this, so if you didn't notice issue there then this is fine to enable. uamrt takes `-d`/`--fast-idiv` to do the same thing. 
- `UamrtFlag_FastCompile`: unrolls fewer loops, which cuts compile time by up to 10x (50-100 ms down to 7-25 ms) but makes output code take up to 25% slower. uamrt does the same with `-f`/`--fast-compile` (would not recommend for uamrt).

Link with `-luamrt -lstdc++` before `-ldeko3d -lnx`.

## Dynamic linking

libuamrt can (and should!) be loaded at runtime with [libnx-dlink](https://github.com/PalindromicBreadLoaf/libnx-dlink). The standard location for dnro's is `sdmc:/lib/`, so it is recommended to keep that as the place your app looks for `uamrt.dnro`. Instead of linking as `-luamrt`, compile the three source files that `meson install` puts in $DEVKITPRO/portlibs/switch/lib/dnro-host/ into your app and link `-ldlink -lstdc++` before `-lnx`. The first one loads the module (or call `uamrt_dnro_load(dir)` yourself to load it in) (see `uamrt_dnro.h` for more information). Usage besides that is the same as statically linking said module.

## Building

Needs devkitPro with devkitA64, libnx, `meson`, a Rust toolchain with `rust-src`, `bindgen`, and network access (Mesa is fetched on first go).

A uamrt binary can be output to run on your computer that can be used like uam. It sometimes produces faster shaders than uam does, so it may be worth trying even if you aren't using the runtime capabilities of libuamrt. 

To build uamrt:

```
meson setup build
ninja -C build
build/source/uamrt -s frag -o out.dksh [-r raw.bin] [-a out.asm] shader.spv
```

Stages are `vert`, `tess_ctrl`, `tess_eval`, `geom`, `frag`, `comp`.

To build libuamrt:

```
cross/rust/build-std-sysroot.sh
meson setup build-switch --cross-file cross/switch.cross -Druntime=true
ninja -C build-switch
meson install -C build-switch
```

To build the module (`dlink_dir` is a libnx-dlink checkout):

```
cross/rust/build-std-sysroot.sh
meson setup build-dnro --cross-file cross/switch-dnro.cross -Druntime=true -Ddnro=true -Ddlink_dir=/path/to/libnx-dlink
ninja -C build-dnro
meson install -C build-dnro
```
