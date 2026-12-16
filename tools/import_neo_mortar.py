#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Build Desert Combat Neo's optional mortar presentation from the owner's game files."""
import argparse
import os
from pathlib import Path
import re
import struct
import subprocess
import tempfile


def key(path):
    return str(path).strip().strip('"').replace('\\', '/').lstrip('/').lower()


def child(directory, name):
    for entry in directory.iterdir():
        if entry.name.casefold() == name.casefold():
            return entry
    raise ValueError(f"Cannot find {name} in {directory}")


class Resources:
    def __init__(self, archives, command):
        self.command = command
        self.files = {}
        for archive in archives:
            with archive.open('rb') as stream:
                table = struct.unpack('<I', stream.read(4))[0]
                stream.seek(table)
                entries = struct.unpack('<I', stream.read(4))[0]
                if entries > 1000000:
                    raise ValueError(f"Invalid archive table in {archive}")
                for _ in range(entries):
                    size = struct.unpack('<I', stream.read(4))[0]
                    if not 0 < size <= 4096:
                        raise ValueError(f"Bad asset name length in {archive}")
                    name = stream.read(size).decode('latin1')
                    stream.seek(24, 1)
                    self.files[key(name)] = (archive, name)

    def read(self, path):
        archive, name = self.files[key(path)]
        return subprocess.check_output([*self.command, archive, name])

    def text(self, path):
        return self.read(path).decode('latin1').replace('\r', '')


def encode_archive(files):
    payload = bytearray(156)
    table = bytearray(struct.pack('<I', len(files)))
    for name, data in sorted(files.items()):
        name = name.encode('ascii')
        table.extend(struct.pack('<I', len(name)) + name)
        table.extend(struct.pack('<6I', len(data), len(data), len(payload), 0, 0, 0))
        payload.extend(data)
    struct.pack_into('<I', payload, 0, len(payload))
    return payload + table


def collision_only_mesh(data):
    version = struct.unpack_from('<I', data)[0]
    if version not in (9, 10):
        raise ValueError(f"Unsupported DC mortar SM version {version}")
    pos = 32 + int(version == 10)
    count = struct.unpack_from('<I', data, pos)[0]
    pos += 4
    for _ in range(count):
        pos += 4 + struct.unpack_from('<I', data, pos)[0]
        if pos > len(data):
            raise ValueError("Truncated mortar collision mesh")
    return data[:pos] + struct.pack('<II', 1, 0)


def opaque_diffuse(data):
    # BFV stores gloss in these opaque materials' BC3 alpha plane. The older
    # BF1942 shader uses diffuse alpha as pixel coverage. Preserve every RGB
    # endpoint/index and every mip, supplying it a private opaque color view.
    if len(data) < 128 or data[:4] != b'DDS ' or data[84:88] != b'DXT5' or (len(data)-128)%16:
        raise ValueError('Expected the owned BC3 gloss-in-alpha mortar texture')
    result = bytearray(data)
    for pos in range(128,len(data),16):
        result[pos:pos+8] = b'\xff\xff'+bytes(6)
    return bytes(result)


def commands(source):
    for line in source.splitlines():
        tokens = line.split()
        if tokens and tokens[0].lower() not in ('rem', '//'):
            yield tokens


def block_lines(lines):
    return ('\n'.join(lines) + '\n').encode('latin1')


