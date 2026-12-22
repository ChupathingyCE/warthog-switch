#!/usr/bin/env python3
"""The self-updater's checks of a release (port/switch/host/host_update.c,
host_update_list.c), built and run on this machine: no console toolchain.

Two parts:

- port/switch/tests/host_update_list_test.c: the check of a release's signed
  list of its files, case by case.
- the updater itself, built with stand-ins for the console's parts
  (port/switch/tests/update_flow) and run against a folder that plays the
  release: a signed release is installed, and one whose list is missing, not
  signed by the build's key, changed, another build's, or whose archive is
  not the one the list names leaves the card as it was.

The keys are made here, for the test alone. Needs a C compiler ($CC, or cc),
the game's Monocypher and tomlc17 (the chupathingyce submodule, or --game) and
the openssl command (OpenSSL 3, or the one $OPENSSL names).

    tools/test_switch_update.py [--game <the game's checkout>]
"""

import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
HOST = ROOT / "port/switch/host"
TESTS = ROOT / "port/switch/tests"
ASSET = "halo-switch-release.zip"
# (an Ed25519 public key's DER: a prefix, then its 32 bytes)
PUBLIC_KEY_SIZE = 32


def openssl() -> str:
    return os.environ.get("OPENSSL", "openssl")


def run(arguments, **keywords):
    return subprocess.run([str(argument) for argument in arguments], check=True, **keywords)


def make_key(path: Path) -> bytes:
    """a throwaway key at path; its public half"""
    run([openssl(), "genpkey", "-algorithm", "ed25519", "-out", path])
    der = run([openssl(), "pkey", "-in", path, "-pubout", "-outform", "DER"], capture_output=True).stdout
    return der[-PUBLIC_KEY_SIZE:]


def sign(path: Path, key: Path) -> None:
    """path.sig: the signature of path's bytes, as 128 hex digits and a line feed"""
    signature = run([openssl(), "pkeyutl", "-sign", "-inkey", key, "-rawin", "-in", path], capture_output=True).stdout
    Path(f"{path}.sig").write_text(signature.hex() + "\n")


def make_archive(path: Path, tag: str) -> None:
    """a release's archive, stored as the releases' are, small enough to stay under one progress step"""
    with zipfile.ZipFile(path, "w", zipfile.ZIP_STORED) as archive:
        archive.writestr("halo.nro", f"program {tag}" * 2000)
        archive.writestr("halo_guest.elf", f"image {tag}" * 3000)
        archive.writestr("brokers.txt", "a broker\n")
        archive.writestr("menus/chupathingy/main.xml", "<menu/>")
        archive.writestr("README.md", "not the updater's")


