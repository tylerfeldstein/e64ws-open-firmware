#!/usr/bin/env python3
"""Make an update package of our system, signed: the .swu that coffee-update installs on the grinder.

  package.py IMAGES OUT.swu [--key PEM] [--version V00.01-20261203]

IMAGES is the folder build.sh writes, os/out/: rootfs.ext4.gz, rollback.scr and version. The package is an
SWUpdate container as the stock's is (the stock package's own sw-description, [firmware]): a cpio "newc"
archive whose first member is sw-description, its second sw-description.sig, then the files sw-description names,
each with its SHA-256. The signature is RSA PKCS #1 v1.5 over SHA-256 of sw-description, which SWUpdate checks with
the public key in the image (SIGALG_RAWRSA, os/board/swupdate.config), the way the stock's packages are signed.

The private key is ~/.config/coffee/swupdate-key.pem unless --key names another. It is handed to OpenSSL by its path
and never read, copied or printed here.

Where the stock's package carries an application and a root filesystem for each slot (emmc,systemA and appA, ...),
ours carries one root filesystem, our programs in it, for either slot: the selection coffee,slot-a writes partition
4 and coffee,slot-b partition 5 (the hardware map, "Storage"). Each also puts rollback.scr on the boot partition and
sets U-Boot's bootsystem to its slot, dest_dev to its partition and coffee_tries to 0; SWUpdate sets ustate to 1
after that, and the boot tries the new slot once (../boot/rollback.cmd).
"""

import argparse
import hashlib
import os
import re
import subprocess
import sys
import tempfile

HARDWARE = "100"  # the revision in /etc/hwrevision, "HEM-HSG-HMI-P01 100": the board's scl (os/board/post-build.sh)
SLOTS = {"slot-a": ("A", "/dev/mmcblk1p4"), "slot-b": ("B", "/dev/mmcblk1p5")}
IMAGE, FAILSAFE = "rootfs.ext4.gz", "rollback.scr"


def semver(version):
    """Our version in the stock's form, V00.01-20261203 (programs/CMakeLists.txt), as SWUpdate compares versions:
    0.1.20261203. Its parts are past 65535, so SWUpdate takes it as a semantic version, never as four numbers."""
    m = re.fullmatch(r"V(\d{1,2})\.(\d{1,2})-(\d{1,8})", version)
    if not m:
        raise ValueError(f"not a version of ours: {version!r}")
    return ".".join(str(int(part)) for part in m.groups())


def sha256(path):
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for piece in iter(lambda: handle.read(1 << 20), b""):
            digest.update(piece)
    return digest.hexdigest()


def description(version, image_sum, failsafe_sum):
    slots = []
    for name, (system, device) in SLOTS.items():
        slots.append(f"""		{name}: {{
			images: (
				{{
					filename = "{IMAGE}";
					sha256 = "{image_sum}";
					type = "raw";
					device = "{device}";
					compressed = "zlib";
				}}
			);
			files: (
				{{
					filename = "{FAILSAFE}";
					sha256 = "{failsafe_sum}";
					type = "rawfile";
					path = "/boot/firmware/{FAILSAFE}";
					atomic-install = true;
				}}
			);
			bootenv: (
				{{ name = "bootsystem"; value = "{system}"; }},
				{{ name = "dest_dev"; value = "{device}"; }},
				{{ name = "coffee_tries"; value = "0"; }}
			);
		}};""")
    body = "\n".join(slots)
    return f"""software =
{{
	version = "{semver(version)}";
	description = "coffee {version}";
	hardware-compatibility: [ "{HARDWARE}" ];

	coffee: {{
{body}
	}};
}};
"""


def cpio_member(out, name, data_path=None, data=None, ino=1):
    """One member of a cpio "newc" archive, as SWUpdate reads it (070701, every field 8 hex digits)."""
    size = len(data) if data is not None else os.path.getsize(data_path)
    encoded = name.encode() + b"\0"
    fields = [ino, 0o100644, 0, 0, 1, 0, size, 0, 0, 0, 0, len(encoded), 0]
    header = b"070701" + b"".join(f"{f:08X}".encode() for f in fields)
    out.write(header + encoded)
    out.write(b"\0" * (-(len(header) + len(encoded)) % 4))
    if data is not None:
        out.write(data)
    elif data_path is not None:
        with open(data_path, "rb") as handle:
            for piece in iter(lambda: handle.read(1 << 20), b""):
                out.write(piece)
    out.write(b"\0" * (-size % 4))


def sign(manifest, key):
    """The signature of `manifest` with the key at `key`, by OpenSSL; the key stays in its file."""
    with tempfile.TemporaryDirectory() as folder:
        path = os.path.join(folder, "sw-description")
        with open(path, "wb") as handle:
            handle.write(manifest)
        result = subprocess.run(["openssl", "dgst", "-sha256", "-sign", key, path], capture_output=True, timeout=60)
    if result.returncode != 0 or not result.stdout:
        raise RuntimeError("openssl could not sign with the key given")  # its own words may name the key: not shown
    return result.stdout


def make(images, out, key, version=None):
    if version is None:
        with open(os.path.join(images, "version")) as handle:
            version = handle.read().strip()
    image, failsafe = os.path.join(images, IMAGE), os.path.join(images, FAILSAFE)
    manifest = description(version, sha256(image), sha256(failsafe)).encode()
    signature = sign(manifest, key)
    partial = out + ".part"
    with open(partial, "wb") as handle:
        cpio_member(handle, "sw-description", data=manifest, ino=1)
        cpio_member(handle, "sw-description.sig", data=signature, ino=2)
        cpio_member(handle, IMAGE, data_path=image, ino=3)
        cpio_member(handle, FAILSAFE, data_path=failsafe, ino=4)
        cpio_member(handle, "TRAILER!!!", data=b"", ino=0)
    os.replace(partial, out)
    return version


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("images", help="the folder with rootfs.ext4.gz, rollback.scr and version (os/out)")
    parser.add_argument("out", help="the package to write, a .swu")
    parser.add_argument("--key", default=os.path.expanduser("~/.config/coffee/swupdate-key.pem"),
                        help="the private key that signs (default ~/.config/coffee/swupdate-key.pem)")
    parser.add_argument("--version", help="the version, V00.01-YYYYMMDD (default: the one in IMAGES/version)")
    args = parser.parse_args()
    if not os.path.isfile(args.key):
        sys.exit(f"no signing key at {args.key}")
    try:
        version = make(args.images, args.out, args.key, args.version)
    except (OSError, ValueError, RuntimeError, subprocess.TimeoutExpired) as error:
        sys.exit(f"no package: {error}")
    print(f"{args.out}: coffee {version} ({semver(version)}), {os.path.getsize(args.out)} bytes")


if __name__ == "__main__":
    main()
