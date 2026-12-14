#!/usr/bin/env python3
"""The SIMD guard's check (ADR-0003 6.2): every string kernel in simd_guard keeps its vector
instructions, so that no compiler turns a kernel scalar without a test failing.

    check_simd_guard.py <simd_guard executable> <objdump> <nm>

Runs the executable for its table (simd_guard.cpp: per kernel its symbol, the least number of
vector floating-point instructions it must hold, and the most scalar floating-point instructions
it may hold, or -1 for a kernel with the scalar tail; and twins, a kernel with the scalar tail on
StringLayout's blocks and the same kernel on contiguous columns (or "twin_scalar": a pass whose sums
are serial chains, the A6 idle commit's lifted_idle, which need not hold a vector instruction but
holds the same floating-point instructions as its contiguous form), which must hold the same counts
where the twins' type fuses its multiply-add (the slice's fast_fma_double or fast_fma_float): the
blocked kernel's tail must be vectorized as the contiguous one's (before the negated columns, a
compiler could fold the free increment's negation into the multiply-add in scalar code and not
in vector code, so which tail modes ran in vectors decided the sign of an exactly zero
increment; with them no sign depends on it, and the rule guards the tail's speed); where the
type does not fuse, a difference is reported as a note), disassembles the
executable, assigns each instruction to the function whose symbol starts at or below its address
(nm), and checks each kernel's counts. A universal macOS binary is checked slice by slice, each
with the table of that slice run under `arch`; a slice that cannot run on this machine is reported
and not checked. On the scalar backend there is nothing to guard. Exits 0 when every checked
kernel passes.
"""

from __future__ import annotations

import bisect
import re
import subprocess
import sys

ARM_FP = {
    "fadd",
    "fsub",
    "fmul",
    "fdiv",
    "fmla",
    "fmls",
    "fneg",
    "fabs",
    "fmadd",
    "fmsub",
    "fnmadd",
    "fnmsub",
    "fnmul",
    "faddp",
    "fcvt",
    "fcvtl",
    "fcvtl2",
}
# x86: packed (pd, ps) or scalar (sd, ss) arithmetic, AT&T or Intel syntax alike
X86_FP = re.compile(
    r"^v?(?:add|sub|mul|div|f?n?m(?:add|sub)\d*|xor|andn|and|hadd|min|max|sqrt|cvtps2|cvtss2|cvtpd2|cvtsd2)"
    r"(pd|ps|sd|ss)$"
)
INSN = re.compile(r"^\s*([0-9a-fA-F]+):\s+(\S+)\s*(.*)$")


def run(cmd: list[str]) -> str:
    return subprocess.run(cmd, check=True, capture_output=True, text=True).stdout


def slices(exe: str) -> list[str | None]:
    """The architectures of a universal Mach-O binary, or [None] for a single-architecture one."""
    if sys.platform != "darwin":
        return [None]
    try:
        archs = run(["lipo", "-archs", exe]).split()
    except (OSError, subprocess.CalledProcessError):
        return [None]
    return archs if len(archs) > 1 else [None]


def table(
    exe: str, arch: str | None
) -> tuple[dict[str, str], list[tuple[str, int, int]], list[tuple[str, str, bool]]]:
    out = run(["arch", f"-{arch}", exe] if arch else [exe])
    head: dict[str, str] = {}
    kernels: list[tuple[str, int, int]] = []
    # (blocked, contiguous, whether the contiguous one must hold a vector instruction)
    twins: list[tuple[str, str, bool]] = []
    for line in out.splitlines():
        parts = line.split()
        if parts and parts[0] == "backend":
            head = dict(zip(parts[0::2], parts[1::2], strict=False))
        elif parts and parts[0] == "kernel":
            kernels.append((parts[1], int(parts[2]), int(parts[3])))
        elif parts and parts[0] in ("twin", "twin_scalar"):
            twins.append((parts[1], parts[2], parts[0] == "twin"))
    return head, kernels, twins


