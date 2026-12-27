import os
import shutil

Import("env")

PROJECT_DIR = env.get("PROJECT_DIR")
ENV_NAME = env["PIOENV"]

LVGL_LIBDEPS_PATH = os.path.join(
    PROJECT_DIR, ".pio", "libdeps", ENV_NAME, "lvgl"
)

ARCH_DIRS_TO_DISABLE = [
    os.path.join(LVGL_LIBDEPS_PATH, "src", "draw", "sw", "blend", "helium"),
    os.path.join(LVGL_LIBDEPS_PATH, "src", "draw", "sw", "blend", "neon"),
    os.path.join(LVGL_LIBDEPS_PATH, "draw", "sw", "blend", "helium"),
    os.path.join(LVGL_LIBDEPS_PATH, "draw", "sw", "blend", "neon"),
]

def disable_dir(path):
    if os.path.isdir(path):
        print(f"[strip_lvgl_arm_asm] Borrando: {path}")
        shutil.rmtree(path)
    else:
        pass

for d in ARCH_DIRS_TO_DISABLE:
    disable_dir(d)