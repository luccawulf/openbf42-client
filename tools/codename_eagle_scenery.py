# SPDX-License-Identifier: GPL-3.0-or-later
"""Translate placed CE scenery into map-local BF1942 models and object instances."""
import math
import re
import struct
from collections import defaultdict
from functools import lru_cache
from itertools import product
from pathlib import PurePosixPath

from import_codename_eagle import dds, decimal
from codename_eagle_lighting import smooth_normals
from codename_eagle_pickups import pickup_for, write_pickups
from codename_eagle_weapon_pickups import HANDHELDS

# Some authored actors have visible geometry but are operated or collected by
# the mission script. Importing them as inert solid scenery would block play.
# The other gameplay controllers and spawn markers have no rigid model at all.
EXCLUDED_ACTORS = set("""
    amopack rockets hpacklg gasamo grenade toolbox hpacksml kpist parachu amoclip
    sebguard jacket1 gasw snipegun jacket2 bazooka twback gwagon flamew bird
    bdytruck moose pickwir gun idcard rocket1 wrench ski crazepp allyoff
    redstart teamapos teambpos tank tank2 tank3 motorcyc torpboat woodboat
    battleshipa zeppelin strain gggun
""".split())
VEGETATION = re.compile(r'^(?:grass|tree|dtree|leaftr|pines?|oak|tall$|palm|bush|cactus|tbranch)')


def triangle_normal(a, b, c):
    u = tuple(y-x for x, y in zip(a, b))
    v = tuple(y-x for x, y in zip(a, c))
    normal = (u[1]*v[2]-u[2]*v[1], u[2]*v[0]-u[0]*v[2], u[0]*v[1]-u[1]*v[0])
    size = math.sqrt(sum(q*q for q in normal))
    return tuple(q/size for q in normal) if size > 1e-9 else None


def collision(vertices, faces):
    # BF collision format 5. Each low-poly prop gets one leaf, with a
    # two-sided contact record per face (including back faces of open walls).
    material = 0  # Stock Default solid contact material.
    data = bytearray(struct.pack('<III', 0xeb97c2fa, 5, len(vertices)))
    for vertex in vertices:
        data.extend(struct.pack('<3fHBB', *vertex, material, 0, 0))
    data.extend(struct.pack('<I', len(faces)))
    for ids, normal in faces:
        data.extend(struct.pack('<4H', *ids, material))
    count = len(faces)*2
    data.extend(struct.pack('<III', count, 0, count))
    for (i, j, k), normal in faces:
        data.extend(struct.pack('<3f5I', *normal, 0, i, j, k, material))
        data.extend(struct.pack('<3f5I', *(-a for a in normal), 0, k, j, i, material))
    data.extend(struct.pack('<6fI', 0, 0, 0, 0, 0, 0, count))
    data.extend(struct.pack(f'<{count}I', *range(count)))
    data.extend(b'\0\0')
    return data


