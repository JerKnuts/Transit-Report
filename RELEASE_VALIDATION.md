# 1.2.6 validation

Build and automated checks only. In-game: after 30 seconds of play, fast travel twice in a row; both loading screens should show lifetime stats. The log should show "TR snapshot reset" lines with 66 counters kept. Returning to the main menu and loading another character must not show the first character's stats. Owner confirmed 1.2.6 working on 2026-12-07; the log shows two resets from the load event with 66 counters kept and no warnings. The different-character case was optional and not confirmed.

# 1.2.5 validation

The loading menu rebuilt without the location messages. In-game: load a save and confirm a normal Starfield tip appears with no "Returning to" text; once progress exists, only about one full load in four shows a milestone and the rest show Starfield tips. Owner confirmed 1.2.5 working on 2026-12-07; the log shows 66 counters captured and no warnings. The milestone odds were not separately counted.

# 1.2.4 validation

The native build reports 1.2.4.0 from VERSION. All twelve JavaScript and Python checks and the package check passed. In-game: quit Starfield from the main menu and from gameplay after a loading screen played music; the game should close promptly. Confirmed by the owner on 2026-12-07 (log shows v1.2.4.0, no errors). The unsupported-version message can only be confirmed on another Starfield version.

# 1.2.3 validation

Offline checks cover preserving lifetime pages across load completion, paging through the retained stats, and resetting the cached pages on a new load. Confirmed in game by the owner on 2026-12-06 (log shows v1.2.3.0; exit confirmation held the screen and accepted input).

# 1.2.2 release validation

Build, theme, settings, and installer checks verify the additional 25% gain and packaging of all eight tracks. In-game volume and playback verification are pending.

# 1.2.1 Loading Music Gain Test

Build and installer checks cover the 1.5× playback gain and five existing presets. In-game volume verification is pending.

# 1.2.0 Faction Loading Music Test

All seven imported WAVs match the supplied archive byte for byte. Build and installer checks cover the audio bank, faction mapping, and existing volume controls. In-game playback and theme matching are pending.

# 1.1.19 Loading Music Volume Test

Build and installer checks cover all five levels across the three settings methods and the original volume at 100%. In-game audio verification is pending.

# 1.1.18 Active Input Prompt Test

The installer checks cover the shared icon position, separately aligned caption, and keyboard and controller switching logic. In-game switching and visual verification are pending.

# 1.1.17 Exit Confirmation Icons Test

The installer and loading-movie checks cover the authored E and A icons, transparent caption, and bottom-right anchor. In-game verification is pending.

# 1.1.16 Exit Confirmation Prompt Test

The 1.1.15 in-game log confirms that Starfield held the completed load and accepted E, while the user reported that the prompt was missing. The 1.1.16 loading screen places a dedicated authored text field in the bottom-right safe area. In-game retest pending.

# 1.1.15 Wallpaper and Confirmation Test

The native and UI builds, seven three-image wallpaper timelines, and installer archive passed offline checks. Verify continuous music, the bottom-right prompt and unchanged hints, and the pause with both inputs in Starfield 1.16.244.0.

# 1.1.13 Confirmation Test

Builds on the United Colonies wallpaper test at the same version. Native and UI builds, installer settings, and archive validation passed. In-game timing, pause behavior, and both inputs still need verification on Starfield 1.16.244.0.

# Version 1.1.13 validation record

Choose United Colonies and set Loading background to Theme. Verify the checkpoint and reception views and the five-second rotation in a full load. In-game verification is pending.

# Version 1.1.12 validation record

Choose a faction with two wallpapers and set Loading background to Theme. On a full load longer than ten seconds, check that a new image is fully visible every five seconds with a 1.5-second transition. In-game verification is pending.

# Version 1.1.11 validation record

Choose Trackers Alliance and set Loading background to Theme. Check a full load longer than six seconds for the tracker portrait and headquarters display crossfades. In-game verification is pending.

# Version 1.1.10 validation record

Choose Ryujin Industries and set Loading background to Theme. Check a full load longer than six seconds for the reception alcove and dragon atrium crossfades. In-game verification is pending.

# Version 1.1.9 validation record

Choose House Va'ruun and set Loading background to Theme. Check a full load longer than six seconds for the candlelit plaza and rift overlook crossfades. In-game verification is pending.

# Version 1.1.8 validation record

Constellation and Freestar Collective each have two wallpapers. Set Loading background to Theme and choose each faction in turn. Check a full load longer than six seconds for the three-second transitions and repeat to check the random starting image. Check a one-wallpaper theme on a long load. In-game wallpaper verification is pending.

