Better MTX 1.6.0
==================
Quality-of-life patch for MTX Mototrax (PC, 2004): modern controllers with console button icons,
vibration that follows the engine, brakes and ground, a windowed mode, brightness sliders, and more.


What it does
------------
* Modern controllers through SDL3: Xbox (360 / One / Series), DualShock 4, DualSense, DualShock 3,
  Switch Pro and most others, with no extra tools needed (DualShock 3: see Controller notes).
  Default layout: RT = gas, LT = brake / reverse, A/Cross = compress, B/Circle = trick 1,
  Y/Triangle = trick 2, X/Square = clutch, LB/RB = rotate. Sticks and d-pad work in menus and riding.
* Console button icons in menus and guides instead of keyboard keys: PlayStation icons for Sony
  controllers, Xbox icons for everything else. They switch as soon as you pick up the other controller,
  and to keyboard key names as soon as you press a key.
* Starts in fullscreen, or in a window or borderless if you like (it switches while you play). The window can be
  resized by its edges, minimized and maximized, and its size picked in the game (Window Size).
* On wide screens the menus, HUD, text and videos keep their 4:3 shape in the middle instead of being
  stretched; the 3D world and full-screen backgrounds still fill the screen.
* Only one copy of the game runs at a time: starting it again brings the running game to the front.
* Includes AlphaYellow's widescreen fix: the game renders at your screen's resolution with a wider view (Render Size:
  Window draws a window or borderless at the size picked under Window Size instead, which is faster).
* Settings in the game: Options > Better MTX Options ("Options > Better MTX" below), with pages for Display, Controls,
  Camera, Vibration, Xbox, DualShock 4 and DualSense. Window, brightness, lighting, effects and field of view change as
  you pick them, the rest when you leave the page (Done or Back), which also saves them.
* Mouse in the menus, with a pointer in the game's own style: point at an item to select it, left click to choose, right click to go back, wheel to
  move up and down. On an option, click the left or right half of its box to change it.
* Alerts: a warning when your controller disconnects while you ride (the game pauses), and one in the menus when a
  controller mapper is at work (DS4Windows, DSX, Steam Input, reWASD...), because that can take away vibration,
  button icons, lightbar, triggers, speaker and gyro. Each has its own switch
  (Options > Better MTX > Display > Advanced > Alerts: Controller Lost, Controller Apps; on by default).
* Units: speed in mph or km/h, wheelies and jumps in feet or metres (Options > Better MTX > Display > Units).
* Trigger Calibration for every controller: where the gas and brake triggers start and where they reach
  full, with live readings (Options > Better MTX > Controls > Trigger Calibration).
* Brightness sliders in the game: Options > Game Options > Display Options > "Game Brightness"
  (the 3D world) and "UI Brightness" (menus, HUD and text); also under Options > Better MTX > Display.
* Vibration made for each controller (see "Vibration by controller" below).
* DualShock 4 and DualSense lightbar: green and orange by default, changes to your bike maker's colour.
* DualShock 4 and DualSense speaker (Bluetooth or USB cable): menu sounds and your engine play through the
  controller's speaker (menu sounds take priority), and the race announcer. Rider and mission voice lines
  stay on your speakers.
* DualSense HD haptics (Bluetooth or USB cable): the engine, the ground and impacts are played on the grip
  actuators as real vibration waveforms instead of plain rumble.
* Discord status: shows what you're doing (career race, free ride, menus...), the track and the time
  on your Discord profile while Discord is running. Off switch: Options > Better MTX > Display.
* Photo Mode: pause the race and pick Photo Mode to circle or fly around your frozen rider, strike a
  trick pose, zoom, add motion blur, focus, filters, a logo watermark and a white frame, and save
  photos to
  Pictures\MTX Mototrax Captures
  (see Photo Mode below).
* Field of View: widen or narrow the riding camera, and more camera distances when you press Select to
  change view (Options > Better MTX > Camera).
* Speed Blur: while you ride, the world streaks past with your speed and your rider stays sharp, the
  way modern racing games do it: everything blurs along its own path on screen (the ground beside you
  most, the distance hardly, and turns too), for the same exposure time at any frame rate. It follows the
  camera's real motion at any speed, so each frame's smear leads into the next and 60 fps looks fluid.
  Going straight, your speed is played up a little, as racing games do; turning is true to life. Riders
  and bikes stay sharp down to the tyres and boots, while the ground right beside them blurs. It is made
  to hold 60 fps on low-end laptop graphics, and looks the same on every PC. 60 fps comes first: where the
  game itself misses 60 fps for a while (a heavy part of a level), only small things step aside: the blur takes
  fewer samples (hardly visible), then the soft shade in corners (ambient occlusion) and the finest grain of the
  ground go. They are tried again after 15 s at 60. The lighting, sun, fog, water, ground textures, dirt and the
  blur itself are never switched off, and nothing is drawn at a lower resolution.
  The streaks stay, frozen, behind the pause menu, and the main menu's moving scenes blur too. Select Rider, Select Bike and the Trick Book stay sharp.
  (Options > Better MTX > Display > Advanced > Effects > Speed Blur: Off or 1 to 10, 10 by default.)
