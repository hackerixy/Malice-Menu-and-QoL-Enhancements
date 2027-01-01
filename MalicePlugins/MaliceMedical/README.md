# Malice Medical

A standalone EMS job plugin for Malice Menu, written for the Malice Lua 5.4 plugin SDK (system 0.11).

## Current implementation

- Dedicated **MALICE MEDICAL | EMS** plugin page.
- On-duty / off-duty lifecycle and saved shift statistics.
- EMT, Paramedic and Medical Supervisor role selection with configurable EMS unit number.
- Unit status and radio channel selection.
- Canned radio transmissions, inbound radio log and inter-plugin unit/dispatch/patient/handoff events for other local Malice plugins.
- EMS radio HUD with L1 push-to-talk state indicator and local confirmation tones.
- Dispatch offers based on nearby NPCs with reduced health, prioritized by severity and distance; the offer board presents up to five nearby candidates, supports D-pad up/down cycling, and keeps accept/decline controls independent of the EMS menu.
- Persistent dispatch activity log (last 20 events) covering offers, assignment, declines, expiry, shift start, hospital admission, discharge and incident closure.
- Radio traffic history (last 20 messages) with previous/next log browsing, plus inbound unit-status and dispatch event notifications for local Malice plugins.
- Persistent career XP and six progression ranks (Cadet, EMT, Paramedic, Senior Paramedic, Medical Supervisor, Field Training Officer). XP is awarded for shift participation, call assignment, successful field treatment/CPR, confirmed admission and discharge.
- EMS ambulance deployment, map marker, patient loading into an available passenger seat and transport status.
- GPS waypoint routing with a 30-metre arrival check.
- Hospital interior allowlist: register a hospital interior while physically inside it; patient handoff is rejected unless the player is currently inside a registered interior.
- Verified ambulance-to-hospital transfer: handoff requests the patient exit, waits up to eight seconds, and only records admission after confirming the patient is out of the vehicle and nearby.
- Three logical emergency-department beds now support up to three concurrent admitted patients. Each admission reserves a distinct slot before transfer; bed occupancy is reconciled periodically, dead/stale occupants are released, and failed transfers free their reservation.
- Select ED bed 1/2/3 to switch the active patient-care target. Treatment, discharge assessment and discharge apply to the selected patient; after discharge or patient loss, the plugin automatically selects another living admitted patient. Procedures remain serialized so patients cannot be switched mid-procedure.
- Manual ED reassessment records current health, timestamp and a gameplay condition tier (critical/urgent/routine/stable) for the selected patient. This is a health-ratio simulation, not clinical vitals or diagnosis. Timed hospital health-restoration treatment is followed by a separate eight-second discharge assessment; discharge is blocked unless reassessment passes the 60% gameplay health threshold, the patient remains nearby, and the player is inside a registered hospital interior.
- Admission triage assigns each arriving patient a one-time gameplay acuity score (0–100) using the recorded dispatch priority and current health ratio, labels the admission critical/urgent/routine/low, and displays that initial acuity and score on the ED bed board. The score is a game mechanic, not a clinical triage instrument.
- Two selectable hospital care pathways: **Trauma stabilization** takes 12 seconds, restores up to 60% of maximum health and consumes two trauma kits; **Recovery care** takes 8 seconds, restores up to 35% and consumes one kit. A pathway only consumes supplies when health is successfully restored. Both still require the separate discharge assessment.
- Selected-patient chart navigation with Previous / Next controls. The viewer steps through the most recent ten recorded hospital events and shows the event detail and elapsed time; history is session-only and is not persisted across plugin reloads.
- Saved handoff, admission and discharge counters; local discharge event for other plugins.
- Saved hospital interior IDs, with register/unregister controls and a live registry count.
- Consumable trauma and CPR kits; successful procedures consume supplies, and completed handoffs restock a limited amount.
- Accept / decline dispatch using D-pad right / left.
- GPS objective marker for an accepted call.
- Patient examination with severity triage, suspected-trauma classification and a health-based bleeding-risk indicator.
- Player self-examination with current health status.
- Active-call bleeding simulation: untreated high-risk patients gradually deteriorate; field treatment controls the simulated bleed and restores health.
- Timed field-treatment procedure with proximity / movement cancellation and a health-restoration effect.
- Timed CPR / resuscitation workflow using the SDK-documented `REVIVE_INJURED_PED` and `SET_ENTITY_HEALTH` natives, with a post-procedure revival check.
- Patient-care status feedback and saved patient-care counts.
- Saved career counters and patient examination summary.
- Cleanup of markers, HUD and controller capture on plugin unload.


