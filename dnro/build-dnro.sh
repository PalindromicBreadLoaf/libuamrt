#!/usr/bin/env bash
# Links libuamrt into a dlink module.
#
#   build-dnro.sh <uamrt.o> <out dir> <libnx-dlink dir>
#
# Produces <out dir>/uamrt.dnro and <out dir>/uamrt_dnro_imports.c.
set -euo pipefail

obj="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
out="$(mkdir -p "$2" && cd "$2" && pwd)"
dlink="$(cd "$3" && pwd)"
here="$(cd "$(dirname "$0")" && pwd)"

dkp="${DEVKITPRO:-/opt/devkitpro}"
bin="$dkp/devkitA64/bin/aarch64-none-elf-"
arch="-march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIC"

[ -f "$obj" ] || { echo "error: $obj not found" >&2; exit 1; }
[ -f "$dlink/tools/module.specs" ] || { echo "error: $dlink is not a libnx-dlink checkout" >&2; exit 1; }

mkdir -p "$out/obj"
${bin}gcc -c "$here/crt0.s" -o "$out/obj/crt0.o" $arch
${bin}gcc -c "$here/stub.c" -o "$out/obj/stub.o" $arch -O2

${bin}g++ -specs="$dlink/tools/module.specs" $arch -shared -nodefaultlibs \
	-L"$dkp/portlibs/switch/lib" -L"$dkp/libnx/lib" \
	-o "$out/uamrt.elf" \
	-Wl,-Bsymbolic -Wl,--hash-style=sysv \
	-Wl,--spare-dynamic-tags=2 \
	-Wl,--version-script="$here/exports.map" \
	-Wl,-Map,"$out/uamrt.map" \
	"$out/obj/crt0.o" "$out/obj/stub.o" "$obj" \
	-lgcc

if ! ${bin}readelf -dW "$out/uamrt.elf" | grep -q '(NULL)'; then
	echo "error: uamrt.elf .dynamic has no DT_NULL terminator" >&2
	exit 1
fi
if ${bin}readelf -rW "$out/uamrt.elf" | grep -qE 'TLS(DESC|_TPREL|LE|IE)|TPREL64'; then
	echo "error: uamrt.elf has TLS relocations dlink cannot resolve:" >&2
	${bin}readelf -rW "$out/uamrt.elf" | grep -E 'TLS(DESC|_TPREL|LE|IE)|TPREL64' | head >&2
	exit 1
fi

exports="$(${bin}nm -D --defined-only "$out/uamrt.elf" | awk '$2=="T" {print $3}' | sort | tr '\n' ' ')"
if [ "$exports" != "uamrt_compile_spirv uamrt_exit uamrt_init uamrt_set_flags " ]; then
	echo "error: unexpected exports: $exports" >&2
	exit 1
fi

${bin}nm -D --undefined-only "$out/uamrt.elf" | awk '{print $NF}' | sort -u > "$out/uamrt.imports"
{
	echo "unsigned int dlink_provide(const char *name, void *addr);"
	grep -vx __tls_get_addr "$out/uamrt.imports" | sed 's/.*/extern char &[];/'
	echo "void uamrt_dnro_provide_imports(void)"
	echo "{"
	grep -vx __tls_get_addr "$out/uamrt.imports" | sed 's/.*/\tdlink_provide("&", \&&);/'
	echo "}"
} > "$out/uamrt_dnro_imports.c"

python3 -I "$dlink/tools/elf2dnro.py" "$out/uamrt.elf" "$out/uamrt.dnro"
echo "imports: $(wc -l < "$out/uamrt.imports"), see $out/uamrt.imports"
