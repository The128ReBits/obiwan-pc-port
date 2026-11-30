"""Split a large generated translation unit at whole-function boundaries."""
import re
import sys
from pathlib import Path


def main(source, output):
    original = source.read_bytes()
    starts = [match.start() for match in re.finditer(
        rb"(?m)^/\*\*\r?\n \* [^\r\n]+\r?\n \* Original: 0x", original)]
    header = re.search(rb"(?m)^ \* Functions: (\d+) ", original)
    if not header or len(starts) != int(header[1]) or not starts:
        raise ValueError(f"Unrecognized generated file: {source}")

    preamble = original[:starts[0]]
    limit = 2 * 1024 * 1024
    part = bytearray(preamble)
    parts = []
    for start, end in zip(starts, starts[1:] + [len(original)]):
        if len(part) > len(preamble) and len(part) + end - start > limit:
            parts.append(part)
            part = bytearray(preamble)
        part.extend(original[start:end])
    parts.append(part)

    output.mkdir(parents=True, exist_ok=True)
    for i, contents in enumerate(parts):
        path = output / f"{source.stem}_{i:02d}.c"
        if not path.exists() or path.read_bytes() != contents:
            path.write_bytes(contents)
        print(path.as_posix())


if __name__ == "__main__":
    main(Path(sys.argv[1]), Path(sys.argv[2]))