def model_files(mesh, scale, texture, stem, axes=None, *, collidable=True, contact_mesh=None, authored_sides=False, translucent=False, collision_only=False):
    def transform(points):
        points = [(x*scale, -y*scale, z*scale) for x, y, z in points]
        if axes:
            return [tuple(sum(v[i]*axes[i][j] for i in range(3)) for j in range(3)) for v in points]
        return points

    vertices = transform(mesh.vertices)
    if not vertices:
        return None
    normals = smooth_normals(vertices, mesh.faces, reverse=True)
    sections = defaultdict(list)
    contacts = []
    for face in mesh.faces:
        if len(face.vertices) < 3:
            continue
        uv = face.uv or ((0., 0.),)*len(face.vertices)
        corners = list(zip(face.vertices, uv))
        diffuse, cutout = texture(face.texture, face.color & 0xffffff, bool(face.material & 2))
        # CE leaves are intersecting cutout cards. The separately authored
        # opaque trunk geometry remains a solid part of the tree.
        solid = collidable and contact_mesh is None and stem != 'watfall' and not (VEGETATION.match(stem) and cutout)
        for j in range(1, len(corners)-1):
            # Reflecting Y to BF model space reverses handedness.
            tri = (corners[0], corners[j+1], corners[j])
            ids = tuple(c[0] for c in tri)
            normal = triangle_normal(*(vertices[i] for i in ids))
            if normal is None:
                continue
            if solid:
                contacts.append((ids, normal))
            # CE 0x46a818 accepts back-facing polygons only for material bit 0.
            both_sides = not authored_sides or bool(face.material & 1)
            sections[diffuse, cutout, not bool(face.material & 4), both_sides].extend(
                (*vertices[i], *normals[i], *coord) for i, coord in tri)
    if collision_only:
        sections.clear()
    elif not sections:
        return None
    headers = bytearray()
    streams = bytearray()
    shaders = []
    count = 0
    for (diffuse, cutout, lit, both_sides), rows in sorted(sections.items()):
        for start in range(0, len(rows), 65535):
            batch = rows[start:start+65535]
            label = f'm{count}'
            count += 1
            headers.extend(struct.pack('<I', len(label))+label.encode())
            headers.extend(struct.pack('<9I', 0, 0, 0, 4, 0, 32, len(batch), len(batch), 0))
            streams.extend(b''.join(struct.pack('<8f', *row) for row in batch))
            streams.extend(struct.pack(f'<{len(batch)}H', *range(len(batch))))
            shaders.extend([f'subshader {label} StandardMesh/Default {{', f'twoSided {"true" if both_sides else "false"};',
                            f'lighting {"true" if lit else "false"};', f'texture "{diffuse}";'])
            if translucent:
                shaders.extend(['transparent true;', 'depthWrite false;'])
            elif cutout:
                shaders.extend(['alphaTest true;', 'alphaTestRef 0.5;'])
            shaders.append('}')
    contact_vertices = vertices
    if collidable and contact_mesh is not None:
        contact_vertices = transform(contact_mesh.vertices)
        contacts = []
        for face in contact_mesh.faces:
            for j in range(1, len(face.vertices)-1):
                ids = (face.vertices[0], face.vertices[j+1], face.vertices[j])
                normal = triangle_normal(*(contact_vertices[i] for i in ids))
                if normal:
                    contacts.append((ids,normal))
    if contacts and len(contact_vertices) > 65535:
        raise ValueError('Cannot encode CE collision vertex indices for ' + stem)
    bounds = vertices
    if contacts and contact_vertices is not vertices:
        bounds = vertices + contact_vertices
    low = tuple(min(v[i] for v in bounds) for i in range(3))
    high = tuple(max(v[i] for v in bounds) for i in range(3))
    data = bytearray(struct.pack('<II6fI', 9, 0, *low, *high, bool(contacts)))
    if contacts:
        block = collision(contact_vertices, contacts)
        data.extend(struct.pack('<I', len(block))+block)
    data.extend(struct.pack('<II', 1, count)+headers+streams+bytes(8))
    return bytes(data), ('\n'.join(shaders)+'\n').encode(), low, high, bool(contacts)


def angles(dof, up, right):
    # Object.rotation applies right-handed yaw, pitch and roll about
    # the current local axes. Invert Ry * Rx * Rz from its three BF columns.
    pitch = -math.asin(max(-1, min(1, dof[1])))
    if abs(math.cos(pitch)) > 1e-6:
        yaw = math.atan2(dof[0], dof[2])
        roll = math.atan2(right[1], up[1])
    else:
        yaw = -math.atan2(right[2], right[0])
        roll = 0.
    return tuple(math.degrees(a) for a in (yaw, pitch, roll))


def instance_pose(axes):
    lengths = tuple(math.hypot(*axis) for axis in axes)
    if min(lengths) < 1e-8:
        return None
    right, up, forward = [tuple(value/length for value in axis) for axis, length in zip(axes, lengths)]
    for a, b in ((right, up), (right, forward), (up, forward)):
        if abs(sum(i*j for i, j in zip(a, b))) > .001:
            # An affine placement cannot be expressed by BF Euler rotation
            # and three scales. Keep its full transform in this mesh variant.
            return None
    handed = sum(forward[i]*(right[(i+1)%3]*up[(i+2)%3] - right[(i+2)%3]*up[(i+1)%3]) for i in range(3))
    if handed < 0:
        lengths = (-lengths[0], *lengths[1:])
        right = tuple(-v for v in right)
    return angles(forward, up, right), lengths


