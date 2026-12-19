"""Run the pure monitoring code as Cortex-M instructions without a board."""
from pathlib import Path
import os
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

from unicorn import Uc, UC_ARCH_ARM, UC_MODE_MCLASS, UC_MODE_THUMB
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_SP

ROOT = Path(__file__).resolve().parents[1]
CORE = Path(os.environ.get("PLATFORMIO_CORE_DIR", Path.home() / ".platformio"))
TOOLS = CORE / "packages/toolchain-gccarmnoneeabi/bin"


def tool(name):
    exe = "arm-none-eabi-" + name + (".exe" if sys.platform == "win32" else "")
    return str(TOOLS / exe) if (TOOLS / exe).exists() else shutil.which(exe) or exe


def run():
    base = 0x08000000
    end = base + 0x1fffe
    with TemporaryDirectory() as directory:
        elf = Path(directory) / "tests.elf"
        image = elf.with_suffix(".bin")
        subprocess.run([tool("gcc"), "-mcpu=cortex-m4", "-mthumb", "-Os", "-std=c11",
                        "-ffreestanding", "-Wall", "-Wextra", "-Werror", "-nostartfiles",
                        "-Wl,-e,main", f"-Wl,-Ttext={base:#x}", "-Iinclude", "src/monitor.c",
                        "src/rw007.c", "test/monitor_test.c", "-o", elf], cwd=ROOT, check=True)
        subprocess.run([tool("objcopy"), "-O", "binary", elf, image], check=True)
        symbols = subprocess.check_output([tool("nm"), elf], text=True).splitlines()
        entry = next(int(s.split()[0], 16) for s in symbols if s.endswith(" T main"))
        cpu = Uc(UC_ARCH_ARM, UC_MODE_MCLASS | UC_MODE_THUMB)
        cpu.mem_map(base, 0x20000)
        cpu.mem_map(0x20000000, 0x20000)
        cpu.mem_write(base, image.read_bytes())
        cpu.reg_write(UC_ARM_REG_SP, 0x20020000)
        cpu.reg_write(UC_ARM_REG_LR, end | 1)
        cpu.emu_start(entry | 1, end, count=200000)
        if cpu.reg_read(UC_ARM_REG_PC) != end:
            raise SystemExit("Test did not return before instruction limit")
        line = cpu.reg_read(UC_ARM_REG_R0)
        if line:
            raise SystemExit(f"Failed at monitor_test.c line {line}")
        print("PASS: sensor decoding, independent audio/environment alerts, tick wrap and RW007 frames")


if __name__ == "__main__":
    run()