* Better Lighting: the level's sun shines on the bikes, helmets, goggles, boots and pads, which also reflect
  the sky and the ground: bare metal most, paint and plastic less, mud hardly.
  Water mirrors the sky, what stands around it and the riders in it, moves, glitters in the sun, and gets darker the deeper it is;
  your wheels draw rings and a white wake, on every track that has some. The pool at Travis' house is clear blue.
  Riders in the shade get the light that the ground around them throws back, so they no longer turn nearly black.
  Corners and the ground under things get soft shade (ambient occlusion), and riders and bikes a bright rim against the light. Riders take on
  the light of the place they are in: darker in a cave, tinted by the ground. Shadows are deeper where the light is strong.
  Every free ride map, track and arena has its own light and air: pockets of sun between the Redwoods' trees, stone dust in the
  quarry, dry desert air at Devils Gate. In the indoor arenas the floodlights lay bright pools on the track with faint beams above it,
  the stands stay darker, and riders brighten as they pass under a lamp. Outdoors, trees and buildings cast shadows by the level's sun, light
  falls through the leaves, and riders and bikes lighten and darken part by part as they cross a shadow.
  (Options > Better MTX > Display > Advanced > Lighting > Lighting: Better, the default, or Classic, the game's own light
  as it was in 2004. Classic also leaves out Surface Detail, Sun Rays and Ground Fog; wheel tracks stay.)
* Surface Detail: every picture on the ground, rocks, walls and signs gets bumps, depth, roughness and metal of its own. They are worked
  out from the picture itself the first time the game loads it, so mods with new textures get them too, with nothing to install, and kept
  in BetterMTX-maps.cache (up to 600 MB, safe to delete) for the next start. Small pictures also get a sharper version, kept in
  BetterMTX-textures.cache (the same). Rock and soil look rough, steel girders and corrugated iron
  shine. Bikes have shiny metal and paint, and pick up mud as you ride, most of it low down; riding into deep water washes it off at once. Riders'
  clothes, gloves and helmets catch the light without any bumps
  (Lighting > Surface Detail: On / Off, on by default; needs Better Lighting).
* Sun Rays: rays of light past whatever stands in front of the sun, and lens flares with a slight rainbow when you look at it, where the
  level's sky has its sun (Lighting > Sun Rays: On / Off, on by default; needs Better Lighting).
* Ground Fog: mist that lies in the hollows of the Everglades, the Bayou, the Redwoods and other damp places and parts where bikes ride through
  it, and dust that hangs over dry ground behind every bike (Lighting > Ground Fog: On / Off, on by default; needs Better Lighting).
* Extra Dirt: dirt and dust thrown up by the rear wheel (little when slow, more with speed and slides), torn off the lip when you take off from a jump and off the
  wheels in the air, and burst out where you land, in the colour of the ground under you; the other riders throw it too.
  In water it splashes instead. Soft exhaust smoke comes out of each bike's own silencer. Wheels leave their tracks in dirt, mud, sand, snow and grass
  (Effects > Extra Dirt: On / Off, on by default).
* Ruts: the wheels dig real grooves into dirt, sand, snow and grass, and the bikes and riders go down into them. They come from riding, and deeper ones from corners,
  slides, landings, donuts and spinning the wheel on the spot. Every rider digs the same ground, so the line everybody takes gets deeper lap after lap (8 inches and more in
  soft, damp dirt). How deep goes by your speed, how often the line was ridden and the soil: pale, dry ground gets shallower and lighter ruts than dark, damp ground, and
  metal, planks, rails, cement and bare rock (the quarry) get none. The soil they throw out piles up beside them, most of it on the outside of a turn, and you feel it when you cross it. You see them far down the track, and they stay until you leave it or the race starts again. Part of Extra Dirt; off with Ruts=0 under [Display] in BetterMTX.ini. Not in split screen.
* Soft Shadows: the rider's shadow gets a soft edge instead of the original blocky, stepped one
  (Effects > Soft Shadows: On / Off, on by default).