- Field primary-survey snapshots for the active/last examined patient: health trend, gameplay condition tier, responsiveness flag, simulated bleeding flag and timestamp; up to ten snapshots can be browsed. These are game-state indicators, not real clinical vitals. The SDK does not expose reliable blood pressure, pulse, respiratory rate or oxygen saturation here.
- Rank-scaled equipment capacity: each career rank increases the maximum trauma/CPR kit loadout. Successful hospital handoff replenishes supplies within the rank cap, and a dedicated resupply action refills the loadout while inside a registered hospital interior.
- Radio priority alert queue: up to eight recent inbound radio/dispatch/unit-status alerts, severity-ranked and browsable/clearable from the radio and records pages. Added canned 10-4 acknowledgement, en-route and 10-7 out-of-service status-code transmissions.

## Hospital setup and verification boundary

The SDK documents `GET_INTERIOR_FROM_ENTITY`, so the plugin can verify that the player is currently inside an interior whose ID has been registered. To register one, enter a confirmed hospital interior while on duty and select **Register current hospital interior**. Use **Unregister current interior** to remove the current interior from the allowlist.

This is an explicit user-maintained allowlist, not automatic recognition of hospital buildings. Do not register ordinary apartments, shops or other interiors. The plugin checks the GPS waypoint arrival radius and that the assigned patient remains inside the deployed EMS ambulance at handoff. The hospital loop supports up to three concurrent admitted patients in logical ED slots. Select a bed to target its patient with timed health-restoration treatment, separate timed discharge reassessment (60% gameplay health threshold), and discharge. The live ED board displays each bed's occupancy, stage, health and health-ratio condition; the ED monitor alerts on deterioration and the patient event history records major care events. ED reassessment and monitoring do not provide clinical blood pressure, pulse, oxygen saturation or diagnosis. The plugin does not spawn or position physical bed props or animate patient placement. It does not simulate surgery or advanced care. GTA VI hospital interior IDs and patient transfer behavior still require in-game validation. The current transfer is a game-task-driven walk-out of the ambulance, not a stretcher carry or animated paramedic transfer.

## Radio capability boundary

The SDK exposes controller button state, local plugin sounds and plugin-to-plugin events. It does **not** expose a documented microphone capture, voice encoder or online voice-channel transport API. The current PTT is therefore a local transmit-state indicator with confirmation tones; it is not live two-way voice. Priority alerts are local plugin events/notifications and are not a networked dispatch service. Canned radio messages and event notifications are routed through the SDK's local plugin-to-plugin event bus when another plugin subscribes. This is not a network dispatch service or live voice.

## Installation

1. Use Malice Menu v0.9 or newer with plugin system 0.11.
2. Copy the complete `MaliceMedical` folder to `/data/malice/plugins/MaliceMedical/` on the PS5 using FTP.
3. Ensure the entry file is `/data/malice/plugins/MaliceMedical/main.lua`.
4. In Malice Menu, open **Plugins**, enable plugins, select **Look for new plugins**, then enable **MaliceMedical**.
5. Open the plugin page **MALICE MEDICAL | EMS**. Press **X** to open/close the custom EMS panel; use D-pad Up/Down, Cross to select and Circle to return.

The `MaliceMedical-ObjectRuntime` build artifact contains two separate files: `plugins.elf` (the plugin-host runtime) and `MaliceMedical-Full.zip` (the EMS plugin folder with generated voice clips). Install the ZIP as the plugin folder described above. `plugins.elf` is not a Lua addon and must be deployed only through the matching Malice plugin-host update procedure for your installed Malice build; do not put the ELF inside `MaliceMedical/`.

The SDK's own `MalicePlugins/sdk/tools/send.py` can also be used to send a single Lua plugin file, but this project uses a folder layout so the plugin can grow into modules and assets.

## Controls

- X: open/close the full custom EMS panel (Malice-PD-style).
- D-pad Up/Down while a dispatch offer is active and the panel is closed: cycle through up to five nearby call candidates.
- D-pad Right: accept the selected dispatch offer when one is active; otherwise open the on-screen radio prompt.
- D-pad left: decline the selected dispatch offer.
- D-pad Right (with no incoming offer): open the separate GTA-style EMS radio prompt; Up/Down selects, Cross sends, Circle closes.
- Aim at an injured NPC while on duty: show `EMS PATIENT | X INTERACT`; Cross opens the contextual patient-care options.
- While on foot and not assigned to an active scene, the nurse and doctor follow behind the player. They board the deployed ambulance when the player enters it and leave it again when the player exits.
- During patient transport, the ambulance monitor shows game health plus clearly labelled simulated BP and SpO2 estimates. These are gameplay estimates, not real vitals.
- Hold L1 while on duty with Radio Monitor enabled: show the local PTT transmitting state. L1 is captured while the radio monitor is active.
- Hold L1 + Square/Triangle/Cross/Circle: quick radio calls for backup/critical patient/transporting/unit available.
- Radio and dispatch histories are browsable from the custom panel. XP/rank is visible under Career & Patient Records.