def symbols(nm: str, exe: str, arch: str | None) -> list[tuple[int, str]]:
    cmd = [nm, "-n"] + ([f"--arch={arch}"] if arch else []) + [exe]
    syms = []
    for line in run(cmd).splitlines():
        parts = line.split()
        if len(parts) == 3 and parts[1] in ("T", "t"):
            syms.append(
                (int(parts[0], 16), parts[2].lstrip("_") if sys.platform == "darwin" else parts[2])
            )
    return sorted(syms)


def classify(arch: str, mnemonic: str, operands: str) -> str | None:
    """'v' for a vector floating-point instruction, 's' for a scalar one, None otherwise."""
    if arch == "arm64":
        if mnemonic.split(".")[0] not in ARM_FP:
            return None
        dest = operands.split(",")[0].strip()
        return "v" if dest.startswith("v") else "s"
    m = X86_FP.match(mnemonic)
    if not m:
        return None
    return "v" if m.group(1) in ("pd", "ps") else "s"


def counts(
    objdump: str, exe: str, arch: str | None, isa: str, syms: list[tuple[int, str]]
) -> dict[str, list[int]]:
    cmd = [objdump, "-d", "--no-show-raw-insn"] + ([f"--arch={arch}"] if arch else []) + [exe]
    starts = [a for a, _ in syms]
    names = [n for _, n in syms]
    result: dict[str, list[int]] = {}
    for line in run(cmd).splitlines():
        m = INSN.match(line)
        if not m:
            continue
        addr = int(m.group(1), 16)
        i = bisect.bisect_right(starts, addr) - 1
        if i < 0:
            continue
        kind = classify(isa, m.group(2), m.group(3))
        if kind is None:
            continue
        c = result.setdefault(names[i], [0, 0])
        c[0 if kind == "v" else 1] += 1
    return result


def main(argv: list[str]) -> int:
    if len(argv) != 4:
        print(__doc__)
        return 2
    exe, objdump, nm = argv[1:]
    failures = 0
    checked = 0
    for arch in slices(exe):
        label = arch or "native"
        try:
            head, kernels, twins = table(exe, arch)
        except (OSError, subprocess.CalledProcessError) as e:
            print(f"slice {label}: not checked, it does not run here ({e})")
            continue
        print(
            f"slice {label}: backend {head.get('backend')}, {len(kernels)} kernels, widths double "
            f"{head.get('width_double')} float {head.get('width_float')}, fast FMA float "
            f"{head.get('fast_fma_float')} double {head.get('fast_fma_double')}"
        )
        if head.get("backend") == "scalar":
            print(f"slice {label}: the scalar backend, nothing to guard")
            continue
        isa = head.get("arch", "")
        if isa not in ("arm64", "x86_64"):
            print(f"slice {label}: no instruction classes for architecture {isa!r}, not checked")
            continue
        syms = symbols(nm, exe, arch)
        found = counts(objdump, exe, arch, isa, syms)
        for symbol, min_vector, max_scalar in kernels:
            vec, sca = found.get(symbol, [0, 0])
            ok = vec >= min_vector and (max_scalar < 0 or sca <= max_scalar)
            checked += 1
            if not ok:
                failures += 1
            limit = f"at most {max_scalar}" if max_scalar >= 0 else "not limited"
            verdict = "ok  " if ok else "FAIL"
            print(
                f"{verdict} {label} {symbol}: {vec} vector (at least {min_vector}), "
                f"{sca} scalar ({limit})"
            )
        fused = {"d": head.get("fast_fma_double") == "1", "f": head.get("fast_fma_float") == "1"}
        for blocked, contiguous, vector in twins:
            got = found.get(blocked, [0, 0])
            want = found.get(contiguous, [0, 0])
            ok = got == want and (want[0] > 0 if vector else want[0] + want[1] > 0)
            # The twins' type: the symbols name it after the kernel ("_d_" double, "_f_" float).
            kind = "d" if "_d_" in blocked else "f" if "_f_" in blocked else None
            required = kind is None or fused[kind]
            checked += 1
            if not ok and required:
                failures += 1
            verdict = "ok  " if ok else "FAIL" if required else "note"
            print(
                f"{verdict} {label} {blocked}: {got[0]} vector, {got[1]} scalar, as {contiguous}: "
                f"{want[0]} vector, {want[1]} scalar"
            )
    print(f"simd guard: {checked} kernels checked, {failures} failed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
