# Malice Medical — Full Version Implementation Plan

## Product structure
- Standalone plugin page: MALICE MEDICAL | EMS.
- Duty lifecycle: role selection, unit identifier, status, shift statistics.
- Communications: channel selector, PTT state, dispatch traffic, call acknowledgements, radio log, inter-plugin event bridge where supported.
- Dispatch: generated and detected emergency incidents, priority, acceptance/decline, GPS markers, unit assignment.
- Patient care: patient identification, primary/secondary survey, vitals, injury classification, treatment workflow, CPR/defibrillation and patient handoff.
- Field operations: ambulance access/spawn, equipment loadout, stretcher and patient transport.
- Hospital: emergency department, admission, bed allocation, treatment and discharge.
- Persistence: career progression, certifications, equipment unlocks, records and preferences.

## Technical phases
1. **Foundation:** dedicated plugin menu, duty toggle, roles, status, radio channel selector, local PTT indicator, nearby injured-NPC dispatch offers, GPS call marker and basic patient examination.
2. **Patient simulation (in progress):** timed field treatment and CPR/resuscitation workflows call documented health/revival natives; health-based trauma triage and active-call simulated bleeding/deterioration with field bleed control are implemented. Remaining: richer injury profiles, defibrillation and validated native animations/effects.
3. **Ambulance operations (in progress):** EMS ambulance deployment, vehicle marker, passenger-seat patient loading and transport status are implemented. Patient exit from ambulance is now requested and verified before admission; a single-admission guard prevents overwriting a current patient. Remaining: vehicle selection, stretcher/carry animations, safe transfer presentation, ambulance AI and in-game verification.
4. **Hospital loop (expanded):** GPS waypoint routing, arrival-radius check, saved hospital-interior allowlist registration/unregistration, interior-ID verification at handoff, patient-in-ambulance verification, handoff counter and limited supply restocking. This is not automatic hospital recognition: the player must register a confirmed hospital interior while inside it. Admission state, timed hospital health-restoration treatment, a separate timed discharge reassessment with a gameplay health threshold, discharge gate and saved admission/discharge counters are implemented. Three logical ED beds support up to three concurrent admitted patients, distinct reservations, bed selection, serialized per-selected-patient treatment/assessment/discharge, automatic selection of the next living patient, stale/dead occupant reconciliation and failed-transfer rollback. A live three-bed dashboard shows occupancy, stage, health and condition; admission-time gameplay acuity scoring combines dispatch priority and health ratio; periodic ED monitoring raises deterioration alerts; per-patient event history records admission, treatment, reassessment, deterioration and discharge. The selected-patient chart viewer navigates the latest ten session events. Two selectable care pathways are implemented: 12-second trauma stabilization (up to 60% max-health restoration, two trauma kits) and 8-second recovery care (up to 35%, one kit); successful care still requires a separate discharge assessment. These scores and health effects are game mechanics, not clinical triage or treatment. Remaining: validated GTA VI hospital IDs, physical bed placement, stretcher-based transfer, persistent patient charts, per-patient treatment concurrency and richer hospital care.
5. **Communications depth (in progress):** canned radio transmissions, inbound channel log and inter-plugin unit-status/dispatch/patient/handoff events are implemented. Remaining: dispatch queue, richer call logs, audio callouts and channel permissions.
6. **Validation and packaging:** Lua syntax checks, SDK API audit, PS5 runtime tests, memory/cleanup tests, install ZIP and release notes.

## Explicit SDK constraints
- SDK documents Lua 5.4 plugin APIs, controller polling, menu rows, HUD text, notifications, local WAV playback, plugin-to-plugin events, NPC/vehicle spawning, markers and saved tables.
- SDK documents `GET_INTERIOR_FROM_ENTITY`; this supports interior-ID checking but does not identify a hospital by name or building type. The current allowlist is populated by the player while inside a confirmed hospital interior.
- SDK does not document microphone capture or online voice transport. PTT currently means a local controller-driven transmit indicator and cue, not real voice.
- All GTA native calls must be checked against the SDK's generated native signatures and then tested in-game before being used for consequential actions.
- Do not modify Malice Menu or Malice Loader for this plugin.


## Custom interface phase (implemented; runtime validation pending)

- Added a plugin-owned Malice-PD-style custom EMS panel using the documented panel/text drawing APIs.
- Main panel shortcut: L3 + Circle. D-pad Up/Down navigates; Cross selects; Circle or D-pad Left returns/closes.
- Added grouped pages for duty/unit, dispatch, radio, field care, ambulance, emergency department, and career/patient records.
- Kept the original native plugin page as a fallback.
- Added independent radio quick-call combos while on duty: hold L1 + Square/Triangle/Cross/Circle for backup/critical/transporting/available. L1 alone remains the local PTT indicator, not live voice.
- Existing D-pad dispatch accept/decline behavior remains intact.
- Build-time Lua syntax validation is required; in-game PS5/GTA VI UI layout, button interception and gameplay compatibility still need user runtime testing.
