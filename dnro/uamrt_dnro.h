#pragma once

#ifdef __cplusplus
extern "C" {
#endif

// Loads uamrt.dnro from dir
int uamrt_dnro_load(const char* dir);

// Unloads the module.
void uamrt_dnro_unload(void);

#ifdef __cplusplus
}
#endif
