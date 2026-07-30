import argparse
import re
import struct
import zlib
from pathlib import Path


IMAGE_SIZE_THRESHOLD = 64
IMAGE_BINARY_MAGIC = 0x474D4950
IMAGE_BINARY_VERSION = 1
IMAGE_BINARY_MAX_SIZE = 3 * 1024 * 1024
IMAGE_BINARY_HEADER_FORMAT = "<IIIII"
IMAGE_BINARY_HEADER_SIZE = struct.calcsize(IMAGE_BINARY_HEADER_FORMAT)
IMAGE_DESCRIPTOR_PATTERN = re.compile(
    r"^const\s+(lv_(?:image|img)_dsc_t)\s+([A-Za-z_]\w*)\s*=",
    re.MULTILINE,
)
IMAGE_OFFSET_DEFINE_PATTERN = re.compile(
    r"^#define\s+UI_IMAGE_OFFSET_([A-Z0-9_]+)\s+0x([0-9a-fA-F]+)$",
    re.MULTILINE,
)


def align_up(value, alignment):
    return (value + alignment - 1) & ~(alignment - 1)


def image_offset_macro(symbol):
    return f"UI_IMAGE_OFFSET_{symbol.upper()}"


def is_external_image(image):
    return (image["width"] > IMAGE_SIZE_THRESHOLD or
            image["height"] > IMAGE_SIZE_THRESHOLD)


def find_image_map(content, symbol):
    pattern = re.compile(
        rf"static\s+const\s+.*?\buint8_t\s+{re.escape(symbol)}_map\s*\[\s*\]\s*=\s*\{{(?P<body>.*?)\n\}};",
        re.DOTALL,
    )
    return pattern.search(content)


def parse_image(path):
    symbol = path.stem
    content = path.read_text(encoding="utf-8", errors="ignore")
    descriptor = find_image_descriptor(path)
    map_match = find_image_map(content, symbol)
    width_match = re.search(r"\.w\s*=\s*(\d+)\s*,", content)
    height_match = re.search(r"\.h\s*=\s*(\d+)\s*,", content)

    if descriptor is None or map_match is None:
        return None
    if width_match is None or height_match is None:
        raise RuntimeError(f"image size not found: {path.name}")

    values = re.findall(r"0x[0-9a-fA-F]+|\b\d+\b", map_match.group("body"))
    image_data = bytes(int(value, 0) for value in values)
    return {
        "content": content,
        "data": image_data,
        "descriptor": descriptor,
        "height": int(height_match.group(1)),
        "map_match": map_match,
        "symbol": symbol,
        "width": int(width_match.group(1)),
    }


def find_image_descriptor(path):
    symbol = path.stem
    content = path.read_text(encoding="utf-8", errors="ignore")
    attribute = f"LV_ATTRIBUTE_{symbol.upper()}"

    if attribute not in content:
        return None

    map_match = find_image_map(content, symbol)
    if map_match is None:
        return None

    for descriptor_type, descriptor_symbol in IMAGE_DESCRIPTOR_PATTERN.findall(content):
        if descriptor_symbol == symbol:
            return descriptor_type, descriptor_symbol

    return None


def clean_generated_images(directory):
    for path in sorted(directory.glob("*.c")):
        descriptor = find_image_descriptor(path)
        if descriptor is None:
            continue

        path.unlink()
        print(f"deleted {path.name}")


def generate_declarations(directory):
    declarations = []

    for path in sorted(directory.glob("*.c")):
        descriptor = find_image_descriptor(path)
        if descriptor is not None:
            declarations.append(descriptor)

    lines = [
        "#ifndef _IMAGES_DECLARE_H",
        "#define _IMAGES_DECLARE_H",
        "",
        '#include "lvgl.h"',
        "",
    ]
    lines.extend(
        f"extern const {descriptor_type} {symbol};"
        for descriptor_type, symbol in declarations
    )
    lines.extend(["", "#endif", ""])

    header_path = directory / "images_declare.h"
    header_path.write_text("\n".join(lines), encoding="utf-8", newline="\n")
    print(f"generated {header_path.name}")


def collect_external_images(directory):
    images = []
    data_offset = IMAGE_BINARY_HEADER_SIZE

    for path in sorted(directory.glob("*.c")):
        image = parse_image(path)
        if image is None or not is_external_image(image):
            continue

        data_offset = align_up(data_offset, 4)
        images.append((path, image, data_offset))
        data_offset += len(image["data"])

    return images, data_offset


def generate_offset_header(directory, images, total_size):
    lines = [
        "#ifndef IMAGE_OFFSETS_H",
        "#define IMAGE_OFFSETS_H",
        "",
        f"#define UI_IMAGE_BINARY_VERSION    {IMAGE_BINARY_VERSION}",
        f"#define UI_IMAGE_BINARY_TOTAL_SIZE {total_size}",
        f"#define UI_EXTERNAL_IMAGE_COUNT    {len(images)}",
        "",
    ]
    lines.extend(
        f"#define {image_offset_macro(image['symbol']):<52} 0x{data_offset:08x}"
        for _, image, data_offset in images
    )
    lines.extend(["", "#endif", ""])

    header_path = directory / "image_offsets.h"
    header_path.write_text("\n".join(lines), encoding="utf-8", newline="\n")
    print(f"generated {header_path.name}")


