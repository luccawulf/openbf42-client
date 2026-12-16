# SPDX-License-Identifier: GPL-3.0-or-later
"""Build shared Battlefield Vietnam mod archives using the installed PC data."""
import locale
import math
import io
import posixpath
import re
import shutil
import struct
import wave
from pathlib import PurePosixPath

from bfv_flight import align_rotor_lods, install_flight, parts, rotor_axes
from bfv_gameplay import declarations, infantry_assets
from import_neo_mortar import encode_archive, opaque_diffuse


def convert_standard_mesh(data):
    """Keep the BF42 diffuse layout and retain every BFV auxiliary vertex stream."""
    word = struct.Struct('<I')
    version, = word.unpack_from(data)
    if version not in (9, 10):
        # Two retail sniper flash members have invalid version words. Leave
        # unsupported assets intact so the reader can diagnose the original.
        return data
    at = 32 + (version == 10)
    collisions, = word.unpack_from(data, at)
    at += 4
    for _ in range(collisions):
        length, = word.unpack_from(data, at)
        at += 4 + length
    lods, = word.unpack_from(data, at)
    at += 4
    if lods > 64:
        raise ValueError('Invalid BFV mesh render LOD count')
    # Apply edits backwards to keep all offsets in the source coordinate space.
    edits = []
    streams = []
    for lod in range(lods):
        count, = word.unpack_from(data, at)
        at += 4
        if count > 4096:
            raise ValueError('Invalid BFV mesh material count')
        blocks = []
        for _ in range(count):
            length, = word.unpack_from(data, at)
            at += 4 + length
            primitive, layout, stride, vertices, indices = struct.unpack_from('<5I', data, at + 12)
            dual_stream = (primitive, layout, stride) == (4, 1041, 64)
            if dual_stream:
                edits.append((at + 20, at + 24, word.pack(32)))
            blocks.append((stride, vertices, indices, dual_stream))
            at += 36
        for material, (stride, vertices, indices, dual_stream) in enumerate(blocks):
            # For each material BFV stores all NV position/normal/UV tuples
            # contiguously, then NV additional 32-byte shader inputs and the
            # ordinary u16 indices. It does NOT interleave 64-byte vertices.
            if dual_stream:
                first, last = at + 32 * vertices, at + stride * vertices
                streams.append(struct.pack('<3I', lod, material, vertices) + data[first:last])
                edits.append((first, last, b''))
            at += stride * vertices + 2 * indices
            if at > len(data):
                raise ValueError('Truncated BFV render block')
    if not edits:
        return data
    result = bytearray(data)
    for start, end, replacement in reversed(edits):
        result[start:end] = replacement
    # The original mesh's remaining LOD, shadow and collision bytes end
    # before this table. Earlier clients read their usual prefix unchanged.
    offset = len(result)
    result.extend(word.pack(len(streams)))
    for stream in streams:
        result.extend(stream)
    result.extend(struct.pack('<I8s', offset, b'OB42BFV1'))
    return bytes(result)


def opaque_shader_views(script, source, textures):
    """Give opaque gloss-in-alpha materials a private BC3 colour view."""
    def rewrite(block):
        # The outer sandbag LOD omits the terminator after its numeric power.
        # Keep both its authored power and the transparency on the next line.
        if re.match(rb'(?i)subshader\s+"o_sbag_U_M1_Material0"', block):
            block = re.sub(rb'(?im)^(\s*materialSpecularPower[ \t]+2)[ \t]*(\r?\n)',
                           rb'\1;\2', block)
        # The retail BTR60 right wheel has an extra closing brace after its
        # complete material. Keep the declaration; the native reader rejects
        # the stray token and would otherwise discard every right wheel.
        tokens = re.sub(rb'//[^\n]*|/\*.*?\*/|"[^"]*"', b'', block, flags=re.S)
        if tokens.count(b'{') == 1 and tokens.count(b'}') == 2:
            block = re.sub(rb'}(\s*)}([\r\n \t]*)$', rb'}\1\2', block, count=1)
        if (not re.search(rb'\bglossmapinalphadiffuse\s+true\s*;', block, re.I)
                or re.search(rb'\btransparent\s+(?:true|1)\s*;', block, re.I)):
            return block
        def texture(match):
            name = match[1].decode('ascii').lower().replace('\\', '/')
            path = PurePosixPath(name).with_suffix('.dds')
            original = str(path)
            if original not in source.files:
                return match[0]
            alias = path.with_name('bfvopaque_' + path.name)
            if str(alias) not in textures:
                raw = source(original)
                if raw[84:88] != b'DXT5':
                    return match[0]
                textures[str(alias)] = opaque_diffuse(raw)
                # Alternative texture paths select by basename, including the
                # authored mud and dust paint schemes on vehicle cockpits.
                for variant in source.files:
                    if variant.startswith('texture/') and variant.endswith('/' + path.name) and variant != original:
                        alt = PurePosixPath(variant)
                        pixels = source(variant)
                        textures[str(alt.with_name(alias.name))] = (
                            opaque_diffuse(pixels) if pixels[84:88] == b'DXT5' else pixels)
            return (b'openbf42GlossMap "' + name.encode('ascii') + b'";\n\ttexture "'
                    + str(alias.with_suffix('')).encode('ascii') + b'"')
        return re.sub(rb'\btexture\s+"([^"]+)"', texture, block, flags=re.I)
    return b''.join(rewrite(block) for block in re.split(rb'(?i)(?=\bsubshader\s+)', script))


