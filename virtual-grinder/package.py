# A made-up update package for the virtual grinder: an archive whose first member, sw-description, says
# "coffee VERSION", as our packages' do, and SIZE MB of filler after it. Not signed: only the virtual grinder's SWUpdate
# (tools/swupdate) takes it; the grinder's refuses it.
#
#   python3 -I firmware/virtual-grinder/package.py V00.01-20991231 FILE [SIZE]
import os
import sys

version, path = sys.argv[1], sys.argv[2]
size_mb = float(sys.argv[3]) if len(sys.argv) > 3 else 8


def member(name, data):
    name_bytes = name.encode() + b"\0"
    head = b"070701" + b"".join(b"%08X" % v for v in (0, 0o100644, 0, 0, 1, 0, len(data), 0, 0, 0, 0, len(name_bytes), 0))
    pad = lambda n: b"\0" * (-n % 4)
    return head + name_bytes + pad(len(head) + len(name_bytes)) + data + pad(len(data))


description = ('software = { version = "%s"; description = "coffee %s"; };\n' % (version, version)).encode()
with open(path, "wb") as f:
    f.write(member("sw-description", description))
    f.write(member("rootfs.ext4.gz", os.urandom(int(size_mb * 1024 * 1024))))
    f.write(member("TRAILER!!!", b""))
print("%s: coffee %s, %d bytes" % (path, version, os.path.getsize(path)))
