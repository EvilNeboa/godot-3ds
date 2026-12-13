import os
import shutil
import sys
from pathlib import Path
from typing import TYPE_CHECKING

from methods import print_error, print_info, print_warning
from platform_methods import validate_arch

if TYPE_CHECKING:
    from SCons.Script.SConscript import SConsEnvironment


def _get_devkitpro_path(env=None) -> str:
    if env is not None and env.get("devkitpro_path"):
        return env["devkitpro_path"]
    if os.environ.get("DEVKITPRO"):
        return os.environ["DEVKITPRO"]
    user_dkp = os.path.expanduser("~/devkitpro")
    if os.path.isdir(user_dkp):
        return user_dkp
    return "/opt/devkitpro"


def _get_devkitarm_path(env=None) -> str:
    if env is not None and env.get("devkitarm_path"):
        return env["devkitarm_path"]
    dkp = _get_devkitpro_path(env)
    return os.environ.get("DEVKITARM", os.path.join(dkp, "devkitARM"))


def get_name():
    return "Nintendo 3DS"


def can_build():
    dkarm = _get_devkitarm_path()
    dkp = _get_devkitpro_path()
    gxx = os.path.join(dkarm, "bin", "arm-none-eabi-g++")
    libctru = os.path.join(dkp, "libctru", "include", "3ds.h")
    if os.path.isfile(gxx) and os.path.isfile(libctru):
        return True
    # Allow detection if arm-none-eabi-g++ is in PATH and DEVKITPRO is set.
    return shutil.which("arm-none-eabi-g++") is not None and os.path.isfile(libctru)


def get_tools(env: "SConsEnvironment"):
    return ["cc", "c++", "ar", "link", "textfile", "zip"]


def get_opts():
    from SCons.Variables import BoolVariable

    dkp = _get_devkitpro_path()
    dkarm = _get_devkitarm_path()

    return [
        ("devkitpro_path", "Path to devkitPro root directory", dkp),
        ("devkitarm_path", "Path to devkitARM toolchain directory", dkarm),
        BoolVariable("new_3ds", "Target New 3DS hardware clocks/RAM hints where applicable", False),
        BoolVariable("citro2d", "Use citro2d/citro3d 2D hardware renderer instead of dummy renderer", True),
        BoolVariable("build_3dsx", "Automatically package a .3dsx file using 3dsxtool after linking", True),
        BoolVariable("use_lto", "Enable link-time optimization (alias helper for size)", False),
    ]


def get_doc_classes():
    return []


def get_doc_path():
    return "doc_classes"


def get_flags():
    return {
        "arch": "arm32",
        "target": "template_debug",
        "threads": False,
        "rendering_device": False,
        "forward_plus_renderer": False,
        "forward_mobile_renderer": False,
        "vulkan": False,
        "opengl3": False,
        "d3d12": False,
        "metal": False,
        "angle": False,
        "accesskit": False,
        "sdl": False,
        "disable_navigation_3d": True,
        "disable_xr": True,
        "builtin_pcre2_with_jit": False,
        "builtin_embree": False,
        "builtin_openxr": False,
        "builtin_glslang": False,
        "builtin_rvo2_3d": False,
        "builtin_xatlas": False,
        "module_raycast_enabled": False,
        "module_openxr_enabled": False,
        "module_mobile_vr_enabled": False,
        "module_jolt_physics_enabled": False,
        "module_navigation_3d_enabled": False,
        "module_gridmap_enabled": False,
        "module_gltf_enabled": False,
        "module_fbx_enabled": False,
        "module_vhacd_enabled": False,
        "module_xatlas_unwrap_enabled": False,
        "module_webrtc_enabled": False,
        "module_enet_enabled": False,
        "module_multiplayer_enabled": False,
        "module_upnp_enabled": False,
        "module_mbedtls_enabled": False,
        "module_theora_enabled": False,
        "module_text_server_adv_enabled": False,
        "module_text_server_fb_enabled": True,
        "optimize": "size",
    }


def get_program_suffix():
    return "3ds"