* Smooth Edges: anti-aliasing for the 3D world, so the edges of riders, bikes and the track blend instead
  of showing jagged steps; menus and text stay crisp (Effects > Smooth Edges: On / Off, on by default).
* Vignette: darker edges while you ride, for a focused look. Sides darkens towards the corners, Top shades
  the sky from the top of the screen down (the GTA VI look), Both does both. Once you ride it stays on, through the
  pause menu and the game's cutscenes, and fades out for loading and the main menus; the HUD isn't touched (Effects > Vignette: Off / Sides /
  Top / Both, Both by default).
* The speedometer stays in its widescreen corner while your rider falls after a crash, and speeds of 100 and more fit its dial.
* Skip Intro: start straight at the menus, without the logo and intro movies (Options > Better MTX >
  Display > Advanced > Skip Intro; on by default). The intro can still be watched from the game's movie list.
* Optional console extras from your own PS2, Xbox or PSP disc image: the console soundtrack (5 more songs,
  and better-sounding copies of the other 31), and from the PSP disc its 32 extra race tracks (see
  "Console extras" below).
* 4 GB memory patch for MTX.exe (fewer out-of-memory crashes).
* Brighter menus.
* Every feature can be switched off in one settings file, sorted by controller (see Settings).


Photo Mode
----------
Pause during a race or free ride and pick Photo Mode. The game stays frozen - the rider, the bike,
the dirt and the spray hang in the air. The settings are a small list in the top left made from the
game's own menus (tabs, option boxes, sliders), and the camera starts where your camera was. Taking a
photo plays the starting gate dropping, the game's "off to the race" sound and the PDA's email sound.

Two cameras (Camera tab):
  Orbit  goes round your bike: the left stick circles it, the right stick looks around, LT / RT move
         farther / closer. This is the default.
  Free   flies anywhere up to about 18 m (60 ft) from your rider: the left stick moves, the right stick
         looks, LT / RT go down / up.

  Controller                          Keyboard and mouse (key names show in yellow, like the game's)
  LB / RB      tabs (shown as the     Tab / Shift+Tab
  (L1 / R1)    Xbox White / Black buttons)
  D-pad        pick and change a setting   arrow keys
  A / Cross    take a photo           Space or Enter
  Y / Triangle hide everything        H  (B / Esc also bring it back)
  X / Square   reset the camera       R  (asks first: A / Space to reset, B / Esc to keep)
  L3           move speed             C
  B / Circle   back                   Esc or Backspace
  Orbit: W A S D around the bike, Q / E farther / closer.  Free: W A S D move, Q / E down / up, Shift
  faster, Ctrl slower.  Both: right mouse button + mouse to turn, mouse wheel or Z / X to zoom.

Settings, in four tabs:
  Camera   Camera (Orbit / Free), Zoom, Tilt (roll the camera), Move Speed, Rider Pose, Rider (Show / Hide)
  Lens     Focus Blur (everything but the rider, or the middle of the picture, goes soft), Focus On,
           Focus Area, Motion Blur, Background Blur, Speed Lines
  Effects  Filter (Black & White, Sepia, Vintage, Vivid, Cold, Warm, Noir, Faded, Sunset), Exposure,
           Contrast, Saturation, Vignette, Top Shade, Film Grain
  Watermark  Watermark (None / Full Color / Monochrome), Logo (MTX Mototrax or Better MTX), Corner,
           White Frame (None / Thin / Thick), Letterbox. The logo is small and stays inside the frame and
           letterbox.

Rider Pose puts your frozen rider into one of the game's held tricks: Superman, Can Can, Nac Nac,
Heelclicker, Cliffhanger, Hart Attack, Lazy Boy, Kiss Of Death, Indian Air and more (33 in all). The
bike stays where it was. None, or leaving Photo Mode, puts the rider back exactly as they were riding.
Rider: Hide takes your rider off the bike for the picture; the bike stays where it is.
Smooth Edges works in Photo Mode too.
Your ride's effects come with you: with Speed Blur on, Motion Blur starts at the same shutter (4 at
Speed Blur 10, less below it), and with the Vignette on, Vignette and Top Shade start at the ride's strength (5),
so the picture looks as it did. Turn any of them down or off in the panel; what you change is kept for
your next photo.

