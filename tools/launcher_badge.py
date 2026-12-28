"""The program's icon: the first letter of the logo with the dragon's tail round it. Blender runs it:

    blender -b -P tools/launcher_badge.py -- WORK           into WORK/badge.npz

tools/icon_art.py calls it and makes every size from it. A desktop shows an icon at 48 pixels or less, where a whole logo is
only a blur. All shapes are our own.
"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import bpy
from mathutils import Vector

from launcher_kit import FONTS, WORK, light, materials, scaled_tail
from launcher_shapes import light_only, link, render, start, worn

SIDE = 1024


def thick_letter(letter, size, at, m, deep):
    """A golden face on a violet block, with its middle at `at`."""
    for material, extrude, bevel, away, wider in ((m["letter"], .030 * size, .022 * size, 0, -.022 * size), (m["block"], deep, .030 * size, .070 * size, .022 * size)):
        curve = bpy.data.curves.new(letter, "FONT")
        curve.body, curve.size = letter, size
        curve.font = bpy.data.fonts.load(os.path.join(FONTS, "title.ttf"), check_existing=True)
        curve.extrude, curve.bevel_depth, curve.bevel_resolution, curve.offset = extrude, bevel, 4, wider
        curve.materials.append(material)
        thing = link(bpy.data.objects.new(letter, curve))
        thing["high"] = .78 * size
        bpy.context.view_layer.update()
        corners = [Vector(corner) for corner in thing.bound_box]
        middle = sum(corners, Vector()) / len(corners)
        thing.location = at + Vector((-middle.x, away + (extrude if away else 0), -middle.y))
        thing.rotation_euler = (math.pi / 2, 0, 0)


def main():
    scene = start((int(SIDE * 1.5), int(SIDE * 1.5)), int(os.environ.get("HT_ART_PERCENT", 100)), 128)
    worn.update(edge=.022, corner=.30)
    m, at = materials(), Vector((SIDE / 200, 0, -SIDE / 200))
    path = [(-1.3, 1.7, -2.5), (-3.3, 1.5, -2.35), (-4.15, 1.3, -.70), (-3.95, 1.1, 1.35), (-2.55, 1.0, 3.05), (-.10, 1.0, 3.75), (2.45, .9, 3.05), (3.95, .5, 1.25), (4.00, -.1, -1.05), (2.75, -.9, -2.95), (.75, -1.5, -3.70), (-1.15, -1.7, -3.45)]
    scaled_tail(m, [tuple(at + Vector(p)) for p in path], 1.08, -1.0, relief=.62, scales=9, hidden=.09, end=.24, fan_size=.62, plates=.62)
    thick_letter("H", 8.3, at + Vector((0, -.25, -.24)), m, .50)
    light(None)
    view = bpy.data.cameras.new("camera")
    view.type, view.ortho_scale = "ORTHO", SIDE / 100 * 1.08
    camera = scene.camera = link(bpy.data.objects.new("camera", view))
    camera.location, camera.rotation_euler = (SIDE / 200, -30, -SIDE / 200), (math.pi / 2, 0, 0)
    light_only(scene, ((.42, .36, .62), .42), "sun")
    render(scene, WORK, "badge")


if __name__ == "__main__":
    main()
