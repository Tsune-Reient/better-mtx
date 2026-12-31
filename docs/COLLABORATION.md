# BetterMTX collaboration handoff — 31 December 2026

This is a source-only coordination branch, not a release or a combined build. Current upstream contribution rules require one topic per PR, signed commits, and a single native BetterMTX.asi. Read [CONTRIBUTING.md](../CONTRIBUTING.md). Do **not** merge unfinished features into fork main or upstream experimental.

## Choose the branch

| Work | Current source | Status |
| --- | --- | --- |
| Release baseline | [main](https://github.com/Tsune-Reient/better-mtx/tree/main), 641e142 | Matches upstream main; leave in sync. |
| Development baseline | [upstream experimental](https://github.com/steb-git/better-mtx/tree/experimental), 10be9e7 | Includes the original separate FPS option from PR #3 and contribution guide. |
| Native variable FPS | [feature/native-fps-unlock](https://github.com/Tsune-Reient/better-mtx/tree/feature/native-fps-unlock), a3d25f8 | [Draft upstream PR #5](https://github.com/steb-git/better-mtx/pull/5); Windows verification pending. |
| Original PS2 visuals | [feature/ps2-rendering](https://github.com/Tsune-Reient/better-mtx/tree/feature/ps2-rendering), fea212a | Fog, mip-bias, shadows, clear-depth sky correction; manual testing and material research pending. |
| Collaboration | collaboration/handoff | This document only; use the feature branch for work. |

Older supersampling-ASI, variable-FPS, 4K-loading and temporary build branches are historical work, not additional features to merge blindly. The current native FPS branch incorporates the previous FPS implementation. The PS2 branch was based on f7f199a. A trial three-way merge of the current FPS and PS2 tips conflicts in plugin/setup/settings_block.h, plugin/setup/setup.cpp and tools/menu_settings.py. Both features alter the settings menu/setup archive; regenerate a single combined settings header and recompute verified archive hashes if a **separate integration test branch** is needed. Never take one side's generated header or setup validation wholesale. Do not mix the original FPS companion DLL with the integrated ASI. No merged integration build has been tested.

## Get started

Clone just the public source; supply your own legitimate game copy and SDK dependencies. Example for the PS2 work:

```sh
git clone git@github.com:Tsune-Reient/better-mtx.git
cd better-mtx
git remote add upstream https://github.com/steb-git/better-mtx.git
git fetch --all
git switch --create work/ps2-visuals --track origin/feature/ps2-rendering
```

For FPS work use origin/feature/native-fps-unlock instead. Check git status and HEAD before building or testing. Work on a separate topic branch or coordinate before pushing directly to a shared feature branch. Sign using your own key registered as a GitHub **Signing Key**, and check Verified status. Do not rewrite others' history or change PR #5 without coordination.

Follow the relevant branch's README: normal Visual Studio Win32 build with CMake and matching SDL3 VC dependency, SDK fxc for shader regeneration, Python 3 for menu regeneration. Keep original PC and console files, IDBs, dumps, logs with local paths, saves and compiled binaries out of Git. Use separate game copies and confirm which binary is installed before comparing results. See [upstream build and test reference](https://github.com/steb-git/better-mtx/blob/10be9e7e3854d103398479f4861298b703943176/README.md#building-it).

## PS2 visuals — next priority

Detailed technical notes: [PS2 rendering](https://github.com/Tsune-Reient/better-mtx/blob/fea212af50295cf34db5ca5e72a436cc2c6a1e6f/docs/ps2-rendering.md).

### Completed source / evidence

- b2ccef8: native Original PS2 preset (Lighting setting 2); existing script-driven reciprocal-depth fog with readable INTZ, neutral world brightness/contrast, preserves stored settings, independent supersampling/sharpening. PC enable/start/RGBA 0x73E230/0x65ED60/0x65ED7C, forced fog off 0x5A24E8/0x5BB59A, sample before HUD 0x59CCFA; PS2 EE 0x17CD4C–0x17CD9C, opacity clamped A/128 × saturate(1−start/z). 29 matching scripted light blocks; EE 0x1759D0/0x175A3C and PC 0x59FFA0/0x5A0020 RGB modulation /128. Not proof of full material/lighting parity; no global grading.
- a100826: world mip bias clamp across stages 0–3, including depth-only path with Smooth Edges off. PC 0x5BB6DE/0x5BB6F3/0x5BB6F9 cache 0x765810. Restore requested bias before HUD. Negative bound-stage samples 1185/2566→0 and Everglades matched foliage motion residual .931→.776. Prior fog/mip build received positive manual feedback.
- 29409a4: PS2 vertical rider shadows. EE 0x115AB0 256² mask; 0x1C9DFC direction (0,−1,0,1), distance72; 0x1761A0 X/Z scale1/128, centered caster, ±64 at 0x17C418. GS context2 ALPHA 0x3000000066, TEST 0x5080B; fog exempt, destination weight .625 vs PC160/255. PC 0x44B170→0x5856C0 recover existing target from view, caster view+0x0C, mask+0x4C, receiver+0x8C at 0x5BB7B0. Update only view and XY scales 2/120→2/128, restoring originals on each advance. Mask 0x5BBFC0 and receiver 0x5BC3A0 both exhaust 0x57CAB0 to null. No near/far or blend changes. Quarry/Everglades matched footprint; eight-rider Miami tested with 33,351 receiver draws and 41,760 matrix restores, no errors; direct paused preset switch tested. 15,497 ramp and 100,745 Miami overlapping spheres no near rejects (global near=2, receiver ortho near=80). 4K soft shadow event-driven replay passed. Direct replay script from console crashed; use normal event instead.
- fea212a: four GS dumps: 920 nondegenerate all-zero-Z triangles, counts112/724/40/44, fog F185/115/95/175. INTZ cleared depth1.0 now means full scripted opacity, not finite far-plane depth. Compiled D3D9 ps_3_0 shader object 392 bytes, generated header exact. Four isolated 1920×1080 A/B Quarry/Everglades captures completed, each 10.02 simulated and real seconds. Visual comparisons preliminary: clear-depth overlays or far-plane writes may be indistinguishable, no universal fog per material. Sky fix has not been manually approved or deployed to the ordinary game.

### Open and reproduce

1. Reproduce shadow placement under the bike in Rock Quarry/Everglades, including ramps, high jumps, pause and Classic/Better/Original PS2 switches. Paused direct-config switch is tested; menu input transition under shadow candidate is not fully covered. Validate manually before release.
2. Compare matched PS2 airborne shadow cutoff. Existing PC far plane500 rejects high airborne receivers; no verified PS2 cutoff yet. Do **not** change clip planes based only on screenshots.
3. Compare aligned depth-masked sky/foreground; per-draw fog enabled/disabled, alpha-test/transparency, sky and HUD. The screen-space fog approximation cannot distinguish all GS material flags. Test clear-depth and finite-depth pixels, with/without supersampling and MSAA. No global darkening/gamma guess.
4. Native Windows Win32 build, Setup install/reinstall/uninstall exact restore, actual gameplay split-screen, unlocked FPS and legacy community archive. No native Windows certification, no full campaign parity. Keep modern resolutions, supersampling, FPS controls, and independent light settings. Finish PS2 before Xbox research.

## Native FPS track — draft PR #5

- c97bd66: fixed harness PE load layout (reserve game range 0x400000–0x7a7fff at process load; test EXE only). Shipping ASI retains ASLR, DEP, relocations.
- a3d25f8: integrate existing variable-step timing in one BetterMTX.asi; native Camera FPS Limit/VSync; original 60-Hz behavior by default and riding-only 24/30 modes. Old companion must not coexist. 260 switchable changes, original-code restoration and cadence across 60/144/1000/mixed tested under Wine. Setup verified on owned retail copy including rollback. Actual scripted Proton rides 60/144/30 and matching game/real time; menu save/restart, VSync at startup verified.
- Matched upstream host+companion vs integrated: wheel contact diverges between 60 and 144 at the same terrain contact before integration; same-rate paths near matched through eight seconds (≤1.5 cm at60, ≤8.4 cm at144). Not full physics parity. Do not claim later high-FPS trajectories identical. Artificial direct Camera script/back test crashed; normal submenu navigation saved and exited cleanly.
- **Priority:** native Windows normal VS build, Win32 MSYS2/MinGW developer harness both test orders and real owned retail copy; actual Windows play, multiplayer, ordinary navigation, legacy community archive. Use the PR description and comments for exact acceptance criteria. Harness command on the FPS branch: `cd plugin/fps && make test GAME="/path/to/your/Game"` (native Windows or Linux/Wine). Under Windows the Makefile runs directly; Linux uses Wine. Never distribute retail files.
- Keep the PR draft until required native tests are demonstrated. Separate FPS and PS2 review units; integration only on dedicated scratch branch if necessary.

## What to report when stopping

Branch and exact signed commit, changed files, original-byte guards, generated menu/header and archive hashes, test command and actual game/Windows/GPU environment, verified observations vs hypotheses, untested paths and next bounded task. Save local annotated IDBs and preserve earlier findings; add source-only findings to docs. Do not publish a release or merge another contributor's work without coordination.