def configure(env: "SConsEnvironment"):
    supported_arches = ["arm32"]
    validate_arch(env["arch"], get_name(), supported_arches)

    if env.editor_build:
        print_error("Building the Godot Editor for Nintendo 3DS is not supported. Use target=template_debug or template_release.")
        sys.exit(255)

    dkp = _get_devkitpro_path(env)
    dkarm = _get_devkitarm_path(env)
    dkarm_bin = os.path.join(dkarm, "bin")
    tools_bin = os.path.join(dkp, "tools", "bin")

    if not os.path.isdir(dkarm_bin):
        print_error(f"devkitARM bin directory not found: {dkarm_bin}. Set DEVKITARM or devkitarm_path=...")
        sys.exit(255)

    env["CC"] = os.path.join(dkarm_bin, "arm-none-eabi-gcc")
    env["CXX"] = os.path.join(dkarm_bin, "arm-none-eabi-g++")
    env["AR"] = os.path.join(dkarm_bin, "arm-none-eabi-ar")
    env["RANLIB"] = os.path.join(dkarm_bin, "arm-none-eabi-ranlib")
    env["STRIP"] = os.path.join(dkarm_bin, "arm-none-eabi-strip")
    env["OBJCOPY"] = os.path.join(dkarm_bin, "arm-none-eabi-objcopy")
    env["N3DS_3DSXTOOL"] = os.path.join(tools_bin, "3dsxtool")
    env["N3DS_PICASSO"] = os.path.join(tools_bin, "picasso")
    env["ENV"] = os.environ.copy()
    env["ENV"]["PATH"] = f"{dkarm_bin}:{tools_bin}:" + env["ENV"].get("PATH", "")

    # 3DS binaries are ELF intermediates later converted to .3dsx.
    env["PROGSUFFIX"] = ".elf"
    env["LIBPREFIX"] = "lib"
    env["LIBSUFFIX"] = ".a"
    env["OBJSUFFIX"] = ".o"

    # ARM11 MPCore (ARMv6K) flags required by devkitARM / 3ds_rules.
    arch_flags = [
        "-march=armv6k",
        "-mtune=mpcore",
        "-mfloat-abi=hard",
        "-mtp=soft",
        "-mword-relocations",
        "-ffunction-sections",
        "-fdata-sections",
        "-Wno-psabi",
    ]
    env.Append(CCFLAGS=arch_flags)
    env.Append(CFLAGS=["-Wno-incompatible-pointer-types"])
    env.Append(ASFLAGS=arch_flags)

    # newlib + libctru + portlibs paths.
    libctru_dir = os.path.join(dkp, "libctru")
    portlibs_dir = os.path.join(dkp, "portlibs", "3ds")
    env.Prepend(CPPPATH=["#platform/3ds"])
    env.Append(
        CPPPATH=[
            os.path.join(libctru_dir, "include"),
            os.path.join(portlibs_dir, "include"),
        ]
    )
    env.Append(
        LIBPATH=[
            os.path.join(libctru_dir, "lib"),
            os.path.join(portlibs_dir, "lib"),
        ]
    )

    env.Append(
        CPPDEFINES=[
            "N3DS_ENABLED",
            "__3DS__",
            "ARM11",
            "_3DS",
            "LIBCTRU_NO_DEPRECATION",
            "NO_STATVFS",
        ]
    )

    if env["new_3ds"]:
        env.Append(CPPDEFINES=["N3DS_NEW_3DS_TARGET"])

    if env["citro2d"]:
        env.Append(CPPDEFINES=["CITRO2D_ENABLED"])
        env.Append(LIBS=["citro2d", "citro3d"])
    else:
        print_info("Building Nintendo 3DS target with dummy renderer (citro2d=no).")

    env.Append(LIBS=["ctru", "m"])
    env.Append(
        LINKFLAGS=[
            "-specs=3dsx.specs",
            "-march=armv6k",
            "-mtune=mpcore",
            "-mfloat-abi=hard",
            "-mtp=soft",
            "-Wl,--gc-sections",
        ]
    )

    if env["lto"] == "auto" or env["use_lto"]:
        env.Append(CCFLAGS=["-flto"])
        env.Append(LINKFLAGS=["-flto"])

    if env["threads"]:
        print_warning("Threads enabled for 3DS: note that Old 3DS has strict thread/core limits.")
