"""Build the offline C and Rust reference, using the real manifests of each stage."""
from __future__ import annotations

import html
import os
import shlex
import shutil
from pathlib import Path
import subprocess
import tempfile
import tomllib

ROOT = Path(__file__).resolve().parents[2]
TARGET = "riscv64imac-unknown-none-elf"


def doxygen(project: Path, inputs: list[Path], output: Path, title: str) -> None:
    output.mkdir(parents=True)
    config = (ROOT / "tools/docs/kernel-api.doxy").read_text()
    config += (f'\nPROJECT_NAME = "{title}"\nOUTPUT_DIRECTORY = "{output.parent}"\nHTML_OUTPUT = "{output.name}"\n'
               f'STRIP_FROM_PATH = "{ROOT}"\n')
    config += "INPUT = " + " ".join(f'"{path}"' for path in inputs)
    subprocess.run(["doxygen", "-"], input=config + "\n", text=True, cwd=project, check=True)
    fix_doxygen_underscore_links(output)


def fix_doxygen_underscore_links(folder: Path) -> None:
    """Doxygen 1.18 links the '_' tab to a nonexistent page instead of its own section."""
    for category in ("globals", "globals_vars", "globals_func", "globals_defs",
                     "globals_enum", "globals_eval", "globals_type"):
        broken = f'{category}__.html'
        if (folder / broken).exists():
            continue
        pages = sorted(folder.glob(f"{category}*.html"))
        section = next((p for p in pages if (p.stem == category or
                        p.stem.startswith(category + "__")) and
                        'id="index__5F"' in p.read_text()), None)
        if section:
            for page in pages:
                original = page.read_text()
                fixed = original.replace(f'{broken}#index__"', f'{section.name}#index__5F"')
                if fixed != original:
                    page.write_text(fixed)


def stage_manifest(project: Path, overlay: Path, crate_name: str) -> Path:
    """Give rustdoc a distinct library name without changing the stage's package/lock."""
    destination = overlay / "stages" / project.name
    destination.mkdir(parents=True)
    (destination / "src").symlink_to(project / "src", target_is_directory=True)
    (destination / "Cargo.lock").write_bytes((project / "Cargo.lock").read_bytes())
    source = (project / "Cargo.toml").read_text()
    path = destination / "Cargo.toml"
    path.write_text(source.replace("[lib]\n", f'[lib]\nname = "{crate_name}"\n', 1))
    return path


def rustdoc(project: Path, manifest: Path, work: Path, packages: list[str]) -> Path:
    target_dir = work / "cargo"
    command = ["cargo", "doc", "--locked", "--offline", "--no-deps", "--document-private-items",
               "--target", TARGET, "--target-dir", str(target_dir), "--manifest-path", str(manifest)]
    for package in packages:
        command.extend(["-p", package])
    env = dict(os.environ, OSLAB_TEACHING_DIR=str(ROOT / "labs/support/teaching"))
    # A dependency's source link may reveal the absolute checkout location even
    # when Cargo was invoked from its consumer. Publish course-relative paths.
    encoded = env.get("CARGO_ENCODED_RUSTDOCFLAGS")
    flags = encoded.split("\x1f") if encoded else shlex.split(env.get("RUSTDOCFLAGS", ""))
    env["CARGO_ENCODED_RUSTDOCFLAGS"] = "\x1f".join([
        *flags, "-Z", "unstable-options", "--enable-index-page", "--document-hidden-items",
        "--remap-path-prefix", f"{ROOT}=.",
        "--remap-path-prefix", f"{work / 'rust-kernel'}=reference/rust-kernel",
    ])
    subprocess.run(command, cwd=project, env=env, check=True)
    return target_dir / TARGET / "doc"


def source_listing(site: Path, source: Path) -> tuple[str, str]:
    """Render assembly, linker scripts and opt-in teaching modules as local HTML."""
    name = source.relative_to(ROOT).as_posix()
    relative_page = f"source/{name}.html"
    page = site / relative_page
    page.parent.mkdir(parents=True, exist_ok=True)
    label = html.escape(name)
    page.write_text('<!doctype html><html lang="zh-CN"><meta charset="utf-8">'
                    f'<title>{label}</title><h1>{label}</h1>'
                    f'<pre><code>{html.escape(source.read_text())}</code></pre></html>')
    return relative_page, name


def stage_sources(project: Path, full: bool) -> list[Path]:
    files = list((project / "src").glob("*.S"))
    if full:
        files += [project / "kernel.ld", *(project / "boot").rglob("*.S"),
                  *(project / "src").glob("teaching*")]
    return sorted(files)


