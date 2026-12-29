"""PlatformIO post-build script to produce a merged single-file flash binary.

The merged binary (<env>_merged.bin) can be flashed at offset 0x0 using either
esptool or ESP Web Tools in the browser.
"""

Import("env")
import os
import subprocess

def merge_firmware(source, target, env):
    build_dir = env.subst("$BUILD_DIR")
    pioenv = env.subst("$PIOENV")
    bootloader = os.path.join(build_dir, "bootloader.bin")
    partitions = os.path.join(build_dir, "partitions.bin")
    firmware = os.path.join(build_dir, "firmware.bin")
    merged = os.path.join(build_dir, f"{pioenv}_merged.bin")

    framework_dir = env.PioPlatform().get_package_dir("framework-arduinoespressif32")
    boot_app0 = os.path.join(framework_dir, "tools", "partitions", "boot_app0.bin")

    for path in (bootloader, partitions, boot_app0, firmware):
        if not os.path.exists(path):
            print(f"[merge_bin] Skipping merge, missing: {path}")
            return

    esptool = env.subst("$UPLOADER")
    if not esptool or not os.path.exists(esptool):
        tool_dir = env.PioPlatform().get_package_dir("tool-esptoolpy")
        candidate = os.path.join(tool_dir, "esptool.py")
        if os.path.exists(candidate):
            esptool = candidate

    flash_mode = env.BoardConfig().get("build.flash_mode", "dio")
    flash_freq = env.BoardConfig().get("build.f_flash", "40000000L")
    freq_arg = "80m" if "80" in str(flash_freq) else "40m"

    cmd = [
        env.subst("$PYTHONEXE"),
        esptool,
        "--chip", "esp32",
        "merge_bin",
        "-o", merged,
        "--flash_mode", flash_mode,
        "--flash_freq", freq_arg,
        "--flash_size", "4MB",
        "0x1000", bootloader,
        "0x8000", partitions,
        "0xe000", boot_app0,
        "0x10000", firmware,
    ]
    print(f"[merge_bin] Generating {merged}")
    result = subprocess.run(cmd, capture_output=True, text=True)
    if result.returncode != 0:
        print(f"[merge_bin] Warning: merge_bin failed ({result.returncode}): {result.stderr}")
    else:
        print(f"[merge_bin] OK -> {merged} ({os.path.getsize(merged)} bytes)")

env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", merge_firmware)
