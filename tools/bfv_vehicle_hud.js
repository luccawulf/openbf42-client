// SPDX-License-Identifier: GPL-3.0-or-later
// The retail menu's ShowGyroScope panel is anchored at 276,532 on its 800x600 canvas.
// The BFV HUD update at 0x4ab740 supplies GyroRoll, PitchXOffset and PitchYOffset.
(() => {
    const instruments = new Set(__BFV_GYROS__);
    const acos = x => Math.acos(Math.max(-1, Math.min(1, x)));
    return {
        aircraftHud(event) {
            if (event.phase !== 'draw' || !event.pilot || event.guided || !instruments.has(event.station)) return [];
            const quarter = Math.PI / 2, turn = Math.PI * 2;
            let bank = acos(-event.rightY);
            if (event.upY < 0) bank = turn - bank;
            bank = turn - (bank < quarter ? bank + 3 * quarter : bank - quarter);
            const pitch = acos(-event.forwardY) * 16.233802795410156;
            const x = 276, y = 532;
            const image = (handle, x, y) => ({op: 'image', handle, x, y, width: 64, height: 64});
            const result = [image('gyroBlue', x, y)];
            for (const [dx, dy, w, h] of [[19, 3, 24, 58], [12, 7, 37, 51], [5, 15, 52, 35]]) {
                const horizon = {...image('gyroLine', x + Math.sin(bank) * pitch, y + 5 + Math.cos(bank) * pitch),
                    angle: bank, clipX: x + dx, clipY: y + dy, clipWidth: w, clipHeight: h};
                result.push({...horizon, r: .3764, g: .2745, b: .247}, horizon);
            }
            result.push(image('gyroBorder', x, y));
            return result;
        }
    };
})()
