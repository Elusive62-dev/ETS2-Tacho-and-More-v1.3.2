# ETS2 Tacho and More v1.3.2 – daily walkaround check, run sheet & tachograph for Euro Truck Simulator 2

*Formerly “ETS2 Run Sheet”.*

A telemetry plugin for ETS2 (also works in ATS) on **Windows, macOS and Linux**. When you accept a job, it opens a UK-style **daily vehicle check sheet** and **run sheet** for you to fill in, the way a real HGV driver does before moving off. It also tracks the shift and fills in the machine side for you: odometer, times, refuels, fines and ferries. A built-in **tachograph** keeps your drivers' hours and working time.

**New in 1.3.2**
- **High-priority safe-temperature recovery alert (reefers):** When a refrigerated trailer recovers back into its safe temperature range after an out-of-temperature fault, a high-priority food-safety event fires (chime on PC and tablet, top-of-sheet high-priority banner, modal prompt, TACHO bar button, tachograph LCD alert, and Stream Deck status) prompting you to contact the customer within the configured deadline to confirm safe temperature is restored. Press **📞 Confirm safe temp to customer**, use your Inform customer hotkey (**Ctrl+Shift+F7**), or call `/api/reefer/inform` (`?kind=recovery` also works). Missing confirmation before the deadline or delivering without confirming logs a **CRITICAL** food-safety infringement and affects your Driver Score.

**New in 1.3.1**
- **New name: ETS2 Tacho and More.** The plugin is now `ets2_tacho_and_more.dll` (`.so` / `.dylib`). The installers remove the old `ets2_runsheet` file, because two copies would both run. If you install by hand, delete the old file yourself.
- **Sheets folder renamed:** `RunSheets` is now `Tacho and More`, and the standalone's `Documents/Run Sheet` is now `Documents/ETS2 Tacho and More`. Both are moved across automatically the first time it runs, so your history, open shift and tachograph carry on.

**New in 1.3**
- **Opens with the game.** The sheet opens when ETS2 starts, not just when you take a job.
- **ETS2 Tacho and More Launcher.** Use it to open your sheets without the game. If the game is already running, it opens the game's own sheet. If not, it shows your sheets read-only (History, editing filed sheets, Driver Score). It switches over by itself when the game starts.
- **Driver card.** Click **CARD 1** on the tachograph to insert your card. The screen shows the welcome, your last withdrawal and asks for the start country, like a real unit. Click it again to withdraw it (end country). Driving without the card is an infringement.
- **Save the printout.** **Tear off** now asks whether to save the printout as a **.txt** or **PDF** file, and you choose where it goes.
- **Reset your hours after filing.** After **Finish shift & file** you choose: **find a place to rest** (hours stay as they are), or **Reset now**. Reset clears driving and working time so you can save and quit, or keep hauling. Tick the box to reset the week too.
- **Change the hotkeys.** Every tachograph action can be set to any key combination in Settings. F13–F24 are ideal for a Stream Deck.
- **Windows, macOS and Linux.** There's a plugin for each, and `install.sh` installs it on Mac and Linux.
- **The duplicate** (`duplicate` folder) is a standalone ETS2 Tacho and More for FiveM roleplay and other truck games. Everything is typed by hand, and the tachograph is switched by you or your Stream Deck. See `duplicate/README.md`.

**New in 1.2**
- **Own truck = one sheet, many jobs.** If the truck is yours, a new job never closes the sheet. It's added as the next run with **its own trailer column**, and the truck counts as permanently in use: its post check is only due when you finish the shift. Quick Jobs (company trucks) still get a sheet each.
- **Edit filed sheets.** History has an **✎ Edit** button. You can change everything you wrote, and on the **Mod data** tab everything the mod recorded (times, odometer, cargo, damage, temperatures, events, tachograph).
- **Tachograph faceplate.** It's styled on a real 1-DIN digital tacho, with an LCD, the **1** key to change activity, **▲▼** to page through screens, **OK** to acknowledge alerts, and a **PRINT** key that gives a 24 h thermal-paper style printout.
- **Refrigerated trailers.** Reefers get a temperature: frozen −25 to −14 °C, chilled 1 to 7 °C. Now and then the fridge goes **out of temperature**, and you have to press **📞 Inform customer** on the run sheet. Miss the deadline and a **CRITICAL** infringement is logged.
- **Driver Score tab.** Hours, working time, checks, cargo, truck and trailer damage, punctuality, traffic offences and temperature control are each scored, with an **overall score out of 100**.
- **Installer** asks whether to switch off the game's own **Rest State** and **Mandatory Break**.