# Version 1.1.7 validation record

Rangers Wallpaper Test: set Theme to Freestar Collective and Loading background to Theme. Check two consecutive full loads for the headquarters and tavern views. In-game wallpaper rotation has yet to be tested.

# Version 1.1.6 validation record

Version 1.1.6 contains the fix tested in-game in the 1.1.5 Save Menu Stability Test. The fix restores save details, location tips and the initial-load fallback by registering the listeners after the main menu opens. The user reported that the build appeared to work. The OSF Settings test log confirms registration of all five listeners, capture of all five save fields from a manually selected save, a transition from minimal to full loading mode, and arrival in gameplay. The log does not establish coverage of Continue, cancel-and-reselect, or the other settings backends.

# Version 1.1.5 validation record

The user confirmed that the 1.1.5 initial-load black-screen fix worked in-game. If the issue recurs, check the `TR initial load` entries in `LSCNativeBridge.log` and note whether music played and gameplay started.

Three November 24 crash logs place the 1.1.4 bridge on the stack during main-menu save listener registration. Two other logs show Scaleform crashes without a Transit Report frame. The same registration code is present in 1.1.5. A separate crash isolation build uses `diagnostic_no_save_selection` to skip that code path. Initial save details, location tips and the initial-save fallback depend on the listeners and are unavailable in that build.

On November 25, the user reported no crashes with the isolation build. The native log confirms that OSF Settings and the isolation build were active, the save reached gameplay, and lifetime stats were collected. This supports main-menu listener registration as the suspected cause of the three crashes that included Transit Report. The other two crashes remain unattributed.

# Version 1.1.4 validation record

Verify that **Initial save stats** shows and hides the save details on a full initial load without changing contextual tips. Verify that **Loading music** starts only on full loading screens when enabled and stops when the screen closes. Check both settings from OSF Settings, Gameplay Options and the installer-only setup. On a fresh install, verify that music plays, zero-value counters are hidden, and the badge and background use the same randomly selected faction. In-game verification is pending.

# Version 1.1.2 validation record

Save-selection capture test. Earlier 1.1 tests failed to display metadata. Log confirmed the main menu had been destroyed. Capture now uses selection events. In-game verification pending.

# Version 1.1 validation record

Save details Test 2, 2026-11-20. The first test showed no added details in-game. Capture timing and script-object lookup were revised. In-game verification pending for Continue and manually selected older saves. Version 1.0 validation below is historical.

# Version 1.0 validation record

Current version: **1.0**, built at the user's request on 2026-11-10. Source branch: **test/gameplay-panel-bridge**. Packaging does not publish, tag or merge the repository.

## Evidence recorded

- On 2026-11-10, the user tested the new 1.0 features in-game and reported that all worked.

- The user confirmed the OSF installation works.
- Gameplay Panel Bridge Test 1 could save/apply settings, but immediate Esc after loading produced repeated crashes, including on another character/save. It is superseded and must not be the release candidate.
- Test 2 removed native creation-time panel lookup/refresh calls, queues the connection, and refreshes from the panel's own frame event after readiness.
- The user reported Test 2 seemed fine with no crashes. The successful repeat is runtime evidence, not proof of long-term stability.
- The user previously verified Custom animated GIF badge playback and reported the post-load freeze resolved.
- Native/UI builds and automated settings, installer, random-stat, zero-filter, artwork and package checks passed on the current test code.

## Remaining hands-on validation

- [ ] Confirm main-menu and pause-menu Gameplay settings both work after a cold start.
- [ ] Confirm settings survive fully exiting and restarting with each chosen backend, especially Gameplay and installer-only.
- [ ] Repeat immediate-Esc and delayed-Esc tests after full loads on both characters; review any new logs.
- [ ] Check all seven coin glints, sizes, short-transition exclusivity, Custom pools and animated GIFs.
- [ ] Verify the untitled OSF dividers, Lifetime stats On/Off, hide-zero and 1-5-page navigation with keyboard/controller.
- [ ] Review compatibility with the user's other settings-panel mods.
- [x] User approved version 1.0 metadata and release packaging.
- [x] User tested the newly added 1.0 features in-game and reported all worked.
- [ ] Reconcile/tag/publish the repository when requested.

## Limits and unresolved history

The older FaceCustomization renderer crash was also reproduced with Transit Report disabled; its cause remains unresolved. Do not claim this work fixed it. No native runtime other than Starfield 1.16.244.0 is supported. Detailed panel-bridge evidence is retained in docs/PANEL_BRIDGE_TEST.md; old documentation is retained under docs/history and the staging Archive folder.
