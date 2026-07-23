#!/usr/bin/env python3

import argparse
import pathlib
import re
import shutil
import struct
import subprocess
import tempfile
import zlib


FONT_MAGIC = 0x544E4650
FONT_FORMAT_VERSION = 2
FONT_PIXEL_SIZE = 14
FONT_BPP = 4
FONT_LOAD_ADDRESS = 0x90000000
FONT_MAX_SIZE = 4 * 1024 * 1024
FONT_HEADER_FORMAT = "<IHBBIIIIIIIhhhHI"
FONT_GLYPH_FORMAT = "<IIHBBbbH"
FONT_HEADER_SIZE = struct.calcsize(FONT_HEADER_FORMAT)
GB2312_GRID_WIDTH = 94
GB2312_MAP_SIZE = GB2312_GRID_WIDTH * GB2312_GRID_WIDTH


def ParseArguments():
    parser = argparse.ArgumentParser(description="generate prism nor font")
    parser.add_argument("source", type=pathlib.Path)
    parser.add_argument("output", type=pathlib.Path)
    return parser.parse_args()


def BuildGb2312Characters():
    characters = {chr(codepoint) for codepoint in range(0x20, 0x7F)}

    for highByte in range(0xA1, 0xF8):
        for lowByte in range(0xA1, 0xFF):
            encoded = bytes((highByte, lowByte))
            try:
                character = encoded.decode("gb2312")
            except UnicodeDecodeError:
                continue
            characters.add(character)

    characters = sorted(characters, key=ord)
    if len(characters) != 7540:
        raise RuntimeError(f"unexpected gb2312 character count: {len(characters)}")
    return characters


def FindArray(sourceText, arrayName):
    pattern = rf"\b{arrayName}\[\]\s*=\s*\{{(.*?)\n\}};"
    match = re.search(pattern, sourceText, re.DOTALL)
    if match is None:
        raise RuntimeError(f"array not found: {arrayName}")
    return match.group(1)


def ParseBitmap(sourceText):
    arrayText = FindArray(sourceText, "glyph_bitmap")
    arrayText = re.sub(r"/\*.*?\*/", "", arrayText, flags=re.DOTALL)
    values = re.findall(r"0x[0-9a-fA-F]+|\b\d+\b", arrayText)
    return bytes(int(value, 0) for value in values)


def ParseGlyphs(sourceText, characters):
    arrayText = FindArray(sourceText, "glyph_dsc")
    pattern = re.compile(
        r"\.bitmap_index\s*=\s*(\d+)\s*,\s*"
        r"\.adv_w\s*=\s*(\d+)\s*,\s*"
        r"\.box_w\s*=\s*(\d+)\s*,\s*"
        r"\.box_h\s*=\s*(\d+)\s*,\s*"
        r"\.ofs_x\s*=\s*(-?\d+)\s*,\s*"
        r"\.ofs_y\s*=\s*(-?\d+)"
    )
    descriptors = [tuple(int(value) for value in match.groups())
                   for match in pattern.finditer(arrayText)]

    if len(descriptors) != len(characters) + 1:
        raise RuntimeError(
            f"glyph descriptor count mismatch: {len(descriptors)}")

    packedGlyphs = bytearray()
    for codepoint, descriptor in zip(map(ord, characters), descriptors[1:]):
        bitmapIndex, advanceWidth, boxWidth, boxHeight, offsetX, offsetY = descriptor
        packedGlyphs.extend(struct.pack(
            FONT_GLYPH_FORMAT,
            codepoint,
            bitmapIndex,
            advanceWidth,
            boxWidth,
            boxHeight,
            offsetX,
            offsetY,
            0,
        ))
    return bytes(packedGlyphs)


def BuildGb2312Map(characters):
    codepoints = [0] * GB2312_MAP_SIZE

    for character in characters:
        encoded = character.encode("gb2312")
        if len(encoded) != 2:
            continue
        mapIndex = ((encoded[0] - 0xA1) * GB2312_GRID_WIDTH +
                    encoded[1] - 0xA1)
        codepoints[mapIndex] = ord(character)

    return struct.pack(f"<{GB2312_MAP_SIZE}H", *codepoints)


