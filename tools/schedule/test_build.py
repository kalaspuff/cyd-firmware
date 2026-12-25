#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.11"
# dependencies = ["anyascii==0.3.3"]
# ///
"""Tests for build.py, on a made-up schedule: uv run tools/schedule/test_build.py"""

import copy
import json
import subprocess
import sys
import tempfile
import time
import unittest
from collections import Counter
from datetime import datetime, timedelta
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).parent))
import build


def example():
    """40 talks in each hall, 10 a day, the last 3 of them in German, and one somewhere else.

    The last talks in access are the four in ALSO, one a day: 144 talks are chosen, 140 of them in English."""
    days, also = [], list(build.ALSO)
    for d in range(4):
        rooms = {}
        for room in build.ROOMS:
            rooms[room] = []
            for i in range(10):
                start = datetime.fromisoformat("2026-12-27T11:00:00+01:00") + timedelta(days=d, hours=i)
                rooms[room].append({
                    "guid": also[d] if (room, i) == ("access", 9) else f"{room}-{d}-{i}", "date": start.isoformat(), "duration": "00:40",
                    "end": (start + timedelta(minutes=40)).isoformat(), "title": f"Talk {d}.{i} in {room}",
                    "language": "en" if i < 7 else "de", "track": "Science", "persons": [{"public_name": "Ada"}, {"name": "Grace"}],
                })
        rooms["Elsewhere"] = [{"guid": f"other-{d}", "title": None}]
        days.append({"index": d + 1, "rooms": rooms})
    return {"schedule": {"conference": {"days": days}}}