def write_index(site: Path, language: str, stages: list[tuple[str, str]],
                libraries: list[tuple[str, str]], sources: list[tuple[str, str]]) -> None:
    def links(entries: list[tuple[str, str]]) -> str:
        return "<ul>" + "".join(f'<li><a href="{html.escape(path)}">{html.escape(label)}</a></li>'
                                for path, label in entries) + "</ul>"

    title = f"OSLab {language} 内核参考文档"
    (site / "index.html").write_text(
        '<!doctype html><html lang="zh-CN"><meta charset="utf-8">'
        f'<title>{title}</title><h1>{title}</h1><h2>参考内核</h2>{links(stages)}'
        f'<h2>随工程提供的库</h2>{links(libraries)}'
        f'<details><summary>汇编、链接脚本与按需接入的教学代码</summary>{links(sources)}</details></html>')


def build_c(project: Path, stages: list[str], site: Path) -> None:
    rows = []
    sources = []
    for stage in stages:
        full = stage == "complete"
        kernel = project if full else project / "stages" / stage
        title = "完整参考内核" if full else stage
        inputs = [kernel / "src", project / "include"]
        if full:
            inputs += [project / "lib", ROOT / "labs/support/teaching/kernel-c.h",
                       ROOT / "labs/support/teaching/pages-c.h"]
        doxygen(project, inputs, site / stage, "OSLab C · " + title)
        rows.append((f"{stage}/index.html", title))
        sources.extend(source_listing(site, file) for file in stage_sources(kernel, full))
    write_index(site, "C", rows, [("complete/files.html", "C 头文件与库源码")], sources)


def build_rust(project: Path, stages: list[str], site: Path, work: Path) -> None:
    manifest = tomllib.loads((project / "Cargo.toml").read_text())
    packages = [manifest["package"]["name"], *manifest["dependencies"]]
    # Preserve each real manifest's relative paths to shared libraries and platform definitions.
    overlay = work / "rust-kernel"
    overlay.mkdir()
    for directory in ("lib", "config"):
        (overlay / directory).symlink_to(project / directory, target_is_directory=True)
    rows = []
    sources = []
    for stage in stages:
        full = stage == "complete"
        kernel = project if full else project / "stages" / stage
        crate_name = packages[0].replace("-", "_") if full else "oslab_" + stage.replace("-", "_")
        manifest_path = project / "Cargo.toml" if full else stage_manifest(kernel, overlay, crate_name)
        rust_out = rustdoc(kernel, manifest_path, work, packages if full else [packages[0]])
        rows.append((f"rustdoc/{crate_name}/index.html", "完整参考内核" if full else stage))
        sources.extend(source_listing(site, file) for file in stage_sources(kernel, full))
    shutil.copytree(rust_out, site / "rustdoc", ignore=shutil.ignore_patterns(".*"))
    sources.extend(source_listing(site, file) for file in
                   sorted((ROOT / "labs/support/teaching").glob("*-rust.rs")))
    doxygen(project, [project / "lib/heap/core"], site / "heap", "Rust 固定堆的 C 实现")
    libraries = [(f"rustdoc/{name.replace('-', '_')}/index.html", name) for name in packages[1:]]
    write_index(site, "Rust", rows, [*libraries, ("heap/index.html", "Rust 固定堆的 C 实现")], sources)


def publish(site: Path, destination: Path) -> None:
    """Replace a complete generated tree, dropping pages removed since the previous build."""
    previous = site.with_name(site.name + "-previous")
    if destination.exists():
        destination.rename(previous)
    try:
        site.rename(destination)
    except OSError:
        if previous.exists():
            previous.rename(destination)
        raise


def build() -> None:
    reference = ROOT / "reference"
    c = reference / "c-kernel"
    rust = reference / "rust-kernel"
    # The user-ABI part of lab 4 requires the read/write and wait paths of lab 7.
    stages = ["complete", *sorted((p.parent.name for p in (c / "stages").glob("lab*/Makefile")),
                                 key=lambda name: 7.5 if name == "lab4-abi" else int(name[3:]))]
    with tempfile.TemporaryDirectory(prefix=".kernel-docs-", dir=reference) as temporary:
        work = Path(temporary)
        c_site = work / "c-docs"
        rust_site = work / "rust-docs"
        build_c(c, stages, c_site)
        build_rust(rust, stages, rust_site, work)
        publish(c_site, c / "docs")
        publish(rust_site, rust / "docs")


if __name__ == "__main__":
    build()
