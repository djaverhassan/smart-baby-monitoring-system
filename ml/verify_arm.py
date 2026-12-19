"""Replay held-out WAVs through the compiled Cortex-M4F model using Unicorn."""
import csv
import sys
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory

from scipy.io import wavfile
from scipy.signal import resample_poly
import numpy as np
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_MODE_MCLASS
from unicorn.arm_const import (UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0,
                               UC_ARM_REG_SP, UC_ARM_REG_C1_C0_2, UC_ARM_REG_FPEXC)
from fetch import CACHE, ROOT

sys.path.insert(0, str(ROOT / "firmware/tools"))
from test_arm import tool


def build(temp):
    elf, binary = temp / "verify.elf", temp / "verify.bin"
    wrapper = temp / "check.c"
    wrapper.write_text("""
#include "cry.h"
static Features state;
static Confirmation confirm;
unsigned check(int first) {
    if (first) cry_reset(&state, &confirm);
    CryResult result;
    const int16_t *pcm = (const int16_t *)0x20004000;
    for (unsigned i=0; i<50; ++i) {
        if (cry_push(&state,&confirm,pcm + 320*i,&result) != (i==49)) return 0xffff;
    }
    return result.score | (result.detected << 16);
}
""", encoding="ascii")
    subprocess.run([tool("gcc"), "-mcpu=cortex-m4", "-mthumb", "-Os", "-ffreestanding",
                    "-mfpu=fpv4-sp-d16", "-mfloat-abi=hard", "-fno-math-errno", "-nostartfiles",
                    "-Wl,-e,check", "-Wl,-Ttext=0x08000000", "-Wl,-Tdata=0x20000000",
                    "-Iinclude", "src/cry.c", wrapper, "-lm", "-o", elf],
                   cwd=ROOT / "firmware", check=True)
    subprocess.run([tool("objcopy"), "-O", "binary", "-j", ".text", "-j", ".rodata",
                    elf, binary], check=True)
    names = subprocess.check_output([tool("nm"), elf], text=True).splitlines()
    entry = next(int(s.split()[0], 16) for s in names if s.endswith(" T check"))
    cpu = Uc(UC_ARCH_ARM, UC_MODE_MCLASS | UC_MODE_THUMB)
    cpu.mem_map(0x08000000, 0x20000)
    cpu.mem_map(0x20000000, 0x20000)
    cpu.mem_write(0x08000000, binary.read_bytes())
    cpu.reg_write(UC_ARM_REG_C1_C0_2, 0xf << 20)
    cpu.reg_write(UC_ARM_REG_FPEXC, 1 << 30)

    def classify(audio, first):
        cpu.mem_write(0x20004000, audio.tobytes())
        cpu.reg_write(UC_ARM_REG_R0, int(first))
        cpu.reg_write(UC_ARM_REG_LR, 0x0801ffff)
        cpu.reg_write(UC_ARM_REG_SP, 0x20020000)
        cpu.emu_start(entry | 1, 0x0801fffe, count=12000000)
        value = cpu.reg_read(UC_ARM_REG_R0)
        if cpu.reg_read(UC_ARM_REG_PC) != 0x0801fffe or (value & 65535) > 1000:
            raise RuntimeError("Cortex-M replay did not finish correctly")
        return value & 65535, bool(value >> 16)

    return classify


def run():
    with TemporaryDirectory() as tmp:
        classify = build(Path(tmp))
        assert classify(np.zeros(16000, dtype=np.int16), True) == (0, False)
        with (ROOT / "ml/evaluation.csv").open() as fp:
            cases = list(csv.DictReader(fp))
        errors, maximum_diff = [], 0
        for i, case in enumerate(cases):
            sr, pcm = wavfile.read(CACHE / case["filename"])
            assert sr == 44100
            audio = resample_poly(pcm.astype(float), 160, 441)
            frames = np.clip(np.rint(audio), -32768, 32767).astype("<i2").reshape(-1, 16000)
            outputs = [classify(frame, n == 0) for n, frame in enumerate(frames)]
            expected = list(map(int, case["scores_per_mille"].split()))
            maximum_diff = max(maximum_diff, max(abs(v[0]-s) for v, s in zip(outputs, expected)))
            if any(v[1] for v in outputs) != bool(int(case["cry_detected"])):
                errors.append(case["filename"])
            if (i+1) % 20 == 0:
                print(i+1, "clips checked", flush=True)
        print(len(cases), "clips, max score difference per mille", maximum_diff)
        if errors:
            raise SystemExit(f"Different event decisions for {errors}")
        print("PASS: Python and ARM clip decisions agree")


if __name__ == "__main__":
    run()
