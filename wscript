#
# This file is the default set of rules to compile a Pebble application.
#
# Feel free to customize this to your needs.
#
import json
import os
import os.path
import subprocess
import sys

top = '.'
out = 'build'

# Platforms with 64 KB of app RAM (see ASTRO_LOW_MEMORY in docs/DESIGN.md).
LOW_MEMORY_PLATFORMS = ('flint', 'basalt', 'chalk', 'diorite')

# Platforms that include the satellite propagator (src/c/astro/sgp4.c). Removing a
# platform from this list compiles satellites out there: ASTRO_SATELLITES is not
# defined, sgp4.c compiles to nothing and astro_satellites_supported() is false.
# SGP4 needs about 9.7 KB and does not fit the 64 KB platforms (DESIGN.md §12.2, #105).
SATELLITE_PLATFORMS = ('emery', 'gabbro')

# Platforms that hold catalogs sent by the phone (src/c/catalog/catalog_cache.c, catalog_sync.c).
# Removing a platform compiles them out there: CATALOG_PHONE is not defined and
# catalog_phone_supported() is false. They cost 4.7 KB on flint, which has no room (DESIGN.md
# §8.8, §12.2, #101).
PHONE_CATALOG_PLATFORMS = ('emery', 'gabbro')


def options(ctx):
    ctx.load('pebble_sdk')
    ctx.add_option('--mode', choices=('release', 'debug'), default='release',
                   help='Build mode: release (default) or debug')
    ctx.add_option('--test-sgp4', action='store_true', default=False,
                   help='Define TEST_SGP4: propagate a fixed ISS element set on every minute '
                        'tick and log the timing and alt/az (src/c/test_sgp4.c). '
                        'Use: pebble build -- --test-sgp4')


def generate_resources():
    with open('catalogs/catalogs.json', encoding='utf-8') as registry_file:
        catalog_files = json.load(registry_file)['catalogs']
    generators = [
        ('tools/build_catalogs.py',
         ['resources/generated/catalogs.bin', 'resources/generated/catalog_credits.json',
          'CREDITS.md'],
         ['catalogs/catalogs.json'] + [os.path.join('catalogs', name) for name in catalog_files],
         ['--credits-json', 'resources/generated/catalog_credits.json',
          '--credits-md', 'CREDITS.md']),
        ('tools/build_catalog_index.py', ['resources/generated/catalog_index.json'],
         ['catalogs/catalogs.json', 'tools/build_catalogs.py'] +
         [os.path.join('catalogs', name) for name in catalog_files], []),
        ('tools/build_ephemeris.py', ['resources/generated/ephemeris.bin'],
         ['ephemeris/minor_planets.csv'] +
         ['ephemeris/meeus/{}.csv'.format(name)
          for name in ('moon_longitude', 'moon_latitude', 'pluto')] +
         ['ephemeris/vsop87d/VSOP87D.{}.gz'.format(name)
          for name in ('mer', 'ven', 'ear', 'mar', 'jup', 'sat', 'ura', 'nep')], []),
    ]
    for script, outputs, inputs, extra_args in generators:
        newest = max(os.path.getmtime(path) for path in [script] + inputs)
        if any(not os.path.exists(path) or os.path.getmtime(path) < newest for path in outputs):
            subprocess.check_call([sys.executable, script, '--output', outputs[0]] + extra_args)

def configure(ctx):
    """
    This method is used to configure your build. ctx.load(`pebble_sdk`) automatically configures
    a build for each valid platform in `targetPlatforms`. Platform-specific configuration: add your
    change after calling ctx.load('pebble_sdk') and make sure to set the correct environment first.
    Universal configuration: add your change prior to calling ctx.load('pebble_sdk').
    """
    generate_resources()
    ctx.load('pebble_sdk')
    if ctx.options.mode == 'debug':
        ctx.env.PROJECT_INFO['uuid'] = '7a86959b-99d5-4c48-b075-9ae23c165744'
        debug_name = ctx.env.PROJECT_INFO['displayName'] + ' Debug'
        ctx.env.PROJECT_INFO['displayName'] = debug_name
        ctx.env.PROJECT_INFO['shortName'] = debug_name
        ctx.env.PROJECT_INFO['longName'] = debug_name
        for platform in ctx.env.TARGET_PLATFORMS:
            ctx.all_envs[platform].append_value('DEFINES', ['ASTRO_DEBUG=1'])
            # The 64 KB platforms have no room for a non-LTO debug build (DESIGN.md §12.2).
            if platform in LOW_MEMORY_PLATFORMS:
                ctx.all_envs[platform].append_value(
                    'CFLAGS', ['-flto', '-fno-fat-lto-objects'])
                ctx.all_envs[platform].append_value('LINKFLAGS', ['-flto'])
    else:
        for platform in ctx.env.TARGET_PLATFORMS:
            ctx.all_envs[platform].append_value(
                'CFLAGS', ['-flto', '-fno-fat-lto-objects'])
            ctx.all_envs[platform].append_value('LINKFLAGS', ['-flto'])


def build(ctx):
    generate_resources()
    ctx.load('pebble_sdk')

    build_worker = os.path.exists('worker_src')
    binaries = []

    cached_env = ctx.env
    for platform in ctx.env.TARGET_PLATFORMS:
        ctx.env = ctx.all_envs[platform]
        if platform in LOW_MEMORY_PLATFORMS:
            ctx.env.append_value('DEFINES', 'ASTRO_LOW_MEMORY')
        if platform in SATELLITE_PLATFORMS:
            ctx.env.append_value('DEFINES', 'ASTRO_SATELLITES')
        if platform in PHONE_CATALOG_PLATFORMS:
            ctx.env.append_value('DEFINES', 'CATALOG_PHONE')
        if ctx.options.test_sgp4:
            ctx.env.append_value('DEFINES', 'TEST_SGP4')
        ctx.set_group(ctx.env.PLATFORM_NAME)
        app_elf = '{}/pebble-app.elf'.format(ctx.env.BUILD_DIR)
        ctx.pbl_build(source=ctx.path.ant_glob('src/c/**/*.c'), target=app_elf, bin_type='app')

        if build_worker:
            worker_elf = '{}/pebble-worker.elf'.format(ctx.env.BUILD_DIR)
            binaries.append({'platform': platform, 'app_elf': app_elf, 'worker_elf': worker_elf})
            ctx.pbl_build(source=ctx.path.ant_glob('worker_src/c/**/*.c'),
                          target=worker_elf,
                          bin_type='worker')
        else:
            binaries.append({'platform': platform, 'app_elf': app_elf})
    ctx.env = cached_env

    ctx.set_group('bundle')
    ctx.pbl_bundle(binaries=binaries,
                   js=ctx.path.ant_glob(['src/pkjs/**/*.js',
                                         'src/pkjs/**/*.json',
                                         'src/common/**/*.js',
                                         'package.json']),
                   js_entry_file='src/pkjs/index.js')
