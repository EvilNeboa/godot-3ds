# Minimal SCons profile for building a lightweight 2D-only Nintendo 3DS export template.
# Usage:
#   scons platform=3ds profile=platform/3ds/3ds_2d_profile.py target=template_debug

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
disable_advanced_gui = "no"

minizip = "yes"
brotli = "yes"
tests = "no"
deprecated = "yes"

# Disable all optional modules by default and keep only the essentials for 2D games.
modules_enabled_by_default = "no"
module_bcdec_enabled = "yes"
module_freetype_enabled = "yes"
module_gdscript_enabled = "yes"
module_godot_physics_2d_enabled = "yes"
module_jpg_enabled = "yes"
module_mp3_enabled = "yes"
module_msdfgen_enabled = "yes"
module_ogg_enabled = "yes"
module_svg_enabled = "yes"
module_text_server_fb_enabled = "yes"
module_tilemap_enabled = "yes"
module_vorbis_enabled = "yes"
module_webp_enabled = "yes"
