#!/usr/bin/env python3
"""Build the local RV64 user applications without repository-level inputs."""
from __future__ import annotations

import argparse
import os
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def build(apps: list[str], output: Path, toolchain: str, target: str) -> None:
    output.mkdir(parents=True, exist_ok=True)
    rustc = ["rustup", "run", toolchain, "rustc"]
    sysroot = Path(subprocess.check_output([*rustc, "--print", "sysroot"], text=True).strip())
    version = subprocess.check_output([*rustc, "--version", "--verbose"], text=True)
    host = next(line.split(": ", 1)[1] for line in version.splitlines() if line.startswith("host: "))
    linker = sysroot / "lib" / "rustlib" / host / "bin" / "rust-lld"
    flags = ["-C", f"linker={linker}", "-C", f"link-arg=-T{ROOT / 'linker.ld'}",
             "-C", "link-arg=-zmax-page-size=4096", "-C", "link-arg=--build-id=none",
             "-C", "link-arg=--no-relax", "-C", "link-arg=--discard-locals",
             "-C", "relocation-model=static",
             "--remap-path-prefix", f"{ROOT}=.",
             "--remap-path-prefix", f"{sysroot}=rust-toolchain"]
    # 应用与内联core的源码位置都交给rustc实际重映射。保留正常panic及位置
    # 信息，但不把构建者home/toolchain绝对路径写进用户ELF及MiniFS镜像。
    # 去掉 .L 临时链接标签，保留函数/对象符号；否则符号表会挤占 MiniFS 文件槽。
    env = dict(os.environ)
    env["CARGO_TARGET_DIR"] = str(output / "target")
    env["CARGO_ENCODED_RUSTFLAGS"] = "\x1f".join(flags)
    command = ["rustup", "run", toolchain, "cargo", "build", "--manifest-path",
               str(ROOT / "Cargo.toml"), "--locked", "--offline", "--release", "--target", target]
    for app in apps:
        subprocess.run([*command, "-p", f"oslab-{app}", "--bin", app, "--features", "rv64-app"],
                       env=env, cwd=ROOT, check=True)
        destination = output / f"{app}.elf"
        shutil.copy2(output / "target" / target / "release" / app, destination)
        print(f"ELF: {destination}", flush=True)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--app", choices=("rm", "editor"))
    parser.add_argument("--build-dir", type=Path, default=Path("build"))
    parser.add_argument("--toolchain", default="nightly-2026-09-01")
    parser.add_argument("--target", default="riscv64imac-unknown-none-elf")
    args = parser.parse_args()
    build([args.app] if args.app else ["rm", "editor"], args.build_dir.resolve(), args.toolchain, args.target)


if __name__ == "__main__":
    main()
