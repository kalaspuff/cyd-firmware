#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.11"
# dependencies = ["anyascii==0.3.3"]
# ///
"""Turn the official 40C3 schedule into the small binary file the device reads.

    uv run tools/schedule/build.py                       # download, update data/ and src/schedule/
    uv run tools/schedule/build.py --input schedule.json # the same from a file
    uv run tools/schedule/build.py --out new.bin --previous old.bin

It holds the talks in LANGUAGE and those in ALSO, below, not all that take place. The format is
described in src/schedule/schedule.h. Nothing is written when the input
looks broken (exit status 1). When the talks are those of the previous file, that file is
written again byte for byte, so its "updated" time tells when the talks last changed.
"""

import argparse
import json
import os
import re
import struct
import sys
import time
import unicodedata
import urllib.request
import zlib
from collections import Counter, namedtuple
from datetime import datetime, timedelta
from pathlib import Path

from anyascii import anyascii

URL = "https://api.events.ccc.de/congress/2026/schedule.json"
ROOT = Path(__file__).resolve().parents[2]
ROOMS = ["access", "distribute", "fork", "inspect", "modify"]

# The device shows the talks of the five halls in this language, and these ones whatever theirs is.
LANGUAGE = "en"
ALSO = {
    "67fc59ed-a487-5e7c-97bf-1a508a460e10": "40C3: Opening Ceremony",
    "1dffd455-0f94-5180-9251-53674f1aba63": "Hacker Jeopardy",
    "580d3ef0-eb55-5a27-acb8-9670d3317519": "Security Nightmares",
    "9d805730-9787-51ac-a646-d85f53de3d3b": "40C3: Closing Ceremony",
}

MAGIC, VERSION = b"40C3", 1
HEADER = struct.Struct("<4sHHIIHH")  # magic, version, talks, file size, updated, tracks, string bytes
TRACK = struct.Struct("<HB")  # name offset, name bytes
TALK = struct.Struct("<IIHHBBBB2s")  # start, end, title and speakers offsets, their bytes, room, track, language
NO_TRACK = 255

# The limits below are the reader's too (src/schedule/schedule.h).
MAX_FILE, MAX_TALKS, MAX_TRACKS, MAX_TEXT = 60 * 1024, 1000, 32, 255
EVENT_BEGIN = int(datetime.fromisoformat("2026-12-27T00:00:00+01:00").timestamp())
EVENT_END = int(datetime.fromisoformat("2026-12-31T06:00:00+01:00").timestamp())
MAX_DURATION = 12 * 3600

# What makes a schedule too small to be true. On December 25th there were 205 talks, 38 or more in
# each hall; 129 of them were in English, 24 or more in each hall.
MIN_TALKS, MIN_ROOM_TALKS = 150, 20  # in all languages
MIN_CHOSEN, MIN_ROOM_CHOSEN = 90, 10  # in LANGUAGE
MIN_SHARE, MIN_ROOM_SHARE = 0.85, 0.6  # of those in LANGUAGE in the previous file
MAX_DOWNLOAD = 32 * 1024 * 1024

Talk = namedtuple("Talk", "room start end title speakers language track")


class Refused(Exception):
    """The input looks broken, so nothing may be written."""


# --- Text ---------------------------------------------------------------------------------

PUNCTUATION = "–—‘’‚“”„†‡•…‰‹›€™"
REPLACE = str.maketrans({
    "‐": "-", "‑": "-", "‒": "–", "―": "—", "−": "-", "′": "'", "″": '"', "‛": "‘", "‟": "“",
    "→": "->", "←": "<-", "↔": "<->", "⇒": "=>", "≤": "<=", "≥": ">=", "≠": "!=", "≈": "~",
    "ẞ": "SS",
})


def allowed(c):
    """Whether the device's fonts are expected to have it."""
    return " " <= c <= "~" or "\u00a1" <= c <= "\u017f" and c != "\u00ad" or c in PUNCTUATION


def replace(c):
    if allowed(c):
        return c
    category = unicodedata.category(c)
    if category[0] in "ZC" and category not in ("Cf", "Co", "Cn"):
        return " "  # spaces of any width, line breaks and other control characters
    if category[0] in "MC" or category in ("So", "Sk"):
        return ""  # emoji and their modifiers, zero-width characters, stray accents
    plain = "".join(x for x in unicodedata.normalize("NFKD", c) if not unicodedata.combining(x))
    if plain and all(map(allowed, plain)):
        return plain
    return anyascii(c)