Motion Blur works like a racing game's photo mode: the camera follows your bike during the exposure, so
the rider stays sharp and the world behind smears with the speed you had when you paused (nearer things
more). Standing still, there is nothing to smear. Higher = a longer exposure, in small steps at the low end
(1 is a hint, 10 a long smear). Background Blur is a panning shot
without the speed: the rider stays sharp and everything else smears the same amount along the way the
bike goes on screen, even standing still. Low values are a light touch (it adds to Motion Blur). With anti-aliasing on
(the game's own setting) the blur can't tell near from far and smears everything the same.

Photos are saved as PNG at the size the game is drawn at (Render Size: Full gives larger ones, see
"Window or fullscreen") in your Pictures folder, under
"MTX Mototrax Captures". The menus and the HUD are never in the photo.
Not in online games or split screen.


Camera
------
Options > Better MTX > Camera:
* Field of View: -10 to +30 degrees added to the riding cameras (Original = the game's view). The
  camera keeps its distance from the bike, so a wider view shows more around you. Works together with
  the widescreen fix's FOVFactor.
* More Cameras: Select (the change-view button) cycles through five more chase views after the game's
  three: Close, Far, Very Far, High and Low. Off = the game's three views only.
* Camera Motion: the camera moves a little with the bike: it leans, sinks on landings, falls back on the gas and
  looks into turns, always smoothly (Off or 1 to 10, 6 by default; 10 is the most). The first-person view shows your rider's
  arms and hands on the handlebar now, with a slight colour fringe at the edges of the picture as a real lens has (with Better
  Lighting) and now and then a small speck of mud at the side that the wind takes away in a few seconds (with Extra Dirt).


Install
-------
1. Close the game.
2. Copy everything in this zip into your MTX Mototrax folder (the one with MTX.exe).
   If Windows asks to replace files, choose Replace (but see the winmm.dll note below).
3. Double-click BetterMTX-Setup.exe. It applies the 4 GB patch, the brighter menus, the
   brightness sliders and the Better MTX settings page to YOUR copy of the game and keeps
   backups (*.mtxe-backup).
   It also creates the settings file BetterMTX.ini and shows where it is, and adds a
   "Better MTX Mototrax" shortcut to your desktop and Start menu.
   If the game is in Program Files, Windows will ask for permission - click Yes.
4. Optional: pick fullscreen, windowed or borderless in the game (Options > Better MTX > Display > Advanced > Window
   Mode). It changes at once; if the game is drawn smaller than your screen, Fullscreen fills the screen without a
   border first and becomes real fullscreen at the next start.
5. Start the game with the "Better MTX Mototrax" shortcut (or MTX.exe as usual). It opens in
   fullscreen unless you chose a window or borderless.

Updating from an earlier version: do the same steps. Setup keeps your original backups and
updates your settings file with the new options, keeping your choices (a file from before 1.3 is also kept as
BetterMTX.ini.v1-backup to .v8-backup).

Better MTX was called "MTX Enhanced" up to 1.2.0. Updating from MTX Enhanced works the same way:
Setup removes the old MTXEnhanced.asi (both must never be loaded together), and your settings
(MTXEnhanced.ini) and backups are taken over under the new name, with all your choices kept.
You can delete the old "Uninstall MTX Enhanced.bat" and MTXEnhanced-Setup.exe afterwards.

Widescreen: the zip includes AlphaYellow's MTX Mototrax Widescreen Fix (MTXMototraxWidescreenFix.asi),
which makes the game render at your screen's resolution with a wider field of view (in a window or borderless, Render
Size: Window draws it at the size picked under Window Size instead). Setup creates its
settings file, MTXMototraxWidescreenFix.ini, if you don't have one (Width/Height 0 = your screen's
resolution; FOVFactor widens or narrows the view). An existing one is kept.

Already using another ASI mod? It uses the same winmm.dll (Ultimate ASI Loader).
Keep the one you have if asked to overwrite; they are the same loader. Setup never replaces it.


