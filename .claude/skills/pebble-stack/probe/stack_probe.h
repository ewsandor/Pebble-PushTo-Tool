#pragma once

// Measurement-only app stack high-water probe. Copy into src/c/ temporarily;
// do not commit. Enabled by ASTRO_DEBUG or -DSTACK_PROBE.
#if defined(ASTRO_DEBUG) || defined(STACK_PROBE)
void stack_probe_init(void);
void stack_probe_deinit(void);
void stack_probe_check(const char *where);
#else
#define stack_probe_init() ((void)0)
#define stack_probe_deinit() ((void)0)
#define stack_probe_check(where) ((void)0)
#endif
