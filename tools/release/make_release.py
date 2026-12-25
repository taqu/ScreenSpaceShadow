"""Builds the release candidate from an explicit allowlist.

  python tools/release/make_release.py
"""
import hashlib, json, shutil, subprocess, zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
VERSION = "0.2.0-rc.1"
FILES = {  # package path: repository path
    "README.md": "release/README.md", "LICENSE": "LICENSE", "NOTICE": "release/NOTICE",
    "CMakeLists.txt": "release/CMakeLists.txt",
    **{p: p for p in ("release/product.cmake", "release/compile_manifest.json", "release/build.ps1",
                      "shaders/ScreenSpaceShadows.hlsl", "host/include/sss/screen_space_shadows.h",
                      "host/src/screen_space_shadows.cpp", "host/src/parallel.cpp", "third_party/bend_sss/bend_sss_cpu.h",
                      "third_party/bend_sss/LICENSE-2.0.txt", "third_party/bend_sss/PROVENANCE.md",
                      "examples/minimal/main.cpp", "tests/selection_test.cpp", "tests/package_smoke.ps1")},
    **{f"docs/{n}": f"release/docs/{n}" for n in ("integration.md", "shader_configuration.md", "benchmarks.md",
                                                  "release_notes.md", "example_output.png")},
}


def main():
    out = ROOT / "outputs" / "phase7_1" / "release"
    stage = out / f"screen-space-shadows-{VERSION}"
    shutil.rmtree(stage, ignore_errors=True)
    hashes = {}
    for packaged, source in sorted(FILES.items()):
        target = stage / packaged
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(ROOT / source, target)
        hashes[packaged] = hashlib.sha256(target.read_bytes()).hexdigest()
    head = subprocess.run(["git", "rev-parse", "HEAD"], cwd=ROOT, capture_output=True, text=True).stdout.strip()
    dirty = bool(subprocess.run(["git", "status", "--porcelain"], cwd=ROOT, capture_output=True, text=True).stdout.strip())
    manifest = {"version": VERSION, "source_revision": head, "uncommitted_changes": dirty, "files": hashes}
    (stage / "MANIFEST.json").write_bytes(json.dumps(manifest, indent=1).encode())
    archive = out / f"{stage.name}.zip"
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as z:
        for f in sorted(stage.rglob("*")):
            if f.is_file():
                z.write(f, f.relative_to(out))
    print(archive, len(hashes) + 1, "files", hashlib.sha256(archive.read_bytes()).hexdigest())


if __name__ == "__main__":
    main()