Console extras (optional)
-------------------------
MTX Mototrax on the PS2, Xbox and PSP has 5 songs the PC version doesn't, and its copies of the other 31
sound better (the PC's songs lose everything above 12 kHz). If you have your own disc image (.iso) of one of
them, setup can add them to your PC game:

  PS2   all 36 songs, the best-sounding copies (clear highs up to 20 kHz)
  PSP   all 36 songs (highs up to 15.5 kHz), and the 32 extra race tracks ("MTX Racing Track")
  Xbox  all 36 songs (highs up to 20 kHz, but a little more hiss than the PS2 and PSP copies)

The race tracks were made for the PSP version and are only on its disc. A PS2 or Xbox image alone works
too: you get the songs, just not the tracks. You can give setup more than one image: with PS2 + PSP you get
the PS2 songs and the PSP race tracks.

The 5 console-only songs: God Forbid - Better Days (Instrumental), Misfits - 20 Eyes, Pennywise - Now I
Know, The Stooges - Funhouse, Thrice - Artist in the Ambulance.

* At the end of setup, answer y to "Add them now?" and pick the .iso file(s) (Ctrl+click to pick more
  than one). It takes about a minute.
* Did it later, or got another disc since? Just run BetterMTX-Setup.exe again. It asks while there is
  something to add (the songs, better-sounding songs from a PS2 disc, or the PSP race tracks), and keeps
  what you already have: songs are only replaced by better-sounding ones.
* Or from a command prompt: BetterMTX-Setup.exe "/disc:D:\path\to\your.iso" (repeat /disc: for more).

What you get: the console soundtrack plays in the game in place of the PC's (the songs are converted to
Better MTX song files in data\bettermtx-psp, which only the game plays), and with the PSP disc,
Exhibition > MTX Racing Track lists the 32 tracks. Nothing is downloaded and none of it comes with
Better MTX: it is all read from your disc images. Uninstalling Better MTX removes the extras too.


Window or fullscreen
--------------------
Open BetterMTX.ini with Notepad (see Settings for where it is). Near the top, in the [Display]
section, is this line:
  WindowMode=fullscreen
Change it to one of:
  windowed     a normal window with a title bar
  borderless   a borderless window covering the whole screen (quick alt-tab, no flicker)
  fullscreen   the game's original exclusive fullscreen (default)
For example, for a window:  WindowMode=windowed
Save the file and restart the game.
Or change it in the game: Options > Better MTX > Display > Advanced > Window Mode (it switches at once).

Window size: Options > Better MTX > Display > Advanced > Window Size: Fit Screen (as large as fits), 720p, 900p,
1080p, 1440p, 2160p, or Custom (the size you last dragged the window to). 1080p by default, smaller if your screen is. It changes at once.
You can also drag the window's edges (the picture keeps its shape) or use the maximize button (the picture
fills the window, slightly stretched if its shape is different; with FlipPresent=0, or after a start in fullscreen, it
keeps its shape, with black bars).
In BetterMTX.ini: [Display] WindowSize,
for example WindowSize=1600x900.

FlipPresent in BetterMTX.ini (1 = on): windows and borderless are shown without Windows copying every picture. Set it
to 0 if a window flickers or stays black.
Render Size (same page): Window draws the game at the size picked under Window Size, in a window and in borderless
(stretched over the screen there). That is much faster than drawing it larger: try it if a window runs slowly. Full, the default, is a little sharper, and photo mode
saves larger pictures. Used at the next start. If the game is drawn smaller than your screen, picking Fullscreen
fills the screen without a border first and becomes real fullscreen at the next start.


Brightness
----------
In the game: Options > Game Options > Display Options. Highlight "Game Brightness" or "UI Brightness"
and press left / right (d-pad or stick). 100 is normal, 50 is darker, 150 is brighter.
A new install starts at Game 125 / UI 110, which looks better on modern screens; 100 / 100 is the original look.
The values are saved straight away and also appear in BetterMTX.ini under [Display].


Gas and brake triggers
----------------------
On every controller, how far you pull the gas and brake triggers sets how much: a light pull gives
gentle throttle (and a lower top speed) or light braking, the full effect comes near the end of the
travel. To go back to the original on/off triggers (any pull = full gas / full brake), turn off
"Analog Triggers" in the Better MTX settings, or set [Controls] AnalogTriggers=0 in BetterMTX.ini.

Trigger Calibration (Options > Better MTX > Controls): if a worn trigger never reaches full, or gives gas
without being touched, set where it starts and where it is full. "Gas Now" and "Brake Now" show what the
trigger reads while you pull it. Trigger Point is how far a pull counts as a button press.


Gyro steering
-------------
Controllers with motion sensors (DualShock 4, DualSense, Switch Pro) can steer by turning the
controller like a steering wheel. Switch it on in the game: Options > Better MTX > Controls >
Steering: Gyro (or [Controls] Steering=gyro in BetterMTX.ini). Hold the controller level to ride
straight. "Gyro Sensitivity" (1-10, default 5) sets how far you turn it for full lock: higher
means less turning (10 = 15 degrees, 5 = 40, 1 = 60). The left stick still works and adds to the
tilt. Tilt steers while you ride, in the air too, so you can turn to set up your landing; menus
use the stick as usual. Steering: Stick switches it off again.


