"""Builds the release candidate from an explicit allowlist.

  python tools/release/make_release.py

Writes outputs/final_release/release/screen-space-shadows-<VERSION>.zip and .zip.sha256. Earlier
candidates (outputs/phase7_1) are not touched. Refuses to overwrite an existing archive.
"""
import hashlib, json, shutil, subprocess, sys, zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
VERSION = "0.2.0-rc.2"
QUALIFICATION_RUN = "final-20261226-01"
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
SCOPE = {
    "api": "D3D12, shader model 6.0 (6.6 for the min/max traversal), wave operations",
    "sample_counts": "12..63 (default 60), 128, 256",
    "packaged_counts": [16, 32, 60, 128, 256],
    "tested_devices": {"NVIDIA GeForce RTX 4070 Ti SUPER": "all packaged configurations (this candidate)",
                       "Intel UHD Graphics 770": "original and parallel paths (this candidate)",
                       "NVIDIA GeForce RTX 4060 Ti": "0.2.0-rc.1 (same shader source), not rerun for this candidate"},
    "depth": "reversed-Z only",
    "untested": "AMD and all other hardware",
}


def sha(data):
    return hashlib.sha256(data).hexdigest()


def git(*args):
    return subprocess.run(["git", *args], cwd=ROOT, capture_output=True, text=True, check=True).stdout


def tree_digest(paths):
    """sha256 over "<file sha256>  <path>" lines of the sorted paths."""
    return sha("".join(f"{sha((ROOT / p).read_bytes())}  {p}\n" for p in sorted(paths)).encode())


def main():
    out = ROOT / "outputs" / "final_release" / "release"
    name = f"screen-space-shadows-{VERSION}"
    stage, archive = out / name, out / f"{name}.zip"
    if archive.exists():
        sys.exit(f"{archive} exists: earlier candidates are not overwritten")
    shutil.rmtree(stage, ignore_errors=True)
    hashes = {}
    for packaged, source in sorted(FILES.items()):
        target = stage / packaged
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(ROOT / source, target)
        hashes[packaged] = sha(target.read_bytes())
    status = git("status", "--porcelain").splitlines()
    repository = [p for p in (git("ls-files") + git("ls-files", "--others", "--exclude-standard")).splitlines() if (ROOT / p).is_file()]
    manifest = {
        "version": VERSION,
        "source_revision": git("rev-parse", "HEAD").strip(),
        "uncommitted_changes": bool(status),
        "changed_paths": [line[3:] for line in status],
        "package_source_digest": tree_digest(FILES.values()),
        "repository_tree_digest": tree_digest(repository),
        "supported_scope": SCOPE,
        "provenance": {"built_by": "tools/release/make_release.py", "qualification_run": QUALIFICATION_RUN,
                       "bytecode_included": False, "signature": None},
        "files": hashes,
    }
    (stage / "MANIFEST.json").write_bytes(json.dumps(manifest, indent=1).encode())
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as z:
        for f in sorted(stage.rglob("*")):
            if f.is_file():  # fixed timestamp: the same inputs give the same archive
                info = zipfile.ZipInfo(f.relative_to(out).as_posix(), date_time=(2026, 1, 1, 0, 0, 0))
                info.compress_type = zipfile.ZIP_DEFLATED
                z.writestr(info, f.read_bytes())
    digest = sha(archive.read_bytes())
    Path(f"{archive}.sha256").write_bytes(f"{digest} *{archive.name}\n".encode())
    print(archive, len(hashes) + 1, "files", digest)


if __name__ == "__main__":
    main()