class Presentation:
    def __init__(self, vietnam, desert):
        self.vietnam = vietnam
        self.desert = desert
        self.files = {}

    def add_mesh(self, stem):
        path = 'standardmesh/' + key(stem)
        for ext in ('.sm', '.rs'):
            self.files[path + ext] = self.vietnam.read(path + ext)
        material = self.files[path + '.rs'].decode('latin1')
        def texture(match):
            source = key(match[1])
            original = source if source.endswith('.dds') else source+'.dds'
            raw = self.vietnam.read(original)
            if (re.search(r'\bglossmapinalphadiffuse\s+true',match.string,re.I)
                    and not re.search(r'\btransparent\s+true', match.string, re.I)):
                private = 'texture/openbf42visual/'+Path(original).name
                self.files[private] = opaque_diffuse(raw)
                return 'texture "'+private[:-4]+'"'
            self.files[original] = raw
            return match[0]
        # Bind each texture according to its own shader declaration.
        blocks = re.split(r'(?i)(?=\bsubshader\s+)', material)
        for n,block in enumerate(blocks):
            blocks[n] = re.sub(r'\btexture\s+"([^"]+)"', texture, block, flags=re.I)
        self.files[path+'.rs'] = ''.join(blocks).encode('latin1')

    def carry(self, dc_item, vn_item):
        base = f'objects/handweapons/{dc_item}/'
        other = f'objects/handweapons/{vn_item}/'
        old = self.desert.text(base + 'objects.con')
        tree = self.vietnam.text(other + 'objects.con')
        marker = re.compile(r'^objecttemplate\.createskeleton\b', re.I | re.M)
        prefix = marker.split(old, maxsplit=1)
        if len(prefix) != 2:
            raise ValueError(f"No existing carried skeleton in {dc_item}")
        start = marker.search(tree)
        if start is None:
            raise ValueError(f"Missing carried model in {vn_item}")
        body = []
        for tokens in commands(tree[start.start():]):
            cmd = tokens[0].lower()
            if cmd == 'objecttemplate.create':
                if tokens[1].lower() == 'animatedbund':
                    tokens[1] = 'AnimatedBundle'
                tokens[2] = 'Neo' + tokens[2]
            elif cmd == 'objecttemplate.addtemplate':
                tokens[1] = 'Neo' + tokens[1]
            elif cmd == 'objecttemplate.createskeleton':
                self.files[key(tokens[1])] = self.vietnam.read(tokens[1])
            elif cmd == 'objecttemplate.lodselector':
                # Retail BF1942 distcompare selects complex first, followed by
                # the third-person detail levels. The root forwards animation
                # state changes to its first child's first child.
                tokens[1] = 'NeoMortarCarrySelector'
            body.append(' '.join(tokens))
        lod = next(i for i, line in enumerate(body) if line.lower().startswith('objecttemplate.lodselector '))
        if len(body[lod+1:]) != 3 or not all(line.lower().startswith('objecttemplate.addtemplate ') for line in body[lod+1:]):
            raise ValueError(f"Unexpected carried LOD hierarchy in {vn_item}")
        body[lod+1:] = [body[-1], body[-3]]
        self.files[base+'objects.con'] = prefix[0].encode('latin1') + block_lines(body)
        geom = self.vietnam.text(other+'geometries.con')
        for t in commands(geom):
            if t[0].lower() == 'geometrytemplate.file':
                self.add_mesh(t[1])
        self.files[base+'geometries.con'] = (self.desert.text(base+'geometries.con')+'\n'+geom).encode('latin1')
        if dc_item == 'mortar_weap':
            # The close/third-person threshold in BFV's HandWeaponLodSelector1p is four.
            self.files[base+'geometries.con'] += block_lines([
                'LodSelectorTemplate.create DistCompareSelector2 NeoMortarCarrySelector',
                'LodSelectorTemplate.addLodComparison 0.0',
                'LodSelectorTemplate.addLodDistance 4'])

    def emplaced(self):
        base = 'objects/vehicles/land/mortar/'
        geom = self.desert.text(base+'geometries.con')
        self.files[base+'geometries.con'] = (geom+'\n'+self.vietnam.text(
            'objects/vehicles/land/mortarus/geometries.con')).encode('latin1')
        # Preserve the DC nodes' exact collision sections and bound extents. Only
        # the two visual mesh slots are empty in the new private aliases.
        scripts = self.desert.text(base+'objects.con')
        for alias,source in [('mortar_base','mortar_base'),('m224_main','m224_main')]:
            dst = 'openbf42visual/'+alias
            self.files['standardmesh/'+dst+'.sm'] = collision_only_mesh(self.desert.read(
                'standardmesh/desertcombat/mortar/'+source+'.sm'))
            self.files['standardmesh/'+dst+'.rs'] = b''
            self.files[base+'geometries.con'] += b'\n' + block_lines([
                'GeometryTemplate.create StandardMesh NeoPhysical_'+alias,
                'GeometryTemplate.file '+dst])
            scripts = re.sub(r'(?im)^(ObjectTemplate\.geometry\s+)'+re.escape(alias)+r'(?=\s*$)',
                             r'\g<1>NeoPhysical_'+alias, scripts)
        # Model-space offsets are terminal mesh attachments. The DC physical
        # pivots, entry, sight, springs, collision and weapon stay intact.
        mapping = [
            ('Mortar', 'W_usmortartstand2dep_m1', '0/0/0'),
            ('mortarPoint', 'w_usMortardep_m1', '0/-0.222/0.133'),
            # The DC pitch node's -0.2 runtime pivot cancels its authored +0.2 translation.
            ('mortarRotation', 'w_usmortartubedep_m1', '0/-0.125/-0.307'),
            ('mortarRotation', 'w_usmortartstanddep_m1', '0/0.388/0.133')]
        # Append to each existing declaration after its original commands. A new
        # child must never capture the previous child's transforms or animation.
        pattern = re.compile(r'^objecttemplate\.create\s+\S+\s+(\S+).*$',re.I|re.M)
        starts=list(pattern.finditer(scripts))
        for idx in range(len(starts)-1,-1,-1):
            match=starts[idx]
            pieces=[v for v in mapping if v[0].lower()==match.group(1).lower()]
            if not pieces:
                continue
            end=starts[idx+1].start() if idx+1<len(starts) else len(scripts)
            new=''.join(f'\nObjectTemplate.addTemplate NeoDisplay_{mesh}\nObjectTemplate.setPosition {offset}\n' for _,mesh,offset in pieces)
            scripts=scripts[:end]+new+scripts[end:]
        vietnam_station = self.vietnam.text('objects/vehicles/land/mortarus/objects.con')
        support_controls=[]
        selection=''
        for t in commands(vietnam_station):
            if t[0].lower()=='objecttemplate.create':
                selection=key(t[2])
            if selection=='mortarsupportus' and key(t[0]) in {
                'objecttemplate.minrotation','objecttemplate.maxrotation','objecttemplate.maxspeed',
                'objecttemplate.acceleration','objecttemplate.inputtopitch'}:
                support_controls.append(' '.join(t))
        if len(support_controls)!=5:
            raise ValueError('Incomplete original support articulation')
        for _,mesh,_ in mapping:
            self.add_mesh(mesh)
            support = key(mesh)=='w_usmortartstanddep_m1'
            kind = 'RotationalBundle' if support else 'SimpleObject'
            scripts+=f'\nObjectTemplate.create {kind} NeoDisplay_{mesh}\nObjectTemplate.geometry {mesh}\n'
            if support:
                scripts+='\n'.join(support_controls)+'\n'
        scripts = scripts.replace('Ub_KneelMortar', 'Ub_PassengerInMortar').replace('Lb_KneelMortar', 'Lb_PassengerInMortar')
        self.files[base+'objects.con']=scripts.encode('latin1')

    def animations(self, items):
        # Both engines create soldier and held-item states by cloning the active
        # state through singleShotWeapons.inc. The installed mod controls that
        # call order. Supply its two new item names and their actual BAF paths.
        clones = 'animations/singleshotweaponsmod.inc'
        final = 'animations/animationstatesmod.con'
        single = [self.desert.text(clones)]
        adjustments = [self.desert.text(final)]
        for dc_item, vn_item in items:
            rename = re.compile(re.escape(vn_item), re.I)
            def translate(value):
                return rename.sub(dc_item, value)
            single.append(f'AnimationStateMachine.copyState2 {dc_item} v_arg1')
            for member in self.vietnam.files:
                if member.endswith('.baf') and '/'+key(vn_item)+'/' in member:
                    self.files[key(translate(member))] = self.vietnam.read(member)

            def selected_blocks(script):
                selected = False
                for tokens in commands(self.vietnam.text('animations/'+script+'.con')):
                    op = tokens[0].lower()
                    if op in ('animationstatemachine.setactivestate',
                              'animationstatemachine.createstate'):
                        selected = bool(rename.search(tokens[1]))
                    if selected and op.startswith('animationstatemachine.'):
                        adjustments.append(translate(' '.join(tokens)))

            selected_blocks('animationstatesupper')

            # BFV gives the raised soldier state an accompanying device motion.
            # BF1942's generic raise does not bind a device state itself.
            deploy_file = self.vietnam.text('animations/animationstateschangeweapon.con')
            active = ''
            for tokens in commands(deploy_file):
                op = tokens[0].lower()
                if op in ('animationstatemachine.createstate','animationstatemachine.setactivestate'):
                    active = tokens[1]
                if active == 'WeaponDeployDefaultMulti' and op in (
                        'animationstatemachine.createstate','animationstatemachine.addanimation',
                        'animationstatemachine.addtransitionwhendone','animationstatemachine.setmorphfactor'):
                    adjustments.append(' '.join(tokens).replace('DefaultMulti', dc_item))
                if (active in ('Ub_StandRaiseWeaponDefaultMulti','Ub_CrouchRaiseWeaponDefaultMulti',
                               'Ub_LieRaiseWeaponDefaultMulti') and op=='animationstatemachine.setotherstate'
                        and key(tokens[1])=='c_asmweaponstate'):
                    adjustments.append('AnimationStateMachine.setActiveState '+active.replace('DefaultMulti',dc_item))
                    adjustments.append(' '.join(tokens).replace('DefaultMulti',dc_item))
            for script in ('3panimationstweaking', '1panimationstweaking', 'miscanimationstweaking'):
                for tokens in commands(self.vietnam.text('animations/'+script+'.con')):
                    if (tokens[0].lower() in ('animationstatemachine.set1panimationspeed',
                                              'animationstatemachine.set3panimationspeed')
                            and rename.search(tokens[1])):
                        adjustments.append(translate(' '.join(tokens)))

        seat_states = {'lb_passengerinmortar','ub_passengerinmortar','ub_firedeployedmortar'}
        selected = False
        for tokens in commands(self.vietnam.text('animations/animationstatesvehicle.con')):
            op = tokens[0].lower()
            if op in ('animationstatemachine.createstate', 'animationstatemachine.setactivestate'):
                selected = key(tokens[1]) in seat_states
            if selected and op.startswith('animationstatemachine.'):
                adjustments.append(' '.join(tokens))
                if op == 'animationstatemachine.addanimation':
                    self.files[key(tokens[1])] = self.vietnam.read(tokens[1])
        self.files[clones] = block_lines(single)
        self.files[final] = block_lines(adjustments)