Vibration by controller
-----------------------
Xbox One / Series (impulse triggers, USB or Bluetooth)
  * RT (gas) buzzes with the engine the moment you press it: harder the further you press and the
    higher the revs, with a beat that speeds up with the engine.
  * LT (brake) grinds: a rough, uneven texture with the odd hard bite, stronger the harder you brake
    and the faster you go.
  * Both triggers also carry the ground (rear wheel in RT, front wheel in LT: bumps, gravel, sliding)
    and kick on landings. Quiet in the air.
  * The grip motors shake like a DualShock's: the engine's beat and the ground in the right grip, bumps,
    braking and landings in the left, plus the game's own rumble (crashes). Softer than the triggers;
    Engine Buzz, Ground Rumble and Brake Feel switch the parts on and off.

Switch Pro Controller, Joy-Cons (HD Rumble)
  * Right grip: the engine, its tone rising with the revs, and the ground under the rear wheel.
    Left grip: brake and front wheel. Landings and the game's own rumble in both.
  * Joy-Cons: a left and a right one, paired with Windows over Bluetooth, act as one controller.
  * Plain rumble instead: [Vibration] SwitchHDRumble=0.

Steam Controllers (new, not tried on a real one yet)
  * Right side: the engine and the ground under the rear wheel. Left side: brake and front wheel. Landings and
    the game's own rumble in both.
  * 2026 model: the motors in the grips. SteamHaptics=2 under [Vibration] adds an engine tone on the right
    trackpad that rises with the revs (experimental).
  * 2015 model: it has no motors; the trackpads buzz instead.

Generic controllers, Xbox 360 (no trigger motors)
  * Gas: both motors work together. The big one thumps and leans in while the engine pulls, the small one's
    buzz climbs with the revs, and you feel each gear change, the wheel spinning and the engine running free in
    the air. More gas, more of both. Nothing at idle.
  * Brake: a drag in the big motor with some grit in the small one, only while you roll.
  * Ground, bumps and landings, plus the game's own rumble.

DualShock 4 and DualSense (body motors)
  * Gas: an engine buzz that follows the revs - distinct thumps low down, a tighter buzz near the top,
    never quite the same beat twice - with a surge when the engine pulls and a kick when the revs drop
    suddenly (gear change, bogging down on a landing).
  * Brake: a soft drag on the heavy motor, firmer the harder you brake and the faster you go.
  * Ground texture, bumps and landings, plus the game's rumble.
  * The revs come from your own bike's engine sound, not the crowd or the ambience.

DualSense, in addition
  * Adaptive triggers: the gas trigger has a firm step in the first third of the pull and past it buzzes with the engine
    while you hold it; the buzz drops out when you pull the clutch or change gear and comes back as the
    revs climb. The brake trigger firms up near the end. Paused, in menus and between races both
    triggers are free.
  * HD haptics (Bluetooth or USB cable): instead of the body motors, the grip actuators play the engine (its beat
    follows the revs), the rear wheel's ground in the right grip and the front wheel and brake in the left,
    a handlebar shake that grows with speed, and landings and crashes, plus the same body shake a
    DualShock 4 gives (engine pulls, gear changes, brakes, bumps). Turn off: [DualSense] HDHaptics=0.

DualShock 3
  * The big motor carries the engine, brakes, ground and landings; the small one can only be on or off.

A faint engine buzz stays at idle, except on Xbox 360 and generic controllers. Set Idle Buzz to 0 (Options > Better MTX > Vibration) for none, which saves battery.


Settings
--------
Easiest: in the game, Options > Better MTX. Left / right changes a value; leaving the page (Done
or Back) applies the changes and saves them to BetterMTX.ini. Only Skip Intro and Render Size wait for the next start,
and Fullscreen when the game is drawn at another size than your screen (see Window or fullscreen).

BetterMTX.ini is created by Setup (or the first time you start the game), next to MTX.exe.
If the game is in Program Files, it goes to %LOCALAPPDATA%\BetterMTX instead (paste that into the
Explorer address bar). Setup prints the exact location.
Open it with Notepad. 1 = on, 0 = off. Every option is explained inside the file.
Changes take effect the next time you start the game. Delete the file to go back to the defaults.