def list_text(archive: Path, build: int = 57) -> str:
    data = archive.read_bytes()
    return json.dumps({
        "format": "warthog-switch-updates 1", "build": build, "version": "0.9.0", "commit": "0" * 40,
        "files": [{"name": ASSET, "size": len(data), "sha256": hashlib.sha256(data).hexdigest()}],
    }, indent=2) + "\n"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--game", type=Path, default=ROOT / "chupathingyce")
    parser.add_argument("--keep", action="store_true", help="keep the work folder")
    arguments = parser.parse_args()
    third_party = arguments.game / "port/third_party"
    monocypher = third_party / "monocypher"
    toml = next((path.parent for path in third_party.rglob("tomlc17.c")), None)
    if not (monocypher / "monocypher-ed25519.c").is_file() or toml is None:
        print(f"no game checkout at {arguments.game} (git submodule update --init, or --game)")
        return 2
    compiler = os.environ.get("CC", "cc")
    work = Path(tempfile.mkdtemp(prefix="switch-update-test-"))
    failed = []
    try:
        crypto = [monocypher / "monocypher.c", monocypher / "monocypher-ed25519.c"]
        flags = ["-O1", "-g", "-Wall", "-Wextra", "-fsanitize=address,undefined", "-fno-sanitize-recover=undefined"]

        # 1. the list's check
        run([compiler, *flags, f"-I{HOST}", f"-I{monocypher}", TESTS / "host_update_list_test.c",
             HOST / "host_update_list.c", *crypto, "-o", work / "list_test"])
        if subprocess.run([str(work / "list_test")]).returncode != 0:
            failed.append("host_update_list_test")

        # 2. the updater, as build 50, with the test's key as its release key
        source = work / "source"
        source.mkdir()
        for name in ("host_update.c", "host_update_list.c", "host_update_list.h", "host_ui.h"):
            shutil.copy(HOST / name, source / name)
        for path in (TESTS / "update_flow").iterdir():
            shutil.copy(path, source / path.name)
        (work / "guest").mkdir()
        shutil.copy(ROOT / "port/switch/guest/dk_shaders.h", work / "guest/dk_shaders.h")
        key, other_key = work / "key.pem", work / "other.pem"
        public = make_key(key)
        make_key(other_key)
        (source / "update_key.h").write_text(
            "static const unsigned char update_public_keys[][32] =\n{\n\t{ 0 },\n\t{ "
            + ", ".join(f"0x{byte:02x}" for byte in public) + " },\n};\n")
        run([compiler, *flags, "-DHALO_BUILD_NUMBER=50", f"-I{source}", f"-I{monocypher}", f"-I{toml}",
             source / "host_update.c", source / "host_update_list.c", source / "update_driver.c", *crypto,
             toml / "tomlc17.c", "-o", work / "update_driver"])

        def case(name: str, prepare, installed: bool) -> None:
            card, release = work / "card", work / "release"
            for folder in (card, release):
                shutil.rmtree(folder, ignore_errors=True)
                folder.mkdir()
            (card / "halo.nro").write_text("old program")
            (card / "halo_guest.elf").write_text("old image")
            # (what an update that was cut off left: never used, and taken away)
            (card / "halo_guest.elf.part").write_text("half an image")
            make_archive(release / ASSET, "new")
            (release / "updates.json").write_text(list_text(release / ASSET))
            sign(release / "updates.json", key)
            prepare(release)
            result = subprocess.run([str(work / "update_driver"), str(card), str(release)], capture_output=True,
                                    text=True)
            files = sorted(path.relative_to(card).as_posix() for path in card.rglob("*") if path.is_file())
            program = (card / "halo.nro").read_text()
            image = (card / "halo_guest.elf").read_text()
            asked_for_archive = f"get: {ASSET}" in result.stdout
            if installed:
                good = (result.returncode == 0 and program.startswith("program new") and image.startswith("image new")
                        and files == ["brokers.txt", "halo.nro", "halo_guest.elf", "menus/chupathingy/main.xml"]
                        and "[UPDATE INSTALLED]" in result.stdout)
            else:
                good = (result.returncode == 0 and program == "old program" and image == "old image"
                        and files == ["halo.nro", "halo_guest.elf"]
                        and "[THE UPDATE DID NOT FINISH]" in result.stdout and "[UPDATE INSTALLED]" not in result.stdout)
            said = [line[len("screen: "):] for line in result.stdout.splitlines() if "DID NOT FINISH" in line]
            print(("ok      " if good else "FAILED  ") + name + (f": {said[0]}" if said else ""))
            if not good:
                print(result.stdout, result.stderr, files, sep="\n")
                failed.append(name)
            return asked_for_archive

        def other_archive(release: Path) -> None:
            make_archive(release / ASSET, "odd")

        def longer(release: Path) -> None:
            with open(release / ASSET, "ab") as archive:
                archive.write(b"more")

        def shorter(release: Path) -> None:
            (release / ASSET).write_bytes((release / ASSET).read_bytes()[:-4])

        def changed_list(release: Path) -> None:
            path = release / "updates.json"
            path.write_text(path.read_text().replace("0.9.0", "0.9.1"))

        def new_list_old_signature(release: Path) -> None:
            other_archive(release)
            (release / "updates.json").write_text(list_text(release / ASSET))

        def other_build(release: Path) -> None:
            (release / "updates.json").write_text(list_text(release / ASSET, 56))
            sign(release / "updates.json", key)

        case("a release with a signed list is installed", lambda release: None, True)
        case("another archive under the signed list", other_archive, False)
        case("an archive with more after it", longer, False)
        case("an archive cut short", shorter, False)
        # (and for these the archive is never asked for)
        for name, prepare in (
            ("a release with no list", lambda release: (release / "updates.json").unlink()),
            ("a list with no signature", lambda release: (release / "updates.json.sig").unlink()),
            ("a list signed by another key", lambda release: sign(release / "updates.json", other_key)),
            ("a list changed after it was signed", changed_list),
            ("a new list under the old signature", new_list_old_signature),
            ("another build's list", other_build),
        ):
            if case(name, prepare, False):
                print(f"FAILED  {name}: the archive was downloaded")
                failed.append(name + " (archive downloaded)")
    finally:
        if arguments.keep:
            print(f"kept: {work}")
        else:
            shutil.rmtree(work, ignore_errors=True)
    if failed:
        print(f"{len(failed)} failed: {', '.join(failed)}")
        return 1
    print("test_switch_update: all passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