## Compatibility and safety

This plugin is built against the SDK included in this repository. It has not yet been run on a PS5 or validated against a live GTA VI game session. Treatment and CPR procedures use documented game natives but still require PS5 in-game verification. The generated SDK task library does not expose `TASK_PLAY_ANIM`, so no CPR animation is claimed or faked. Hospital verification is only as trustworthy as the manually registered interior allowlist; it is not automatic hospital-name/building recognition. Supply restocking is tied to a successful registered-interior handoff. Physical stretcher spawning and patient attachment are implemented. The ambulance operations page includes a read-only gurney diagnostic. It checks `GET_IS_CARRIABLE_ENTITY`, reads `GET_CARRIABLE_ENTITY_STATE`, records the spawned object's model hash, measures the active crew members' distances from the stretcher, and probes `_GET_OPTIMAL_CARRY_CONFIG` for indices 0–3. For nonzero results it requests the corresponding carriable-config assets and logs whether each request is pending or loaded when the check is run; repeat the check after a short wait to observe asynchronous loading. The diagnostic never starts `TASK_CARRIABLE`. GTA VI also has dedicated pickup/place input actions, and decompiled scripts show `TASK_CARRIABLE` being used for carried props and carried peds, but no public reference located so far establishes the correct gurney config, two-carrier slot arrangement, or paired animation. Carrying/pushing and animated paramedic transfer remain outstanding until those values and task behavior are verified on the target game build. Hospital beds are logical ED slots rather than physical bed props, and the treatment pathways are scripted gameplay actions rather than a complete clinical simulation. Radio announcements use generated local audio clips for incoming calls, dispatch, on-scene, transport, hospital arrival, ETA, backup and critical-patient alerts; they are not live voice communications or a network dispatch service. Bleeding and injury labels are gameplay simulation inferred from the NPC health ratio, not anatomical diagnosis or real medical assessment. Primary-survey history stores health-derived game indicators and does not fabricate pulse, blood pressure, respiratory rate or SpO2 values. Bleeding simulation is only applied to an accepted active dispatch after patient examination. Do not interpret these labels as a complete medical diagnosis.


## Custom EMS interface and quick controls

The primary EMS interface is a plugin-owned custom panel styled after Malice PD's in-game settings UI. Open or close it with **X**. Use D-pad Up/Down to move, Cross to select, and Circle or D-pad Left to go back. A separate patient interaction panel appears when aiming at an injured NPC; it does not replace the main EMS panel. The panel groups duty/unit controls, dispatch, radio, field medical care, ambulance operations, the emergency department, and career/patient records. The original Malice plugin page remains available as a fallback.

Radio shortcuts work without opening the panel while on duty and with the radio monitor enabled: hold **L1** and press **Square** (request backup), **Triangle** (patient critical), **Cross** (transporting), or **Circle** (unit available). Holding L1 alone remains the local PTT indicator/cue; this is not microphone capture or online voice. D-pad Right accepts an active dispatch offer; when no offer is active, it opens the on-screen radio prompt. D-pad Left declines an active offer.

### Certification enrollment

In Career & patient records, enroll in Resuscitation (100 XP), Advanced trauma (300 XP), and Hospital care (700 XP). Enrollment is saved. CPR requires Resuscitation; both hospital pathways require Hospital care, and Trauma stabilization also requires Advanced trauma. Field care remains available from the start. These are gameplay unlocks, not real certifications. Existing XP counts toward eligibility; enroll manually to unlock.

Physical stretcher deployment and basic patient attachment are implemented, but stretcher carrying/pushing and animated paramedic transfer remain outstanding. Live voice communication and console runtime verification also remain outstanding; the radio is a local prompt/PTT simulation, not a networked voice channel.

### Secondary survey

Field Medical Care includes a secondary survey after the primary survey. It compares current health against the last primary snapshot and records the latest ten comparisons in the active patient record (session only). The injury label is a gameplay estimate, not a clinical diagnosis.
