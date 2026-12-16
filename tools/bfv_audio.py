# SPDX-License-Identifier: GPL-3.0-or-later
"""Translate retail Vietnam sound scripts for the BF1942 sound bank."""
import re


def install_vehicle_radio(mod, source):
    from import_neo_radio import write_playlist
    directory = mod / 'openbf42'
    write_playlist(directory / 'radio', source)
    with (directory / 'manifest').open('a') as manifest:
        manifest.write('optional-local-playlist radio/playlist.tsv\n')


def buffered_script(body):
    # BFV's stream command creates a recording. BF42 starts a sampled layer
    # with load and applies the remaining volume, loop and envelope commands
    # to that layer.
    return re.sub(rb'(?im)^([ \t]*)stream([ \t]+@root/)', rb'\1load\2', body)


def buffered_recordings(source):
    result = {}
    for path in source.files:
        if not path.endswith('.ssc') or not path.startswith(('objects/', 'bfvietnam/game/')):
            continue
        original = source(path)
        body = buffered_script(original)
        if path.startswith('objects/vehicles/air/'):
            # BFV's external-source setter converts its second token using
            # atoi (0x5de7a0..0x5de7cb). The F-4's bare "speed" selects
            # external slot zero, RPM in its included Engine map.
            body = re.sub(rb'(?im)^(\s*controlSource[ \t]+Extern[ \t]+)speed\b',
                          rb'\1#map<Engine::Rpm>', body)
        if path.startswith('objects/vehicles/air/') and path.endswith('/sounds/enginehigh.ssc'):
            # Both patches start with the engine. The first is the startup
            # recording, the second owns the motor and cabin radio loops.
            # A BF1942 engine performance holds these co-started layers in
            # one patch. Keep every layer and its original envelope.
            starts = list(re.finditer(rb'(?im)^[ \t]*newPatch[ \t]*\r?$', body))
            if len(starts) == 2:
                second = starts[1]
                body = body[:second.start()] + body[second.end():]
        # The three BFV amphibious engine scripts play the same water loop
        # with authored release envelopes. The BF42 engine sound adapter can
        # stop the layer immediately, but cannot finish its current cycle.
        if path.startswith('objects/vehicles/') and path.endswith('/water_high.ssc'):
            body = re.sub(rb'(?im)^([ \t]*stop[ \t]+)FinishSample\b', rb'\1Immediate', body)
        if path == 'objects/vehicles/land/pt76/sounds/high/pt76turret.ssc' and not patches(body):
            # BFV comments out the whole turret script. The host engine
            # requires exactly one patch, even for a silent motor.
            body = b'newPatch\nload @ROOT/Sound/@RTD/silence.wav\n'
        if body != original:
            result[path.replace('bfvietnam/game/', 'bf1942/game/', 1)] = body
    return result


COMMON = 'objects/soldiers/common/'
HOST = COMMON + 'sounds/'
# BFV assigns US Army / Special Forces and Marines separate voice performers.
# The menu also asks for UsEnglish directly, independently of the soldier.
VOICES = {'usenglish': ('ussounds', '1'), 'usenglish/us1': ('ussounds', '2'), 'nva': ('nvasounds', '')}
RECORDING = re.compile(r'^(?:load|stream)\s+@root/sound/@rtd/(\S+)', re.I)
SILENCE = 'load @ROOT/Sound/@RTD/silence.wav'


def radio_directory(radio_script):
    match = re.search(rb'(?im)^[ \t]*(?:load|stream)[ \t]+@root/sound/@rtd/(nva/|usenglish/us[12]/)', radio_script)
    if not match:
        raise ValueError('Missing BFV faction radio recording')
    directory = match[1].decode('ascii').lower().rstrip('/')
    return 'usenglish' if directory == 'usenglish/us2' else directory


def patches(body):
    """Read active HIGH patches, retaining layer settings and the retail patch headings."""
    result = []
    title = ''
    skip = False
    high = True
    for raw in body.decode('latin1').splitlines():
        line = raw.strip()
        if line == 'endSkip' or '*/' in line:
            skip = False
        elif line == 'beginSkip' or '/*' in line:
            skip = True
        elif line.lower().startswith('#templatelevel '):
            high = line.split()[1].lower() == 'high'
        elif line and high and not skip:
            heading = re.fullmatch(r'#+\s*([^#\s].*?)\s*#+', line)
            if heading:
                title = heading[1].lower()
            elif line.lower() == 'newpatch':
                result.append((title, []))
                title = ''
            elif result and not line.startswith(('#', '*')):
                result[-1][1].append(line)
    return result


def faction_script(name, group, variant):
    numbered = name in ('soldiervoice', 'menuradiosound') or group == 'ussounds' and name in (
        'gameplay', 'soldierffhitdamage', 'soldierhitdamage', 'soldierkilled')
    return COMMON + group + '/' + name + ((variant or '1') if numbered else '') + '.ssc'


