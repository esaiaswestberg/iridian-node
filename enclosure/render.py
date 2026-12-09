"""Path-traced pictures of the case (Blender Cycles).

Run:  /Applications/Blender.app/Contents/MacOS/Blender -b -P enclosure/render.py -- BOARD.glb OUTDIR [samples]
BOARD.glb comes from:
  kicad-cli pcb export glb --subst-models --user-origin 102.5x85mm -o BOARD.glb layouts/default/default.kicad_pcb
"""
import sys, math
from pathlib import Path
import bpy
from mathutils import Vector

args = sys.argv[sys.argv.index("--") + 1:]
board_glb, outdir = args[0], Path(args[1])
samples = int(args[2]) if len(args) > 2 else 256
here = Path(__file__).parent
MM = 0.001

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene


def principled(name, **kw):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    for k, v in kw.items():
        b.inputs[k].default_value = v
    return m


frost = principled("frosted resin", **{"Base Color": (0.93, 0.96, 0.98, 1), "Roughness": 0.2,
                                      "IOR": 1.5, "Transmission Weight": 1.0})
grey = principled("black nylon", **{"Base Color": (0.022, 0.022, 0.025, 1), "Roughness": 0.75})
floor_m = principled("floor", **{"Base Color": (0.55, 0.56, 0.58, 1), "Roughness": 0.6})


def load_stl(name, mat):
    bpy.ops.wm.stl_import(filepath=str(here / "out" / f"{name}.stl"), global_scale=MM)
    o = bpy.context.selected_objects[0]
    o.data.materials.append(mat)
    try:
        bpy.ops.object.shade_auto_smooth(angle=math.radians(30))
    except Exception:
        pass
    return o


lid = load_stl("iridian-node-case-top", frost)
tray = load_stl("iridian-node-case-bottom", grey)

before = set(bpy.data.objects)
bpy.ops.import_scene.gltf(filepath=board_glb)
board = [o for o in bpy.data.objects if o not in before]
zs = [(o.matrix_world @ Vector(c)).z for o in board if o.type == "MESH" for c in o.bound_box]
print("BOARD z range (m):", min(zs), max(zs), "objects", len(board))

zmin = min((tray.matrix_world @ Vector(c)).z for c in tray.bound_box)
bpy.ops.mesh.primitive_plane_add(size=4, location=(0, 0, zmin))
bpy.context.object.data.materials.append(floor_m)

# light: soft grey sky plus a large key light and a rim light
world = bpy.data.worlds.new("w"); scene.world = world; world.use_nodes = True
bg = world.node_tree.nodes["Background"]
bg.inputs[0].default_value = (0.9, 0.92, 0.95, 1); bg.inputs[1].default_value = 0.22


def area(loc, size, power):
    d = bpy.data.lights.new("a", "AREA"); d.size = size; d.energy = power
    o = bpy.data.objects.new("a", d); scene.collection.objects.link(o)
    o.location = loc
    o.rotation_euler = (Vector((0, 0, 0.01)) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()


area((0.25, 0.30, 0.40), 0.35, 7)
area((-0.35, -0.10, 0.30), 0.30, 3)
area((0.05, -0.35, 0.20), 0.25, 2.5)

cam_d = bpy.data.cameras.new("c"); cam_d.lens = 70
cam = bpy.data.objects.new("c", cam_d); scene.collection.objects.link(cam); scene.camera = cam

scene.render.engine = "CYCLES"
c = scene.cycles
c.samples = samples; c.use_denoising = True
c.max_bounces = 16; c.transmission_bounces = 16; c.glossy_bounces = 8
try:
    prefs = bpy.context.preferences.addons["cycles"].preferences
    prefs.compute_device_type = "METAL"; prefs.get_devices()
    for d in prefs.devices:
        d.use = True
    c.device = "GPU"
except Exception as e:
    print("GPU not used:", e)
scene.render.resolution_x, scene.render.resolution_y = 1600, 1100
scene.view_settings.view_transform = "AgX"

VIEWS = {"front": (0.20, 0.34, 0.24), "back": (-0.20, -0.34, 0.24), "top": (0.0, 0.10, 0.50)}
target = Vector((0, 0, 0.012))


def shot(name, pos):
    cam.location = pos
    cam.rotation_euler = (target - Vector(pos)).to_track_quat("-Z", "Y").to_euler()
    scene.render.filepath = str(outdir / f"render-{name}.png")
    bpy.ops.render.render(write_still=True)


def show(*objs):
    for o in [lid, tray] + board:
        o.hide_render = o not in objs


def rest_on_floor(o, flipped):
    """Stand a part on the floor, the right way up or upside down."""
    o.rotation_euler = (math.pi, 0, 0) if flipped else (0, 0, 0)
    o.location = (0, 0, 0)
    bpy.context.view_layer.update()
    low = min((o.matrix_world @ Vector(c)).z for c in o.bound_box)
    o.location = (0, 0, zmin - low)


for name, pos in VIEWS.items():            # the assembled case
    shot(name, pos)

# each part on its own, the right way up and upside down
for part, label in ((lid, "top-part"), (tray, "bottom-part")):
    show(part)
    rest_on_floor(part, False)
    shot(label, (0.20, 0.34, 0.30))
    rest_on_floor(part, True)
    shot(label + "-flipped", (0.20, -0.34, 0.30))