def project_level_materials(files, level, source):
    """Bind BFV's map-specific shaders even when their geometry is shared."""
    prefix = f'Bf1942/Levels/{level}/'.encode('ascii')
    def read(name):
        return files[name] if name in files else source(name)
    read.files = source.files.keys() | files.keys()
    textures = {}
    overrides = {}
    for name, data in files.items():
        if (not name.startswith('standardmesh/') or not name.endswith('.rs')
                or b'standardmesh/default' not in data.lower()):
            continue
        data = opaque_shader_views(data, read, textures)

        def local_texture(match):
            path = match[2].decode('latin1').lower().replace('\\', '/')
            for suffix in ('.dds', '.tga'):
                filename = str(PurePosixPath(path).with_suffix(suffix))
                if filename in files or filename in textures:
                    return match[1] + b' "' + prefix + match[2] + b'"'
            return match[0]

        data = re.sub(rb'(?i)\b(texture|normalmap|openbf42glossmap)\s+"([^"]+)"',
                      local_texture, data)
        overrides['openbf42/materials/' + name[len('standardmesh/'):]] = data
    files.update(textures)
    files.update(overrides)


# BFV uses the property's bare spelling for these commands, while the BF42
# declarations and the native component readers use the set-prefixed spelling.
# Restrict the translation to vehicle and mounted weapon scripts.
_VEHICLE_SETTERS = frozenset(b"""
    acceleration asynchronyfire attachtolistener automaticreset crosshairtype
    damping differential enginetype entryradius flaplift floatmaxlift floatminlift
    gearchangetime geardown geardownengineinput geardownheight gearup
    gearupengineinput hastarget hasturreticon hullheight inputfire inputtopitch
    inputtoroll inputtoyaw maxrotation maxspeed minimapicon minrotation
    nopropellereffectatspeed numberofgears numberofweaponicons pcoid pitchoffset
    pivotposition position positionoffset primaryammobar primaryammoicon rotation
    secondaryammobar secondaryammoicon strength tooltiptype torque vehiclecategory
    vehicleicon vehicleiconpos vehicletype winglift
""".split())