def ParseMetric(sourceText, fieldName):
    match = re.search(rf"\.{fieldName}\s*=\s*(-?\d+)", sourceText)
    if match is None:
        raise RuntimeError(f"font metric not found: {fieldName}")
    return int(match.group(1))


def GenerateLvglSource(fontPath, characters, outputPath):
    npxPath = shutil.which("npx.cmd") or shutil.which("npx")
    if npxPath is None:
        raise RuntimeError("npx not found")

    nonAsciiCharacters = [character for character in characters
                          if ord(character) > 0x7E]
    command = [
        npxPath,
        "--yes",
        "lv_font_conv@1.5.3",
        "--size", str(FONT_PIXEL_SIZE),
        "--bpp", str(FONT_BPP),
        "--format", "lvgl",
        "--font", str(fontPath),
        "--range", "0x20-0x7e",
        "--symbols", "".join(nonAsciiCharacters),
        "--no-compress",
        "--no-kerning",
        "--lv-font-name", "g_chineseFont14Generated",
        "--output", str(outputPath),
    ]
    subprocess.run(command, check=True)


def BuildFontBinary(sourcePath):
    characters = BuildGb2312Characters()

    with tempfile.TemporaryDirectory(prefix="prism_font_") as temporaryDirectory:
        generatedPath = pathlib.Path(temporaryDirectory) / "font.c"
        GenerateLvglSource(sourcePath, characters, generatedPath)
        sourceText = generatedPath.read_text(encoding="utf-8")

    bitmap = ParseBitmap(sourceText)
    glyphs = ParseGlyphs(sourceText, characters)
    gb2312Map = BuildGb2312Map(characters)
    lineHeight = ParseMetric(sourceText, "line_height")
    baseLine = ParseMetric(sourceText, "base_line")
    underlinePosition = ParseMetric(sourceText, "underline_position")
    underlineThickness = ParseMetric(sourceText, "underline_thickness")

    glyphOffset = FONT_HEADER_SIZE
    gb2312MapOffset = glyphOffset + len(glyphs)
    bitmapOffset = (gb2312MapOffset + len(gb2312Map) + 3) & ~3
    padding = bytes(bitmapOffset - gb2312MapOffset - len(gb2312Map))
    payload = glyphs + gb2312Map + padding + bitmap
    totalSize = FONT_HEADER_SIZE + len(payload)

    if totalSize > FONT_MAX_SIZE:
        raise RuntimeError(f"font exceeds reserved space: {totalSize}")

    payloadCrc = zlib.crc32(payload) & 0xFFFFFFFF
    header = struct.pack(
        FONT_HEADER_FORMAT,
        FONT_MAGIC,
        FONT_FORMAT_VERSION,
        FONT_PIXEL_SIZE,
        FONT_BPP,
        totalSize,
        payloadCrc,
        len(characters),
        glyphOffset,
        bitmapOffset,
        len(bitmap),
        FONT_LOAD_ADDRESS,
        lineHeight,
        baseLine,
        underlinePosition,
        underlineThickness,
        gb2312MapOffset,
    )
    return header + payload, len(characters), len(bitmap)


def Main():
    arguments = ParseArguments()
    sourcePath = arguments.source.resolve()
    outputPath = arguments.output.resolve()

    if not sourcePath.is_file():
        raise RuntimeError(f"font source not found: {sourcePath}")

    fontBinary, glyphCount, bitmapSize = BuildFontBinary(sourcePath)
    outputPath.parent.mkdir(parents=True, exist_ok=True)
    temporaryPath = outputPath.with_suffix(outputPath.suffix + ".tmp")
    temporaryPath.write_bytes(fontBinary)
    temporaryPath.replace(outputPath)
    print(f"font generated: {outputPath}")
    print(f"glyphs: {glyphCount}, bitmap: {bitmapSize}, total: {len(fontBinary)}")


if __name__ == "__main__":
    Main()