def clean(text):
    text = unicodedata.normalize("NFC", text).translate(REPLACE)
    text = " ".join("".join(map(replace, text)).split())
    if len(text.encode()) > MAX_TEXT:
        text = text.encode()[: MAX_TEXT - 3].decode(errors="ignore").rstrip() + "…"
    return text


# --- Reading the official schedule ----------------------------------------------------------


def download(url):
    if not url.startswith("https://"):
        raise Refused("only https:// addresses are downloaded")
    request = urllib.request.Request(url, headers={"User-Agent": "schedule-builder/1"})
    for attempt in range(4):
        if attempt:
            time.sleep(5 * attempt)
        try:
            with urllib.request.urlopen(request, timeout=60) as response:
                data = response.read(MAX_DOWNLOAD + 1)
            if len(data) > MAX_DOWNLOAD:
                raise Refused(f"the download is larger than {MAX_DOWNLOAD} bytes")
            return data
        except OSError as error:
            print(f"Download attempt {attempt + 1} failed: {error}", file=sys.stderr)
    raise Refused(f"could not download {url}")


def parse_talk(room, event):
    title = clean(event["title"])
    if not title:
        # A title of nothing but emoji still says something: ":rocket:".
        title = clean(anyascii(event["title"]))
    if not title:
        raise Refused(f"a talk in {room} has no title: {event.get('guid')}")
    start = datetime.fromisoformat(event["date"])
    if start.tzinfo is None:
        raise Refused(f"the start of {title!r} has no time zone: {event['date']}")
    match = re.fullmatch(r"(?:(\d+):)?(\d{1,2}):(\d{2})", event["duration"])
    if not match:
        raise Refused(f"the duration of {title!r} is not a time: {event['duration']!r}")
    days, hours, minutes = (int(x or 0) for x in match.groups())
    end = start + timedelta(days=days, hours=hours, minutes=minutes)
    if event.get("end") and datetime.fromisoformat(event["end"]) != end:
        print(f"Warning: {title!r} says it ends at {event['end']}, but its duration says {end}", file=sys.stderr)
    start, end = int(start.timestamp()), int(end.timestamp())
    if not (EVENT_BEGIN <= start < end <= EVENT_END and end - start <= MAX_DURATION):
        raise Refused(f"{title!r} in {room} is outside the event or lasts too long: {event['date']}, {event['duration']}")
    names = [clean(p.get("public_name") or p.get("name") or "") for p in event.get("persons") or []]
    language = (event.get("language") or "").lower()[:2]
    return Talk(
        room=ROOMS.index(room), start=start, end=end, title=title,
        speakers=clean(", ".join(filter(None, names))),
        language=language if re.fullmatch("[a-z]{2}", language) else "",
        track=clean(event.get("track") or ""),
    )


def parse(data):
    """All talks of the five halls, by guid."""
    try:
        days = json.loads(data)["schedule"]["conference"]["days"]
        talks = {}
        for day in days:
            for name, events in day["rooms"].items():
                room = name.strip().lower()
                if room not in ROOMS:
                    continue
                for event in events:
                    if event["guid"] in talks:
                        raise Refused(f"the talk {event['guid']} is listed twice")
                    talks[event["guid"]] = parse_talk(room, event)
    except (KeyError, TypeError, ValueError, AttributeError, OverflowError) as error:
        raise Refused(f"this is not the schedule as we know it: {type(error).__name__}: {error}") from error
    return talks


def check(talks, previous, least_talks, least_in_room, what):
    """Refuse talks that are too few to be true, also next to the previous ones."""
    count, before = Counter(t.room for t in talks), Counter(t.room for t in previous)
    for room, name in enumerate(ROOMS):
        least = max(least_in_room, MIN_ROOM_SHARE * before[room])
        if count[room] < least:
            raise Refused(f"{name} has only {count[room]} {what}, and had {before[room]} before (least: {least:.0f})"
                          if previous else f"{name} has only {count[room]} {what} (least: {least:.0f})")
    least = max(least_talks, MIN_SHARE * len(previous))
    if len(talks) < least:
        raise Refused(f"there are only {len(talks)} {what}, and were {len(previous)} before (least: {least:.0f})"
                      if previous else f"there are only {len(talks)} {what} (least: {least:.0f})")


