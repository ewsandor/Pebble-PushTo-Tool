CC ?= cc
CFLAGS ?= -O2 -std=c11 -Wall -Wextra -Werror
LDLIBS ?= -lm

ROOT := ../..
SOURCE := $(ROOT)/src/c/astro
OUT := $(ROOT)/build/host-tests
EPHEMERIS := $(ROOT)/resources/generated/ephemeris.bin
FULL_EPHEMERIS := $(OUT)/ephemeris-full-moon.bin
FULL_VSOP_EPHEMERIS := $(OUT)/ephemeris-full-vsop.bin
EPHEMERIS_INPUTS := $(ROOT)/ephemeris/minor_planets.csv \
                    $(wildcard $(ROOT)/ephemeris/meeus/*.csv) \
                    $(wildcard $(ROOT)/ephemeris/vsop87d/VSOP87D.*.gz)

.PHONY: all test references
all: test

references: $(OUT)/test_core $(OUT)/test_horizons $(OUT)/pointing_reference $(EPHEMERIS)

test: $(OUT)/test_core $(OUT)/test_ephemeris $(OUT)/test_horizons $(OUT)/test_horizons_low \
      $(OUT)/test_accuracy_budget_full $(OUT)/test_accuracy_budget_low \
      $(OUT)/test_accuracy_full $(OUT)/test_accuracy_low \
      $(OUT)/test_math_full $(OUT)/test_math_low \
      $(OUT)/test_moon_truncation $(OUT)/test_vsop_truncation \
      $(OUT)/test_log_release $(OUT)/test_log_debug \
      $(OUT)/test_selection $(OUT)/test_catalog_cache $(OUT)/test_catalog_cache_small $(OUT)/test_catalog_cache_off \
      $(OUT)/test_sgp4_full $(OUT)/test_sgp4_low $(OUT)/test_sgp4_off \
      $(OUT)/test_satellite_decode $(OUT)/test_satellite_decode_off \
      $(EPHEMERIS) $(FULL_EPHEMERIS) $(FULL_VSOP_EPHEMERIS)
	$(OUT)/test_core
	$(OUT)/test_ephemeris $(EPHEMERIS) $(FULL_EPHEMERIS)
	$(OUT)/test_horizons $(EPHEMERIS)
	$(OUT)/test_horizons_low $(EPHEMERIS)
	$(OUT)/test_accuracy_budget_full
	$(OUT)/test_accuracy_budget_low
	python3 test_accuracy.py $(OUT)/test_accuracy_full $(OUT)/test_accuracy_low $(EPHEMERIS)
	$(OUT)/test_math_full
	$(OUT)/test_math_low
	$(OUT)/test_moon_truncation $(EPHEMERIS) $(FULL_EPHEMERIS)
	$(OUT)/test_vsop_truncation $(EPHEMERIS) $(FULL_VSOP_EPHEMERIS)
	$(OUT)/test_log_release
	$(OUT)/test_log_debug
	$(OUT)/test_selection
	$(OUT)/test_catalog_cache
	$(OUT)/test_catalog_cache_small
	$(OUT)/test_catalog_cache_off
	$(OUT)/test_sgp4_full data
	$(OUT)/test_sgp4_low data
	$(OUT)/test_sgp4_off
	$(OUT)/test_satellite_decode
	$(OUT)/test_satellite_decode_off
	python3 test_sgp4_sweep.py $(OUT)/test_sgp4_full
	python3 test_sgp4_sweep.py $(OUT)/test_sgp4_low

$(OUT):
	mkdir -p $@

$(OUT)/test_core: test_core.c $(SOURCE)/astro.c $(SOURCE)/events.c $(SOURCE)/astro.h $(SOURCE)/events.h | $(OUT)
	$(CC) $(CFLAGS) $(filter %.c,$^) $(LDLIBS) -o $@

$(OUT)/test_ephemeris: test_ephemeris.c $(SOURCE)/astro.c $(SOURCE)/events.c $(SOURCE)/ephemeris.c $(SOURCE)/astro.h $(SOURCE)/events.h $(SOURCE)/ephemeris.h | $(OUT)
	$(CC) $(CFLAGS) $(filter %.c,$^) $(LDLIBS) -o $@

$(OUT)/test_horizons: test_horizons.c $(SOURCE)/astro.c $(SOURCE)/ephemeris.c $(SOURCE)/accuracy.c $(SOURCE)/astro.h $(SOURCE)/ephemeris.h $(SOURCE)/accuracy.h | $(OUT)
	$(CC) $(CFLAGS) $(filter %.c,$^) $(LDLIBS) -o $@

$(OUT)/test_horizons_low: test_horizons.c $(SOURCE)/astro.c $(SOURCE)/ephemeris.c $(SOURCE)/accuracy.c $(SOURCE)/astro.h $(SOURCE)/ephemeris.h $(SOURCE)/accuracy.h | $(OUT)
	$(CC) $(CFLAGS) -DASTRO_LOW_MEMORY $(filter %.c,$^) $(LDLIBS) -o $@

$(OUT)/test_accuracy_budget_full: test_accuracy_budget.c $(SOURCE)/astro.c $(SOURCE)/accuracy.c $(SOURCE)/astro.h $(SOURCE)/accuracy.h | $(OUT)
	$(CC) $(CFLAGS) $(filter %.c,$^) $(LDLIBS) -o $@

$(OUT)/test_accuracy_budget_low: test_accuracy_budget.c $(SOURCE)/astro.c $(SOURCE)/accuracy.c $(SOURCE)/astro.h $(SOURCE)/accuracy.h | $(OUT)
	$(CC) $(CFLAGS) -DASTRO_LOW_MEMORY $(filter %.c,$^) $(LDLIBS) -o $@

$(OUT)/test_accuracy_full: test_accuracy.c $(SOURCE)/astro.c $(SOURCE)/events.c $(SOURCE)/ephemeris.c $(SOURCE)/astro.h $(SOURCE)/events.h $(SOURCE)/ephemeris.h | $(OUT)
	$(CC) $(CFLAGS) $(filter %.c,$^) $(LDLIBS) -o $@

$(OUT)/test_accuracy_low: test_accuracy.c $(SOURCE)/astro.c $(SOURCE)/events.c $(SOURCE)/ephemeris.c $(SOURCE)/astro.h $(SOURCE)/events.h $(SOURCE)/ephemeris.h | $(OUT)
	$(CC) $(CFLAGS) -DASTRO_LOW_MEMORY $(filter %.c,$^) $(LDLIBS) -o $@

$(OUT)/test_math_full: test_math.c $(SOURCE)/astro.c $(SOURCE)/astro.h | $(OUT)
	$(CC) $(CFLAGS) $(filter %.c,$^) $(LDLIBS) -o $@

$(OUT)/test_math_low: test_math.c $(SOURCE)/astro.c $(SOURCE)/astro.h | $(OUT)
	$(CC) $(CFLAGS) -DASTRO_LOW_MEMORY $(filter %.c,$^) $(LDLIBS) -o $@

$(OUT)/test_moon_truncation: test_moon_truncation.c $(SOURCE)/astro.c $(SOURCE)/events.c $(SOURCE)/ephemeris.c $(SOURCE)/astro.h $(SOURCE)/events.h $(SOURCE)/ephemeris.h | $(OUT)
	$(CC) $(CFLAGS) $(filter %.c,$^) $(LDLIBS) -o $@

# Includes ephemeris.c to reach the static VSOP87 decoder.
$(OUT)/test_vsop_truncation: test_vsop_truncation.c $(SOURCE)/astro.c $(SOURCE)/events.c $(SOURCE)/ephemeris.c $(SOURCE)/astro.h $(SOURCE)/events.h $(SOURCE)/ephemeris.h | $(OUT)
	$(CC) $(CFLAGS) test_vsop_truncation.c $(SOURCE)/astro.c $(SOURCE)/events.c $(LDLIBS) -o $@

$(OUT)/pointing_reference: pointing_reference.c $(SOURCE)/astro.c $(SOURCE)/ephemeris.c $(SOURCE)/astro.h $(SOURCE)/ephemeris.h | $(OUT)
	$(CC) $(CFLAGS) $(filter %.c,$^) $(LDLIBS) -o $@

$(OUT)/test_log_release: test_log.c $(ROOT)/src/c/logging.h | $(OUT)
	$(CC) $(CFLAGS) $(filter %.c,$^) -o $@

$(OUT)/test_log_debug: test_log.c $(ROOT)/src/c/logging.h | $(OUT)
	$(CC) $(CFLAGS) -DASTRO_DEBUG=1 $(filter %.c,$^) -o $@

$(EPHEMERIS): $(ROOT)/tools/build_ephemeris.py $(EPHEMERIS_INPUTS)
	python3 $< --output $@

$(FULL_EPHEMERIS): $(ROOT)/tools/build_ephemeris.py $(EPHEMERIS_INPUTS) | $(OUT)
	python3 $< --output $@ --full-moon-series

$(FULL_VSOP_EPHEMERIS): $(ROOT)/tools/build_ephemeris.py $(EPHEMERIS_INPUTS) | $(OUT)
	python3 $< --output $@ --full-vsop

$(OUT)/test_selection: test_selection.c $(ROOT)/src/c/services/selection.c $(ROOT)/src/c/services/selection.h stub/pebble.h | $(OUT)
	$(CC) $(CFLAGS) -Istub $(filter %.c,$^) -o $@

CATALOG_SOURCES := $(ROOT)/src/c/catalog/catalog.c $(ROOT)/src/c/catalog/catalog_cache.c \
                   $(SOURCE)/astro.c $(SOURCE)/ephemeris.c
CATALOG_HEADERS := $(wildcard $(ROOT)/src/c/catalog/*.h) $(ROOT)/src/c/logging.h stub/pebble.h

# Phone catalogs on with four slots and no satellites, on with one slot, a small cache and
# satellites, and off (the 64 KB platforms).
$(OUT)/test_catalog_cache: test_catalog_cache.c $(CATALOG_SOURCES) $(CATALOG_HEADERS) | $(OUT)
	$(CC) $(CFLAGS) -Istub -DCATALOG_PHONE $(filter %.c,$^) $(LDLIBS) -o $@

$(OUT)/test_catalog_cache_off: test_catalog_cache.c $(CATALOG_SOURCES) $(CATALOG_HEADERS) | $(OUT)
	$(CC) $(CFLAGS) -Istub -DASTRO_LOW_MEMORY -Wno-unused-function -Wno-unused-variable $(filter %.c,$^) $(LDLIBS) -o $@

$(OUT)/test_catalog_cache_small: test_catalog_cache.c $(CATALOG_SOURCES) $(CATALOG_HEADERS) | $(OUT)
	$(CC) $(CFLAGS) -Istub -DCATALOG_PHONE -DCATALOG_CACHE_SLOTS=1 -DCATALOG_CACHE_CHUNKS=20 -DASTRO_SATELLITES \
	  -DASTRO_LOW_MEMORY $(filter %.c,$^) $(LDLIBS) -o $@

SGP4_SOURCES := $(SOURCE)/astro.c $(SOURCE)/sgp4.c $(SOURCE)/astro.h $(SOURCE)/sgp4.h

$(OUT)/test_sgp4_full: test_sgp4.c $(SGP4_SOURCES) | $(OUT)
	$(CC) $(CFLAGS) -DASTRO_SATELLITES $(filter %.c,$^) $(LDLIBS) -o $@

$(OUT)/test_sgp4_low: test_sgp4.c $(SGP4_SOURCES) | $(OUT)
	$(CC) $(CFLAGS) -DASTRO_SATELLITES -DASTRO_LOW_MEMORY $(filter %.c,$^) $(LDLIBS) -o $@

# Flag off: sgp4.c compiles to nothing and astro_satellites_supported() is false.
$(OUT)/test_sgp4_off: test_sgp4_off.c $(SGP4_SOURCES) | $(OUT)
	$(CC) $(CFLAGS) $(filter %.c,$^) $(LDLIBS) -o $@

# The ElementRecord conversion in catalog.c, with and without the satellite code.
$(OUT)/test_satellite_decode: test_satellite_decode.c $(CATALOG_SOURCES) $(SOURCE)/sgp4.c $(CATALOG_HEADERS) | $(OUT)
	$(CC) $(CFLAGS) -Istub -DCATALOG_PHONE -DASTRO_SATELLITES $(filter %.c,$^) $(LDLIBS) -o $@

$(OUT)/test_satellite_decode_off: test_satellite_decode.c $(CATALOG_SOURCES) $(SOURCE)/sgp4.c $(CATALOG_HEADERS) | $(OUT)
	$(CC) $(CFLAGS) -Istub -DCATALOG_PHONE $(filter %.c,$^) $(LDLIBS) -o $@