**New in 1.1**
- **One sheet per shift.** It covers your own truck and as many trailers and runs as you do. Use **+ Add trailer** for each trailer column (T1, T2, T3…). The truck's post-use check is only needed when you **finish your shift**.
- **Interactive tachograph:** Drive / Other work / Availability / Break-Rest, in game time. A chime plays 30 minutes before 4h30 driving and again at 4h30, and you can dismiss it. Global hotkeys and web links are ready for a Stream Deck.
- **Streamer mode:** your IP address, port and Windows user name are hidden on screen unless you tick **Show IP address and port**.

> ETS2 mods can't add new windows inside the game. So the sheet opens as its own window (an Edge or Chrome app window with no browser bars), or on a phone/tablet next to you. The plugin talks to the game through SCS's official Telemetry SDK.

**What's in the zip**
| | |
|---|---|
| `Install.bat` + `Install-TachoAndMore.ps1`, `Restore-InGameRest.bat` | Windows installer |
| `install.sh` | macOS / Linux installer |
| `ETS2 Tacho and More Launcher.exe` | Windows launcher – opens your sheets with or without the game |
| `launcher/macOS`, `launcher/Linux` | the launcher for Mac and Linux |
| `plugins/win_x64`, `plugins/mac`, `plugins/linux_x64` | the plugin for each system |
| `duplicate/` | standalone ETS2 Tacho and More for FiveM and other games |
| `source/` | full source and tests |

---

## Install

**Windows:** extract the zip, then double-click **`Install.bat`**. It finds your Steam copy of ETS2 (and ATS) and copies the plugin in. Close the game first.