def shared_script(name, body, source, base):
    from bfv_coop import shared_ai_script
    body = shared_ai_script(name, body)
    if name == 'animations/animationstates.con':
        body += b'\nAnimationStateMachine.useBattlefieldVietnamSoldierPhysics\n'
        # Wall hangings have rigid geometry and no animated clip. The host
        # requires a state on every team-switchable AnimatedBundle.
        body += b'\nAnimationStateMachine.createState BFVStationaryFlag\n'
    if name == 'objects/items/flag/objects.con':
        def stationary_flag(match):
            block = match[0]
            if (re.search(rb'(?im)^ObjectTemplate\.geometry\s+O_tunnel_flag_\w+', block)
                    and not re.search(rb'(?im)^ObjectTemplate\.setAnimationState\b', block)):
                return block.rstrip() + b'\nObjectTemplate.setAnimationState BFVStationaryFlag\n\n'
            return block
        body = re.sub(rb'(?ims)^ObjectTemplate\.create AnimatedBundle\b.*?(?=^ObjectTemplate\.create\b|\Z)',
                      stationary_flag, body)
    if name == 'animations/animationstatescamerashakes.con':
        from bfv_coop import mounted_camera_shake
        body = mounted_camera_shake(body, base)
    if name.startswith(('objects/vehicles/', 'objects/stationary_weapons/')) and '/ai/' not in name:
        def setter(match):
            property_name = match[2]
            if property_name.lower() in _VEHICLE_SETTERS:
                return match[1] + b'set' + property_name
            return match[0]
        body = re.sub(rb'(?im)^([ \t]*ObjectTemplate\.)(\w+)', setter, body)
        # The mounted FireArms reader uses the setter spelling; infantry,
        # projectiles and vehicle roots have their own command projections.
        def firearm_network(match):
            if match[1].lower() == b'firearms':
                block = re.sub(rb'(?im)^([ \t]*ObjectTemplate\.)networkableinfo\b',
                               rb'\1setNetworkableInfo', match[0])
                # The Ontos uses the standard alternating-barrel mode on its
                # primary trigger. Its alternate trigger can additionally
                # switch all six barrels to a simultaneous salvo in BFV.
                if name == 'objects/vehicles/land/ontos/weapons.con':
                    block = re.sub(rb'(?im)^([ \t]*ObjectTemplate\.disableAsynchronyFireOnAltFire\b)',
                                   rb'rem \1', block)
                # Keep BFV's normal artillery marker and its authored lifetime.
                # The host lacks the OH-6's additional detection timer.
                if name == 'objects/vehicles/air/oh-6/weapons.con':
                    block = re.sub(rb'(?im)^([ \t]*ObjectTemplate\.detectionTime\b)', rb'rem \1', block)
                # The Mutt TOW script rotates a child before adding any child.
                # Its muzzle and loaded-missile positions are separate fields.
                if name == 'objects/vehicles/land/mutt/weapons.con':
                    child = re.search(rb'(?im)^[ \t]*ObjectTemplate\.addTemplate\b', block)
                    end = child.start() if child else len(block)
                    block = re.sub(rb'(?im)^([ \t]*ObjectTemplate\.setRotation\b)',
                                   rb'rem \1', block[:end]) + block[end:]
                return block
            return match[0]
        body = re.sub(rb'(?ims)^ObjectTemplate\.create[ \t]+(\w+)\b.*?(?=^ObjectTemplate\.(?:create|active)\b|\Z)',
                      firearm_network, body)
        # Both BFV exhaust bundles use the same two smoke/fire emitters,
        # transforms and lifetimes. The 01 variant omits the nested muzzle
        # flash, which the host cannot initialize on a mounted projectile.
        body = re.sub(rb'(?im)^([ \t]*ObjectTemplate\.addTemplate[ \t]+)e_rocketFume\b',
                      rb'\1e_rocketFume01', body)
        # 1.2 registers c_ETHelicopter as 33 (propeller bit 1 plus helicopter
        # bit 0x20). The host supplies the shared propeller mounting slot;
        # the local BFV vehicleForces module owns the rotor forces and inputs.
        def propeller(match):
            block = match[0]
            if not re.search(rb'(?im)^ObjectTemplate\.setEngineType[ \t]+c_ETHelicopter\s*$', block):
                return block
            if re.search(rb'(?im)^ObjectTemplate\.setTorque[ \t]+0(?:\.0+)?\s*$', block):
                # The host Engine constructor requires positive torque even for
                # a free shaft. With its authored zero differential the carrier
                # has zero drive. The rotor callback uses the original zero
                # torque for both force and feedback, including windmilling.
                if not re.search(rb'(?im)^ObjectTemplate\.setDifferential[ \t]+0(?:\.0+)?\s*$', block):
                    raise ValueError('Unsupported zero-torque BFV rotor with a driven shaft')
                block = re.sub(rb'(?im)^(ObjectTemplate\.setTorque[ \t]+)0(?:\.0+)?(?=\s*$)', rb'\g<1>1', block)
            return re.sub(rb'(?im)^(ObjectTemplate\.setEngineType[ \t]+)c_ETHelicopter\b', rb'\1c_ETPlane', block)
        body = re.sub(rb'(?ims)^ObjectTemplate\.create Engine\b.*?(?=^ObjectTemplate\.(?:create|active)\b|\Z)',
                      propeller, body)
        # The right AC-47 engine's gearDown literal has an extra trailing i.
        # Its numeric extraction and the left engine both give 0.3.
        body = re.sub(rb'(?im)^(ObjectTemplate\.setGearDown[ \t]+)0\.3i(?=[ \t]*\r?$)', rb'\g<1>0.3', body)
    if re.search(rb'(?im)^\s*if\s+c_blood\s*$', body):
        # BFV selects between the two authored particle colours using the
        # user-default Windows locale (retail 1.2, 0x896e45..0x896eb6).
        selected = locale.getlocale()[0] or ''
        suppressed = {locale.windows_locale.get(n) for n in
                      (0x11, 0x12, 0x407, 0x40c, 0x411, 0x412, 0x812)}
        def select_colour(match):
            return match[2] if selected in suppressed else match[1]
        body = re.sub(rb'(?im)^if[ \t]+c_blood[ \t]*\r?\n([^\r\n]*\r?\n)else\r?\n([^\r\n]*\r?\n)endif\r?\n',
                      select_colour, body)
    if name.startswith('animations/'):
        # The BF42 runtime starts the authored companion state via setOtherState.
        # Its clocks run independently; BFV's additional synchronization flag
        # has no matching BF42 command.
        body = re.sub(rb'(?im)^([ \t]*AnimationStateMachine\.syncOtherState\b)', rb'rem \1', body)
        def optional(match):
            relative = match[2].decode('latin1').strip('"').lower().replace('\\', '/')
            path = posixpath.normpath(posixpath.join(posixpath.dirname(name), relative))
            if not PurePosixPath(path).suffix:
                path += '.con'
            if path in source.files or path in base.files:
                return match[1] + b' ' + match[2]
            return b'rem soft' + match[1] + b' ' + match[2]
        body = re.sub(rb'(?im)^[ \t]*soft(run|include)[ \t]+([^\s]+)', optional, body)
    return body


