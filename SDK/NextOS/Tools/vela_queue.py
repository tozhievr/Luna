"""Run locally built Vela tests with a simulated NextOS system call gate."""
import ctypes as c
import mmap
import struct


def run(data, meta, gate, page, protect, word):
    # Only run our locally built example. Replace the verified NPABI gate with
    # a jump to the test queue before granting execute permission to any Vela page.
    stub = bytes.fromhex("4889f84889f74889d64889ca0f05c3")
    if data.count(stub) != 1:
        raise ValueError("expected exactly one NextOS syscall gate")
    target = struct.pack("<Q", c.cast(gate, c.c_void_p).value)
    data = data.replace(stub, b"\x48\xb8" + target + b"\xff\xe0\xcc\xcc\xcc")
    area = mmap.mmap(-1, meta["span"], prot=mmap.PROT_WRITE | mmap.PROT_READ)
    base = c.addressof(word.from_buffer(area))
    for part in meta["maps"]:
        dest = part["rva"]
        start, size = part["fo"], part["file_len"]
        area[dest:dest + size] = data[start:start + size]
        mode = {1: 5, 2: 1, 3: 3, 4: 3}[part["class"]]
        if protect(base + dest, part["mem_len"], mode):
            raise OSError("cannot map Vela")
    fn = c.CFUNCTYPE(c.c_int, c.c_void_p)(base + meta["entry"])
    status = fn(c.addressof(page))
    return status
