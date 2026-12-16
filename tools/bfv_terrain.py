# SPDX-License-Identifier: GPL-3.0-or-later
"""Adapt an owned BFV level's terrain, sky, water and growth to the host renderer."""
import re
from xml.etree import ElementTree
from xml.parsers import expat

from import_neo_mortar import key


def growth_tree(data):
    # Four retail WSTs have incorrect closing names. The opening material and
    # geometryName attributes specify their slots. Only mend a mismatched
    # closing name in one of these two positions; reject structural damage.
    data = data.strip()
    for _ in range(3):
        parser = expat.ParserCreate()
        stack = []
        parser.StartElementHandler = lambda name, attrs: stack.append(name)
        parser.EndElementHandler = lambda name: stack.pop()
        try:
            parser.Parse(data, True)
            return ElementTree.fromstring(data)
        except expat.ExpatError as error:
            if (error.code != expat.errors.codes[expat.errors.XML_ERROR_TAG_MISMATCH]
                    or len(stack) not in (4, 6) or stack[2] != 'materials'
                    or (len(stack) == 6 and stack[4] != 'types')):
                raise
            start = parser.ErrorByteIndex
            close = re.match(rb'[A-Za-z0-9_]+(?=>)', data[start:])
            if data[start - 2:start] != b'</' or close is None:
                raise
            data = data[:start] + stack[-1].encode('ascii') + data[start + close.end():]
    raise ValueError('Too many malformed closing tags in BFV growth data')


def prepare_growth(files, read, level, layer):
    stem = layer.lower()
    path = 'growth/' + stem + '.wst'
    if path not in files:
        return
    tree = growth_tree(files[path])
    config = tree.find(layer)
    if config is None or config.find('materials') is None:
        raise ValueError(f'{level}: missing {layer} materials')
    for prop, value in config.attrib.items():
        if prop.lower() == 'materialmapfilename':
            name = key(value)
            for root in ('bfvietnam', 'bf1942'):
                name = name.removeprefix(f'{root}/levels/{level.lower()}/')
            name = name.removeprefix('level/')
            if name + ('' if name.endswith('.raw') else '.raw') not in files:
                raise ValueError(f'{level}: missing {layer} mask {value!r}')
            config.set(prop, 'level/' + name)
    nodes = config.findall('materials/*/types/*')
    for node in nodes:
        # Retail grass definitions include '0`', padded scalars and one
        # doubled slash before an otherwise complete scale distribution.
        for prop, value in node.attrib.items():
            value = value.strip()
            if prop.lower() == 'minradiusdisttoothers' and value == '0`':
                value = '0'
            if prop.lower() in ('scale', 'rotation'):
                fields = [part.strip() for part in value.split('/')]
                if len(fields) == 5 and not fields[1]:
                    del fields[1]
                value = '/'.join(fields)
            node.set(prop, value)
    files[path] = ElementTree.tostring(tree, encoding='utf-8', xml_declaration=True)

    def local(name):
        if name not in files:
            files[name] = read(name)
        return files[name]

    names = {key(node.attrib['geometryName']) for node in nodes}
    for name in names:
        if not re.fullmatch(r'[\w-]+(?:/[\w-]+)*', name, re.ASCII):
            raise ValueError(f'{level}: invalid {layer} mesh {name!r}')
    if layer == 'underGrowth':
        # The close-grass renderer reads its mesh and atlas in the level
        # namespace. BFV normally shares these across levels.
        for name in names:
            local('standardmesh/' + name + '.sm')
        shader = local('standardmesh/undergrowth.rs').decode('latin1')
        atlas = re.search(r'\btexture\s+"(texture/[\w./-]+)"', shader, re.I)
        if atlas is None or '..' in atlas[1].split('/'):
            raise ValueError(f'{level}: missing undergrowth atlas binding')
        texture = key(atlas[1])
        local(texture if texture.endswith('.dds') else texture + '.dds')
    else:
        # BFV can replace just a shared mesh's material in a map. The host
        # loads a forest material alongside its mesh. Pair the two locally.
        near = {name[:-1] + '1' for name in names if name[-2:-1] == 'm'}
        for name in names | near:
            mesh = 'standardmesh/' + name
            if mesh + '.rs' in files:
                local(mesh + '.sm')


def localize_overgrowth(files, level, script, read_level):
    # Landing Zone Albany explicitly runs Ia Drang's canopy. The host only
    # mounts the selected level, so resolve the source script's material map
    # in its owning archive. The receiving level still supplies its own
    # tree shaders, terrain, grass and placement height.
    reference = re.compile(rb'(?im)^[ \t]*run[ \t]+[/\\]?(?:bfvietnam|bf1942)[/\\]levels[/\\]'
                           rb'([\w-]+)[/\\]growth[/\\]overgrowth[ \t]*\r?$')
    match = reference.search(script)
    if not match:
        return script
    owner = match[1].decode('ascii').lower()
    prefix = f'bfvietnam/levels/{owner}/'
    tree = growth_tree(read_level(prefix+'growth/overgrowth.wst'))
    config = tree.find('overGrowth')
    if config is None:
        raise ValueError(f'{level}: missing overgrowth in {owner}')
    mask = key(config.attrib['materialMapFilename']).removeprefix(prefix).removeprefix('level/')
    if not re.fullmatch(r'growth/[\w-]+(?:\.raw)?', mask):
        raise ValueError(f'{level}: invalid overgrowth mask from {owner}: {mask}')
    raw = mask if mask.endswith('.raw') else mask+'.raw'
    files[raw] = read_level(prefix+raw)
    config.set('materialMapFilename', 'level/'+mask)
    files['growth/overgrowth.wst'] = ElementTree.tostring(tree, encoding='utf-8')
    return script[:match.start()] + script[match.end():]


def convert_terrain(files, level, read, base, read_level=None):
    # Height and material samples, world scale, DDS patches and the six sky
    # faces are already accepted by the native loaders. The caller translates
    # the BFVietnam/Levels namespace in CON paths.
    script = files['init.con']
    script = localize_overgrowth(files, level, script, read_level)
    # The host constructs both growth layers from the WST directly. Its
    # script runner would otherwise look for a same-named CON file.
    script = re.sub(rb'(?im)^[ \t]*run[ \t]+growth[/\\](?:over|under)growth[ \t]*\r?$', b'', script)
    view = re.compile(rb'(?im)^[ \t]*game\.viewdistance[ \t]+([^\s]+)[ \t]*\r?$')
    match = view.search(script)
    if match:
        # The BF1942 setter resets the fog endpoints. Supply the BFV camera
        # range first, followed by the map's explicit fog settings.
        script = b'Game.setViewDistance ' + match[1] + b'\n' + view.sub(b'', script)

    files['init.con'] = script
    for layer in ('overGrowth', 'underGrowth'):
        prepare_growth(files, read, level, layer)
