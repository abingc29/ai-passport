#!/usr/bin/env python3
"""Static and structural contracts for Daniel's Passport on FoloToy AI Passport."""

from __future__ import annotations

import math
from pathlib import Path
import re
import unittest
import zlib


ROOT = Path(__file__).resolve().parents[1]


def read(relative_path: str) -> str:
    return (ROOT / relative_path).read_text(encoding="utf-8")


def rounded_row_span(y: int, width: int = 240, height: int = 320, radius: int = 30) -> tuple[int, int]:
    """Match bsp_display_rounded_row_span visible pixel bounds [x1, x2]."""
    if y < radius:
        dy = radius - 1 - y
    elif y >= height - radius:
        dy = y - (height - radius)
    else:
        return (0, width - 1)
    dx = int(math.isqrt(radius * radius - dy * dy - 1))
    inset = radius - 1 - dx
    return (inset, width - 1 - inset)


class DanielsPassportContractTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.cmake = read("main/CMakeLists.txt")
        cls.main_c = read("main/main.c")
        cls.quotes_h = read("main/passport_quotes.h")
        cls.quotes_c = read("main/passport_quotes.c")
        cls.logic_h = read("main/passport_logic.h")
        cls.logic_c = read("main/passport_logic.c")
        cls.storage_c = read("main/passport_storage.c")
        cls.ui_c = read("main/passport_ui.c")

    def test_redesigned_ui_never_reuses_baseline_demo_shell(self) -> None:
        app_sources = (
            self.cmake,
            self.main_c,
            self.quotes_h,
            self.quotes_c,
            self.logic_h,
            self.logic_c,
            self.storage_c,
            self.ui_c,
        )
        forbidden = (
            "ui_pixel.h",
            "ui_pixel_screen_create",
            "ui_pixel_panel_create",
            "ui_pixel_mascot_create",
            "demo.h",
            "demo_navigation.h",
            "DEMOS[",
        )
        for source in app_sources:
            for symbol in forbidden:
                self.assertNotIn(symbol, source)

    def test_cmake_stays_purely_offline(self) -> None:
        for src in (
            "main.c",
            "passport_quotes.c",
            "passport_logic.c",
            "passport_storage.c",
            "passport_ui.c",
        ):
            self.assertIn(f'"{src}"', self.cmake)
        for forbidden in ("esp_wifi", "bt", "demo_wifi.c", "demo_ble.c"):
            self.assertNotIn(forbidden, self.cmake)

    def test_exact_four_habits_and_365_quotes_array(self) -> None:
        for habit in (
            "Homework checked",
            "Reading 30 min",
            "Piano practice",
            "Chinese 10 chars",
        ):
            self.assertIn(f'"{habit}"', self.logic_c)

        match = re.search(
            r"const\s+char\s*\*quotes\[365\]\s*=\s*\{(.*?)\};",
            self.quotes_c,
            re.DOTALL,
        )
        self.assertIsNotNone(match)
        entries = re.findall(r'"([^"]+)"', match.group(1))
        self.assertEqual(len(entries), 365)
        self.assertEqual(entries[0], "Well begun is half done.")
        self.assertEqual(entries[17], "Today\u2019s effort is tomorrow\u2019s ease.")
        self.assertEqual(entries[-1], "A little each day is enough.")

    def test_harrow_palette_and_required_ui_copy(self) -> None:
        self.assertIn("0x0A1F44u", self.ui_c)
        self.assertIn("0xD4AF37u", self.ui_c)
        for copy in (
            "Daniel's Passport",
            "Done",
            "Skip",
            "Skip today",
            "Back",
            "All done today.",
            "Set Date",
            "Edit Habit Names",
            "Clear a Day's Mistake",
        ):
            self.assertIn(f'"{copy}"', self.ui_c + self.logic_h)

    def test_dual_slot_nvs_and_60_plus_day_retention(self) -> None:
        history_days = int(
            re.search(r"#define\s+PASSPORT_HISTORY_DAYS\s+(\d+)", self.logic_h).group(1)
        )
        self.assertGreaterEqual(history_days, 60)
        self.assertIn('"slot_a"', self.storage_c)
        self.assertIn('"slot_b"', self.storage_c)
        self.assertIn("nvs_commit(", self.storage_c)
        self.assertIn("passport_pick_newest_slot(", self.storage_c)

        # Verify bitwise IEEE CRC-32 matches standard zlib.crc32
        self.assertIn("0xEDB88320u", self.logic_c)
        sample = b"DanielsPassport-HarrowHK"
        crc = 0xFFFFFFFF
        for byte in sample:
            crc ^= byte
            for _ in range(8):
                mask = -(crc & 1) & 0xFFFFFFFF
                crc = (crc >> 1) ^ (0xEDB88320 & mask)
        self.assertEqual((~crc) & 0xFFFFFFFF, zlib.crc32(sample) & 0xFFFFFFFF)

    def test_runtime_invariants_and_rounded_corner_geometry(self) -> None:
        on_key_match = re.search(r"static void on_key\b[^{]*\{(.*?)\n\}", self.main_c, re.DOTALL)
        self.assertIsNotNone(on_key_match)
        on_key_body = on_key_match.group(1)
        self.assertIn("xQueueSend(", on_key_body)
        self.assertNotIn("bsp_lvgl_lock", on_key_body)
        self.assertNotIn("nvs_", on_key_body)

        # Top-right battery SOC integration with -1 graceful hide
        self.assertIn("bsp_battery_soc()", self.ui_c)
        self.assertIn("LV_OBJ_FLAG_HIDDEN", self.ui_c)

        # Header crest (x=18) and battery tip (x=214+2-1=215) at y=16..27 fit inside r=30 corners
        for y in (16, 27):
            x1, x2 = rounded_row_span(y)
            self.assertGreaterEqual(18, x1)
            self.assertLessEqual(215, x2)

        # Bottom quote / footer (x=20..219, y=255..295) fits inside r=30 bottom corners
        for y in (255, 295):
            x1, x2 = rounded_row_span(y)
            self.assertGreaterEqual(20, x1)
            self.assertLessEqual(219, x2)


if __name__ == "__main__":
    unittest.main()
