"""End-to-end test of ETS2 Tacho and More (v1.3.1): fake game harness + real plugin build + the sheet page in Chromium.
Covers shifts with several runs/trailers, the tachograph and alerts, streamer mode, filing, history, restart."""
import json, os, shutil, subprocess, sys, time, urllib.request
from playwright.sync_api import sync_playwright

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DATA = "/tmp/rs-test2"
GAME = "/tmp/rs-game"
OUT = os.path.join(ROOT, "test", "out")
BASE = "http://127.0.0.1:31377"
os.makedirs(OUT, exist_ok=True)


class Game:
    def __init__(self):
        env = dict(os.environ, RUNSHEET_DATA_DIR=DATA, RUNSHEET_GAME_DIR=GAME, RUNSHEET_NO_LAUNCH="1")
        self.log = open(f"{OUT}/harness_stderr.log", "a")
        self.p = subprocess.Popen([f"{ROOT}/build/linux/harness", f"{ROOT}/build/linux/ets2_tacho_and_more.so"],
                                  stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=self.log, text=True, env=env)
        print("harness:", self.p.stdout.readline().strip())
        time.sleep(0.4)

    def cmd(self, c):
        self.p.stdin.write(c + "\n"); self.p.stdin.flush()
        while True:
            line = self.p.stdout.readline()
            if not line: raise RuntimeError("harness died")
            if line.startswith(("OK", "ERR")):
                return line.strip()

    def quit(self):
        self.p.stdin.write("quit\n"); self.p.stdin.flush()
        self.p.wait(timeout=10)


def get(path):
    return urllib.request.urlopen(BASE + path).read().decode()


def state():
    return json.loads(get("/api/state"))


def check(cond, msg):
    print(("PASS " if cond else "FAIL ") + msg)
    if not cond:
        check.failed += 1
check.failed = 0


def click_all_ok(page, cols):
    keys = page.eval_on_selector_all("[data-allok]", "els => els.map(e => e.dataset.allok)")
    for k in keys:
        if k.split("|")[1] in cols:
            if page.locator(f"[data-allok='{k}']").count():
                page.click(f"[data-allok='{k}']")
                page.wait_for_timeout(40)


def draw(page, key):
    loc = page.locator(f"canvas[data-sig={key}]")
    loc.evaluate("e => e.scrollIntoView({block: 'center'})")
    page.wait_for_timeout(100)
    b = loc.bounding_box()
    page.mouse.move(b["x"] + 20, b["y"] + 50); page.mouse.down()
    for i in range(10):
        page.mouse.move(b["x"] + 30 + i * 20, b["y"] + 30 + (i % 3) * 14)
    page.mouse.up()


def close_modal(page, which="#mLater"):
    if page.locator("#modal:not([hidden])").count():
        page.click(which)
        page.wait_for_timeout(150)


def expect_modal(page, which="#mLater", timeout=4000):
    try:
        page.wait_for_selector("#modal:not([hidden])", timeout=timeout)
        page.click(which)
        page.wait_for_timeout(150)
    except Exception:
        pass


def sigs():
    return set(filter(None, state()["shift"]["sigs"].split(",")))


shutil.rmtree(DATA, ignore_errors=True)
shutil.rmtree(GAME, ignore_errors=True)
os.makedirs(f"{GAME}/profiles/4A6F6E", exist_ok=True)  # profile "Jon" with traffic offences switched off
open(f"{GAME}/profiles/4A6F6E/config.cfg", "w").write('uset g_fatigue "1"\nuset g_police "0"\n')
os.makedirs(f"{DATA}/runs", exist_ok=True)
open(f"{DATA}/settings.ini", "w").write("reefer_chance=0\n")  # no random fridge faults until the reefer test turns them on
# a sheet filed by v1.0 must still open in History
shutil.copy(f"{ROOT}/test/fixtures/v1_archive.json", f"{DATA}/runs/20261209-223528.json")
open(f"{DATA}/history.tsv", "w").write("20261209-223528\t2026-12-09 22:35:28\tdelivered\t1\tBirmingham\tLeeds\tChilled Food\tWX76 XXK\t180.0\n")