def cursor_tga(dds):
    # The gameplay pointer is uploaded by the host's original TGA path. The
    # BFV DDS is already four-byte BGRA, in top-to-bottom row order.
    height, width = struct.unpack_from('<2I', dds, 12)
    channels = struct.unpack_from('<6I', dds, 84)
    if (dds[:4] != b'DDS ' or channels != (0, 32, 0xff0000, 0xff00, 0xff, 0xff000000)
            or not 0 < width <= 65535 or not 0 < height <= 65535 or len(dds) != 128+4*width*height):
        raise ValueError('Unexpected BFV menu cursor format')
    return struct.pack('<BBB9xHHBB', 0, 0, 2, width, height, 32, 0x28) + dds[128:]


def sound_patch(source):
    patch = {}
    for name, (archive, spelling) in source.files.items():
        if not name.startswith('sound/'):
            continue
        if archive.name.lower() == 'sound_001.rfa':
            patch[spelling] = source(name)
        if not name.endswith('.wav'):
            continue
        # Four BFV PCM files contain a valid header and zero sample frames.
        # The host mixer requires a nonempty buffer, even for a silent layer.
        with wave.open(io.BytesIO(source(name)), 'rb') as sample:
            if sample.getnframes():
                continue
            output = io.BytesIO()
            with wave.open(output, 'wb') as silent:
                silent.setparams(sample.getparams())
                width = sample.getsampwidth()
                silence = b'\x80' if width == 1 else bytes(width)
                silent.writeframes(silence * sample.getnchannels())
            patch[spelling] = output.getvalue()
    return patch


