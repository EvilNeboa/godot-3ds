# Minimal SCons profile for building a lightweight 2D-only Nintendo 3DS export template
# without advanced GUI nodes or vector/TrueType/MSDF text rendering (supports bitmap .fnt fonts).
# Usage:
#   scons platform=3ds profile=platform/3ds/3ds_2d_simple_profile.py target=template_release

platform = "3ds"
target = "template_debug"
arch = "arm32"
threads = "no"
optimize = "size"

rendering_device = "no"
forward_plus_renderer = "no"
forward_mobile_renderer = "no"
vulkan = "no"
opengl3 = "no"
d3d12 = "no"
metal = "no"
angle = "no"
accesskit = "no"
sdl = "no"

disable_3d = "yes"
disable_physics_3d = "yes"
disable_navigation_3d = "yes"
disable_navigation_2d = "yes"
disable_xr = "yes"
disable_advanced_gui = "yes"

minizip = "yes"
brotli = "no"
tests = "no"
deprecated = "no"

# Disable all optional modules by default and keep only lightweight 2D essentials.
modules_enabled_by_default = "no"
module_bcdec_enabled = "yes"
module_freetype_enabled = "no"
module_gdscript_enabled = "yes"
module_godot_physics_2d_enabled = "yes"
module_jpg_enabled = "yes"
module_mp3_enabled = "yes"
module_msdfgen_enabled = "no"
module_ogg_enabled = "yes"
module_svg_enabled = "no"
module_text_server_fb_enabled = "yes"
module_tilemap_enabled = "yes"
module_vorbis_enabled = "yes"
module_webp_enabled = "yes"
