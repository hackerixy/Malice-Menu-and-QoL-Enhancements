# Malice Medical

A standalone EMS job plugin for Malice Menu, written for the Malice Lua 5.4 plugin SDK (system 0.11).

## Current implementation

- Dedicated **MALICE MEDICAL | EMS** plugin page.
- On-duty / off-duty lifecycle and saved shift statistics.
- EMT, Paramedic and Medical Supervisor role selection.
- Unit status and radio channel selection.
- EMS radio HUD with L1 push-to-talk state indicator and local confirmation tones.
- Dispatch offers based on nearby NPCs with reduced health.
- Accept / decline dispatch using D-pad right / left.
- GPS objective marker for an accepted call.
- Patient examination using the documented entity health natives.
- Saved career counters and patient examination summary.
- Cleanup of markers, HUD and controller capture on plugin unload.

## Radio capability boundary

The SDK exposes controller button state, local plugin sounds and plugin-to-plugin events. It does **not** expose a documented microphone capture, voice encoder or online voice-channel transport API. The current PTT is therefore a local transmit-state indicator with confirmation tones; it is not live two-way voice. Inter-plugin radio message routing can be added for other local Malice plugins, but that does not create network voice.

## Installation

1. Use Malice Menu v0.9 or newer with plugin system 0.11.
2. Copy the complete `MaliceMedical` folder to `/data/malice/plugins/MaliceMedical/` on the PS5 using FTP.
3. Ensure the entry file is `/data/malice/plugins/MaliceMedical/main.lua`.
4. In Malice Menu, open **Plugins**, enable plugins, select **Look for new plugins**, then enable **MaliceMedical**.
5. Open the plugin page **MALICE MEDICAL | EMS**.

The SDK's own `MalicePlugins/sdk/tools/send.py` can also be used to send a single Lua plugin file, but this project uses a folder layout so the plugin can grow into modules and assets.

## Controls

- D-pad right: accept a pending dispatch offer.
- D-pad left: decline a pending dispatch offer.
- Hold L1 while on duty with Radio Monitor enabled: show the local PTT transmitting state. L1 is captured while the radio monitor is active.

## Compatibility and safety

This plugin is built against the SDK included in this repository. It has not yet been run on a PS5 or validated against a live GTA VI game session. Native treatment effects, CPR animations, stretcher handling, ambulance AI, hospital admission and actual voice communications remain subsequent implementation and in-game validation tasks. Do not interpret the examination's health ratio as a complete medical diagnosis.
