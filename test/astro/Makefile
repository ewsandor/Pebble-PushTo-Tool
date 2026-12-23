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
      $(OUT)/test_selection $(OUT)/test_format $(OUT)/test_pass_format $(OUT)/test_pass_alert $(OUT)/test_favorites_50 $(OUT)/test_favorites_100 $(OUT)/test_catalog_cache $(OUT)/test_catalog_cache_small $(OUT)/test_catalog_cache_off \
      $(OUT)/test_sgp4_full $(OUT)/test_sgp4_low $(OUT)/test_sgp4_off \
      $(OUT)/test_satellite_decode $(OUT)/test_satellite_decode_off \
      $(OUT)/test_satellite_reference_full $(OUT)/test_satellite_reference_low \
      $(OUT)/test_passes_full $(OUT)/test_passes_low \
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
	$(OUT)/test_format
	$(OUT)/test_pass_format
	$(OUT)/test_pass_alert
	$(OUT)/test_favorites_50
	$(OUT)/test_favorites_100
	$(OUT)/test_catalog_cache
	$(OUT)/test_catalog_cache_small
	$(OUT)/test_catalog_cache_off
	$(OUT)/test_sgp4_full data
	$(OUT)/test_sgp4_low data
	$(OUT)/test_sgp4_off
	$(OUT)/test_satellite_decode
	$(OUT)/test_satellite_decode_off
	$(OUT)/test_satellite_reference_full data/satellites
	$(OUT)/test_satellite_reference_low data/satellites
	$(OUT)/test_passes_full data/satellites
	$(OUT)/test_passes_low data/satellites
	python3 test_sgp4_sweep.py $(OUT)/test_sgp4_full
	python3 test_sgp4_sweep.py $(OUT)/test_sgp4_low

$(OUT):
	mkdir -p $@

# Every astro test links astro.c and astro_math.c.
ASTRO_CORE := $(SOURCE)/astro.c $(SOURCE)/astro_math.c $(SOURCE)/astro.h $(SOURCE)/astro_math.h \
              $(ROOT)/src/c/util/bytes.h

# $(call astro_test,target,test source,other astro modules,flags): $(OUT)/target from the test
# source, ASTRO_CORE and src/c/astro/<module>.c for each module.
define astro_test
$$(OUT)/$(1): $(2) $(ASTRO_CORE) $(foreach m,$(3),$$(SOURCE)/$(m).c $$(SOURCE)/$(m).h) ephemeris_file.h | $$(OUT)
	$$(CC) $$(CFLAGS) $(4) $$(filter %.c,$$^) $$(LDLIBS) -o $$@
endef

# $(call full_low,base,full suffix,test source,other astro modules,flags): the full build
# $(OUT)/base<full suffix> and the 64 KB build $(OUT)/base_low (-DASTRO_LOW_MEMORY).
define full_low
$(call astro_test,$(1)$(2),$(3),$(4),$(5))
$(call astro_test,$(1)_low,$(3),$(4),$(5) -DASTRO_LOW_MEMORY)
endef

$(eval $(call astro_test,test_core,test_core.c,events,))
$(eval $(call astro_test,test_ephemeris,test_ephemeris.c,events ephemeris,))
$(eval $(call full_low,test_horizons,,test_horizons.c,ephemeris accuracy,))
$(eval $(call full_low,test_accuracy_budget,_full,test_accuracy_budget.c,accuracy,))
$(eval $(call full_low,test_accuracy,_full,test_accuracy.c,events ephemeris,))
$(eval $(call full_low,test_math,_full,test_math.c,,))
$(eval $(call astro_test,test_moon_truncation,test_moon_truncation.c,events ephemeris,))
$(eval $(call astro_test,pointing_reference,pointing_reference.c,ephemeris,))

# Includes ephemeris.c to reach the static VSOP87 decoder, so ephemeris.c is not compiled again.
$(OUT)/test_vsop_truncation: test_vsop_truncation.c $(ASTRO_CORE) $(SOURCE)/events.c $(SOURCE)/ephemeris.c $(SOURCE)/events.h $(SOURCE)/ephemeris.h | $(OUT)
	$(CC) $(CFLAGS) $(filter-out %/ephemeris.c,$(filter %.c,$^)) $(LDLIBS) -o $@

$(OUT)/test_log_release $(OUT)/test_log_debug: $(OUT)/test_log_%: test_log.c $(ROOT)/src/c/logging.h | $(OUT)
	$(CC) $(CFLAGS) $(if $(filter debug,$*),-DASTRO_DEBUG=1) $(filter %.c,$^) -o $@

$(EPHEMERIS): $(ROOT)/tools/build_ephemeris.py $(EPHEMERIS_INPUTS)
	python3 $< --output $@

$(FULL_EPHEMERIS): $(ROOT)/tools/build_ephemeris.py $(EPHEMERIS_INPUTS) | $(OUT)
	python3 $< --output $@ --full-moon-series

$(FULL_VSOP_EPHEMERIS): $(ROOT)/tools/build_ephemeris.py $(EPHEMERIS_INPUTS) | $(OUT)
	python3 $< --output $@ --full-vsop

$(OUT)/test_selection: test_selection.c $(ROOT)/src/c/services/selection.c $(ROOT)/src/c/services/selection.h stub/pebble.h | $(OUT)
	$(CC) $(CFLAGS) -Istub $(filter %.c,$^) -o $@

