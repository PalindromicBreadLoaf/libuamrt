void* uamrt_dnro_slots[3];
const unsigned uamrt_dnro_count = 3;
const char* const uamrt_dnro_names[] = {
	"uamrt_init",
	"uamrt_exit",
	"uamrt_compile_spirv",
};

__asm__(".text");
__asm__(".global uamrt_init\n.type uamrt_init, %function\nuamrt_init:\n mov x17, #0\n b uamrt_dnro_tramp\n");
__asm__(".global uamrt_exit\n.type uamrt_exit, %function\nuamrt_exit:\n mov x17, #1\n b uamrt_dnro_tramp\n");
__asm__(".global uamrt_compile_spirv\n.type uamrt_compile_spirv, %function\nuamrt_compile_spirv:\n mov x17, #2\n b uamrt_dnro_tramp\n");
