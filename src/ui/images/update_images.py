import argparse
import re
from pathlib import Path


IMAGE_DESCRIPTOR_PATTERN = re.compile(
    r"^const\s+(lv_(?:image|img)_dsc_t)\s+([A-Za-z_]\w*)\s*=",
    re.MULTILINE,
)


def find_image_descriptor(path):
    symbol = path.stem
    content = path.read_text(encoding="utf-8", errors="ignore")
    attribute = f"LV_ATTRIBUTE_{symbol.upper()}"
    map_pattern = re.compile(rf"\buint8_t\s+{re.escape(symbol)}_map\s*\[\s*\]")

    if attribute not in content:
        return None

    map_match = map_pattern.search(content)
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


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("action", choices=("clean", "declare"))
    args = parser.parse_args()
    directory = Path(__file__).resolve().parent

    if args.action == "clean":
        clean_generated_images(directory)
    else:
        generate_declarations(directory)


if __name__ == "__main__":
    main()
