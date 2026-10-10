"""读取完整校验后的 MiniFS 镜像，列出文件、查看元数据或提取内容。

基础、自定义和图形镜像均须显式给出各自容量。"""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import sys

from tools.minifs import Capacity, FileRecord, MiniFSError, parse_image


def _record_metadata(record: FileRecord) -> dict[str, int | str]:
    return {
        "index": record.index,
        "name": record.text_name,
        "file_length": record.file_length,
        "slot_offset": record.slot_offset,
        "slot_capacity": record.slot_capacity,
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--image", required=True, type=Path)
    parser.add_argument("--entry-count", required=True, type=int)
    parser.add_argument("--slot-size", required=True, type=int)
    parser.add_argument("--slot-sizes", help="逗号分隔的逐槽容量；混合容量镜像使用")
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("list", help="列出镜像信息及所有已用目录项")
    stat = commands.add_parser("stat", help="查看指定文件的元数据")
    stat.add_argument("name")
    extract = commands.add_parser("extract", help="将指定文件提取到尚不存在的路径")
    extract.add_argument("name")
    extract.add_argument("--output", required=True, type=Path)
    args = parser.parse_args(argv)

    try:
        sizes = tuple(int(value) for value in args.slot_sizes.split(",")) if args.slot_sizes else None
        capacity = Capacity(args.entry_count, args.slot_size, sizes)
        image = parse_image(args.image.read_bytes(), capacity=capacity)
        if args.command == "list":
            result = {
                "entry_count": image.header.entry_count,
                "slot_size": image.header.slot_size,
                "data_offset": image.header.data_offset,
                "image_size": image.header.image_size,
                "files": [_record_metadata(record) for record in image.records],
            }
        else:
            record = image.lookup(args.name)
            if record is None:
                raise ValueError(f"file not found: {args.name}")
            result = _record_metadata(record)
            if args.command == "extract":
                # Exclusive creation also refuses the image path, an existing
                # hard link, and a symlink to it: no output can overwrite input.
                with args.output.open("xb") as stream:
                    stream.write(image.read_file(record.name))
                result["output"] = str(args.output)
    except (MiniFSError, ValueError, OSError) as error:
        print(f"minifs-view: {error}", file=sys.stderr)
        return 2

    print(json.dumps(result, sort_keys=True))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
