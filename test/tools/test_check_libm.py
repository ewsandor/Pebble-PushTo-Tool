from pathlib import Path
import sys
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import check_libm  # noqa: E402

LIBM_NM = """
sqrt.o:
00000000 T sqrt
00000000 T __ieee754_sqrt
00000000 T frexp
00000000 D npio2_hw
         U __errno
"""
DENY = check_libm.global_names(LIBM_NM) | check_libm.EXTRA_DENIED


def offenders(elf_nm):
    return [name for name, _ in check_libm.find_offenders(elf_nm, DENY)]


class CheckLibmTest(unittest.TestCase):
    def test_deny_set_is_global_defined_symbols_plus_errno_state(self):
        self.assertEqual(check_libm.global_names(LIBM_NM),
                         {"sqrt", "__ieee754_sqrt", "frexp", "npio2_hw"})
        for name in ("__errno", "_impure_data", "_impure_ptr", "__sf"):
            self.assertIn(name, DENY)

    def test_clean_elf_passes(self):
        nm = ("00008000 00000040 T main\n00008100 00000010 t prv_draw\n"
              "00009000 00000004 B s_state\n         U memcpy\n")
        self.assertEqual(offenders(nm), [])

    def test_linked_function_fails_with_size(self):
        found = check_libm.find_offenders("0000b8dc 0000004e T sqrt\n", DENY)
        self.assertEqual(found, [("sqrt", 0x4e)])

    def test_errno_state_fails(self):
        nm = "0000c238 0000000c T __errno\n0000d598 00000140 D _impure_data\n"
        self.assertEqual(offenders(nm), ["__errno", "_impure_data"])

    def test_plain_nm_without_sizes_is_parsed(self):
        self.assertEqual(offenders("0000b8dc T sqrt\n"), ["sqrt"])

    def test_clone_suffixed_name_fails_in_any_case(self):
        for kind in ("T", "t"):
            for suffix in (".lto_priv.0", ".isra.1", ".constprop.0", ".part.2.cold"):
                nm = "0000b8dc 00000010 %s sqrt%s\n" % (kind, suffix)
                self.assertEqual(offenders(nm), ["sqrt" + suffix])

    def test_local_static_with_a_libm_name_is_ignored(self):
        self.assertEqual(offenders("0000d3f0 00000008 t sqrt\n0000d3f8 00000008 d frexp\n"), [])

    def test_unrelated_suffix_or_prefix_does_not_match(self):
        nm = "00000000 T my_sqrt\n00000000 T sqrt_table\n00000000 t prv_sqrt.lto_priv.0\n"
        self.assertEqual(offenders(nm), [])

    def test_undefined_references_are_not_linked_symbols(self):
        self.assertEqual(offenders("         U sqrt\n         U __errno\n"), [])

    def test_symbol_shared_with_libc_stays_denied(self):
        # frexp is defined in both libm.a and libc.a; the ELF cannot say which one
        # satisfied it, and astro_math.h replaces it, so it is flagged.
        self.assertEqual(offenders("00001000 00000020 T frexp\n"), ["frexp"])


if __name__ == "__main__":
    unittest.main()
