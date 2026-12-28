"""The program's icon where it is small: the dragon's tail as a ring round a gem. Blender runs it:

    blender -b -P tools/launcher_badge.py -- WORK           into WORK/badge.npz

tools/icon_art.py calls it and makes the sizes below 48 pixels from it, as in a taskbar. The logo on its shield is only a
blur there. All shapes are our own.
"""

import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import bpy
from mathutils import Euler, Vector

from launcher_kit import WORK, light, materials, scaled_tail
from launcher_shapes import Material, brilliant, light_only, link, render, start, worn

SIDE = 1024


def ruby():
    """Red, with a tone for each facet from the way it looks. Not shiny, or it would mirror the ring and look hollow."""
    gem, red = Material("ruby"), (.92, .020, .085)
    normal = gem.n("SeparateXYZ", v0=gem.n("NewGeometry").outputs["Normal"]).outputs
    colour = gem.ramp(gem.math("ADD", gem.math("MULTIPLY", normal[0], -.34), gem.math("ADD", gem.math("MULTIPLY", normal[2], .30), .46)),
                      [(.06, tuple(c * .16 for c in red)), (.32, tuple(c * .45 for c in red)), (.56, tuple(c * .90 for c in red)), (.76, tuple(min(1, c * 1.1 + .05) for c in red)), (.96, tuple(c * .40 + .50 for c in red))])
    return gem.finish(colour, .45, 0, None, .25, Emission_Color=colour, Emission_Strength=.30, Coat_Weight=.25, Coat_Roughness=.30)


def ring(at, points=16, first=305, sweep=412, out=3.62):
    """A little more than once round, so that the thin beginning lies behind the end."""
    path = []
    for k in range(points):
        s = k / (points - 1)
        a, wide = math.radians(first - sweep * s), out + .25 * max(0, s - .85) / .15
        path.append(tuple(at + Vector((math.cos(a) * wide, 1.5 - 2.7 * s * s * (3 - 2 * s), math.sin(a) * wide))))
    return path


def main():
    scene = start((int(SIDE * 1.5), int(SIDE * 1.5)), int(os.environ.get("HT_ART_PERCENT", 100)), 128)
    worn.update(edge=.022, corner=.30)
    m, at = materials(), Vector((SIDE / 200, 0, -SIDE / 200))
    scaled_tail(m, ring(at), 1.02, 1.0, relief=.62, scales=9, hidden=.16, end=.34, fan_size=.95, plates=.75)
    stone = brilliant("gem", ruby(), 3.0, 1.10)
    stone.location = at + Vector((0, -1.0, .42))
    stone.rotation_euler = (Euler((0, math.radians(8), 0)).to_matrix() @ Euler((math.radians(22), 0, 0)).to_matrix() @ Euler((0, 0, .39)).to_matrix()).to_euler()
    light(None)
    view = bpy.data.cameras.new("camera")
    view.type, view.ortho_scale = "ORTHO", SIDE / 100 * 1.12
    camera = scene.camera = link(bpy.data.objects.new("camera", view))
    camera.location, camera.rotation_euler = (SIDE / 200, -30, -SIDE / 200), (math.pi / 2, 0, 0)
    light_only(scene, ((.42, .36, .62), .42), "sun")
    render(scene, WORK, "badge")


if __name__ == "__main__":
    main()