g = Game()
s = state()
check(s["shift"] is None, "no shift before a job")
time.sleep(1.6)
check("[tacho-and-more] open http://127.0.0.1:31377/ (app)" in open(f"{OUT}/harness_stderr.log").read(), "sheet opens when the game starts")
check(s["app"] == "game" and not s["tacho"]["card_in"], "game mode, no driver card yet")
check(s["tacho"]["manual"] == "work", "tachograph defaults to Other work")
check(s["traffic"]["detected"] == "off" and s["traffic"]["profile"] == "Jon", f"traffic offences read from the game profile ({s['traffic']})")

print(g.cmd("job"))
time.sleep(0.3)
s = state()
check(s["shift"] is not None and s["shift"]["origin"] == "accepted" and len(s["shift"]["jobs"]) == 1, "job accepted -> new shift with Run 1")

with sync_playwright() as pw:
    b = pw.chromium.launch()
    page = b.new_page(viewport={"width": 1400, "height": 1000})
    errors = []
    page.on("pageerror", lambda e: errors.append(str(e)))
    page.on("console", lambda m: errors.append(m.text) if m.type == "error" else None)
    page.goto(BASE + "/")
    page.wait_for_selector("#modal:not([hidden])", timeout=5000)
    check("New shift" in page.inner_text("#mTitle"), "new-shift prompt shown")
    page.click("#mOk")
    page.wait_for_timeout(1200)
    f = json.loads(state()["shift"]["form"])
    check(f["v"] == 2 and len(f["trailers"]) == 1 and f["trailers"][0]["job"] == "0", "form saved with trailer T1 linked to Run 1")
    check(page.input_value("input[data-f='trailers.0.plate']") == "C7953", "T1 plate follows the job's trailer")
    check(state()["shift"]["owned"] and state()["shift"]["jobs"][0]["temp_type"] == "chilled", "own truck; chilled load on a reefer detected")
    check(page.locator("#tachobar .mode").count() == 4, "tachograph bar shows 4 mode buttons")

    # ---- driver card: reminder, then insert through slot 1 (asks for the driver's name first)
    check("driver card" in page.inner_text("#banners").lower() and page.locator("#tachobar .tb-nocard").count() == 1, "no-card banner and NO CARD on the tacho bar")
    page.click("#banners [data-act=card-insert]")
    page.wait_for_selector("#modal:not([hidden])", timeout=3000)
    page.fill("#dcName", "J. Haddon"); page.fill("#dcNum", "DH123456")
    page.click("#mOk")
    page.wait_for_timeout(700)
    check("Welcome" in page.inner_text("#dlcd"), "card insertion: welcome screen on the tacho LCD")
    page.wait_for_timeout(2300)
    check("Start country" in page.inner_text("#dlcd"), "LCD asks for the start country")
    page.click("[data-tk=down]"); page.wait_for_timeout(100)
    check("IRL" in page.inner_text("#dlcd"), "▼ picks the next country")
    page.click("[data-tk=up]"); page.wait_for_timeout(100)
    page.click("[data-tk=ok]"); page.wait_for_timeout(1000)
    t = state()["tacho"]
    check(t["card_in"] and t["card_country"] == "UK" and state()["settings"]["driver_name"] == "J. Haddon", "card inserted, start country UK, driver name saved")
    check(any("Driver card inserted" in e["text"] for e in state()["shift"]["events"]), "card insertion on the run log")
    check(page.locator("#tachobar .tb-nocard").count() == 0, "NO CARD warning gone")
    page.click("nav#tabs button[data-tab=check]")
    page.wait_for_timeout(300)

    # ---- shift start check: truck + T1
    click_all_ok(page, ("vpre", "t0pre"))
    page.click("[data-cell='o19|t0pre']")  # ok -> defect
    page.fill("input[data-f='defects.o19|t0pre.desc']", "Nearside rear tyre cut in sidewall, cord not visible")
    page.fill("input[data-f='trailers.0.height_ft']", "13")
    page.fill("input[data-f='trailers.0.height_in']", "6")
    draw(page, "pre_sig")
    page.wait_for_timeout(200)
    check("ready to sign" in page.inner_text("[data-missing=pre]"), "missing list updates live to 'ready to sign'")
    page.screenshot(path=f"{OUT}/v13_01_check.png", full_page=True)
    page.click("[data-act=sign-pre]")
    page.wait_for_timeout(1000)
    sg = sigs()
    check({"truck", "t:C7953"} <= sg, f"truck + trailer T1 signed ({sg})")
    check(state()["shift"]["truck_signed"], "plugin knows the truck check is signed")
    check(page.locator("[data-cell='c1|vpost']").is_enabled(), "truck Post V1 column left open for end of shift")

    # ---- tachograph: drive towards 4h30
    print(g.cmd("drive 150 230"))
    t = state()["tacho"]
    check(t["recorded"] in ("drive", "work") and t["cont_drive_min"] == 230, f"drive time counted ({t['cont_drive_min']} min)")
    check(not t["alert_active"], "no alert before 4h00")
    print(g.cmd("drive 15 15"))
    t = state()["tacho"]
    check(t["alert_active"] and t["alert_level"] == "soon", "alert fires 30 min before 4h30")
    page.wait_for_timeout(1700)
    check(page.locator("#tbalert.show").count() == 1 and "Break due in" in page.inner_text("#tbalert"), "alert banner shown in tacho bar")
    page.screenshot(path=f"{OUT}/v13_02_alert.png")
    page.click("#tbalert button")
    page.wait_for_timeout(700)
    check(not state()["tacho"]["alert_active"], "alert dismissed from the page")
    print(g.cmd("drive 20 30"))
    t = state()["tacho"]
    check(t["alert_active"] and t["alert_level"] == "now", "second alert at 4h30")
    check(any(e["type"] == "infringement" and "4h30" in e["text"] for e in state()["shift"]["events"]), "4h30 infringement logged")
    r = json.loads(get("/api/alert/dismiss?src=streamdeck"))
    check(r["ok"] and not r["alert"]["active"], "alert dismissed via GET (Stream Deck style)")
    log = open(f"{OUT}/harness_stderr.log").read()
    check(log.count("*chime*") >= 2, "PC chime played for alerts")

    # ---- stopping switches to Other work; Rest counts as a break
    print(g.cmd("stop 3"))
    t = state()["tacho"]
    check(t["manual"] == "work" and t["recorded"] == "work", "stopping switches tacho to Other work")
    check(t["cont_drive_min"] == 275, "Other work does not reset driving time")
    page.click("#tachobar .mode[data-mode=rest]")
    page.wait_for_timeout(500)
    check(state()["tacho"]["recorded"] == "rest", "Rest selected from the tacho bar")
    print(g.cmd("stop 46"))
    t = state()["tacho"]
    check(t["cont_drive_min"] == 0 and t["work_since_break_min"] == 0, "45 min rest resets driving + WTD counters")
    check(any("Break complete" in e["text"] for e in state()["shift"]["events"]), "break logged")

    # split break 15 + 30
    get("/api/tacho/mode/work")
    print(g.cmd("drive 30 30"))
    get("/api/tacho/mode/rest")
    print(g.cmd("stop 20"))
    get("/api/tacho/mode/work")
    print(g.cmd("stop 1"))
    check(state()["tacho"]["split_partial"], "20 min rest = first part of a split break")
    print(g.cmd("drive 10 10"))
    get("/api/tacho/mode/rest")
    print(g.cmd("stop 31"))
    t = state()["tacho"]
    check(t["cont_drive_min"] == 0 and not t["split_partial"], "15 + 30 split break resets driving time")
    txt = get("/api/tacho/text")
    check(txt.startswith("REST") and "DRV 0:00/4:30" in txt, f"text status for a key title: {txt!r}")
    get("/api/tacho/mode/work")

    # refuel / fine / ferry (clock jump during ferry recorded as rest)
    print(g.cmd("refuel 150"))
    print(g.cmd("fine"))
    print(g.cmd("ferry"))
    t = state()["tacho"]
    check(t["segs"] and t["segs"][-1][2] == "rest" and t["segs"][-1][1] - t["segs"][-1][0] >= 90, "ferry clock jump recorded as rest")
    check(abs(state()["shift"]["fuel_added"] - 150) < 1, "refuel tracked on the shift")

    # ---- run 1 delivered
    print(g.cmd("deliver"))
    page.wait_for_selector("#modal:not([hidden])", timeout=5000)
    check("Run 1 delivered" in page.inner_text("#mTitle"), "delivery prompt mentions drop check")
    close_modal(page, "#mOk")
    s = state()["shift"]
    check(s["status"] == "open" and s["jobs"][0]["status"] == "delivered", "shift stays open after delivery")
    page.click("nav#tabs button[data-tab=check]")
    click_all_ok(page, ("t0post",))
    page.locator("[data-act=sign-tpost][data-ti='0']").first.click()
    page.wait_for_timeout(900)
    check("d:C7953" in sigs(), "T1 drop check signed")

    # ---- run 2 with a new trailer: column added automatically, check, sign, drive -> not flagged
    sid = state()["shift"]["id"]
    print(g.cmd("newtrailer X9TR"))
    print(g.cmd("job2"))
    page.wait_for_selector("#modal:not([hidden])", timeout=5000)
    check("Run 2 accepted" in page.inner_text("#mTitle") and "T2" in page.inner_text("#mBody"), "Run 2 prompt says T2 was added")
    page.click("#mOk")
    page.wait_for_timeout(900)
    s = state()["shift"]
    f = json.loads(s["form"])
    check(s["id"] == sid and len(s["jobs"]) == 2, "own truck: new job joins the same sheet")
    check(len(f["trailers"]) == 2 and f["trailers"][1]["job"] == "1", "trailer column T2 added automatically for Run 2")
    check(page.input_value("input[data-f='trailers.1.plate']") == "X9TR", "T2 plate taken from Run 2's trailer")
    check(page.locator("[data-cell='o10|t1pre']").count() == 1, "T2 columns appear on the check sheet")
    check(f["checks"]["o29"]["t1pre"] == "na", "fridge item pre-filled N/A for the curtainsider")
    click_all_ok(page, ("t1pre",))
    page.fill("input[data-f='trailers.1.height_ft']", "14")
    page.fill("input[data-f='trailers.1.height_in']", "0")
    page.locator("[data-act=sign-tpre][data-ti='1']").first.click()
    page.wait_for_timeout(900)
    check({"t:X9TR", "t:#1"} <= sigs(), "T2 pre-use check signed (plate + run tokens)")
    page.screenshot(path=f"{OUT}/v13_03_two_trailers.png", full_page=True)
    print(g.cmd("drive 3 4"))
    s = state()["shift"]
    check(s["jobs"][1]["departed_gt"] >= 0 and not s["jobs"][1]["moved_before_check"], "Run 2 departs with T2 checked - not flagged")
    print(g.cmd("deliver"))
    expect_modal(page)

    # ---- run 3: T3 added automatically but not checked -> moving off is flagged
    print(g.cmd("newtrailer Z5LOW"))
    print(g.cmd("job3"))
    expect_modal(page)
    check(len(json.loads(state()["shift"]["form"])["trailers"]) == 3, "trailer T3 added automatically")
    check("still needs its pre-use check" in page.inner_text("#banners"), "banner: T3 still needs its check")
    print(g.cmd("drive 3 4"))
    s = state()["shift"]
    check(s["jobs"][2]["moved_before_check"], "Run 3 moving off with an unchecked trailer is flagged")

    # ---- run sheet with three runs
    page.click("nav#tabs button[data-tab=run]")
    page.wait_for_timeout(500)
    rt = page.inner_text("#tab-run")
    check(all(x in rt for x in ("Run 1", "Run 2", "Run 3", "Paper Rolls", "Tyres")), "run sheet lists all three runs")
    page.locator("[data-now='runs.1.times.site_arrival']").click()
    for k in ("rest", "weekly", "card", "other"):
        page.check(f"input[data-f='decl.{k}']")
    draw(page, "decl_sig")
    page.click("[data-act=sign-decl]")
    page.wait_for_timeout(900)
    check(json.loads(state()["shift"]["form"])["decl_signed"], "declaration signed")
    page.screenshot(path=f"{OUT}/v13_04_runsheet.png", full_page=True)

    # ---- tachograph tab
    page.click("nav#tabs button[data-tab=tacho]")
    page.wait_for_timeout(1700)
    tt = page.inner_text("#tab-tacho")
    check(page.locator("#dtco").count() == 1 and "Ctrl" in tt, "tachograph faceplate + hotkeys shown")
    first = page.inner_text("#dlcd")
    page.click("[data-tk=down]"); page.wait_for_timeout(200)
    check(page.inner_text("#dlcd") != first, "▼ changes the tachograph screen")
    before = state()["tacho"]["manual"]
    page.click("[data-tk='1']"); page.wait_for_timeout(700)
    expect = {"work": "poa", "poa": "rest", "rest": "work", "drive": "work"}[before]
    check(state()["tacho"]["manual"] == expect, f"button 1 cycles the activity ({before} -> {expect})")
    page.click("[data-act=print-tacho]"); page.wait_for_timeout(400)
    check("24h" in page.inner_text("#paper") and "Driver" in page.inner_text("#paper"), "24h printout produced")
    check("31377" not in tt, "streamer mode hides the port on the tachograph tab")
    page.screenshot(path=f"{OUT}/v13_05_tacho.png", full_page=True)
    # tear off -> save as PDF / txt (no native picker in the test browser, so it falls back to a download)
    page.evaluate("window.showSaveFilePicker = undefined")
    page.click("[data-act=tear]")
    page.wait_for_selector("#modal:not([hidden])", timeout=3000)
    check("Save as PDF" in page.inner_text("#mBody") and "Save as .txt" in page.inner_text("#mBody"), "tear-off asks to save the printout as .txt or PDF")
    with page.expect_download() as dl:
        page.click("[data-act=po-pdf]")
    d = dl.value
    d.save_as(f"{OUT}/printout.pdf")
    pdf_text = subprocess.run(["pdftotext", f"{OUT}/printout.pdf", "-"], capture_output=True, text=True).stdout
    check(d.suggested_filename.endswith(".pdf") and "24h" in pdf_text and "Driver" in pdf_text, f"printout saved as a valid PDF ({d.suggested_filename})")
    check(page.locator("#paper").count() == 0 and page.locator("#modal:not([hidden])").count() == 0, "printout torn off after saving")
    page.click("[data-act=print-tacho]"); page.wait_for_timeout(300)
    page.click("[data-act=tear]")
    page.wait_for_selector("#modal:not([hidden])", timeout=3000)
    with page.expect_download() as dl:
        page.click("[data-act=po-txt]")
    txt = open(dl.value.path(), encoding="utf-8", newline="").read()
    check(dl.value.suggested_filename.endswith(".txt") and "24h  Driver card" in txt and "\r\n" in txt, "printout saved as .txt")

    # ---- sleep: daily rest -> new day banner
    print(g.cmd("deliver"))
    expect_modal(page)
    get("/api/tacho/mode/rest")
    print(g.cmd("sleep 600"))
    t = state()["tacho"]
    check(t["daily_drive_min"] == 0 and state()["shift"]["daily_rest_seen"], "sleeping counts as daily rest and resets daily driving")
    page.wait_for_timeout(1700)
    check("daily rest" in page.inner_text("#banners").lower(), "banner mentions the daily rest")

    # ---- after a daily rest the own-truck sheet stays open; frozen reefer run with a forced fridge fault
    urllib.request.urlopen(urllib.request.Request(BASE + "/api/settings", data=b"reefer_chance=100\nreefer_inform_min=20", method="POST"))
    get("/api/tacho/mode/work")
    print(g.cmd("frozenjob"))
    expect_modal(page)
    s = state()["shift"]
    j = s["jobs"][-1]
    check(s["id"] == sid and len(s["jobs"]) == 4, "own truck: sheet NOT closed after a daily rest – Run 4 added")
    check(j["temp_type"] == "frozen" and -25 <= j["temp_c"] <= -14, f"frozen load temperature in range ({j['temp_c']:.1f})")
    page.click("nav#tabs button[data-tab=check]")
    click_all_ok(page, ("t3pre",))
    page.fill("input[data-f='trailers.3.height_ft']", "13")
    page.locator("[data-act=sign-tpre][data-ti='3']").first.click()
    page.wait_for_timeout(900)
    for _ in range(14):
        print(g.cmd("drive 10 10"))
        if state()["shift"]["jobs"][-1]["exc_happened"]:
            break
    j = state()["shift"]["jobs"][-1]
    check(j["exc_happened"] and j["temp_depart"] > -900, "random fridge fault happened during the run")
    page.wait_for_timeout(1700)
    check("OUT OF RANGE" in page.inner_text("#banners") and page.locator("#banners [data-act=inform]").count() == 1, "banner with Inform customer button")
    page.screenshot(path=f"{OUT}/v13_06_reefer.png")
    print(g.cmd("drive 20 25"))
    j = state()["shift"]["jobs"][-1]
    check(j["exc_infringed"], "not informing the customer in time = CRITICAL infringement")
    check(any("CRITICAL: Temperature" in e["text"] for e in state()["shift"]["events"]), "critical infringement on the run log")
    page.locator("#banners [data-act=inform]").first.click()
    page.wait_for_timeout(800)
    check(state()["shift"]["jobs"][-1]["exc_informed"], "late inform still recorded")
    print(g.cmd("deliver"))
    expect_modal(page)
    j = state()["shift"]["jobs"][-1]
    check(j["late"] and j["late_min"] > 0, f"late delivery recorded ({j['late_min']} min)")

    # second reefer run: informed in time -> no infringement
    print(g.cmd("frozenjob"))
    expect_modal(page)
    page.click("nav#tabs button[data-tab=check]")
    click_all_ok(page, ("t4pre",))
    page.fill("input[data-f='trailers.4.height_ft']", "13")
    page.locator("[data-act=sign-tpre][data-ti='4']").first.click()
    page.wait_for_timeout(900)
    for _ in range(30):
        print(g.cmd("drive 5 5"))
        if state()["shift"]["jobs"][-1]["exc_happened"]:
            break
    page.wait_for_timeout(1700)
    page.click("nav#tabs button[data-tab=run]")
    page.wait_for_timeout(400)
    check(page.locator("#tab-run [data-act=inform]").count() >= 1, "Inform customer button on the run sheet temperature row")
    page.locator("#tab-run [data-act=inform]").first.click()
    page.wait_for_timeout(900)
    j = state()["shift"]["jobs"][-1]
    check(j["exc_informed"] and not j["exc_infringed"], "informed in time – no infringement")
    print(g.cmd("wear 0.09 0.06"))
    print(g.cmd("drive 20 20"))
    print(g.cmd("deliver"))
    expect_modal(page)
    j = state()["shift"]["jobs"][-1]
    check(j["truck_wear_end"] > j["truck_wear_start"] and j["trailer_wear_end"] > j["trailer_wear_start"], "truck and trailer damage tracked per run")

    # ---- Driver Score
    page.click("nav#tabs button[data-tab=score]")
    page.wait_for_timeout(800)
    sc = page.inner_text("#tab-score")
    check("Disabled in game" in sc, "traffic offences disabled -> left out of the score")
    check(all(x in sc for x in ("Drivers' hours", "Working time", "Vehicle checks", "Cargo care", "Truck damage", "Trailer damage", "Punctuality", "Temperature control")), "all score categories shown")
    import re as _re
    m = _re.search(r"(\d+)\s*out of 100", sc)
    check(m is not None and 0 <= int(m.group(1)) < 100, f"overall score shown ({m.group(1) if m else None})")
    page.screenshot(path=f"{OUT}/v13_07_score.png", full_page=True)
    page.click("[data-scope=all]")
    page.wait_for_timeout(1500)
    check("out of 100" in page.inner_text("#tab-score"), "all-shifts score works")

    # ---- streamer mode on Settings
    page.click("nav#tabs button[data-tab=settings]")
    page.wait_for_timeout(300)
    st = page.inner_text("#tab-settings")
    check("31377" not in st and "•••••" in st, "port hidden by default in Settings")
    check("/tmp/" not in st or "•••" in st, "data folder path masked")
    page.check("#revealNet")
    page.wait_for_timeout(200)
    check("31377" in page.inner_text("#tab-settings"), "ticking 'Show IP address and port' reveals the port")
    page.screenshot(path=f"{OUT}/v13_06_settings.png", full_page=True)
    page.uncheck("#revealNet")
    # ---- rebind hotkeys
    F13 = "document.body.dispatchEvent(new KeyboardEvent('keydown', {key: 'F13', code: 'F13', bubbles: true}))"  # no F13 on the test keyboard
    page.click("[data-act=hk-capture][data-hk=hk_drive]")
    page.evaluate(F13)
    page.wait_for_timeout(900)
    check(state()["settings"]["hk_drive"] == "F13", "hotkey for Drive rebound to F13")
    check(any(k["action"] == "drive" and k["combo"] == "F13" for k in state()["hotkeys"]["keys"]), "new binding applied straight away")
    page.click("[data-act=hk-capture][data-hk=hk_rest]")
    page.keyboard.press("a")
    page.wait_for_timeout(300)
    check("Add Ctrl" in page.inner_text("#toast"), "a bare letter is refused")
    page.keyboard.press("Control+Alt+R")
    page.wait_for_timeout(900)
    check(state()["settings"]["hk_rest"] == "Ctrl+Alt+R", "Ctrl+Alt+R accepted for Break/Rest")
    page.click("nav#tabs button[data-tab=run]")
    page.wait_for_timeout(300)
    page.evaluate(F13); page.wait_for_timeout(900)
    check(state()["tacho"]["manual"] == "drive", "F13 on the sheet sets Drive")
    page.keyboard.press("Control+Alt+R"); page.wait_for_timeout(900)
    check(state()["tacho"]["manual"] == "rest", "Ctrl+Alt+R on the sheet sets Break/Rest")

    # ---- end of shift: truck post + all trailer drop checks, sign, finish
    page.click("nav#tabs button[data-tab=check]")
    click_all_ok(page, ("vpost", "t1post", "t2post", "t3post", "t4post"))
    page.click("nav#tabs button[data-tab=post]")
    page.check("input[data-f='post.cables']")
    page.check("input[data-f='tacho_end.card_out']")
    draw(page, "post_sig")
    page.click("[data-act=sign-post]")
    page.wait_for_timeout(1000)
    sg = sigs()
    check({"end", "d:X9TR", "d:Z5LOW"} <= sg, f"end-of-shift sign-off also signs remaining drop checks ({sg})")
    page.screenshot(path=f"{OUT}/v13_07_post.png", full_page=True)
    # withdraw the card at the end of duty
    page.click("nav#tabs button[data-tab=tacho]"); page.wait_for_timeout(500)
    page.click("#slot1"); page.wait_for_timeout(300)
    check("End country" in page.inner_text("#dlcd"), "withdrawing the card asks for the end country")
    page.click("[data-tk=ok]"); page.wait_for_timeout(1000)
    check(not state()["tacho"]["card_in"] and any("Driver card withdrawn" in e["text"] for e in state()["shift"]["events"]), "card withdrawn and logged")
    page.click("nav#tabs button[data-tab=post]"); page.wait_for_timeout(300)
    page.click("[data-act=finish]")
    page.wait_for_selector("#modal:not([hidden])", timeout=4000)
    if "Finish shift" in page.inner_text("#mTitle"):
        page.click("#mOk")
        page.wait_for_timeout(800)
    page.wait_for_selector("#modal:not([hidden])", timeout=4000)
    check("reset your hours" in page.inner_text("#mTitle").lower(), "after filing: asked whether to reset the hours")
    page.screenshot(path=f"{OUT}/v13_09_reset.png")
    t0 = state()["tacho"]
    page.check("#rsWeek")
    page.click("#mOk")
    page.wait_for_timeout(1000)
    t = state()["tacho"]
    check(t0["week_drive_min"] > 0 and t["cont_drive_min"] == 0 and t["daily_drive_min"] == 0 and t["work_since_break_min"] == 0 and t["week_drive_min"] == 0,
          "Reset now clears driving, working and weekly time")
    check(state()["shift"] is None, "shift filed and cleared")
    hist = json.loads(get("/api/history"))["items"]
    check(len(hist) == 2 and hist[0]["cargo"] == "5 runs", f"history lists the shift as 5 runs ({hist[0] if hist else None})")
    arch = json.loads(get(f"/api/run?id={hist[0]['id']}"))
    check(len(arch["jobs"]) == 5 and arch["filed"] and len(arch["tacho_segments"]) > 3 and "tacho_summary" in arch, "archive has runs, tacho activity and summary")

    # ---- edit a filed sheet: player data + mod data
    page.click("nav#tabs button[data-tab=history]")
    page.wait_for_selector("#tab-history [data-edit]")
    page.locator("#tab-history [data-edit]").first.click()
    page.wait_for_timeout(800)
    check("Editing filed shift" in page.inner_text("#archBanner"), "History → Edit opens the sheet for editing")
    page.fill("input[data-f='driver_name']", "Jon Haddon (edited)")
    page.click("nav#tabs button[data-tab=mod]")
    page.wait_for_timeout(300)
    page.fill("input[data-m='jobs.0.cargo']", "Chilled Food – edited")
    page.fill("input[data-m='jobs.0.delivered_gt']", "Fri 01:05")
    n_ev = len(arch["events"])
    page.locator("[data-act=mod-del-event]").first.click()
    page.click("[data-act=edit-save]")
    page.wait_for_timeout(1200)
    arch2 = json.loads(get(f"/api/run?id={hist[0]['id']}"))
    check(arch2["edited"] and arch2["jobs"][0]["cargo"] == "Chilled Food – edited", "mod data edit saved")
    check(json.loads(arch2["form"])["driver_name"] == "Jon Haddon (edited)", "player data edit saved")
    check(len(arch2["events"]) == n_ev and arch2["events"][-1]["type"] == "edit", "event deleted + edit logged")
    check(arch2["jobs"][0]["delivered_gt"] % 1440 == 65, "game time edited (Fri 01:05)")
    check(os.path.exists(f"{DATA}/runs/{hist[0]['id']}.orig.json"), "as-filed original kept")
    check("read only" in page.inner_text("#archBanner"), "after saving, the edited sheet shows read-only")
    page.click("[data-act=back]")

    page.click("nav#tabs button[data-tab=history]")
    page.wait_for_selector("#tab-history [data-view]")
    page.locator("#tab-history [data-view]").first.click()
    page.wait_for_timeout(800)
    check("read only" in page.inner_text("#archBanner") and page.locator("#tachobar[hidden]").count() == 1, "filed shift opens read-only (tacho bar hidden)")
    page.screenshot(path=f"{OUT}/v13_08_archive.png", full_page=True)
    page.emulate_media(media="print")
    page.pdf(path=f"{OUT}/shift.pdf", format="A4", landscape=True, print_background=True)
    page.emulate_media(media="screen")
    page.click("[data-act=back]")
    page.click("nav#tabs button[data-tab=history]")
    page.wait_for_selector("#tab-history [data-view]")
    page.locator("#tab-history [data-view]").nth(1).click()
    page.wait_for_timeout(800)
    check("Chilled Food" in page.inner_text("#tab-run"), "a v1.0 sheet still opens from History")
    page.click("[data-act=back]")

    # ---- new shift after filing, then restart persistence
    print(g.cmd("quickjob"))
    expect_modal(page)
    s = state()
    check(s["shift"] and len(s["shift"]["jobs"]) == 1 and s["shift"]["jobs"][0]["cargo"] == "Furniture", "next job starts a fresh shift")
    check(s["shift"]["owned"] is False, "quick job = company truck sheet")
    qid = s["shift"]["id"]
    print(g.cmd("job2"))
    expect_modal(page)
    s = state()
    check(s["shift"]["id"] != qid and s["shift"]["owned"], "own-truck job after a quick job gets its own sheet")
    check(json.loads(get("/api/history"))["items"][0]["filed"] is False, "company-truck sheet auto-filed")
    check(not errors, f"no page errors {errors[:3]}")
    b.close()

breaks_before = state()["tacho"]["breaks_taken"]
manual_before = state()["tacho"]["manual"]
g.quit()
check(os.path.exists(f"{DATA}/current_shift.txt") and os.path.exists(f"{DATA}/tacho.txt"), "shift + tachograph saved on shutdown")
g = Game()
s = state()
check(s["shift"] is not None and s["shift"]["jobs"][0]["cargo"] == "Paper Rolls", "open shift resumed after restart")
check(s["tacho"]["breaks_taken"] == breaks_before and s["tacho"]["manual"] == manual_before, "tachograph state resumed after restart")
# the launcher, with the game running, just opens the game's own sheet
r = subprocess.run([f"{ROOT}/build/linux/ets2-tacho-and-more-launcher"], env=dict(os.environ, RUNSHEET_DATA_DIR=DATA, RUNSHEET_NO_LAUNCH="1"),
                   capture_output=True, text=True, timeout=20)
check(r.returncode == 0 and "The game is running - opening its run sheet: http://127.0.0.1:31377/" in r.stdout, "launcher opens the game's sheet when the game is running")
g.quit()
print("\nFAILED:", check.failed) if check.failed else print("\nALL PASSED")
sys.exit(1 if check.failed else 0)
