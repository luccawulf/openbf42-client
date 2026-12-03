# Automatic graphics per device (iOS)

Status: approved 2026-12-03 ("just use 6GB as the strong setting like you proposed before").

## Why

The app runs on very different devices: the 2017 iPad Pro 10.5 (A10X, 4 GB) and the iPhone 15 Pro Max (A17 Pro, 8 GB). A player should get settings that run well on their device the first time they open the app, without knowing what each setting costs. The player keeps the last word: anything the device can do stays available, including full resolution.

## Goals

- On first launch, choose graphics settings from the device's memory and chip.
- An **Automatic** choice that the player can switch back to at any time.
- Every manual choice stays available. Full resolution (100%) is never taken away. Full-size HD textures are offered wherever the device has enough memory for them.

## Not now

- Adapting resolution while playing. It may follow if the old iPad still struggles.
- Shrinking HD Remaster textures. That is the next project; this one only decides which texture sizes a device may use.

## Approaches considered

- **Defaults on first launch** (chosen): pick settings from the device, then leave every one to the player, with Automatic to return to them. Simple and predictable.
- Adapt while playing: change resolution with the frame time. Smoother on weak devices, but the picture's sharpness changes under the player.
- Both: the most work; the second half can be added later.

## Design

**Device class**, from installed memory (`NSProcessInfo.physicalMemory`) and the GPU family (`MTLDevice supportsFamily:`):

| Class | Example | Graphics | Resolution | Frame rate | Shadows | Lightmaps | Water | Largest textures |
|---|---|---|---|---|---|---|---|---|
| Strong: Apple GPU 7 or newer (A14 and later) and 6 GB or more | iPhone 15 Pro Max | High | 100% | 120 Hz where the screen has it | On | On | Enhanced | Full |
| Middle: Apple GPU 4 to 6 (A11 to A13), or a strong chip with less memory | iPhone 11 | High | 100% | 120 Hz where available | On | On | Original | 2K |
| Older: Apple GPU 3 (A9 to A10X) | iPad Pro 10.5 | High | 100% | 120 Hz where available | On | On | Original | 2K |

The older class keeps 100% and 120 Hz because the iPad's own logs show 90 to 120 frames a second with those settings. Below 4 GB the largest texture size is 1K.

**Texture size rule:** Full needs 6 GB of memory or more. On smaller devices the Full choice is shown greyed out, with the reason. This rule is what the HD Remaster import will use.

**First screen:** a new top row, **Settings: Automatic / Custom**. Automatic shows the chosen values in the controls below. Changing any control switches to Custom and keeps the other values. Choosing Automatic again puts back the device's values. In-game Options > Video works the same way and switches to Custom.

**Saved state:** a flag for Automatic or Custom. When it says Automatic, the values come from the device class on every launch, so an app update can improve them.

## Left to the builder

The exact thresholds for GPU families, how the greyed-out reason is worded, and how the Video page shows Automatic.
