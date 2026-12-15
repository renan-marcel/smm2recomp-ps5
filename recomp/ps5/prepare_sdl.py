#!/usr/bin/env python3
"""Apply the small, version-checked SDL 3.4.14 PS5 driver registration."""
from __future__ import annotations

import pathlib
import sys


root = pathlib.Path(sys.argv[1]).resolve()
cmake_top = (root / "CMakeLists.txt").read_text(encoding="utf-8")
if 'project(SDL3 LANGUAGES C VERSION "3.4.14")' not in cmake_top:
    raise SystemExit("expected SDL 3.4.14; refusing to patch an unknown SDL source")
version = "3.4.14"


def replace_once(path: pathlib.Path, before: str, after: str, marker: str) -> None:
    text = path.read_text(encoding="utf-8")
    if marker in text:
        return
    if text.count(before) != 1:
        raise SystemExit(f"unsupported SDL source layout: {path}")
    path.write_text(text.replace(before, after, 1), encoding="utf-8")


video = root / "src/video/SDL_video.c"
replace_once(
    video,
    "static VideoBootStrap *bootstrap[] = {",
    "extern VideoBootStrap SMM2PS5_bootstrap;\nstatic VideoBootStrap *bootstrap[] = {\n    &SMM2PS5_bootstrap,",
    "SMM2PS5_bootstrap",
)

audio = root / "src/audio/SDL_audio.c"
replace_once(
    audio,
    "static const AudioBootStrap *const bootstrap[] = {",
    "extern AudioBootStrap SMM2PS5AUDIO_bootstrap;\nstatic const AudioBootStrap *const bootstrap[] = {\n    &SMM2PS5AUDIO_bootstrap,",
    "SMM2PS5AUDIO_bootstrap",
)

# RADV currently reports a zero CTS conformance version before the console CTS
# gate is met. SDL must still accept this specific Mesa driver.
vulkan = root / "src/gpu/vulkan/SDL_gpu_vulkan.c"
replace_once(
    vulkan,
    "            isConformant = (physicalDeviceDriverProperties.conformanceVersion.major >= 1);\n",
    "#if defined(SMM2_PS5)\n"
    "            isConformant = physicalDeviceDriverProperties.conformanceVersion.major >= 1 ||\n"
    "                           physicalDeviceDriverProperties.driverID == VK_DRIVER_ID_MESA_RADV;\n"
    "#else\n"
    "            isConformant = (physicalDeviceDriverProperties.conformanceVersion.major >= 1);\n"
    "#endif\n",
    "SMM2_PS5",
)

# SDL's virtual joystick backend is useful here because scePad feeds it native
# DualSense state; it does not require HIDAPI on the console.
cmake = root / "CMakeLists.txt"
replace_once(
    cmake,
    'dep_option(SDL_VIRTUAL_JOYSTICK    "Enable the virtual-joystick driver" ON SDL_HIDAPI OFF)',
    'dep_option(SDL_VIRTUAL_JOYSTICK    "Enable the virtual-joystick driver" ON "SDL_HIDAPI OR SMM2_PS5" OFF)',
    "SDL_HIDAPI OR SMM2_PS5",
)

# The cross toolchain presents as FreeBSD to SDL so its pthread layer is
# selected, but the console does not implement the FreeBSD USB HID API. The
# native DualSense driver above feeds SDL's virtual joystick directly.
checks = root / "cmake/sdlchecks.cmake"
replace_once(
    checks,
    "    set(SDL_JOYSTICK_USBHID 1)\n    sdl_glob_sources(\"${SDL3_SOURCE_DIR}/src/joystick/bsd/*.c\")\n    separate_arguments(USB_CFLAGS)\n    sdl_compile_options(PRIVATE ${USB_CFLAGS})\n    #FIXME: properly add usb libs with pkg-config or whatever\n    sdl_link_dependency(usbhid LIBS ${USB_LIBS})\n    set(HAVE_SDL_JOYSTICK TRUE)\n",
    "    if(NOT SMM2_PS5)\n"
    "      set(SDL_JOYSTICK_USBHID 1)\n"
    "      sdl_glob_sources(\"${SDL3_SOURCE_DIR}/src/joystick/bsd/*.c\")\n"
    "      separate_arguments(USB_CFLAGS)\n"
    "      sdl_compile_options(PRIVATE ${USB_CFLAGS})\n"
    "      #FIXME: properly add usb libs with pkg-config or whatever\n"
    "      sdl_link_dependency(usbhid LIBS ${USB_LIBS})\n"
    "      set(HAVE_SDL_JOYSTICK TRUE)\n"
    "    endif()\n",
    "SMM2_PS5",
)

print(f"Prepared SDL {version} for SMM2's PS5 drivers")