The file is sorted like this:
  [Display]      WindowMode, WindowSize, RenderSize (window / full), GameBrightness, UIBrightness, Units (imperial / metric), SmoothEdges (1 = on), RealisticLighting (1 = Better, 0 = Classic), SurfaceDetail (1 = on), SunRays (1 = on), GroundFog (1 = on), ExtraDirt (1 = on), Ruts (1 = on, needs ExtraDirt), ButtonPrompts (auto / playstation / xbox / keyboard),
                 UI4x3 (1 = UI keeps its 4:3 shape on wide screens, 0 = stretched like the original),
                 SkipIntro (1 = no logo / intro movies at startup), FlipPresent (see above), Vignette (0 off, 1 sides, 2 top, 3 both)
  [Camera]       FieldOfView (-10 to +30 degrees added to the riding camera), ExtraCameras (1 = more views), CameraMotion (0 off, 5 normal, 10 twice),
                 SpeedBlurAmount (0 off to 10 full), SoftShadows (0 off, 1 soft, 2 softer)
  [Controls]     every controller: Layout (triggers / xbox / ps2), SplitPlayers (1 = one controller per player, for two
                 players; 0 = every controller drives player 1), deadzones, analog triggers,
                 GasStart / BrakeStart (0.00-0.45) and GasFull / BrakeFull (0.50-1.00) (trigger calibration),
                 Steering (stick / gyro), GyroSensitivity (1-10), GyroDeadzone (degrees), JoyCon2 (1 = look for them),
                 DisconnectPopup and MapperWarning (the two alerts)
  [Vibration]    every controller: Rumble (game rumble) on/off + strength, EngineBuzz on/off + strength,
                 IdleBuzz (0 = off, default 0.20), GroundRumble (ground, bumps and landings), BrakeGrind
                 (brake feel: Xbox trigger grind, DualShock heavy-motor drag), SwitchHDRumble, SteamHaptics (0-2)
  [Xbox]         ImpulseTriggers on/off, TriggerStrength, EngineOnTriggers, TerrainOnTriggers, LandingKicks
  [DualShock4]   Lightbar, LightbarColor (RRGGBB), BikeColor, Speaker, SpeakerVolume (0-79), SpeakerGain,
                 Announcer / MenuSounds / EngineSound levels (0 = not on the speaker)
  [DualSense]    AdaptiveTriggers, Lightbar, LightbarColor, BikeColor, HDHaptics, HapticStrength (0.0-2.0)
                 (the DualSense speaker uses the [DualShock4] Speaker settings)
  [Discord]      Enable, ApplicationID, ShowTrack (the track name in your status), SmallIcons
  [PS2Layout]    which of your buttons stands in for each PS2 button when Layout=ps2

Examples:
  Turn off all controller vibration ............ [Vibration] Rumble=0, EngineBuzz=0, GroundRumble=0,
                                                 BrakeGrind=0, [Xbox] ImpulseTriggers=0 and
                                                 [DualSense] AdaptiveTriggers=0
  Xbox: no engine in the gas trigger ........... [Xbox] EngineOnTriggers=0
  Xbox: no brake grinding ...................... [Vibration] BrakeGrind=0
  Stronger Xbox triggers ....................... [Xbox] TriggerStrength=0.9
  Xbox: use the grip motors instead of triggers  [Xbox] ImpulseTriggers=0
  Lightbar always blue ......................... [DualShock4] LightbarColor=0040FF, BikeColor=0
  No sound from the controller speaker ......... [DualShock4] Speaker=0 (DualShock 4 and DualSense)


Important: DS4Windows, DSX and Steam Input
------------------------------------------
Turn these off while playing (close DS4Windows completely: after Stop it can still keep the controller to itself, and
the game gets no input; in Steam disable Steam Input for the game).
They take over the controller, so the game sees a fake Xbox pad: no PlayStation icons, no lightbar
colours, no speaker, no impulse triggers, and controls may act strangely.
Better MTX warns you in the menus when it finds one at work: DS4Windows, DSX, Steam Input, reWASD, BetterJoy, x360ce,
JoyToKey and others, or a virtual controller of unknown origin. Drivers that are only installed (ViGEmBus, HidHide),
and Steam merely running don't count. If a program keeps your controller to itself, the warning says so, and the
controller works a few seconds after you close that program. It shows once per start of the game; "Don't Show
Again" turns it off (back on: Display > Advanced > Alerts > Controller Apps).


Controller notes
----------------
* Xbox impulse triggers: press any button once after the game starts so the triggers are linked to the
  controller. They only run while the game window is in front (a Windows limit).
* DualShock 3: Windows has no driver of its own. Install DsHidMini (set it to SDL mode) or Sony's
  official driver; in DsHidMini's XInput or DS4Windows modes it works as an Xbox 360 / DualShock 4 pad.
* Google Stadia: rumble works on a cable, and wirelessly with a driver such as StadiaLink.
* Xbox 360: fully supported (USB or wireless receiver); it has no trigger motors, so both grip motors
  carry the engine, brakes and ground.
