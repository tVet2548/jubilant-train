"""Decode the 2x2 smoke artifact independently of the native PNG writer."""
import struct
import sys
import zlib
from pathlib import Path


def main(path):
    data = path.read_bytes()
    assert data[:8] == b"\x89PNG\r\n\x1a\n"
    offset = 8
    pixels = bytearray()
    kinds = []
    while offset < len(data):
        size, kind = struct.unpack_from(">I4s", data, offset)
        payload = data[offset + 8:offset + 8 + size]
        crc, = struct.unpack_from(">I", data, offset + 8 + size)
        assert crc == zlib.crc32(kind + payload)
        kinds.append(kind)
        if kind == b"IHDR":
            assert struct.unpack(">IIBBBBB", payload) == (2, 2, 8, 2, 0, 0, 0)
        elif kind == b"IDAT":
            pixels.extend(payload)
        elif kind == b"IEND":
            assert not payload
        offset += 12 + size
    assert kinds == [b"IHDR", b"IDAT", b"IEND"]
    assert zlib.decompress(pixels) == bytes.fromhex("00 ff0000 00ff00 00 0000ff ffffff")


if __name__ == "__main__":
    main(Path(sys.argv[1]))