def texture_writer(game, number, files):
    """Return a map-local material resolver shared by scenery and gameplay models."""
    @lru_cache(None)
    def texture(name, color, masked):
        if name:
            try:
                width, height, rgba = game.texture_rgba(number, name)
            except KeyError:
                # Some later model revisions reference a padded texture suffix
                # absent from the banks (e.g. the two pole braces on levels 3/4).
                # Their original adjacent faces still reference the base image.
                base = re.sub(r'_{2,}[a-z](?=\.)', '', name)
                if base == name and name == 'grenade6.tga':
                    # The ammo crate embeds the same 21 textured faces as
                    # sgrenad with an obsolete texture filename. Check all
                    # source UVs before resolving to the surviving material.
                    missing = sorted(sorted(f.uv) for f in game.mesh(number,'rockets').faces if f.texture == name)
                    surviving = sorted(sorted(f.uv) for f in game.mesh(number,'sgrenad').faces if f.texture == 'gren64.tga')
                    if missing and missing == surviving:
                        base = 'gren64.tga'
                if base == name:
                    raise
                width, height, rgba = game.texture_rgba(number, base)
            stem = re.sub(r'[^a-z0-9_]', '_', PurePosixPath(name.lower()).stem)
        else:
            width, height, rgba, stem = 1, 1, b'\xff\xff\xff\xff', 'flat'
        pixels = bytearray(rgba)
        cutout = min(rgba[3::4]) < 255
        if masked and not cutout:
            # Masked 24-bit leaves (e.g. palm and pine3d) use an exact black
            # background. Dark pixels on opaque bark using the same RGB stay.
            alpha = bytes(255 if r or g or b else 0
                          for r, g, b in zip(rgba[0::4], rgba[1::4], rgba[2::4]))
            if 0 in alpha:
                pixels[3::4] = alpha
                stem += '_key'
                cutout = True
        if color != 0xffffff:
            # Like the terrain's flat faces, CE uses 00BBGGRR.
            for channel in range(3):
                factor = (color >> (8*channel)) & 255
                if factor != 255:
                    table = bytes((value*factor+127)//255 for value in range(256))
                    pixels[channel::4] = pixels[channel::4].translate(table)
            stem += f'_{color:06x}'
        path = 'texture/ce/'+stem
        if path+'.dds' not in files:
            files[path+'.dds'] = dds(width, height, pixels, 4)
        return path, cutout

    return texture


def build_scenery(game, number, level, prefix):
    files, models = {}, {}
    templates, instances, boxes = [], [], []
    affine_variants = {}
    pickups = {}
    identity = ((1., 0., 0.), (0., 1., 0.), (0., 0., 1.))

    texture = texture_writer(game, number, files)

    for instance, pos, dof, up, right in level.placements:
        stem = re.sub(r'_[0-9]+$', '', instance.lower())
        pickup = pickup_for(game, number, stem)
        if stem in level.landscape_names or (stem in EXCLUDED_ACTORS and not pickup):
            continue
        axes = (right, up, dof)
        pose = instance_pose(axes)
        baked = None
        if pose:
            orientation, scale = pose
            key = stem
        else:
            key = affine_variants.setdefault((stem, axes), f'{stem}_affine{len(affine_variants)}')
            baked, axes = axes, identity
            orientation, scale = (0., 0., 0.), (1., 1., 1.)
        if key not in models:
            models[key] = None
            try:
                # The first detail of a handheld includes the owner's arms.
                # Its second authored mesh is the complete world weapon.
                mesh = game.mesh(number, stem, visual_lod=int(stem in HANDHELDS))
            except KeyError:
                # Script-only actors have named placement records, but no model.
                continue
            # Static scenery uses the separate contact model. An empty model
            # is meaningful, and a pickup has its own scripted overlap volume.
            contact = game.collision_mesh(number, stem) if pickup is None else None
            data = model_files(mesh, level.scale, texture, stem, baked,
                               collidable=pickup is None, contact_mesh=contact)
            if data:
                sm, rs, low, high, solid = data
                asset, geom = 'ce/'+key, 'CEG_'+key
                files['standardmesh/'+asset+'.sm'] = sm
                files['standardmesh/'+asset+'.rs'] = rs
                templates.extend([f'GeometryTemplate.create StandardMesh {geom}',
                                  f'GeometryTemplate.file {asset}', f'ObjectTemplate.create SimpleObject CEO_{key}',
                                  f'ObjectTemplate.geometry {geom}'])
                if solid:
                    templates.append('ObjectTemplate.hasCollisionPhysics 1')
                models[key] = low, high, solid
                if pickup:
                    pickups[key] = pickup
        if not models[key]:
            continue
        instances.extend([f'Object.create CEO_{key}', f'Object.absolutePosition {decimal(pos)}',
                          f'Object.rotation {decimal(orientation)}'])
        if any(abs(v-1.) > 1.e-5 for v in scale):
            instances.append(f'Object.geometry.scale {decimal(scale)}')
        low, high, solid = models[key]
        right, up, dof = axes
        if solid:
            corners = [tuple(pos[j]+right[j]*x+up[j]*y+dof[j]*z for j in (0, 2))
                       for x, y, z in product(*zip(low, high))]
            xs, zs = zip(*corners)
            boxes.append((min(xs), min(zs), max(xs), max(zs)))
    write_pickups(game, files, pickups)
    files['Objects/CEScenery.con'] = ('\n'.join(templates)+'\n').encode()
    files['StaticObjects.con'] = ('\n'.join(instances)+'\n').encode()
    return files, boxes