def passenger_cameras(source):
    """Represent Vietnam's armed-seat soldier view with an explicit BF42 camera."""
    objects = {}
    for path in source.files:
        if not path.startswith('objects/') or not path.endswith('/objects.con') or '/ai/' in path:
            continue
        for block in declarations(source(path)):
            fields = block[0].lower().split()
            if len(fields) == 3 and fields[0] == 'objecttemplate.create':
                objects[fields[2]] = (fields[1], path, block)
    armed = {}
    for name, (kind, _, block) in objects.items():
        if kind == 'seatobject' and any(line.lower().split() == ['objecttemplate.seatflags', 'c_seatshowweapons']
                                        for line in block):
            armed[name] = parts(block)[0]
    # BFV keeps the passenger's soldier view while sitting. Use the authored
    # infantry eye height at this seat and the limits on this specific seat.
    # The host camera uses BFV's existing mouse-look speed and acceleration.
    pose = re.search(rb'(?im)^ObjectTemplate\.setPoseCameraPos[ \t]+c_BfSoldierStanding[ \t]+0/([.\d-]+)/0\b',
                     source('objects/soldiers/common/commonsoldierdata.inc'))
    if not pose:
        raise ValueError('Missing BFV infantry camera height')
    eye = float(pose[1])
    controls = parts(objects['muttcamera'][2])[0]
    additions = {}
    for pco, (kind, path, block) in objects.items():
        if kind != 'playercontrolobject':
            continue
        children = parts(block)[1]
        for seat in children:
            if seat['name'] not in armed:
                continue
            if any(objects.get(c['name'], (None,))[0] == 'camera' for c in children):
                continue
            settings = armed[seat['name']]
            camera = 'BFVPassengerView_' + pco
            pos = list(seat.get('position', (0., 0., 0.)))
            rotation = seat.get('rotation', (0., 0., 0.))
            # placementTransform rotates around successive local Y, X and Z.
            yaw, pitch, roll = map(math.radians, rotation)
            dx, dy, dz = -math.sin(roll), math.cos(roll)*math.cos(pitch), math.cos(roll)*math.sin(pitch)
            pos[0] += eye * (math.cos(yaw)*dx + math.sin(yaw)*dz)
            pos[1] += eye * dy
            pos[2] += eye * (-math.sin(yaw)*dx + math.cos(yaw)*dz)
            fmt = lambda vec: '/'.join(f'{component:.9g}' for component in vec)
            left, right, up, down = (float(settings['passenger'+key+'angle']) for key in
                                     ('turnleft', 'turnright', 'up', 'down'))
            lines = [f'ObjectTemplate.create Camera {camera}',
                     f'ObjectTemplate.setMinRotation {fmt((-left, -up, 0))}',
                     f'ObjectTemplate.setMaxRotation {fmt((right, down, 0))}']
            for key in ('maxspeed', 'acceleration', 'inputtoyaw', 'inputtopitch'):
                lines.append(f'ObjectTemplate.set{key} {controls[key]}')
            lines.extend((f'ObjectTemplate.active {pco}', f'ObjectTemplate.addTemplate {camera}',
                          f'ObjectTemplate.setPosition {fmt(pos)}', f'ObjectTemplate.setRotation {fmt(rotation)}'))
            additions.setdefault(path, []).extend(lines)
    return {name: ('\n' + '\n'.join(lines) + '\n').encode('ascii') for name, lines in additions.items()}