def choose(talks, previous):
    """The talks for the device, sorted by room and time, once all of them look right.

    A file holds no guids, and older ones hold the talks in all languages. So what is compared with
    the previous file is the talks in LANGUAGE, which every file has; those in ALSO only get a warning.
    """
    for room, name in enumerate(ROOMS):
        if not any(t.room == room for t in talks.values()):
            raise Refused(f"the room {name} is missing")
    check(talks.values(), [], MIN_TALKS, MIN_ROOM_TALKS, "talks in all languages")
    spoken = [t for t in talks.values() if t.language == LANGUAGE]
    check(spoken, [t for t in previous if t.language == LANGUAGE], MIN_CHOSEN, MIN_ROOM_CHOSEN, f"talks in {LANGUAGE!r}")
    for guid, title in ALSO.items():
        if guid not in talks:
            print(f"Warning: {title!r} ({guid}) is not in the schedule any more", file=sys.stderr)
    return sorted(t for guid, t in talks.items() if t.language == LANGUAGE or guid in ALSO)


# --- The binary file --------------------------------------------------------------------------


def encode(talks, updated):
    strings, offsets = bytearray(), {}

    def put(text):
        raw = text.encode()
        if raw not in offsets:
            offsets[raw] = len(strings)
            strings.extend(raw)
        return offsets[raw], len(raw)

    tracks = sorted({t.track for t in talks if t.track})
    if len(tracks) > MAX_TRACKS or len(talks) > MAX_TALKS:
        raise Refused(f"{len(talks)} talks in {len(tracks)} tracks are more than the file can hold")
    body = b"".join(TRACK.pack(*put(t)) for t in tracks)
    for t in talks:
        title, title_size = put(t.title)
        speakers, speakers_size = put(t.speakers) if t.speakers else (0, 0)
        track = tracks.index(t.track) if t.track else NO_TRACK
        body += TALK.pack(t.start, t.end, title, speakers, title_size, speakers_size, t.room, track, t.language.encode())
        if len(strings) > MAX_FILE:
            break
    size = HEADER.size + len(body) + len(strings) + 4
    if size > MAX_FILE:
        raise Refused(f"the file would be larger than {MAX_FILE} bytes")
    data = HEADER.pack(MAGIC, VERSION, len(talks), size, updated, len(tracks), len(strings)) + body + strings
    return data + struct.pack("<I", zlib.crc32(data))


def decode(data):
    """The updated time and talks of a file; ValueError when it isn't one."""
    try:
        magic, version, talk_count, size, updated, track_count, string_size = HEADER.unpack_from(data)
        if magic != MAGIC or version != VERSION:
            raise ValueError("it has another format or version")
        at = HEADER.size + track_count * TRACK.size + talk_count * TALK.size
        if size != len(data) or size != at + string_size + 4:
            raise ValueError("its size is wrong")
        if struct.unpack("<I", data[-4:])[0] != zlib.crc32(data[:-4]):
            raise ValueError("its checksum is wrong")

        def text(offset, length):
            return data[at + offset : at + offset + length].decode()

        tracks = [text(*TRACK.unpack_from(data, HEADER.size + i * TRACK.size)) for i in range(track_count)]
        talks = []
        for i in range(talk_count):
            start, end, title, speakers, title_size, speakers_size, room, track, language = TALK.unpack_from(
                data, HEADER.size + track_count * TRACK.size + i * TALK.size)
            talks.append(Talk(room, start, end, text(title, title_size), text(speakers, speakers_size),
                              language.decode().strip("\0"), "" if track == NO_TRACK else tracks[track]))
        return updated, talks
    except (struct.error, IndexError, UnicodeDecodeError) as error:
        raise ValueError(str(error)) from error