**macOS / Linux:** extract the zip, open Terminal in the folder and run `sh install.sh`. It does the same as on Windows: it finds the Steam install, copies the plugin, and asks the rest question below. On a Mac it also clears the download quarantine on the extracted folder, as the game won't load a quarantined plugin. `sh install.sh --restore-rest` undoes the rest change.
- Mac plugin folder: `Euro Truck Simulator 2.app/Contents/MacOS/plugins` (in Steam's `steamapps/common/Euro Truck Simulator 2`). The game runs as Intel code (Rosetta on Apple Silicon), and so does the plugin.
- Linux plugin folder: `Euro Truck Simulator 2/bin/linux_x64/plugins`.

It then asks:

> *Disable the in-game Rest State and Mandatory Break settings so the mod handles rest? (Y/N)*

- **Y:** every ETS2/ATS profile is updated: local, Steam and Steam Cloud copies, including a OneDrive-redirected Documents folder. Each `config.cfg` is backed up first as `config.cfg.runsheet-backup`. Afterwards, check **Options → Gameplay** in game; both should be Off. SCS hasn't published the 1.60 names for these two settings, so the installer finds them by name (`g_fatigue` before 1.60). If either still shows On, switch it off there once. **`Restore-InGameRest.bat`** puts them back.
- **N:** nothing in the game is changed. Note that the in-game rest feature won't sync with the mod's tachograph rest. Set Break/Rest on the tacho yourself.

**Manual way (Windows):** copy `plugins\win_x64\ets2_tacho_and_more.dll` into
`...\steamapps\common\Euro Truck Simulator 2\bin\win_x64\plugins\`
Create the `plugins` folder if it isn't there.

Every time the game starts it will show a notice that **advanced SDK features** are in use. That's normal for any telemetry plugin – click OK.

**Uninstall:** delete `ets2_tacho_and_more.dll` (`.dylib` / `.so` on Mac / Linux) from that `plugins` folder.

### Opening the sheet
- **With the game:** it opens by itself when the game starts and when you accept a job. You can turn both off in Settings.
- **ETS2 Tacho and More Launcher** (`ETS2 Tacho and More Launcher.exe`; on Mac/Linux in `launcher/`):
  - If the game is running, it opens the game's sheet.
  - If not, it opens your sheets read-only: History, editing filed sheets, the Driver Score and Settings.
  - **▶ Start the game** launches ETS2 through Steam. The page then switches to the live sheet and the launcher closes.
  - It's a small console window: close it to stop. You can pin it to the taskbar or make a shortcut to it.

---

## How a shift runs

1. **Accept a job.** A new shift sheet opens with a *New shift – Run 1 accepted* prompt. Trailer **T1** is filled in from the game. **Insert your driver card:** use the banner, the red **NO CARD** button on the TACHO bar, or **CARD 1** on the Tachograph tab.
2. **Daily Check tab – shift start.** Click each box to cycle **✓ → ✗ → N/A → blank**. The *all ✓* buttons tick a whole column.
   - Fill in the **Pre V1** (truck) and **Pre T1** columns, and enter T1's travelling height in the *Trailers on this shift* table.
   - A ✗ adds a line to the defect report: describe it, assess it (*not dangerous* / *dangerous – do not drive*) and say who it was reported to. With no defects the report reads **NIL DEFECTS**.
   - Sign, then press **Sign off shift start check**. A list shows anything you've missed.
3. **Drive.** The plugin records departure, odometer, refuels, fines, tolls, ferries and cargo damage. Moving off before the truck check, or before the check of the trailer you're pulling, is recorded with a red banner.
4. **Delivery.** You're prompted to do the trailer's **drop check** (its Post T column) if you're leaving it. Your truck stays open for the rest of the shift.
5. **Next job.** In your own truck it's added to the same sheet as **Run 2**, with a new trailer column **T2** filled in from the game. Do its Pre column and travelling height, then **Sign T2 pre-use check**. **+ Add trailer** is still there for an extra trailer of your own.
6. **Run Sheet tab.** Sign the drivers' hours declaration once per shift. Every run gets a row for times (**Now** stamps the game clock), trailer, mileage, load/returns/seals, temperatures and delivery sign-off. The tachograph chart and run log fill themselves in.
7. **Post-Trip & File tab – end of shift.**
   - Complete the **Post V1** column and the end-of-shift tasks.
   - Press **Sign off end of shift**. This also signs any trailer drop checks you haven't signed yet.
   - Withdraw your card (click **CARD 1** and confirm the end country).
   - Press **Finish shift & file**. You're then asked whether to **reset your hours** (see below) or **find a place to rest**.
8. **History tab.** Every filed shift is kept. Open one and **Print / save as PDF** to get an A4 landscape paper form.

**When does a sheet close on its own?** In your own truck: never. A daily rest shows a reminder, but the sheet stays open until you file it. A new sheet is started (and the old one auto-filed, marked in History) only when you take a **Quick Job** in a company truck, or switch to a different truck. Whether the truck is yours is decided automatically: freight-market and cargo-market jobs are your own truck, Quick Jobs are a company truck. You can force it either way in Settings → *Is the truck yours?*

### Editing a filed sheet
History → **✎ Edit** (or **Edit** on an open archived sheet). An amber bar shows you're editing.
- All tabs become editable: ticks, defects, runs, times, signatures (re-signing is stamped *edited*).
- A **Mod data** tab appears with the plugin's own records: shift details, every run (cargo, route, depart/deliver times as `Thu 14:32`, odometer, damage, wear, temperatures), the event log (add/delete lines) and tachograph segments.
- **Save changes** writes the sheet, updates History and adds an *edited* line to the log. The first save keeps the original as `runs\<id>.orig.json`. **Cancel** discards everything.

---

## Tachograph

The **TACHO** bar sits at the top of every tab: four mode buttons and a readout of driving since your last break, time until a break is due, daily driving and working time. On a reefer run it also shows the trailer temperature.

The **Tachograph** tab is laid out like a real digital tachograph head unit:
- **LCD** with the standard screen (activity, driving since break, break so far, daily driving) and five more screens on **▲▼**: driving times, time remaining, week totals, working time, trailer temperature. It blinks amber during an alert.
- **1** key cycles Other work → Availability → Break/Rest, like the card-1 key on a real unit. **OK** acknowledges an alert.
- **Card slot 1** shows your driver card inserted while a shift is open.
- **PRINT** produces the day's printout: activity list, totals, infringements and a signature line. **Tear off** clears it.

Below are the big mode buttons, a 36-hour activity chart, today's totals and the hotkey/Stream Deck details.

### Driver card (slot 1)
- **Insert:** click **CARD 1**, or use the banner, the **NO CARD** button or the card hotkey. The first time, it asks for your name and card number (they're saved in Settings). The LCD shows *Welcome*, then *Last withdrawal*, then asks for the **start country**: ▲▼ to change it, **OK** to confirm.
- **Withdraw:** click **CARD 1** again. It asks for the **end country**. You can't withdraw while the truck is moving.
- **Driving without a card** is an infringement (Reg (EU) 165/2014 Art. 34). It goes on the run log and counts in the Driver Score. You can switch this off in Settings.
- Insertions and withdrawals are logged with their countries, and the card line appears on the printout.

### Printout
**PRINT** prints the day. **Tear off** asks whether to keep a copy:
- **Save as .txt** – plain text that opens in Notepad.
- **Save as PDF** – a narrow page like a thermal printer roll.

Your browser asks where to save it: Edge and Chrome show a Save As window, other browsers save to Downloads. **Tear off without saving** just discards it.

### Reset your hours after filing
After **Finish shift & file** you choose:
- **I'll find a place to rest:** your hours carry on. Set Break/Rest and take your break or daily rest in the game.
- **Reset now:** clears driving since the last break, daily driving, working time and today's breaks, so you can save and quit or carry on hauling without interruption. Tick *Also reset weekly driving* for a fresh week. The run log records it as a driver reset, not as rest.

- **Drive is automatic** while the truck moves, like a real digital tacho. When you stop it switches to **Other work** (you can change this in Settings). Pick **Break / Rest** for breaks. Choosing a mode while you're still moving applies when you stop.
- **Only Break/Rest counts as a break.** Other work and Availability don't reset the 4h30 clock.
- **Rules tracked (in-game time):**
  - 4h30 driving, then a 45 min break (a 15 + 30 split counts)
  - 9 h daily driving (10 h twice a week)
  - 56 h weekly driving
  - working time: no more than 6 h without a 15 min break
  - daily rest of 9 h or more resets the day
- **Clock jumps:** sleeping, ferries and trains count as rest. Loading a save doesn't count as anything.
- **Infringements** go in the run log and show as a banner.

### Alerts
A two-tone chime plays **through the PC** 30 minutes before you hit 4h30 of driving, and again at 4h30. It repeats every 10 seconds for up to 2 minutes, until you dismiss it in any of these ways:
- the **Dismiss** button on the sheet
- the hotkey **Ctrl+Shift+F8**
- the web link below

The warning time and the PC chime are in Settings. The sheet can also play the chime on a tablet or phone (Tachograph tab).

### Hotkeys – change them in Settings
| Default keys | Action |
|---|---|
| Ctrl+Shift+F9 | Drive |
| Ctrl+Shift+F10 | Other work |
| Ctrl+Shift+F11 | Availability (POA) |
| Ctrl+Shift+F12 | Break / Rest |
| Ctrl+Shift+F8 | Dismiss alert |
| Ctrl+Shift+F7 | Inform customer (fridge out of temperature) |
| Ctrl+Shift+F6 | Driver card in / out |

To rebind one, go to **Settings → Hotkeys**, press **Change…** next to the action, then press the keys. Changes apply straight away.
- **F13–F24** work on their own. They aren't on a normal keyboard, so they never clash with the game – ideal for Stream Deck **Hotkey** actions.
- Any other key needs Ctrl, Shift or Alt.
- **Clear** removes a binding.
- If a combination is already taken by another program, Settings says so.
- **Windows:** the hotkeys are global and work while the game is fullscreen.
- **macOS / Linux:** they work while the sheet window is focused. In game, use the Stream Deck web links below, as global hotkeys from a game plugin aren't possible there.

### Stream Deck
- **Easiest (Windows):** use the Stream Deck's built-in **Hotkey** action with your keys above – F13–F24 are perfect. No plugin is needed.
- **Any system:** use the built-in **Website** action with **GET request in background** ticked, and one of these links.
- **Web links:** for a web-request plugin, these all work with a plain GET (replace PORT with yours, normally 31377 – it's shown in Settings once you tick *Show IP address and port*):
  - `http://127.0.0.1:PORT/api/tacho/mode/drive` – also `work`, `poa`, `rest`
  - `http://127.0.0.1:PORT/api/alert/dismiss`
  - `http://127.0.0.1:PORT/api/reefer/inform` – inform the customer
  - `http://127.0.0.1:PORT/api/tacho/card?act=toggle` – driver card in/out (`act=insert` / `act=withdraw` also work)
  - `http://127.0.0.1:PORT/api/tacho` – status as JSON (mode, driving since break, break due in, alert)
  - `http://127.0.0.1:PORT/api/tacho/text` – short text for a key title, e.g. `REST / DRV 3:12/4:30 / BRK IN 1:18`

---

## Refrigerated trailers

A trailer counts as refrigerated if its name or body type says reefer, refrigerated or frigo. Frozen loads (cargo names such as *frozen* or *ice*) are held between **−25 and −14 °C**; everything else is chilled, **1 to 7 °C**. The temperature drifts a little while you drive and shows:
- in the **TACHO** bar (`TRL -18.4°C`),
- on the tachograph's trailer-temperature screen,
- in the run sheet's **Temperature checks** table. The depart and arrive readings are filled in for you.

**Out-of-temperature & safe-temperature recovery events.** On a reefer run there's a chance (30 % by default) the fridge plays up partway through. The temperature climbs out of range, a chime sounds and a red banner appears. You have **60 game minutes** to press **📞 Inform customer**. That button is on the banner and in the *Trailer temp (live)* column; you can also use **Ctrl+Shift+F7** or the Stream Deck link. Once the fridge recovers and the trailer temperature returns inside the safe range, a **HIGH PRIORITY · FOOD SAFETY** prompt fires (chime, modal, top banner, TACHO bar badge, and LCD alert) asking you to contact the customer again within the same window to confirm safe temperature is restored (**📞 Confirm safe temp to customer**, **Ctrl+Shift+F7**, or `/api/reefer/inform`). If you're late, or deliver without informing/confirming either event, a **CRITICAL** infringement goes on the sheet and counts against the Driver Score. A late call is still recorded. The chance and the time allowed are in Settings.

> **About the F3 screen:** ETS2's own F3 cargo panel can't be changed by a plugin. The Telemetry SDK is read-only, and UI mods can't show live values from a plugin. So the temperature appears in the places above instead.

---

## Driver Score

The **Driver Score** tab rates *this shift* or *all shifts* (the last 60 filed). Each area gets its own score and reasons:

| Area | What counts | Weight |
|---|---|---|
| Drivers' hours | 4h30 / 9–10 h / 56 h infringements | 18 |
| Working time | 6 h without a break | 10 |
| Vehicle checks | Moving off before a check, unsigned start/end checks | 14 |
| Cargo care | Average cargo damage on delivery | 14 |
| Truck damage | Wear added per run (0.5 % allowed) | 8 |
| Trailer damage | Wear added per run (0.5 % allowed) | 8 |
| Punctuality | Delivered by the deadline | 14 |
| Traffic offences | Fines from the game | 8 |
| Temperature control | Fridge faults not reported to the customer | 6 |

The **overall score out of 100** is the weighted average of the areas that apply. **Traffic offences** are read from your game profile (`g_police`). If they're **disabled in game**, that area shows *Disabled in game – not scored* and is left out. Temperature control is left out if you've had no reefer runs. You can override the traffic detection in Settings.

---

## Streamer mode

The Settings tab hides your **IP address, port, and the Windows user name** inside folder paths. Hidden values show as dots, including the port in the Stream Deck links. Tick **Show IP address and port** to see them. The tick is never saved, so they're hidden again every time the sheet opens.

---

## What's on the check sheet, and why

Columns: **V1** is your truck, **T1, T2, T3…** are trailers. Each has **Pre** (before use) and **Post** (truck at end of shift, trailer when you drop it).

| Section | Items | Basis |
|---|---|---|
| In the cab (1–9) | Front view/mirrors/glass · wipers & washers · warning lamps & gauges · steering · horn · brakes & air build-up · height marker · seat belts · cab, doors & steps | DVSA HGV daily walkaround check |
| Outside (10–27) | Lights & indicators · fuel/oil leaks · body & wings · battery · AdBlue · exhaust smoke · high-voltage cut-off (EV) · alternative fuel isolation · spray suppression · tyres & wheel fixing · brake lines & trailer parking brake · electrical connections · coupling security · load security · number plates · reflectors · markings & warning plates · other equipment | DVSA HGV daily walkaround check |
| Extra trailer checks | Tug test, and fridge unit (reefers only) | Good practice / if fitted |
| Height marker | In-cab notice in feet & inches for vehicles over 3 m | Road Vehicles (Construction & Use) Regs 1986, reg 10 |
| Defect report | Reg, date, defect details, your assessment, your name, who it was reported to. NIL defects recorded when there are none | DVSA defect reporting guidance |
| Tachograph & documents | Tachograph working, card in, start country entered · O-licence disc displayed · licence, driver card & DQC carried | Reg (EU) 165/2014 (assimilated) · GV(LO) Regs 1995 reg 23 · Driver CPC |
| Fluids | Oil, coolant, screenwash, fuel, fridge fuel | Good practice (common on company sheets) |
| Company checks | Dash cam, sat nav, ADAS lamps, London DVS kit | Optional – switch off in Settings |

Some items are filled in as **N/A** for you: AdBlue and smoke on electric trucks, high-voltage and gas checks on diesels, and battery and fridge items on trailers without a fridge unit. You can still change them.

The Daily Check tab can show the DVSA guidance under each item (tick *Show DVSA guidance*). The game's own wear figures appear as small chips, e.g. **TRL wheels/tyres 11%**, as a hint that something may deserve a ✗.

## Phone or tablet as your clipboard

In **Settings**, set *Allow phones/tablets on my network* to **Yes**, then restart the game. Windows will ask to let ETS2 through the firewall – allow it on private networks. Then open `http://<your PC's IP>:31377/` on the tablet. Signatures work with a finger.

If the sheet is already open and visible on a screen when you take a job, the plugin won't open another window. That covers a tablet or second monitor. Set *How to open it* to **Don't open** if you only ever use the tablet.

## Settings

Driver name, driver number, company name (shown in the sheet header), who defects are reported to, km or miles, currency symbol, company checks on/off, and **Is the truck yours?** (auto / always / never). Tachograph: driver card required, hotkeys (each one rebindable). Game: **traffic offences** (auto-detected, or on/off). Refrigerated trailers: random faults on/off, chance per run, time to inform the customer. Tachograph: mode after stopping, alert warning time, PC chime, hotkeys. Opening: when the game starts, on accept, on delivery, how to open, delay. Network: tablet access, port. They're saved in `settings.ini` (see below) and can be edited there too.

## Where your sheets are saved

- **Windows:** `Documents\Euro Truck Simulator 2\Tacho and More\`
- **macOS:** `~/Library/Application Support/Euro Truck Simulator 2/Tacho and More/`
- **Linux:** `~/.local/share/Euro Truck Simulator 2/Tacho and More/`

- `runs\*.json` – each filed shift, including its tachograph activity (`*.orig.json` = the original of an edited sheet)
- `history.tsv` – the History list
- `current_shift.txt` + `current_form.json` – the shift in progress. It survives a game restart.
- `tacho.txt` – the tachograph (your hours carry on across shifts and restarts)
- `settings.ini`

**Upgrading from 1.3.0 or earlier:** run the installer again. It removes the old `ets2_runsheet` plugin file and your sheets folder is renamed automatically.

**Upgrading from 1.2:** run the installer again – your open shift, tachograph and history carry on. Your driver card starts out of the slot, so insert it before you drive.

**Upgrading from 1.1:** just run `Install.bat` again. Your open shift carries on. 1.2 fixes a 1.1 bug where a sheet auto-filed in the same second as a new one started could be overwritten.

**Upgrading from 1.0:** sheets you've already filed still open in History. A 1.0 sheet that was in progress is set aside as `current_run_v1.0.txt`, so file any open sheet before updating.

---

## Troubleshooting

- **Nothing pops up when I accept a job.** Check the game started with the SDK notice. Open `http://127.0.0.1:31377/` in a browser. If that works, check *Open the sheet when a job is accepted* in Settings. ETS2's `game.log.txt` (in `Documents\Euro Truck Simulator 2`) has `[tacho-and-more]` lines showing the address and folder.
- **The game minimises when the sheet opens.** That's exclusive fullscreen. Use borderless/windowed mode or a second screen, raise the open delay, or use a tablet.
- **Port in use.** The plugin tries 31377–31386 and logs which one it got. You can change it in Settings.
- **Loading a save mid-job.** A shift is started for jobs with none on file, with a *job in progress* prompt. Moving off isn't flagged in that case.
- **Hotkeys don't work.** Settings shows each binding as active or not. Another program may already use the combination – pick another one. On Mac/Linux they only work while the sheet window is focused; the game log shows `tachograph hotkeys unavailable`. Use the sheet buttons or web links instead, or turn hotkeys off in Settings.
- **Game still forces me to rest / take breaks.** Close the game and run `Install.bat` again (answer **Y**), or switch Rest State and Mandatory Break off in Options → Gameplay.
- **Driver Score counts traffic offences although they're off.** The profile is read when a shift starts. Check Settings → Game, or set it to *Off*.
- **The sheet window opens behind the game, or the game minimises when it opens.** That's exclusive fullscreen. Use borderless/windowed mode, or switch off *Open the sheet when the game starts* and use the launcher or a tablet.
- **macOS: "cannot be opened because the developer cannot be verified".** The files aren't signed by Apple. Run `sh install.sh` (it clears the quarantine), or right-click the launcher → **Open** once.
- **No chime.** Check *Play the alert chime on the PC* in Settings and your volume mixer. The chime uses the default sound device (on Linux through `paplay`, `pw-play` or `aplay`).

## Building from source

`source\` has everything:
- the plugin and the ETS2 Tacho and More app (C++17)
- the page (`ui\index.html`, embedded at build time)
- the SCS Telemetry SDK headers
- a fake-game test harness
- end-to-end tests: `test/e2e.py`, 118 checks on the game plugin; `test/e2e_standalone.py`, 38 checks on the duplicate and the launcher

`./build.sh` builds everything:
- Windows with mingw-w64
- Linux and macOS with zig (`pip install ziglang`): the Linux build needs glibc 2.17+, and the Mac build is macOS 11+ – an Intel plugin and universal apps
- **Visual Studio:** `CMakeLists.txt` is provided but hasn't been tested with MSVC.

---

*For fun and realism in a game. The check list follows the DVSA HGV daily walkaround guidance and the UK rules named above as of December 2026. It is not legal advice and not a substitute for your operator's own procedures.*
