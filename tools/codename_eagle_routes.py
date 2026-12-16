# SPDX-License-Identifier: GPL-3.0-or-later
"""Read CE's optional campaign actor routes from the installed level."""
from dataclasses import dataclass
import math
import struct

from codename_eagle_terrain import _file


@dataclass(frozen=True)
class ActorRoute:
    mode: str
    actor: str
    radius: float
    variant: str
    points: tuple

    @property
    def name(self):
        return self.actor+'.'+self.variant

    @property
    def initial(self):
        # 42ac67 creates actors for g/p/f. 42ac4f registers s entries
        # for REFSpawnAI and never creates their actors in this branch.
        return self.mode!='s'

    @property
    def forward(self):
        # 4299b0 aims the main project along the first segment on XZ.
        x,y,z=self.points[0]
        dx,_,dz=self.points[1]
        return (dx-x,0.,dz-z)


def actor_routes(game,number):
    path=_file(game.dirs[number],'data2.bin')
    if not path:
        return []
    raw=path.read_bytes()
    pos=0
    routes=[]
    while pos<len(raw):
        if pos+24>len(raw):
            raise ValueError(f'Truncated CE actor route header in {path}')
        label,count=struct.unpack_from('<20sI',raw,pos)
        pos+=24
        name=label.split(b'\0',1)[0].decode('ascii').lower()
        fields=name.split('_')
        if len(fields) not in (3,4) or fields[0] not in ('g','p','f','s') or count<2 or count>(len(raw)-pos)//40:
            raise ValueError(f'Invalid CE actor route {name} in {path}')
        points=tuple(struct.unpack_from('<3f',raw,pos+40*i+4) for i in range(count))
        if not all(math.isfinite(value) for point in points for value in point):
            raise ValueError(f'Invalid CE actor waypoint for {name} in {path}')
        routes.append(ActorRoute(fields[0],fields[1],float(fields[2]),fields[3] if len(fields)==4 else '',points))
        pos+=40*count
    return routes


def write_actor_route(files,level,template_name,route):
    from import_codename_eagle import decimal
    key='OpenBF42/CEActorRoutes.con'
    header=f'{template_name} {route.mode} {route.radius:.9g} {len(route.points)}'
    body=' '.join(decimal(level.point(p)).replace('/',' ') for p in route.points)
    files[key]=files.get(key,b'')+(header+' '+body+'\n').encode('ascii')