def differences(old, new):
    """One line for each talk that came, went or changed."""
    def when(t):
        start = datetime.fromtimestamp(t.start, tz=datetime.fromisoformat("2026-12-27T00:00:00+01:00").tzinfo)
        return f"{ROOMS[t.room]} {start:%b %d %H:%M}"

    gone, come = [t for t in old if t not in new], [t for t in new if t not in old]
    for t in list(come):
        # The same talk is the one of the same title, or else in the same room at the same time.
        match = next((o for o in gone if o.title == t.title), None) or next(
            (o for o in gone if (o.room, o.start) == (t.room, t.start)), None)
        if not match:
            continue
        gone.remove(match)
        come.remove(t)
        changes = []
        if (match.room, match.start) != (t.room, t.start):
            changes.append(f"moved from {when(match)}")
        if match.end - match.start != t.end - t.start:
            changes.append(f"{(match.end - match.start) // 60} -> {(t.end - t.start) // 60} minutes")
        changes += [f"{f}: {getattr(match, f)!r} -> {getattr(t, f)!r}"
                    for f in ("title", "speakers", "language", "track") if getattr(match, f) != getattr(t, f)]
        yield f"~ {when(t)} {t.title}: {'; '.join(changes)}"
    yield from (f"- {when(t)} {t.title}" for t in gone)
    yield from (f"+ {when(t)} {t.title}" for t in come)


def cpp(data):
    lines = "".join("    " + "".join(f"{b}," for b in data[i : i + 32]) + "\n" for i in range(0, len(data), 32))
    return (
        "// Generated by tools/schedule/build.py from the official schedule: don't edit.\n"
        "// The same bytes as data/schedule.bin.\n"
        '#include "schedule_data.h"\n\n'
        "namespace schedule {\n\n"
        f"const size_t kBuiltInSize = {len(data)};\n"
        f"const uint8_t kBuiltIn[{len(data)}] = {{\n{lines}}};\n\n"
        "}  // namespace schedule\n"
    )


def write(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(path.name + ".tmp")
    temporary.write_bytes(data)
    os.replace(temporary, path)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--input", type=Path, help="read this JSON file instead of downloading it")
    parser.add_argument("--url", default=URL)
    parser.add_argument("--out", type=Path, help="write only this binary file, not data/ and src/schedule/")
    parser.add_argument("--previous", type=Path, help="the file to compare with (default: the one to be replaced)")
    args = parser.parse_args()
    out = args.out or ROOT / "data/schedule.bin"
    previous_path = args.previous or out

    try:
        previous_data, updated, previous = None, 0, []
        if previous_path.exists():
            try:
                previous_data = previous_path.read_bytes()
                updated, previous = decode(previous_data)
            except ValueError as error:
                print(f"Warning: {previous_path} is not usable, so there is nothing to compare with: {error}", file=sys.stderr)
                previous_data = None
        elif args.previous:
            raise Refused(f"{previous_path} does not exist")

        source = args.input.read_bytes() if args.input else download(args.url)
        print(f"Read {len(source)} bytes from {args.input or args.url}")
        everything = parse(source)
        talks = choose(everything, previous)
        print(f"Chose {len(talks)} of the {len(everything)} talks: those in {LANGUAGE!r}, and "
              f"{sum(t.language != LANGUAGE for t in talks)} others")
        if previous_data and encode(talks, updated) == previous_data:
            data = previous_data
            print(f"No change: the {len(talks)} talks are the same as in {previous_path}, "
                  f"which was updated {datetime.fromtimestamp(updated).astimezone():%Y-%m-%d %H:%M %Z}.")
        else:
            data = encode(talks, max(int(time.time()), updated + 1))
            if previous_data:
                lines = list(differences(previous, talks))
                print(f"Changed: {len(lines)} of the talks differ from {previous_path}" if lines
                      else "Changed: the talks are the same, but they are written differently")
                print("\n".join(lines))
    except (Refused, OSError) as error:
        print(f"REFUSED, nothing written: {error}", file=sys.stderr)
        return 1

    write(out, data)
    if not args.out:
        write(ROOT / "src/schedule/schedule_data.cpp", cpp(data).encode())
    rooms = Counter(t.room for t in talks)
    print(f"Wrote {out}: {len(data)} bytes, {len(talks)} talks ("
          + ", ".join(f"{name} {rooms[i]}" for i, name in enumerate(ROOMS)) + ")")
    return 0


if __name__ == "__main__":
    sys.exit(main())