def project_performance(source, name, order, output):
    # Stock event numbers are stable. BFV adds e.g. ControlPointUnderAttack
    # between LoseControlPoint and AutoLoseTickets, and removes several local
    # radio commands. Keep a silent patch in every unsupported host slot:
    # BF42 drops empty patches, which would shift all subsequent event numbers.
    voices = {}
    for language, (group, variant) in VOICES.items():
        rows = patches(source(faction_script(name, group, variant)))
        if order is None:
            voices[language] = dict(enumerate(lines for _, lines in rows))
        else:
            # BFV labels its final ArmorSupport patch "Armor", like ArmorSpotted.
            # Both engines request ArmorSpotted at the shared Armor heading.
            by_title = {}
            for title, lines in rows:
                by_title.setdefault(title, lines)
            voices[language] = by_title
    keys = order if order is not None else voices['usenglish'].keys()
    script = []
    for index, key in enumerate(keys):
        script.extend((f'### {key} ###', 'newPatch'))
        choices = {lang: rows.get(key, []) for lang, rows in voices.items()}
        recordings = {lang: [match[1].lower() for line in lines if (match := RECORDING.match(line))]
                      for lang, lines in choices.items()}
        if not any(recordings.values()):
            script.append(SILENCE)
            continue
        if not all(recordings.values()):
            raise ValueError(f'Incomplete BFV voice set for {name}/{key}')
        # The host picks a sound script before expanding @Language. Use the
        # longest authored set and repeat a shorter set in its original order.
        # Each resulting patch still plays a single alternative where BFV used
        # randomPlay; effects/gains come from that patch's authored layers.
        longest = max(choices, key=lambda lang: len(recordings[lang]))
        layer = 0
        for line in choices[longest]:
            match = RECORDING.match(line)
            if not match:
                script.append(line)
                continue
            sources = {lang: paths[layer % len(paths)] for lang, paths in recordings.items()}
            if len(set(sources.values())) == 1:
                script.append('load @ROOT/Sound/@RTD/' + match[1])
            else:
                leaf = match[1].rsplit('/', 1)[-1].lower()
                alias = f'bfv/{name}/{index}_{layer}_{leaf}'
                script.append('load @ROOT/Sound/@RTD/@Language/' + alias)
                for language, recording in sources.items():
                    for rate in ('44khz', '22khz'):
                        src = f'sound/{rate}/{recording}'
                        if rate == '22khz' and src not in source.files:
                            # Some parachute voice takes ship only at 44 kHz.
                            # The mixer reads the sample rate from the WAV.
                            src = f'sound/44khz/{recording}'
                        if src not in source.files:
                            raise ValueError(f'Missing BFV recording {src} for {name}/{key}')
                        output[f'sound/{rate}/{language}/{alias}'] = source(src)
            layer += 1
    return ('\n'.join(script) + '\n').encode('latin1')


def audio_assets(source, base):
    result = buffered_recordings(source)
    result['menu/menusound.ssc'] = source('menu/menusound.ssc')
    # These BF42 events are dispatched by numeric index in the engine. Read
    # their names from the installed host and look them up in Vietnam's banks.
    orders = {
        'soldiervoice': HOST + 'high/soldiervoice.ssc',
        'gameplay': 'bf1942/game/gameplay.ssc',
        'menuradiosound': 'menu/menuradiosoundhigh.ssc',
    }
    for name, host in orders.items():
        order = [title for title, _ in patches(base(host))]
        if not order or not all(order) or len(order) != len(set(order)):
            raise ValueError(f'Unrecognized BF1942 patch order in {host}')
        dest = {'soldiervoice': HOST+'soldiervoice.ssc', 'menuradiosound': 'menu/menuradiosound.ssc'}.get(name, host)
        result[dest] = project_performance(source, name, order, result)

    # BFV retains the same soldier-trigger enumeration, with faction-specific
    # damage, friendly fire, death and parachute voices. A number of movement
    # scripts are shared byte for byte. Keep their material patch indices.
    inc = source(COMMON + 'ussounds/soldiersound1.inc')
    inc = re.sub(rb'(?im)^(SoldierSound\.)(?!set)(\w+Frequency)', rb'\1set\2', inc)
    inc = re.sub(rb'(?im)^(ObjectTemplate\.loadSoundScript[ \t]+\w+?)1\.ssc\b', rb'\1.ssc', inc)
    names = re.findall(rb'(?im)^ObjectTemplate\.loadSoundScript[ \t]+(\w+)\.ssc\b', inc)
    if len(names) != 26:
        raise ValueError('Unexpected BFV infantry sound triggers')
    result[HOST + 'soldiersound.inc'] = inc
    result[HOST + 'materialtosound.con'] = source(COMMON + 'materialtosound.con')
    for stem in names:
        name = stem.decode('ascii').lower()
        if name == 'soldiervoice':
            continue
        path = faction_script(name, *VOICES['usenglish'])
        if name in ('soldierffhitdamage', 'soldierhitdamage', 'soldierkilled', 'soldierfallinghigh'):
            result[HOST + name + '.ssc'] = project_performance(source, name, None, result)
        else:
            result[HOST + name + '.ssc'] = source(path)
    return result
