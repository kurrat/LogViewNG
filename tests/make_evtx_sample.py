#!/usr/bin/env python3
"""Writes tests/samples/eventlog.evtx: a small Windows event log of made-up events.

    python tests/make_evtx_sample.py

The file is built by hand, byte by byte, so that the sample holds no event of a
real machine. It uses what real logs use: two chunks (the later one first in
the file, as in a log that has wrapped around), names and templates stored once
per chunk and referred to by offset, a template inside a value (how classic
events carry their strings), and an event written out of the order of its time.
"""
import datetime
import struct
import zlib
from pathlib import Path

CHUNK = 65536
NS = "http://schemas.microsoft.com/win/2004/08/events/event"

# value types
STRING, UINT8, UINT16, UINT32, BINARY, FILETIME, HEX64, BINXML = 0x01, 0x04, 0x06, 0x08, 0x0E, 0x11, 0x15, 0x21


def filetime(text):
    t = datetime.datetime.strptime(text, "%Y-%m-%d %H:%M:%S.%f").replace(tzinfo=datetime.timezone.utc)
    return int((t - datetime.datetime(1601, 1, 1, tzinfo=datetime.timezone.utc)).total_seconds() * 1000 + 0.5) * 10000


class Chunk:
    def __init__(self):
        self.b = bytearray(CHUNK)
        self.pos = 512
        self.names = {}
        self.templates = {}
        self.records = []  # (id, offset)

    def put(self, fmt, *v):
        struct.pack_into("<" + fmt, self.b, self.pos, *v)
        self.pos += struct.calcsize("<" + fmt)

    def patch32(self, at, v):
        struct.pack_into("<I", self.b, at, v)

    def utf16(self, s):
        raw = s.encode("utf-16-le")
        self.b[self.pos:self.pos + len(raw)] = raw
        self.pos += len(raw)

    def name(self, s):
        """An offset to the name; the name itself follows the first time."""
        if s in self.names:
            self.put("I", self.names[s])
            return
        self.put("I", self.pos + 4)
        at = self.pos
        self.names[s] = at
        h = 0
        for ch in s:
            h = (h * 65599 + ord(ch)) & 0xFFFFFFFF
        self.put("IHH", 0, h & 0xFFFF, len(s))
        self.utf16(s)
        self.put("H", 0)
        slot = 128 + 4 * ((h & 0xFFFF) % 64)  # the chunk's table of names
        if struct.unpack_from("<I", self.b, slot)[0] == 0:
            self.patch32(slot, at)

    def element(self, name, attrs=(), children=None):
        self.put("BH", 0x41 if attrs else 0x01, 0xFFFF)
        size_at = self.pos
        self.put("I", 0)
        self.name(name)
        if attrs:
            list_at = self.pos
            self.put("I", 0)
            for i, (aname, value) in enumerate(attrs):
                self.put("B", 0x46 if i + 1 < len(attrs) else 0x06)
                self.name(aname)
                value(self)
            self.patch32(list_at, self.pos - list_at - 4)
        if children is None:
            self.put("B", 0x03)
        else:
            self.put("B", 0x02)
            for child in children:
                child(self)
            self.put("B", 0x04)
        self.patch32(size_at, self.pos - size_at - 4)

    def template(self, key, body, values):
        """A template instance; the template itself follows the first time."""
        tid = 0x1000 + sum(key.encode())
        self.put("BBI", 0x0C, 1, tid)
        if key in self.templates:
            self.put("I", self.templates[key])
        else:
            self.put("I", self.pos + 4)
            at = self.pos
            self.templates[key] = at
            self.put("I", 0)
            self.put("I", tid)
            self.b[self.pos:self.pos + 12] = bytes(range(1, 13))  # the rest of its GUID
            self.pos += 12
            size_at = self.pos
            self.put("I", 0)
            self.put("BBBB", 0x0F, 1, 1, 0)
            body(self)
            self.put("B", 0x00)
            self.patch32(size_at, self.pos - size_at - 4)
            slot = 384 + 4 * (tid % 32)  # the chunk's table of templates
            if struct.unpack_from("<I", self.b, slot)[0] == 0:
                self.patch32(slot, at)
        self.put("I", len(values))
        table = self.pos
        self.pos += 4 * len(values)
        for i, (vtype, write) in enumerate(values):
            start = self.pos
            write(self)
            struct.pack_into("<HBB", self.b, table + 4 * i, self.pos - start, vtype, 0)

    def record(self, rec_id, when, write):
        start = self.pos
        self.put("IIQQ", 0x00002A2A, 0, rec_id, filetime(when))
        self.put("BBBB", 0x0F, 1, 1, 0)
        write(self)
        self.pos += -(self.pos + 4 - start) % 8
        size = self.pos + 4 - start
        self.put("I", size)
        self.patch32(start + 4, size)
        self.records.append((rec_id, start))

    def finish(self):
        first, last = self.records[0][0], self.records[-1][0]
        struct.pack_into("<8sQQQQIII", self.b, 0, b"ElfChnk\0", first, last, first, last, 128,
                         self.records[-1][1], self.pos)
        self.patch32(52, zlib.crc32(self.b[512:self.pos]))
        self.patch32(120, 1)
        self.patch32(124, zlib.crc32(bytes(self.b[0:120]) + bytes(self.b[128:512])))
        return bytes(self.b)


