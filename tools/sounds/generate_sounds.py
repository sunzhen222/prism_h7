import argparse
import re
import struct
import zlib
from pathlib import Path


SOUND_BINARY_MAGIC = 0x444E5350
SOUND_BINARY_VERSION = 1
SOUND_BINARY_MAX_SIZE = 1024 * 1024
SOUND_BINARY_HEADER_FORMAT = "<IIIII"
SOUND_BINARY_HEADER_SIZE = struct.calcsize(SOUND_BINARY_HEADER_FORMAT)


def align_up(value, alignment):
    return (value + alignment - 1) & ~(alignment - 1)


def sound_symbol(path):
    symbol = re.sub(r"[^A-Za-z0-9]+", "_", path.stem).strip("_").upper()
    if not symbol:
        raise RuntimeError(f"invalid sound name: {path.name}")
    if symbol[0].isdigit():
        symbol = "SOUND_" + symbol
    return symbol


def collect_sounds(directory):
    sounds = []
    symbols = set()
    data_offset = SOUND_BINARY_HEADER_SIZE

    for path in sorted(directory.iterdir(), key=lambda item: item.name.lower()):
        if not path.is_file() or path.name.startswith("."):
            continue

        symbol = sound_symbol(path)
        if symbol in symbols:
            raise RuntimeError(f"duplicate sound symbol: {symbol}")
        symbols.add(symbol)

        data = path.read_bytes()
        data_offset = align_up(data_offset, 4)
        sounds.append({
            "data": data,
            "offset": data_offset,
            "path": path,
            "symbol": symbol,
        })
        data_offset += len(data)

    if not sounds:
        raise RuntimeError(f"no sounds found: {directory}")
    if data_offset > SOUND_BINARY_MAX_SIZE:
        raise RuntimeError(f"sounds exceed reserved space: {data_offset}")
    return sounds, data_offset


def generate_header(header_path, sounds, total_size):
    lines = [
        "#ifndef SOUNDS_H",
        "#define SOUNDS_H",
        "",
        "#include <stdbool.h>",
        "#include <stdint.h>",
        "",
        '#include "drv_flash.h"',
        '#include "flash_map.h"',
        "",
        f"#define SOUNDS_BINARY_MAGIC      0x{SOUND_BINARY_MAGIC:08x}",
        f"#define SOUNDS_BINARY_VERSION    {SOUND_BINARY_VERSION}",
        f"#define SOUNDS_BINARY_TOTAL_SIZE {total_size}",
        f"#define SOUND_RESOURCE_COUNT     {len(sounds)}",
        "",
    ]

    for sound in sounds:
        symbol = sound["symbol"]
        lines.extend([
            f"#define SOUND_OFFSET_{symbol:<32} 0x{sound['offset']:08x}",
            f"#define SOUND_SIZE_{symbol:<34} {len(sound['data'])}",
            f"#define SOUND_ADDRESS_{symbol:<31} (FLASH_BASE_ADDRESS + FLASH_ADDR_SOUNDS + SOUND_OFFSET_{symbol})",
            "",
        ])

    lines.extend([
        "void SoundsInit(void);",
        "bool SoundsIsReady(void);",
        "",
        "#endif",
        "",
    ])
    content = "\n".join(lines)
    header_path.parent.mkdir(parents=True, exist_ok=True)
    if not header_path.exists() or header_path.read_text(encoding="utf-8") != content:
        header_path.write_text(content, encoding="utf-8", newline="\n")
        print(f"generated {header_path.resolve()}")


def build_sound_binary(output_path, sounds, total_size):
    payload = bytearray(b"\xff" * (total_size - SOUND_BINARY_HEADER_SIZE))
    for sound in sounds:
        payload_offset = sound["offset"] - SOUND_BINARY_HEADER_SIZE
        payload[payload_offset:payload_offset + len(sound["data"])] = sound["data"]

    payload_crc = zlib.crc32(payload) & 0xFFFFFFFF
    header = struct.pack(
        SOUND_BINARY_HEADER_FORMAT,
        SOUND_BINARY_MAGIC,
        SOUND_BINARY_VERSION,
        total_size,
        len(sounds),
        payload_crc,
    )
    output_path.parent.mkdir(parents=True, exist_ok=True)
    temporary_path = output_path.with_suffix(output_path.suffix + ".tmp")
    temporary_path.write_bytes(header + payload)
    temporary_path.replace(output_path)
    print(f"sounds generated: {output_path.resolve()}")
    print(f"sounds: {len(sounds)}, total: {total_size}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("source", type=Path)
    parser.add_argument("header", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()

    sounds, total_size = collect_sounds(args.source.resolve())
    generate_header(args.header.resolve(), sounds, total_size)
    build_sound_binary(args.output.resolve(), sounds, total_size)


if __name__ == "__main__":
    main()