* GameSir, GuliKit, 8BitDo and other wireless controllers: vibration works in the controller's Xbox (XInput)
  mode. In other modes Better MTX looks for a vibration command the controller itself offers and uses that.
  Some offer none over Bluetooth; then only a cable, the dongle or another mode helps.
  Reported so: 8BitDo Ultimate 2C Wireless over Bluetooth (its USB cable works).
  No vibration? Send BetterMTX.log: its "rumble:" and "own rumble:" lines say what the controller offers.
* Joy-Con 2 (Nintendo Switch 2), experimental: set JoyCon2=1 under [Controls] in BetterMTX.ini. Don't add them
  in Windows' Bluetooth settings: start the game, then hold the small sync button on both until they
  connect. Needed again each time you play. Left and right together make one controller, with vibration in
  both grips; ZL and ZR are on / off switches. No gyro steering. Windows 10 or newer, with Bluetooth on.
* Steam Controllers (2015 and 2026): work without Steam, gyro steering included. Close Steam completely while you
  play: it takes the controller for itself, and you can get every press twice. Nobody has tried these on a real
  controller yet; if something is off, send BetterMTX.log.
* Controller speaker and DualSense HD haptics work over Bluetooth and over a USB cable. On the cable they go through the
  sound device Windows shows for the controller, so don't disable it in Windows' sound settings. Over Bluetooth there is no
  such device; that is normal. The DualShock 4's speaker on a cable is new and hasn't been tried on a real controller: if it
  stays silent, send BetterMTX.log.


Uninstall
---------
Double-click "Uninstall Better MTX.bat" in the game folder.
This restores MTX.exe, qb.pre and your old controller settings, and removes the plugin,
settings, the console extras and the "Better MTX Mototrax" shortcuts. winmm.dll and the widescreen fix are left in place because they
work without Better MTX; delete winmm.dll and the MTXMototraxWidescreenFix files if you don't want them.
BetterMTX-Setup.exe, BetterMTX-at3.dll, "Uninstall Better MTX.bat", README.txt and LICENSES.txt
stay too; you can delete them.


Problems?
---------
* The game does not start in a window: check [Display] WindowMode in BetterMTX.ini.
* No brightness sliders in Display Options: run BetterMTX-Setup.exe again (it reports what it did).
* Xbox triggers don't vibrate: press a button once, keep the game window in front, and close
  DS4Windows / DSX / Steam Input.
* Console extras: setup says what it didn't like about the .iso (it must be MTX Mototrax for PS2, Xbox or
  PSP). Music still the PC's? BetterMTX.log has a "console music:" line saying what it found.
* Look at BetterMTX.log (same folder as BetterMTX.ini) and include it when reporting a problem.
* More help: the wiki, https://github.com/steb-git/better-mtx/wiki
* Talk to the developer: the MTX Modding Discord is the best place, for support, controller tests and anything else,
  https://discord.gg/FN9ebHNBvf . Issues work too: https://github.com/steb-git/better-mtx/issues

Tested with the 2004 retail data, the v0.1 community data and MTX Mototrax PRO 1.0. On modded versions Setup
finds the menu scripts by their content (it says "a modded version"); anything the plugin
does not recognise is skipped rather than patched, so the game still starts.

Credits
-------
* MTX Mototrax Widescreen Fix by AlphaYellow (MIT) - https://github.com/alphayellow1/AlphaYellowWidescreenFixes
* Ultimate ASI Loader by ThirteenAG (MIT) - https://github.com/ThirteenAG/Ultimate-ASI-Loader
* SDL 3 (zlib) - https://libsdl.org
* libsbc by Google (Apache-2.0) - DualShock 4 speaker audio
* Opus by Xiph.Org and others (BSD) - DualSense speaker audio, console songs
* FFmpeg's ATRAC3plus decoder (LGPL-2.1), via PPSSPP's at3_standalone - reads the songs on your PSP disc image
* switch2_controller_research by ndeadly and joycon2cpp by Frano (TheFrano) - how the Joy-Con 2 talk over Bluetooth
* SAxense by egormanga - how the DualSense HD haptics report is laid out
* dualsense-tester by Xuezhou Dai - how the DualSense speaker report is laid out and paced
* DS4AudioStreamer by Alberto Simon - https://github.com/asimonf/DS4AudioStreamer
  and "Playing sound on DualShock4 from a computer" by a1ien_n3t - https://habr.com/ru/articles/302356/
  - how the DualShock 4 speaker report is laid out
* MTX PRO mod by Shaalek - tested alongside Better MTX
Full licence texts: LICENSES.txt.
