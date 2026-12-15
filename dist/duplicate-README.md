# ETS2 Tacho and More – standalone (the duplicate)

This is ETS2 Tacho and More without the game. It's for FiveM trucker roleplay, other truck games, or anything else where you want a UK-style walkaround check, run sheet and tachograph. It doesn't read any game, so every cell is filled in by you. The tachograph only changes when you, a hotkey or your Stream Deck tell it to.

It has the same sheets as the ETS2 version:
- daily check with defects and trailer columns
- run sheet and declaration
- post-trip and filing
- History with print/PDF and editing
- Driver Score
- the tachograph faceplate, with driver card, printout, alerts and hours reset

## Start it
| System | File | Notes |
|---|---|---|
| Windows | `Windows/ETS2 Tacho and More Standalone.exe` | A small console window stays open while it runs. Close it to stop. |
| macOS | `macOS/ETS2 Tacho and More Standalone` | The first time, right-click it and choose **Open** (it isn't signed by Apple). Terminal stays open while it runs. Runs natively on Intel and Apple Silicon. |
| Linux | `Linux/ets2-tacho-and-more-standalone` | Run it from a terminal (`chmod +x` it first if needed). |

The sheet opens in an app window: Edge or Chrome if installed, otherwise your default browser. Its address is **http://127.0.0.1:31400/**. It uses port 31400, so it can run next to the ETS2 plugin, which uses 31377. Starting it a second time just opens the copy that's already running. **Settings → Quit ETS2 Tacho and More** stops it from the page.

## A shift
1. **Start a shift.** Enter the truck reg, make, model and start mileage, and say whether it's your own truck (one sheet for the whole shift) or a company one.
2. **Daily Check.** Do the walkaround check and sign it.
3. **Insert your driver card.** Click **CARD 1** on the Tachograph tab, or use the banner or the card hotkey.
4. **Run Sheet → + Add run.** Fill in:
   - cargo and weight
   - collect from / deliver to
   - trailer reg and type
   - distance, deliver-by time and pay

   Each run gets its own trailer column on the check sheet. A **chilled** or **frozen** reefer gets a live temperature and random fridge faults, which you report with **📞 Inform customer** — and when it returns to a safe temperature, a high-priority food-safety alert prompts you to confirm with **📞 Confirm safe temp to customer** (or **Ctrl+Shift+F7**).
5. **Fill in the sheet as you go.** Every cell can be typed in, including the runs table (cargo, places, weight, distance, deadline, pay).
   - **Now** buttons stamp the time.
   - **▶ Depart** records the departure. It also flags it if you moved off before the checks were signed.
   - **✓ Delivered** records the delivery with cargo damage and pay, and marks it late if it's past the deadline.
   - **✕ Cancel** cancels a run.
6. **+ Log a fine** puts a fine on the run log. Fines count in the Driver Score unless you switch traffic offences off in Settings.
7. **Mod data** tab: every value ETS2 Tacho and More keeps for the open shift (times, odometer, damage, wear, temperatures, run log, tachograph totals). You can edit any of them.
8. **Post-Trip & File → Finish shift & file.** Then pick **Reset now** or **I'll find a place to rest**.

## Tachograph
- **Nothing switches by itself.** Choose **Drive** when you set off and **Break/Rest** when you stop. Use:
  - the page or the TACHO bar
  - the tacho's **1** key
  - your hotkeys
  - your Stream Deck
- **Clock:** your PC clock by default. **Settings → Tachograph clock** speeds it up (2× to 60×) to match a game or server time scale. ETS2 runs at about 19×. Going back to real time returns to the PC clock.
- **Time while the app is closed** counts as rest, up to 3 days. A longer gap isn't counted.
- **Rules:**
  - 4h30 driving, then a 45 min break (15 + 30 split)
  - 9 h / 10 h daily driving and 56 h weekly
  - working time: 6 h without a 15 min break
  - driving without the card is an infringement

  A chime plays before 4h30, and again at 4h30.

## Hotkeys and Stream Deck
Default keys (change them in **Settings → Hotkeys**; F13–F24 work on their own and are ideal for a Stream Deck):

| Keys | Action |
|---|---|
| Ctrl+Shift+F9 | Drive |
| Ctrl+Shift+F10 | Other work |
| Ctrl+Shift+F11 | Availability (POA) |
| Ctrl+Shift+F12 | Break / Rest |
| Ctrl+Shift+F8 | Dismiss alert |
| Ctrl+Shift+F7 | Inform customer (fridge) |
| Ctrl+Shift+F6 | Driver card in / out |

- **Windows:** the hotkeys are global, so they work while FiveM or another game is in front. If a combination does something in your game, rebind it.
- **macOS / Linux:** the hotkeys work while the sheet window is focused. In game, use the links below.
- **Stream Deck:**
  - On Windows, the **Hotkey** action with your keys works.
  - On any system, use the **Website** action with **GET request in background** ticked. That never takes focus away from the game.
  - Links:
    - `http://127.0.0.1:31400/api/tacho/mode/drive` – also `work`, `poa`, `rest`
    - `http://127.0.0.1:31400/api/alert/dismiss`
    - `http://127.0.0.1:31400/api/reefer/inform`
    - `http://127.0.0.1:31400/api/tacho/card?act=toggle`
    - `http://127.0.0.1:31400/api/tacho/text` – short status for a key title

## Where it's saved
`Documents/ETS2 Tacho and More` (on Mac and Linux, `~/Documents/ETS2 Tacho and More`). It's kept separate from your ETS2 sheets. A `Documents/Run Sheet` folder from v1.3.0 is moved across automatically:
- `runs/*.json` – filed shifts
- `history.tsv` – the History list
- `current_shift.txt` + `current_form.json` – the open shift
- `tacho.txt` – the tachograph
- `settings.ini`

## Settings that only the standalone has
- **Currency symbol** (default £)
- **Tachograph clock** speed
- **Score traffic offences**: whether the fines you log count in the Driver Score
- **Open the sheet when the app starts**
- **Quit ETS2 Tacho and More**

*For roleplay. The checks follow the DVSA HGV walkaround guidance and UK drivers' hours rules as of December 2026. It is not legal advice.*
