#pragma once

// Measurement hook for the SGP4 propagator (issue #105). Enabled only by a
// build with TEST_SGP4 (`pebble build -- --test-sgp4`); otherwise both calls
// compile to nothing and no code or data is linked.
#if defined(TEST_SGP4)
void test_sgp4_init(void);
void test_sgp4_tick(void);
#else
#define test_sgp4_init() ((void)0)
#define test_sgp4_tick() ((void)0)
#endif