def archives(root):
    folder = child(root, 'Archives')
    groups = ('objects','standardmesh','texture','animations')
    return [f for f in sorted(folder.iterdir(), key=lambda p:p.name.lower())
            if f.is_file() and f.suffix.lower()=='.rfa' and
            re.fullmatch(r'(?:'+'|'.join(groups)+r')(?:_[0-9]+)?',f.stem,re.I)]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('vietnam_mod', type=Path, help='Owned Battlefield Vietnam Mods/BfVietnam folder')
    parser.add_argument('installed_neo', type=Path, help='Private Data/Mods/DC_Neo installation')
    reader = parser.add_mutually_exclusive_group()
    reader.add_argument('--client', type=Path, help='OpenBF42 Client app or its bfview executable')
    reader.add_argument('--bfassets', type=Path, help='Native developer archive reader')
    args = parser.parse_args()
    install = args.installed_neo.resolve()
    target = install / 'openbf42'
    checkout = Path(__file__).resolve().parents[1]
    if target.resolve() == checkout/'mods'/'DC_Neo'/'openbf42' or target.is_symlink():
        parser.error('Choose the installed private Neo mod, outside the source overlay.')
    if not (target/'manifest').is_file():
        parser.error('Installed Neo mod needs an openbf42/manifest.')
    def binary(path):
        return path/'Contents'/'MacOS'/'bfview' if path.suffix=='.app' else path
    if args.bfassets:
        command = [args.bfassets.resolve(),'cat']
    elif args.client:
        command = [binary(args.client.resolve()),'--read-archive-member']
    else:
        candidates = [binary(folder/'OpenBF42 Client.app') for folder in
                      (install.parents[2], Path('/Applications'), Path.home()/'Applications')]
        if (checkout/'build'/'bfassets').is_file():
            command = [checkout/'build'/'bfassets','cat']
        else:
            client = next((p for p in candidates if p.is_file()),None)
            if not client:
                parser.error('Specify the archive reader with --client.')
            command = [client,'--read-archive-member']

    local = Resources(archives(args.vietnam_mod),command)
    dc = Resources([archive for name in ('bf1942','DesertCombat','DC_Final')
                    for archive in archives(child(install.parent,name))],command)
    visual = Presentation(local,dc)
    items = [('Mortar_weap','UsMortar'),('mortar_deploy','NVAMortar')]
    for carried, source in items:
        visual.carry(key(carried),source)
    visual.emplaced()
    visual.animations(items)
    marker = 'openbf42visual/mortar-importer'
    visual.files[marker] = b'OpenBF42 private BFV mortar presentation v1\n'
    destination = target/'mortar-presentation.rfa'
    if destination.is_symlink():
        raise ValueError('Refusing to replace a symbolic link')
    result = encode_archive(visual.files)
    if destination.exists():
        old = Resources([destination],command)
        if marker not in old.files or old.read(marker) != visual.files[marker]:
            raise FileExistsError('Existing archive was not created by this importer')
        if destination.read_bytes() == result:
            print(f'Mortar presentation already current ({len(visual.files)} assets).')
            return
    with tempfile.NamedTemporaryFile(dir=target, delete=False) as handle:
        temporary = Path(handle.name)
    try:
        temporary.write_bytes(result)
        os.replace(temporary, destination)
    finally:
        temporary.unlink(missing_ok=True)
    print(f'Installed {len(visual.files)} local assets ({len(result):,} bytes) in {destination}')


if __name__ == '__main__':
    main()