def build_assets(archives, source, base):
    """Populate an empty staging Archives directory; the importer owns its publication."""
    archives.mkdir(parents=True, exist_ok=True)
    sources = {path.name.lower(): path for path, _ in source.files.values()}
    # The BF42 VFS registers these groups in its original search order. Shared
    # assets absent from this mod are supplied by the BF1942 dependency.
    for filename in ('ai.rfa', 'aimeshes.rfa', 'sound.rfa',
                     'texture.rfa', 'standardmesh.rfa'):
        if filename in sources:
            shutil.copyfile(sources[filename], archives / filename)
    install_flight(archives.parent, source)
    from bfv_audio import install_vehicle_radio
    install_vehicle_radio(archives.parent, source)
    from bfv_vehicle_hud import install_vehicle_hud
    install_vehicle_hud(archives.parent, source)
    from bfv_feedback_hud import install_fonts, radio_menu
    install_fonts(archives, source)
    blade_axes = rotor_axes(source)
    replacements = infantry_assets(source, base)
    replacements['menu/radiomenu'] = radio_menu(source, base)
    from bfv_coop import mounted_ai_inputs
    replacements.update(mounted_ai_inputs(source))
    # The original tower and boat templates own spawn groups for their child
    # SpawnPoints. The host reads group ownership from this global table and
    # retains the points on the actual vehicles, including their damage gates.
    from bfv_gameplay import script
    group_file = 'bf1942/game/globalspawngroups.con'
    groups = bytearray(source('bfvietnam/game/globalspawngroups.con'))
    for name in sorted(source.files):
        if name.startswith('objects/') and name.endswith('/objects.con'):
            rows = [line for line in script(source(name)) if line.lower().startswith('spawnpointmanager.')]
            if rows:
                groups.extend(('\n' + '\n'.join(rows) + '\n').encode('latin1'))
    replacements[group_file] = bytes(groups)
    sounds = sound_patch(source)
    for name in list(replacements):
        if name.startswith('sound/'):
            sounds[name] = replacements.pop(name)
    (archives / 'sound_001.rfa').write_bytes(encode_archive(sounds))
    del sounds
    for name, cameras in passenger_cameras(source).items():
        body = replacements[name] if name in replacements else source(name)
        replacements[name] = body + cameras
    texture_views = {}
    meshes = {}
    for name in source.files:
        if not name.startswith('standardmesh/'):
            continue
        if name.endswith('.sm'):
            original = source(name)
            converted = convert_standard_mesh(original)
        elif name.endswith('.rs'):
            original = source(name)
            converted = opaque_shader_views(original, source, texture_views)
        else:
            continue
        if converted != original:
            meshes[name] = converted
    # Use the registered patch group for converted SMs; unaffected meshes and
    # collision stay in the original archive. Merge any authored mesh patch.
    if 'standardmesh_001.rfa' in sources:
        for name, (path, _) in source.files.items():
            if path.name.lower() == 'standardmesh_001.rfa' and name not in meshes:
                meshes[name] = source(name)
    for name in list(replacements):
        if name.startswith('standardmesh/'):
            meshes[name] = replacements.pop(name)
    if meshes:
        (archives / 'standardmesh_001.rfa').write_bytes(encode_archive(meshes))
    del meshes

    for name in list(replacements):
        if name.startswith('texture/'):
            texture_views[name] = replacements.pop(name)
    for name, (path, _) in source.files.items():
        if path.name.lower() == 'texture_001.rfa' and name not in texture_views:
            texture_views[name] = source(name)
    if texture_views:
        (archives / 'texture_001.rfa').write_bytes(encode_archive(texture_views))
    del texture_views

    for group in ('objects', 'animations', 'menu', 'bfvietnam/game'):
        prefix = group + '/'
        destination = 'bf1942/game' if group == 'bfvietnam/game' else group
        entries = {}
        for name, (_, original_name) in source.files.items():
            if not name.startswith(prefix):
                continue
            # The front end follows the selected game's MemeFile layer graph.
            # In-game panels use the bindings projected below for the host.
            if group == 'menu' and not name.startswith('menu/texture/') and name not in replacements:
                if name.count('/') != 1 or not source(name).startswith(b'\x0cMemeFile 2.0'):
                    continue
            if name == 'menu/texture/mouse_s2.dds':
                entries['menu/texture/mouse_s2.tga'] = cursor_tga(source(name))
                # The game resolves DDS before TGA, then uploads this specific
                # pointer with its TGA decoder. Publish only the TGA spelling.
                continue
            target = name
            # Keep exact member spelling for original directory listings, which
            # perform case-sensitive duplicate checks before reading a script.
            spelling = original_name.replace('\\', '/')
            if group == 'bfvietnam/game':
                target = 'bf1942/' + name.split('/', 1)[1]
                spelling = 'Bf1942/' + spelling.split('/', 1)[1]
            if target in replacements:
                body = replacements.pop(target)
            else:
                body = source(name)
            if group == 'bfvietnam/game' and name.endswith(('.con', '.inc', '.wst', '.ssc')):
                body = re.sub(rb'\bbfvietnam(?=[/\\]game[/\\])', b'Bf1942', body, flags=re.I)
            if name.startswith('objects/vehicles/air/') and name.endswith('/objects.con'):
                body = align_rotor_lods(body, blade_axes)
            if group in ('objects', 'animations') and name.endswith(('.con', '.inc')):
                body = shared_script(name, body, source, base)
            entries[spelling] = body
        for name in list(replacements):
            if name.startswith(destination + '/'):
                entries[name] = replacements.pop(name)
        output = archives / ('Bf1942/game.rfa' if group == 'bfvietnam/game' else destination + '.rfa')
        output.parent.mkdir(exist_ok=True)
        output.write_bytes(encode_archive(entries))
    if replacements:
        raise ValueError(f'Unassigned BFV shared resource: {next(iter(replacements))}')
