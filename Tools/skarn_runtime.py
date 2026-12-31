"""Linux runtime boundary shared by Block Lab and tiered execution."""
import ctypes as c
import os
from pathlib import Path
import signal
import subprocess
import time


def bind(root, index, data, harness=None):
    obj = root / f'kernel{index}.o'
    path = root / f'kernel{index}.so'
    obj.write_bytes(data)
    files = [obj] if harness is None else [harness, obj]
    subprocess.run(['ld', '-shared', '-Bsymbolic', '-z', 'now', '-z', 'separate-code',
                    '-z', 'noexecstack', '-z', 'text', '--no-undefined', '-o', path,
                    *files], check=True, timeout=10)
    path.chmod(0o500)
    return path


def load(path):
    module = c.CDLL(str(path), mode=os.RTLD_NOW | os.RTLD_LOCAL)
    info = path.stat()
    executable = False
    with Path('/proc/self/maps').open() as maps:
        for line in maps:
            _, rights, _, device, inode, *_ = line.split()
            if int(inode) != info.st_ino:
                continue
            major, minor = device.split(':')
            if os.makedev(int(major, 16), int(minor, 16)) != info.st_dev:
                continue
            if 'x' in rights:
                if 'w' in rights:
                    raise RuntimeError('writable executable mapping')
                executable = True
    if not executable:
        raise RuntimeError('no executable segment')
    return module


def isolate():
    # No I/O after the filter is loaded. The child communicates through a
    # preallocated mapping and can only terminate via exit or exit_group.
    lib = c.CDLL('libseccomp.so.2')
    lib.seccomp_init.argtypes = [c.c_uint32]
    lib.seccomp_init.restype = c.c_void_p
    lib.seccomp_syscall_resolve_name.argtypes = [c.c_char_p]
    lib.seccomp_rule_add.argtypes = [c.c_void_p, c.c_uint32, c.c_int, c.c_uint]
    lib.seccomp_load.argtypes = [c.c_void_p]
    ctx = lib.seccomp_init(0x80000000)  # SCMP_ACT_KILL_PROCESS
    if not ctx:
        os._exit(70)
    for name in (b'exit', b'exit_group'):
        nr = lib.seccomp_syscall_resolve_name(name)
        if nr < 0 or lib.seccomp_rule_add(ctx, 0x7fff0000, nr, 0):
            os._exit(70)
    if lib.seccomp_load(ctx):
        os._exit(70)
    return lib


def wait_for_child(pid, timeout):
    end = time.monotonic() + timeout
    while True:
        done, status = os.waitpid(pid, os.WNOHANG)
        if done:
            rc = os.waitstatus_to_exitcode(status)
            if rc:
                raise RuntimeError(f'isolated worker exited with {rc}')
            return
        if time.monotonic() >= end:
            os.kill(pid, signal.SIGKILL)
            os.waitpid(pid, 0)
            raise TimeoutError('worker time limit exceeded')
        time.sleep(0.002)