def text(s):
    def write(c):
        c.put("BBH", 0x05, STRING, len(s))
        c.utf16(s)
    return write


def sub(index, vtype, optional=False):
    return lambda c: c.put("BHB", 0x0E if optional else 0x0D, index, vtype)


def el(name, attrs=(), children=None):
    return lambda c: c.element(name, attrs, children)


def s(value):
    return STRING, lambda c: c.utf16(value)


def num(fmt, vtype, value):
    return vtype, lambda c: c.put(fmt, value)


def system():
    """<System> with the values 0 … 6."""
    return el("System", children=[
        el("Provider", attrs=[("Name", sub(0, STRING))]),
        el("EventID", children=[sub(1, UINT16)]),
        el("Level", children=[sub(2, UINT8)]),
        el("Keywords", children=[sub(3, HEX64)]),
        el("TimeCreated", attrs=[("SystemTime", sub(4, FILETIME))]),
        el("Channel", children=[sub(5, STRING)]),
        el("Computer", children=[sub(6, STRING)]),
    ])


def named_event(c):
    """An event with two named values (how manifest-based providers log)."""
    c.element("Event", attrs=[("xmlns", text(NS))], children=[
        system(),
        el("EventData", children=[
            el("Data", attrs=[("Name", text("Unit"))], children=[sub(7, STRING)]),
            el("Data", attrs=[("Name", text("Count"))], children=[sub(8, UINT32)]),
        ]),
    ])


def classic_event(c):
    """An event whose data is a document of its own (how classic events log)."""
    c.element("Event", attrs=[("xmlns", text(NS))], children=[system(), sub(7, BINXML, optional=True)])


def classic_data(c):
    c.element("EventData", children=[
        el("Data", children=[sub(0, STRING)]),
        el("Data", children=[sub(1, STRING)]),
        el("Binary", children=[sub(2, BINARY, optional=True)]),
    ])


def system_values(provider, event_id, level, when, keywords=0x8000000000000000):
    return [s(provider), num("H", UINT16, event_id), num("B", UINT8, level), num("Q", HEX64, keywords),
            num("Q", FILETIME, filetime(when)), s("Application"), s("DEMO-PC")]


def named(c, rec_id, provider, event_id, level, when, unit, count, **kw):
    values = system_values(provider, event_id, level, when, **kw) + [s(unit), num("I", UINT32, count)]
    c.record(rec_id, when, lambda c: c.template("named", named_event, values))


def classic(c, rec_id, provider, event_id, level, when, first, second):
    def data(c):
        c.put("BBBB", 0x0F, 1, 1, 0)
        c.template("data", classic_data, [s(first), s(second), (BINARY, lambda c: None)])
    values = system_values(provider, event_id, level, when) + [(BINXML, data)]
    c.record(rec_id, when, lambda c: c.template("classic", classic_event, values))


def main():
    a = Chunk()
    named(a, 1, "Demo-PumpService", 100, 4, "2026-01-15 09:00:01.250", "Pump 1", 250)
    classic(a, 2, "Microsoft-Windows-Demo-Scheduler", 201, 3, "2026-01-15 09:00:02.500",
            "Queue length 4 above threshold", "(NULL)")
    # Written after the warning, but it happened before it.
    named(a, 3, "Demo-PumpService", 101, 2, "2026-01-15 09:00:02.125", "Pump 2", 0)

    b = Chunk()
    # An audit failure: no level, the keyword says it.
    named(b, 4, "Demo-Security", 4625, 0, "2026-01-15 09:00:03.000", "anna", 3, keywords=0x8010000000000000)
    classic(b, 5, "Demo-PumpService", 102, 4, "2026-01-15 09:00:04.750",
            "Dispensed 250 \u00b5l\r\n\tinto plate 7", "done")

    chunks = [b.finish(), a.finish()]  # the later chunk first: the log has wrapped around
    head = bytearray(4096)
    struct.pack_into("<8sQQQIHHHH", head, 0, b"ElfFile\0", 0, len(chunks) - 1, 6, 128, 1, 3, 4096, len(chunks))
    struct.pack_into("<I", head, 124, zlib.crc32(bytes(head[:120])))
    out = Path(__file__).resolve().parent / "samples" / "eventlog.evtx"
    out.write_bytes(bytes(head) + b"".join(chunks))
    print(out, out.stat().st_size, "bytes")


if __name__ == "__main__":
    main()
