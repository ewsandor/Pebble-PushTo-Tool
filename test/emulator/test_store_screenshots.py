import io
from pathlib import Path
from types import SimpleNamespace
import unittest
from unittest.mock import patch

import run
import store_screenshots as store


class StoreScreenshotTests(unittest.TestCase):
    def test_watch_readiness_requires_a_response(self):
        emulator = SimpleNamespace(args=lambda action: ["pebble", action], env={},
                                   commands=io.StringIO(), output=Path("/tmp"))
        with patch.object(store.subprocess, "run",
                          return_value=SimpleNamespace(returncode=0, stdout="", stderr="")):
            with self.assertRaisesRegex(RuntimeError, "did not become ready"):
                store.wait_for_watch(emulator)
        with patch.object(store.subprocess, "run",
                          return_value=SimpleNamespace(returncode=0,
                                                       stdout="STORE_WATCH_READY\n", stderr="")):
            store.wait_for_watch(emulator)

    def test_scenes_resolve_to_distinct_catalog_objects(self):
        objects = run.catalogs()
        selected = [(catalog, store.object_index(objects, catalog, name))
                    for _, catalog, name, _, _ in store.SCENES]
        self.assertEqual(len(selected), len(set(selected)))
        with self.assertRaisesRegex(ValueError, "exactly one"):
            store.object_index(objects, 0, "not an object")

    def test_screenshot_names_sort_in_listing_order(self):
        names = [store.screenshot_name("emery", position, scene[0])
                 for position, scene in enumerate(store.SCENES)]
        self.assertEqual(names[0], "0-emery-main.png")
        self.assertEqual(sorted(names), names)

    def test_capture_validation_rejects_bad_state_and_weather(self):
        screen = ("0", "0", "0", "Jupiter", "157.2\u00b0", "59.0\u00b0")
        target = (0, 5, store.TIMESTAMP + 5)
        details = ("0", "0", "0", "12:00 AM", "51\u00b0F", "Set 8:00 AM", "-2.7", "")
        store.validate_capture(screen, target, details, None, 0, 5, "Jupiter", False, False)
        invalid = [
            (screen, (0, 6, target[2]), details),
            (screen, (0, 5, store.TIMESTAMP + 60), details),
            (screen, target, details[:4] + ("",) + details[5:]),
            (screen, target, details[:5] + ("",) + details[6:]),
            (screen, target, details[:2] + ("1",) + details[3:]),
            (screen[:4] + ("---.-\u00b0", screen[5]), target, details),
        ]
        for state, selection, info in invalid:
            with self.subTest(state=state, selection=selection, info=info):
                with self.assertRaises(AssertionError):
                    store.validate_capture(state, selection, info, None, 0, 5,
                                           "Jupiter", False, False)

    def test_scene_wait_restores_location_after_phone_error(self):
        class Emulator:
            def __init__(self):
                self.details = None
                self.messages = []

            def capture(self, values=None):
                self.messages.append(values)
                if values:
                    self.details = ("0", "0", "0", "", "", "", "", "")
                elif len(self.messages) == 1:
                    self.details = ("0", "0", "4", "", "", "", "", "")
                else:
                    self.details = ("0", "0", "0", "", "", "Set 8:00 AM", "", "")
                return (("0", "0", "0", "Jupiter", "157.2\u00b0", "59.0\u00b0"), None, None)

        emulator = Emulator()
        with patch.object(store.time, "sleep"):
            store.wait_for_scene(emulator, {"LOC_LAT_E6": 123, "WX_TEMP_DC": 106}, True)
        self.assertEqual(emulator.messages, [None, {"LOC_LAT_E6": 123}, None])

    def test_banner_notice_is_not_a_listing_screenshot(self):
        # A banner capture has no label or coordinates: they share storage with the banner.
        screen = ("1", "1", "0", "", "", "")
        target = (0, 6, store.TIMESTAMP + 5)
        details = ("0", "0", "0", "12:00 AM", "51\u00b0F", "", "", "")
        store.validate_capture(screen, target, details, "", 0, 6, "Saturn", True, True)
        with self.assertRaisesRegex(AssertionError, "warning"):
            store.validate_capture(screen, target, details, "No objects", 0, 6,
                                   "Saturn", True, True)
        with self.assertRaises(AssertionError):
            store.validate_capture(screen, (0, 7, target[2]), details, "", 0, 6,
                                   "Saturn", True, True)

    def test_main_screen_after_a_banner_has_label_and_coordinates(self):
        target = (1, 4, store.TIMESTAMP + 5)
        main = ("0", "0", "0", "alf CMa: Sirius", "157.2\u00b0", "-20.0\u00b0")
        store.validate_main_screen(main, target, 1, 4, "alf CMa: Sirius")
        for screen, selection in (
                (("1", "0", "0", "", "", ""), target),
                (main[:3] + ("alf CMa  Sirius",) + main[4:], target),
                (main[:4] + ("---.-\u00b0", main[5]), target),
                (main, (1, 5, target[2]))):
            with self.subTest(screen=screen, selection=selection):
                with self.assertRaises(AssertionError):
                    store.validate_main_screen(screen, selection, 1, 4, "alf CMa: Sirius")

    def test_expected_label_matches_the_app_id_and_name_mode(self):
        self.assertEqual(store.expected_label({"id": "alf CMa", "name": "Sirius"}),
                         "alf CMa: Sirius")
        self.assertEqual(store.expected_label({"id": "", "name": "Jupiter"}), "Jupiter")
        self.assertEqual(store.expected_label({"id": "Jupiter", "name": ""}), "Jupiter")

    def test_scene_wait_ignores_banner_captures(self):
        class Emulator:
            def __init__(self):
                self.details = ("0", "0", "0", "", "", "", "", "")
                self.count = 0

            def capture(self, values=None):
                self.count += 1
                if self.count == 1:
                    return (("1", "0", "0", "", "", ""), None, None)
                return (("0", "0", "0", "Jupiter", "157.2\u00b0", "59.0\u00b0"), None, None)

        emulator = Emulator()
        with patch.object(store.time, "sleep"):
            store.wait_for_scene(emulator, {}, False)
        self.assertEqual(emulator.count, 2)


if __name__ == "__main__":
    unittest.main()
