"""Pack the corridor-traces text output for the offline viewer (Python standard library)."""
import base64
import gzip
import json
import sys
from array import array
from pathlib import Path


def pack(source):
    terrain, cases, frames = [], [], []
    guides = {}
    for line in source:
        tag, *rest = line.split()
        if tag == "map":
            terrain.append(rest[0])
        elif tag in ("plan", "side"):
            guides[tag] = list(map(float, rest))
        elif tag == "case":
            delay, foot, fork, decision, motion = map(int, rest[:5])
            if delay * 2 + foot != len(cases) or len(frames) != 1321 or len(guides) != 2:
                raise ValueError("Incomplete or out-of-order run")
            # Column-wise deltas preserve every tick and compress stationary stretches.
            deltas = array("h")
            for column in zip(*frames):
                previous = 0
                for value in column:
                    deltas.append(value - previous)
                    previous = value
            if sys.byteorder != "little":
                deltas.byteswap()
            data = gzip.compress(deltas.tobytes(), mtime=0)
            cases.append(dict(fork=fork, decision=decision, motion=motion, **guides,
                              costs=list(map(float, rest[5:8])), ends=list(map(int, rest[8:])),
                              data=base64.b64encode(data).decode("ascii")))
            frames.clear()
            guides.clear()
        else:
            frame = list(map(int, (tag, *rest)))
            if len(frame) != 24:
                raise ValueError("Invalid frame")
            frames.append(frame)
    if len(cases) != 122 or frames:
        raise ValueError("Expected all 61 release times with and without infantry")
    return dict(terrain=terrain, cases=cases)


if __name__ == "__main__":
    source, dest = map(Path, sys.argv[1:])
    with source.open() as stream:
        payload = pack(stream)
    dest.write_text("window.corridorReplays=" + json.dumps(payload, separators=(",", ":")) + ";\n",
                    encoding="ascii")
