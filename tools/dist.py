#!/usr/bin/env python3
"""What a release is made of, once tools/release.sh has filled docs/firmware and kernel/.

    python3 tools/dist.py notes 0.2.0          that version's part of CHANGELOG.md
    python3 tools/dist.py files 0.2.0 dist     the release's files, under their release names
"""
import os, shutil, sys, zipfile

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")


def notes(version):
    out, inside = [], False
    for line in open(os.path.join(ROOT, "CHANGELOG.md"), encoding="utf-8"):
        if line.startswith("## "):
            if inside:
                break
            inside = line[3:].split()[0] == version
            continue
        if inside:
            out.append(line)
    return "".join(out).strip() + "\n"


def files(version, out):
    docs = os.path.join(ROOT, "docs"); os.makedirs(out, exist_ok=True)
    fw = os.path.join(docs, "firmware")
    for name, end in (("firmware.bin", "-ota"), ("bootloader.bin", "-bootloader"),
                      ("partitions.bin", "-partitions"), ("boot_app0.bin", "-boot_app0")):
        shutil.copy(os.path.join(fw, name), os.path.join(out, f"gba-link-{version}{end}.bin"))
    # the kernels: renamed to ezkernelnew.bin on the microSD, see README
    kernel = os.path.join(ROOT, "kernel")
    shutil.copy(os.path.join(kernel, "ezkernelnew-link-1.03.bin"), os.path.join(out, "gba-link-kernel-1.03.bin"))
    shutil.copy(os.path.join(kernel, "ezkernelnew-link-1.03-v8.bin"), os.path.join(out, "gba-link-kernel-1.03-v8-experimental.bin"))
    with zipfile.ZipFile(os.path.join(out, "gba-link-case.zip"), "w", zipfile.ZIP_DEFLATED) as z:
        case = os.path.join(docs, "case")
        for folder, _, names in sorted(os.walk(case)):
            for name in sorted(names):
                if name.endswith(".stl"):
                    path = os.path.join(folder, name)
                    z.write(path, os.path.join("gba-link-case", os.path.relpath(path, case)))
    return sorted(os.listdir(out))


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "notes":
        text = notes(sys.argv[2])
        if not text.strip():
            sys.exit(f"CHANGELOG.md has no section for {sys.argv[2]}")
        sys.stdout.write(text)
    elif len(sys.argv) == 4 and sys.argv[1] == "files":
        print("\n".join(files(sys.argv[2], sys.argv[3])))
    else:
        sys.exit(__doc__)