def externalize_large_images(directory):
    images, total_size = collect_external_images(directory)
    generate_offset_header(directory, images, total_size)

    for path, image, data_offset in images:
        content = image["content"]
        map_text = image["map_match"].group(0)
        external_map = (
            "/* nor image data */\n"
            "#ifdef SIMULATOR\n"
            f"{map_text}\n"
            "#endif"
        )
        content = content[:image["map_match"].start()] + external_map + content[image["map_match"].end():]

        size_pattern = re.compile(
            rf"\.data_size\s*=\s*sizeof\({re.escape(image['symbol'])}_map\)\s*,"
        )
        content, size_count = size_pattern.subn(
            f".data_size = {len(image['data'])},", content, count=1
        )
        data_pattern = re.compile(
            rf"^(?P<indent>[ \t]*)\.data\s*=\s*{re.escape(image['symbol'])}_map\s*,",
            re.MULTILINE,
        )

        def replace_data(match):
            indent = match.group("indent")
            return (
                "#ifdef SIMULATOR\n"
                f"{indent}.data = {image['symbol']}_map,\n"
                "#else\n"
                f"{indent}.data = (const uint8_t *)(FLASH_BASE_ADDRESS + FLASH_ADDR_IMAGES + {image_offset_macro(image['symbol'])}),\n"
                "#endif"
            )

        content, data_count = data_pattern.subn(replace_data, content, count=1)
        if size_count != 1 or data_count != 1:
            raise RuntimeError(f"image descriptor rewrite failed: {path.name}")

        include_marker = '#include "drv_flash.h"'
        if include_marker not in content:
            include_block = (
                "#ifndef SIMULATOR\n"
                '#include "drv_flash.h"\n'
                '#include "flash_map.h"\n'
                '#include "image_offsets.h"\n'
                "#endif\n\n"
            )
            include_position = content.find("\n#ifndef LV_ATTRIBUTE_MEM_ALIGN")
            if include_position < 0:
                raise RuntimeError(f"lvgl include block not found: {path.name}")
            content = content[:include_position + 1] + include_block + content[include_position + 1:]

        path.write_text(content, encoding="utf-8", newline="\n")
        print(
            f"externalized {path.name}: {image['width']}x{image['height']}, "
            f"{len(image['data'])} bytes at 0x{data_offset:08x}"
        )

    print(f"external images: {len(images)}")


def read_image_offsets(directory):
    header_path = directory / "image_offsets.h"
    content = header_path.read_text(encoding="utf-8")
    offsets = {
        symbol.lower(): int(value, 16)
        for symbol, value in IMAGE_OFFSET_DEFINE_PATTERN.findall(content)
    }
    return offsets


def build_image_binary(directory, output_path):
    images = []
    offsets = read_image_offsets(directory)
    total_size = IMAGE_BINARY_HEADER_SIZE

    for path in sorted(directory.glob("*.c")):
        image = parse_image(path)
        if image is None or not is_external_image(image):
            continue
        data_offset = offsets.get(image["symbol"])
        if data_offset is None:
            raise RuntimeError(f"image offset not found: {path.name}")
        expected_offset = align_up(total_size, 4)
        if data_offset != expected_offset:
            raise RuntimeError(
                f"unexpected image offset: {path.name}: "
                f"0x{data_offset:08x} != 0x{expected_offset:08x}"
            )
        images.append((path, image, data_offset))
        total_size = data_offset + len(image["data"])

    if total_size > IMAGE_BINARY_MAX_SIZE:
        raise RuntimeError(f"images exceed reserved space: {total_size}")

    payload = bytearray(b"\xff" * (total_size - IMAGE_BINARY_HEADER_SIZE))
    for path, image, data_offset in images:
        payload_offset = data_offset - IMAGE_BINARY_HEADER_SIZE
        if payload_offset < 0:
            raise RuntimeError(f"invalid image offset: {path.name}")
        payload[payload_offset:payload_offset + len(image["data"])] = image["data"]

    payload_crc = zlib.crc32(payload) & 0xFFFFFFFF
    header = struct.pack(
        IMAGE_BINARY_HEADER_FORMAT,
        IMAGE_BINARY_MAGIC,
        IMAGE_BINARY_VERSION,
        total_size,
        len(images),
        payload_crc,
    )
    output_path.parent.mkdir(parents=True, exist_ok=True)
    temporary_path = output_path.with_suffix(output_path.suffix + ".tmp")
    temporary_path.write_bytes(header + payload)
    temporary_path.replace(output_path)
    print(f"images generated: {output_path.resolve()}")
    print(f"images: {len(images)}, total: {total_size}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("action", choices=("clean", "declare", "externalize", "pack"))
    parser.add_argument("output", nargs="?", type=Path)
    args = parser.parse_args()
    directory = Path(__file__).resolve().parent

    if args.action == "clean":
        clean_generated_images(directory)
    elif args.action == "declare":
        generate_declarations(directory)
    elif args.action == "externalize":
        externalize_large_images(directory)
    else:
        if args.output is None:
            parser.error("pack requires an output path")
        build_image_binary(directory, args.output.resolve())


if __name__ == "__main__":
    main()