$(OUT)/test_format: test_format.c $(ROOT)/src/c/util/format.c $(ROOT)/src/c/util/format.h $(SOURCE)/astro_math.c $(SOURCE)/astro_math.h | $(OUT)
	$(CC) $(CFLAGS) $(filter %.c,$^) $(LDLIBS) -o $@

$(OUT)/test_pass_format: test_pass_format.c $(ROOT)/src/c/util/format.c $(ROOT)/src/c/util/format.h $(SOURCE)/astro_math.c $(SOURCE)/astro_math.h | $(OUT)
	$(CC) $(CFLAGS) $(filter %.c,$^) $(LDLIBS) -o $@

$(OUT)/test_pass_alert: test_pass_alert.c $(ROOT)/src/c/util/pass_alert.c $(ROOT)/src/c/util/pass_alert.h | $(OUT)
	$(CC) $(CFLAGS) -DASTRO_SATELLITES $(filter %.c,$^) -o $@

CATALOG_SOURCES := $(ROOT)/src/c/catalog/catalog.c $(ROOT)/src/c/catalog/catalog_cache.c \
                   $(ROOT)/src/c/services/selection.c \
                   $(SOURCE)/astro.c $(SOURCE)/astro_math.c $(SOURCE)/ephemeris.c \
                   $(SOURCE)/accuracy.c $(SOURCE)/sgp4.c
# The catalog tests that do not test Favorites link an empty one.
CATALOG_STUB := stub/favorites_stub.c
CATALOG_HEADERS := $(wildcard $(ROOT)/src/c/catalog/*.h) $(wildcard $(ROOT)/src/c/util/*.h) \
                   $(ROOT)/src/c/services/persist_keys.h $(ROOT)/src/c/logging.h stub/pebble.h

# Phone catalogs on with five slots and no satellites, on with one slot, a small cache and
# satellites, and off (the 64 KB platforms).
$(OUT)/test_catalog_cache: test_catalog_cache.c $(CATALOG_SOURCES) $(CATALOG_STUB) $(CATALOG_HEADERS) | $(OUT)
	$(CC) $(CFLAGS) -Istub -DCATALOG_PHONE $(filter %.c,$^) $(LDLIBS) -o $@

$(OUT)/test_catalog_cache_off: test_catalog_cache.c $(CATALOG_SOURCES) $(CATALOG_STUB) $(CATALOG_HEADERS) | $(OUT)
	$(CC) $(CFLAGS) -Istub -DASTRO_LOW_MEMORY -Wno-unused-function -Wno-unused-variable $(filter %.c,$^) $(LDLIBS) -o $@

$(OUT)/test_catalog_cache_small: test_catalog_cache.c $(CATALOG_SOURCES) $(CATALOG_STUB) $(CATALOG_HEADERS) | $(OUT)
	$(CC) $(CFLAGS) -Istub -DCATALOG_PHONE -DCATALOG_CACHE_SLOTS=1 -DCATALOG_CACHE_CHUNKS=20 -DASTRO_SATELLITES \
	  -DASTRO_LOW_MEMORY $(filter %.c,$^) $(LDLIBS) -o $@

# Favorites: the real favorites.c on the 64 KB platforms' limit of 50 and the others' 100.
FAVORITES_SOURCES := $(ROOT)/src/c/catalog/favorites.c $(ROOT)/src/c/catalog/favorites.h
$(OUT)/test_favorites_50: test_favorites.c $(FAVORITES_SOURCES) $(CATALOG_SOURCES) $(CATALOG_HEADERS) | $(OUT)
	$(CC) $(CFLAGS) -Istub -DASTRO_LOW_MEMORY $(filter %.c,$^) $(LDLIBS) -o $@

$(OUT)/test_favorites_100: test_favorites.c $(FAVORITES_SOURCES) $(CATALOG_SOURCES) $(CATALOG_HEADERS) | $(OUT)
	$(CC) $(CFLAGS) -Istub $(filter %.c,$^) $(LDLIBS) -o $@

$(eval $(call full_low,test_sgp4,_full,test_sgp4.c,sgp4,-DASTRO_SATELLITES))
# The watch pipeline against Skyfield (tools/generate_satellite_reference.py, committed data).
$(eval $(call full_low,test_satellite_reference,_full,test_satellite_reference.c,sgp4 accuracy,-DASTRO_SATELLITES))
# The pass search against Skyfield's find_events (skyfield_passes_*.csv, same generator).
$(eval $(call full_low,test_passes,_full,test_passes.c,passes sgp4 accuracy,-DASTRO_SATELLITES))
# Flag off: sgp4.c compiles to nothing and astro_satellites_supported() is false.
$(eval $(call astro_test,test_sgp4_off,test_sgp4_off.c,sgp4,))

# The ElementRecord conversion in catalog.c, with and without the satellite code.
$(OUT)/test_satellite_decode: test_satellite_decode.c $(CATALOG_SOURCES) $(CATALOG_STUB) $(CATALOG_HEADERS) | $(OUT)
	$(CC) $(CFLAGS) -Istub -DCATALOG_PHONE -DASTRO_SATELLITES $(filter %.c,$^) $(LDLIBS) -o $@

$(OUT)/test_satellite_decode_off: test_satellite_decode.c $(CATALOG_SOURCES) $(CATALOG_STUB) $(CATALOG_HEADERS) | $(OUT)
	$(CC) $(CFLAGS) -Istub -DCATALOG_PHONE $(filter %.c,$^) $(LDLIBS) -o $@
