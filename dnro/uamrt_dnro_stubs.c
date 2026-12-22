void* uamrt_dnro_slots[4];
const unsigned uamrt_dnro_count = 4;
const char* const uamrt_dnro_names[] = {
	"uamrt_init",
	"uamrt_exit",
	"uamrt_compile_spirv",
	"uamrt_set_flags",
};

__asm__(".text");
__asm__(".global uamrt_init\n.type uamrt_init, %function\nuamrt_init:\n mov x17, #0\n b uamrt_dnro_tramp\n");
__asm__(".global uamrt_exit\n.type uamrt_exit, %function\nuamrt_exit:\n mov x17, #1\n b uamrt_dnro_tramp\n");
__asm__(".global uamrt_compile_spirv\n.type uamrt_compile_spirv, %function\nuamrt_compile_spirv:\n mov x17, #2\n b uamrt_dnro_tramp\n");
__asm__(".global uamrt_set_flags\n.type uamrt_set_flags, %function\nuamrt_set_flags:\n mov x17, #3\n b uamrt_dnro_tramp\n");
