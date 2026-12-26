"""Write a 14-bit DCG driver recipe (app/src/main/assets/dcg14/*.recipe) from stock and patched vivo X200 Ultra files.

    uv run --no-project tools/dcg14/make_recipe.py <stock lib64> <patched lib64> <firmware build> <out.recipe>

Both folders hold the seven files below under the names they have in /vendor/lib64. The recipe carries only the
changed bytes and the hashes of the whole files, so it applies to that exact firmware and to nothing else. The patched
files come from the tools of https://github.com/ (package vivo-x200u-rawr-dcg14) or a port of them.
"""

import hashlib
import struct
import sys
import zlib
from pathlib import Path

FILES = [
    "com.qti.chiusecaseselector.so",
    "hw/com.qti.chi.override.so",
    "camera/com.qti.sensormodule.pd2454_imx06c.bin",
    "camera/com.qti.sensormodule.pd2454_imx06c_wide.bin",
    "camera/com.qti.sensormodule.pd2454_imx06c_wide_cnc.bin",
    "camera/com.qti.sensormodule.pd2454_s5khp9sp.bin",
    "camera/com.qti.sensormodule.pd2454_s5khp9sp_cnc.bin",
]
# Changes closer than this share one EDIT line.
JOIN = 8


def edits(stock: bytes, patched: bytes) -> list[tuple[int, int]]:
    ranges: list[tuple[int, int]] = []
    for i in (i for i, (a, b) in enumerate(zip(stock, patched, strict=True)) if a != b):
        if ranges and i - ranges[-1][1] <= JOIN:
            ranges[-1] = (ranges[-1][0], i + 1)
        else:
            ranges.append((i, i + 1))
    return ranges


def main() -> None:
    stock_dir, patched_dir, build, out = Path(sys.argv[1]), Path(sys.argv[2]), sys.argv[3], Path(sys.argv[4])
    lines = [f"# vivo X200 Ultra (PD2454), firmware {build}: full 4:3 14-bit DCG readout", f"BUILD|{build}"]
    for name in FILES:
        stock, patched = (stock_dir / name).read_bytes(), (patched_dir / name).read_bytes()
        if len(stock) != len(patched):
            sys.exit(f"{name}: sizes differ")
        chromatix = name.endswith(".bin")
        if chromatix and struct.unpack("<I", patched[-4:])[0] != zlib.crc32(patched[:-4]):
            sys.exit(f"{name}: wrong checksum in the patched file")
        ranges = edits(stock, patched)
        if not ranges:
            sys.exit(f"{name}: not patched")
        lines.append(f"FILE|{name}|{hashlib.sha256(stock).hexdigest()}|{hashlib.sha256(patched).hexdigest()}")
        lines += [f"EDIT|{a}|{b - a}|{stock[a:b].hex()}|{patched[a:b].hex()}" for a, b in ranges]
        lines.append(f"ENDFILE|{'CHROMATIX' if chromatix else 'ELF'}")
    out.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    print(f"{out}: {sum(line.startswith('EDIT') for line in lines)} edits in {len(FILES)} files")


if __name__ == "__main__":
    main()