class BuildTest(unittest.TestCase):
    def setUp(self):
        self.data = example()
        self.rooms = self.data["schedule"]["conference"]["days"][0]["rooms"]
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.input, self.out = Path(directory.name, "in.json"), Path(directory.name, "out.bin")

    def run_build(self, data=None):
        self.input.write_text(data if isinstance(data, str) else json.dumps(data or self.data))
        return subprocess.run([sys.executable, build.__file__, "--input", self.input, "--out", self.out],
                              capture_output=True, text=True)

    def assert_refused(self, reason, data=None):
        """With a good file in place, the build fails and leaves that file alone."""
        self.assertEqual(self.run_build(example()).returncode, 0)
        before = self.out.read_bytes()
        result = self.run_build(data)
        self.assertEqual(result.returncode, 1, result.stdout)
        self.assertIn("REFUSED", result.stderr)
        self.assertIn(reason, result.stderr)
        self.assertEqual(self.out.read_bytes(), before)

    def test_round_trip(self):
        talks = build.parse(json.dumps(self.data))
        self.assertEqual(len(talks), 200)
        talks = build.choose(talks, [])
        self.assertEqual(Counter(t.language for t in talks), {"en": 140, "de": 4})
        self.assertEqual({t.room for t in talks if t.language == "de"}, {build.ROOMS.index("access")})
        self.assertEqual(talks[0].speakers, "Ada, Grace")
        self.assertEqual(build.decode(build.encode(talks, 7)), (7, talks))

    def test_unchanged_talks_keep_the_file(self):
        self.run_build()
        updated, talks = build.decode(self.out.read_bytes())
        old = build.encode(talks, updated - 1000)
        self.out.write_bytes(old)
        self.rooms["access"][0]["abstract"] = "Something the device doesn't show"
        self.assertIn("No change", self.run_build().stdout)
        self.assertEqual(self.out.read_bytes(), old)

    def test_a_file_with_all_languages_is_replaced(self):
        """The first files held every talk: the choice must not look like talks gone missing."""
        everything = sorted(build.parse(json.dumps(self.data)).values())
        updated = int(time.time()) + 1000  # later than now: the new file must count as newer still
        self.out.write_bytes(build.encode(everything, updated))
        result = self.run_build()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("Chose 144 of the 200 talks: those in 'en', and 4 others", result.stdout)
        self.assertIn("Changed: 56 of", result.stdout)
        new_updated, talks = build.decode(self.out.read_bytes())
        self.assertEqual(len(talks), 144)
        self.assertGreater(new_updated, updated)
        self.assertIn("No change", self.run_build().stdout)

    def test_a_missing_exception_is_only_a_warning(self):
        self.run_build()
        del self.rooms["access"][9]
        result = self.run_build()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("Warning: '40C3: Opening Ceremony'", result.stderr)
        self.assertEqual(len(build.decode(self.out.read_bytes())[1]), 143)

    def test_changes_are_listed(self):
        self.run_build()
        updated = build.decode(self.out.read_bytes())[0]
        self.rooms["fork"][0].update(title="New title", duration="00:50", end=None)
        self.rooms["modify"][1]["date"] = "2026-12-27T12:05:00+01:00"
        del self.rooms["inspect"][2]
        output = self.run_build().stdout
        self.assertIn("Changed: 3 of", output)
        self.assertIn("~ fork Dec 27 11:00 New title: 40 -> 50 minutes; title: 'Talk 0.0 in fork' -> 'New title'", output)
        self.assertIn("~ modify Dec 27 12:05 Talk 0.1 in modify: moved from modify Dec 27 12:00", output)
        self.assertIn("- inspect Dec 27 13:00", output)
        self.assertGreater(build.decode(self.out.read_bytes())[0], updated)

    def test_refuses_broken_input(self):
        self.assert_refused("not the schedule", "<html>Bad gateway</html>")
        self.assert_refused("not the schedule", "{}")
        self.assert_refused("not the schedule", "[]")

        def broken(change):
            data = copy.deepcopy(self.data)
            change(data["schedule"]["conference"]["days"])
            return data

        self.assert_refused("fork is missing", broken(lambda days: [d["rooms"].pop("fork") for d in days]))
        self.assert_refused("fork has only 14 talks in 'en', and had 28", broken(lambda days: [d["rooms"].pop("fork") for d in days[:2]]))
        self.assert_refused("only 105 talks in 'en', and were 140", broken(lambda days: days.pop()))
        self.assert_refused("fork has only 10 talks in all", broken(lambda days: [d["rooms"].pop("fork") for d in days[:3]]))

        def speak(language, rooms=build.ROOMS):
            """Every talk in these rooms in this language; None: without the field."""
            def change(days):
                for event in (e for d in days for r in rooms for e in d["rooms"][r]):
                    event.pop("language") if language is None else event.update(language=language)
            return broken(change)

        self.assert_refused("access has only 0 talks in 'en'", speak(None))
        self.assert_refused("access has only 0 talks in 'en'", speak(""))
        self.assert_refused("access has only 0 talks in 'en'", speak("de"))
        self.assert_refused("modify has only 0 talks in 'en'", speak("de", ["modify"]))
        talk = lambda days: days[0]["rooms"]["access"][0]
        self.assert_refused("outside", broken(lambda days: talk(days).update(date="2025-12-27T11:00:00+01:00")))
        self.assert_refused("outside", broken(lambda days: talk(days).update(date="2026-12-31T05:50:00+01:00")))
        self.assert_refused("outside", broken(lambda days: talk(days).update(duration="00:00")))
        self.assert_refused("outside", broken(lambda days: talk(days).update(duration="13:00")))
        self.assert_refused("time zone", broken(lambda days: talk(days).update(date="2026-12-27T11:00:00")))
        self.assert_refused("not a time", broken(lambda days: talk(days).update(duration="soon")))
        self.assert_refused("no title", broken(lambda days: talk(days).update(title=" ")))
        self.assert_refused("not the schedule", broken(lambda days: talk(days).update(title=None)))
        self.assert_refused("listed twice", broken(lambda days: talk(days).update(guid="access-0-1")))

    def test_a_broken_previous_file_is_replaced(self):
        self.out.write_bytes(b"40C3 but no schedule")
        self.assertEqual(self.run_build().returncode, 0)
        self.assertEqual(len(build.decode(self.out.read_bytes())[1]), 144)

    def test_clean(self):
        for text, expected in {
            "  two\n spaces\u00a0here\u2003": "two spaces here",
            "u\u0308ber „Straße“ – 5 €…": "über „Straße“ – 5 €…",
            "Łódź, Çelik, Ğ, ő": "Łódź, Çelik, Ğ, ő",
            "Ștefan Nguyễn": "Stefan Nguyen",
            "Владимир, Αθηνά": "Vladimir, Athina",
            "zero\u200bwidth soft\u00adhyphen": "zerowidth softhyphen",
            "non\u2011breaking → x ≤ 2": "non-breaking -> x <= 2",
            "ﬁne ｆｕｌｌ": "fine full",
            "rocket 🚀 heart ❤️ family 👩‍👧": "rocket heart family",
            "\u202eevil\x07": "evil",
        }.items():
            self.assertEqual(build.clean(text), expected)
        long = build.clean("ä" * 200)
        self.assertEqual(long, "ä" * 126 + "…")
        self.assertTrue(all(all(map(build.allowed, build.replace(chr(c)))) for c in range(0x11000) if not 0xD800 <= c < 0xE000))

    def test_only_emoji(self):
        self.rooms["access"][0]["title"] = "🚀"
        self.assertTrue(any(t.title == ":rocket:" for t in build.parse(json.dumps(self.data)).values()))


if __name__ == "__main__":
    unittest.main()
