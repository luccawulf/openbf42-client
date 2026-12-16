# SPDX-License-Identifier: GPL-3.0-or-later
"""Factor the installed motorcycle's rigid handlebar group out of MC.ANM."""
import math
from codename_eagle_terrain import Mesh
from codename_eagle_soldier import morph_frames


def steering_geometry(game, source, scale):
    frames = morph_frames(game, 'mc', len(source.vertices))
    neutral = frames[len(frames)//2][0]
    moving = {i for i,p in enumerate(neutral)
              if any(math.dist(p, points[i]) > .001 for points,_ in frames)}
    fixed_faces, turning_faces = [], []
    for face in source.faces:
        overlap = moving.intersection(face.vertices)
        if overlap and len(overlap) != len(set(face.vertices)):
            raise ValueError('Motorcycle steering crosses a body polygon')
        (turning_faces if overlap else fixed_faces).append(face)
    # The source ANM rotates just one connected set about Y. Recover each
    # frame's transformed basis and translation. Verify every moving point,
    # so an incompatible animation cannot silently acquire an invented pivot.
    a = min(moving)
    b = max(moving, key=lambda i: math.hypot(neutral[i][0]-neutral[a][0], neutral[i][2]-neutral[a][2]))
    x,z = neutral[b][0]-neutral[a][0], neutral[b][2]-neutral[a][2]
    length = x*x+z*z
    samples = []
    for points, origin in frames:
        if any(origin):
            raise ValueError('Motorcycle steering has a translated animation root')
        dx,dz = points[b][0]-points[a][0], points[b][2]-points[a][2]
        c,s = (x*dx+z*dz)/length, (z*dx-x*dz)/length
        tx = points[a][0] - c*neutral[a][0] - s*neutral[a][2]
        tz = points[a][2] + s*neutral[a][0] - c*neutral[a][2]
        for i in moving:
            px,py,pz = neutral[i]
            if math.dist((px*c+pz*s+tx, py, -px*s+pz*c+tz),points[i]) > .001:
                raise ValueError('Non-rigid motorcycle steering pose')
        samples.append((c,s,scale*tx,scale*tz))
    return Mesh(neutral,fixed_faces),Mesh(neutral,turning_faces),samples
