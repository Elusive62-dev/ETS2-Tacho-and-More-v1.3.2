"""End-to-end test of the ETS2 Tacho and More app (v1.3.1) on Linux:
  1. standalone duplicate - manual shift, runs, tachograph on the PC clock, card, fines, reefer, score, filing, quit/restart
  2. launcher - read-only view while the game is off, then hands over to the game's sheet when the game starts"""
import atexit, json, os, shutil, subprocess, sys, time, urllib.request
from playwright.sync_api import sync_playwright

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "test", "out")
SA_DATA = "/tmp/rs-sa-test"
L_DATA = "/tmp/rs-launch-test"
SA = "http://127.0.0.1:31400"
os.makedirs(OUT, exist_ok=True)


def check(cond, msg):
    print(("PASS " if cond else "FAIL ") + msg, flush=True)
    if not cond:
        check.failed += 1
check.failed = 0


def get(base, path):
    return urllib.request.urlopen(base + path, timeout=5).read().decode()


def post(base, path, body=b""):
    return json.loads(urllib.request.urlopen(urllib.request.Request(base + path, data=body, method="POST"), timeout=5).read().decode())


def state(base=SA):
    return json.loads(get(base, "/api/state"))


STARTED = []
atexit.register(lambda: [p.kill() for p in STARTED if p.poll() is None])  # never leave an app holding the port


def start_app(binary, data, log_name):
    env = dict(os.environ, RUNSHEET_DATA_DIR=data, RUNSHEET_NO_LAUNCH="1")
    p = subprocess.Popen([binary], env=env, stdout=open(f"{OUT}/{log_name}", "a"), stderr=subprocess.STDOUT)
    STARTED.append(p)
    return p


def wait_up(base, timeout=8):
    t = time.time()
    while time.time() - t < timeout:
        try:
            get(base, "/api/ping")
            return True
        except Exception:
            time.sleep(0.2)
    return False


def click_all_ok(page, cols):
    keys = page.eval_on_selector_all("[data-allok]", "els => els.map(e => e.dataset.allok)")
    for k in keys:
        if k.split("|")[1] in cols and page.locator(f"[data-allok='{k}']").count():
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


DAYS = ["Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"]
def fmt_gt(gt):
    d, m = divmod(gt, 1440)
    return f"{DAYS[d % 7]} {m // 60:02d}:{m % 60:02d}"


# ====================================================================== standalone
shutil.rmtree(SA_DATA, ignore_errors=True)
os.makedirs(SA_DATA)
open(f"{SA_DATA}/settings.ini", "w").write("port=31400\nclock_speed=60\nreefer_chance=0\nreefer_inform_min=30\n")  # 1 s = 1 tacho minute
app = start_app(f"{ROOT}/build/linux/ets2-tacho-and-more-standalone", SA_DATA, "standalone.log")
check(wait_up(SA), "standalone app serves the sheet on port 31400")
s = state()
check(s["app"] == "standalone" and s["shift"] is None and s["game"]["currency"] == "£", "standalone mode, no shift, £ by default")
time.sleep(1.5)
check("[tacho-and-more] open http://127.0.0.1:31400/ (app)" in open(f"{OUT}/standalone.log").read(), "sheet window opens when the app starts")
second = subprocess.run([f"{ROOT}/build/linux/ets2-tacho-and-more-standalone"], env=dict(os.environ, RUNSHEET_DATA_DIR=SA_DATA, RUNSHEET_NO_LAUNCH="1"),
                        capture_output=True, text=True, timeout=15)
check(second.returncode == 0 and "already running" in second.stdout, "a second copy just opens the running one")

with sync_playwright() as pw:
    b = pw.chromium.launch()
    page = b.new_page(viewport={"width": 1400, "height": 1000})
    errors = []
    page.on("pageerror", lambda e: errors.append(str(e)))
    page.on("console", lambda m: errors.append(m.text) if m.type == "error" else None)
    page.goto(SA + "/")
    page.wait_for_timeout(1500)
    check("standalone" in page.inner_text("#subTitle"), "header says standalone")
    check(page.locator("#tab-check [data-act=sa-start-shift]").count() == 1, "empty state offers a start-shift form")
    page.fill("#tab-check #nsPlate", "RS71 ABC"); page.fill("#tab-check #nsBrand", "Scania"); page.fill("#tab-check #nsModel", "R500")
    page.fill("#tab-check #nsOdo", "120345")
    page.click("#tab-check [data-act=sa-start-shift]")
    page.wait_for_timeout(1200)
    s = state()["shift"]
    check(s and s["truck_plate"] == "RS71 ABC" and s["truck_brand"] == "Scania" and s["start_odo"] == 120345 and s["owned"], "shift started with the typed truck details")

    # walkaround check of the truck
    click_all_ok(page, ("vpre",))
    draw(page, "pre_sig")
    page.click("[data-act=sign-pre]")
    page.wait_for_timeout(900)
    check(state()["shift"]["truck_signed"], "truck walkaround check signed")

    # add a frozen run
    page.click("nav#tabs button[data-tab=run]")
    page.wait_for_timeout(300)
    now = state()["game"]["time"]
    page.click("[data-act=sa-add-run]")
    page.wait_for_selector("#modal:not([hidden])")
    page.wait_for_timeout(200)
    page.fill("#arCargo", "Frozen peas"); page.fill("#arMass", "18.5"); page.fill("#arFrom", "Hull Depot"); page.fill("#arTo", "York DC")
    page.fill("#arTrailer", "FRZ1"); page.select_option("#arType", "frozen"); page.fill("#arKm", "60")
    page.fill("#arDeadline", fmt_gt(now + 90)); page.fill("#arIncome", "950")
    page.click("#mOk")
    page.wait_for_timeout(1200)
    s = state()["shift"]
    j = s["jobs"][0] if s["jobs"] else {}
    check(len(s["jobs"]) == 1 and j["cargo"] == "Frozen peas" and j["cargo_mass"] == 18500 and j["src_company"] == "Hull Depot" and j["trailer_plate"] == "FRZ1",
          f"run added from the form ({ {k: j.get(k) for k in ('cargo', 'cargo_mass', 'src_company', 'dst_company', 'trailer_plate')} })")
    check(j["temp_type"] == "frozen" and -25 <= j["temp_c"] <= -14, f"frozen reefer temperature ({j.get('temp_c')})")
    check(abs(j["delivery_deadline_gt"] - (now + 90)) <= 1 and j["income"] == 950, "deadline and pay stored")
    f = json.loads(state()["shift"]["form"])
    check(len(f["trailers"]) == 1 and f["trailers"][0]["job"] == "0", "trailer T1 column added for the run")

    # every cell is typed: edit the cargo in the runs table
    page.fill("input[data-jf='0.cargo']", "Frozen chips")
    page.press("input[data-jf='0.cargo']", "Tab")
    page.wait_for_timeout(800)
    check(state()["shift"]["jobs"][0]["cargo"] == "Frozen chips", "run cells are editable (cargo changed)")

    # trailer check
    page.click("nav#tabs button[data-tab=check]")
    click_all_ok(page, ("t0pre",))
    page.fill("input[data-f='trailers.0.height_ft']", "13")
    page.locator("[data-act=sign-tpre][data-ti='0']").first.click()
    page.wait_for_timeout(800)

    # driver card
    page.click("#banners [data-act=card-insert]")
    page.wait_for_selector("#modal:not([hidden])")
    page.fill("#dcName", "J. Haddon")
    page.click("#mOk")
    page.wait_for_timeout(3000)
    page.click("[data-tk=ok]")
    page.wait_for_timeout(900)
    check(state()["tacho"]["card_in"], "driver card inserted in the standalone tacho")

    # tachograph: manual Drive on the PC clock (60x)
    page.click("#tachobar [data-mode=drive]")
    page.wait_for_timeout(3500)
    t = state()["tacho"]
    check(t["recorded"] == "drive" and t["cont_drive_min"] >= 2, f"Drive is recorded on the clock ({t['cont_drive_min']} min)")
    page.click("nav#tabs button[data-tab=run]")
    page.wait_for_timeout(300)
    page.click("[data-act=sa-depart][data-run='1']")
    page.wait_for_timeout(800)
    j = state()["shift"]["jobs"][0]
    check(j["departed_gt"] >= 0 and not j["moved_before_check"], "▶ Depart records the departure (checks were signed)")

    # force a fridge fault now and report it from the run sheet
    post(SA, f"/api/data/set?path=jobs.0.exc_plan_gt&value={state()['game']['time']}")
    time.sleep(2.5)
    j = state()["shift"]["jobs"][0]
    check(j["exc_happened"], "fridge fault happens on the standalone clock")
    page.wait_for_timeout(1600)
    page.locator("#banners [data-act=inform]").first.click()
    page.wait_for_timeout(800)
    check(state()["shift"]["jobs"][0]["exc_informed"], "customer informed")

    # fine
    page.click("[data-act=sa-fine]")
    page.wait_for_selector("#modal:not([hidden])")
    page.fill("#fnAmount", "100"); page.fill("#fnOff", "Speeding")
    page.click("#mOk")
    page.wait_for_timeout(800)
    s = state()["shift"]
    check(s["fines_count"] == 1 and any(e["type"] == "fine" and "Speeding" in e["text"] and "£100" in e["text"] for e in s["events"]), "fine logged by hand")

    # page shortcut: Ctrl+Shift+F12 = Break/Rest (global hotkeys are Windows-only)
    page.evaluate("document.activeElement && document.activeElement.blur()")
    page.keyboard.press("Control+Shift+F12")
    page.wait_for_timeout(900)
    check(state()["tacho"]["recorded"] == "rest", "Ctrl+Shift+F12 on the sheet sets Break/Rest")

    # deliver
    page.click("[data-act=sa-deliver][data-run='1']")
    page.wait_for_selector("#modal:not([hidden])")
    page.fill("#dvDamage", "2")
    page.click("#mOk")
    page.wait_for_timeout(1000)
    j = state()["shift"]["jobs"][0]
    check(j["status"] == "delivered" and abs(j["delivered_cargo_damage"] - 0.02) < 1e-9 and j["revenue"] == 950, "✓ Delivered with damage and pay")
    page.wait_for_selector("#modal:not([hidden])", timeout=3000)  # drop-check reminder
    page.click("#mLater")
    page.screenshot(path=f"{OUT}/v13_sa_runsheet.png", full_page=True)

    # raw data tab on the live sheet
    check(page.locator("#modTabBtn:not([hidden])").count() == 1, "Mod data tab available on the live standalone sheet")
    page.click("nav#tabs button[data-tab=mod]")
    page.wait_for_timeout(300)
    page.fill("input[data-m='shift.truck_name']", "R500 V8")
    page.press("input[data-m='shift.truck_name']", "Tab")
    page.wait_for_timeout(800)
    check(state()["shift"]["truck_name"] == "R500 V8", "live data edit saved")

    # score
    page.click("nav#tabs button[data-tab=score]")
    page.wait_for_timeout(800)
    sc = page.inner_text("#tab-score")
    check("Not recorded" in sc and "out of 100" in sc and "1 fine" in sc, "Driver Score: damage not recorded, fines counted, overall score")
    page.screenshot(path=f"{OUT}/v13_sa_score.png", full_page=True)

    # settings: standalone options
    page.click("nav#tabs button[data-tab=settings]")
    page.wait_for_timeout(300)
    st = page.inner_text("#tab-settings")
    check("Tachograph clock" in st and "Quit ETS2 Tacho and More" in st and "Open the sheet when the app starts" in st, "standalone settings shown")

    # end of shift
    page.click("nav#tabs button[data-tab=check]")
    click_all_ok(page, ("vpost", "t0post"))
    page.click("nav#tabs button[data-tab=post]")
    draw(page, "post_sig")
    page.click("[data-act=sign-post]")
    page.wait_for_timeout(800)
    page.click("nav#tabs button[data-tab=tacho]")
    page.wait_for_timeout(400)
    page.click("#slot1"); page.wait_for_timeout(300)
    page.click("[data-tk=ok]"); page.wait_for_timeout(900)
    check(not state()["tacho"]["card_in"], "card withdrawn")
    page.click("nav#tabs button[data-tab=post]")
    page.click("[data-act=finish]")
    page.wait_for_selector("#modal:not([hidden])", timeout=4000)
    if "Finish shift" in page.inner_text("#mTitle"):
        page.click("#mOk"); page.wait_for_timeout(800)
        page.wait_for_selector("#modal:not([hidden])", timeout=4000)
    cont = state()["tacho"]["cont_drive_min"]
    page.click("#mLater")  # I'll find a place to rest
    page.wait_for_timeout(800)
    check(state()["shift"] is None and state()["tacho"]["cont_drive_min"] >= cont > 0, "filed; 'find a place to rest' keeps the hours")
    hist = json.loads(get(SA, "/api/history"))["items"]
    check(len(hist) == 1 and hist[0]["from"] == "Hull Depot" and hist[0]["to"] == "York DC" and hist[0]["cargo"] == "Frozen chips", f"history row ({hist[0] if hist else None})")
    check(not errors, f"no page errors {errors[:3]}")

    # quit from Settings
    page.click("nav#tabs button[data-tab=settings]")
    page.wait_for_timeout(300)
    page.click("[data-act=quit-app]")
    page.wait_for_selector("#modal:not([hidden])")
    page.click("#mOk")
    try:
        app.wait(timeout=10)
        quit_ok = True
    except subprocess.TimeoutExpired:
        quit_ok = False
    check(quit_ok and "Saving and closing" in open(f"{OUT}/standalone.log").read(), "Quit stops the app")
    b.close()

app = start_app(f"{ROOT}/build/linux/ets2-tacho-and-more-standalone", SA_DATA, "standalone.log")
wait_up(SA)
s = state()
check(s["shift"] is None and not s["tacho"]["card_in"] and s["tacho"]["cont_drive_min"] >= cont, "tachograph state kept after a restart")
app.terminate(); app.wait(timeout=10)

# ====================================================================== launcher
shutil.rmtree(L_DATA, ignore_errors=True)
os.makedirs(f"{L_DATA}/runs")
shutil.copy(f"{ROOT}/test/fixtures/v1_archive.json", f"{L_DATA}/runs/20261209-223528.json")
open(f"{L_DATA}/history.tsv", "w").write("20261209-223528\t2026-12-09 22:35:28\tdelivered\t1\tBirmingham\tLeeds\tChilled Food\tWX76 XXK\t180.0\n")
launcher = start_app(f"{ROOT}/build/linux/ets2-tacho-and-more-launcher", L_DATA, "launcher.log")
LB = "http://127.0.0.1:31390"
check(wait_up(LB), "launcher (game not running) serves a read-only view on 31390")
s = state(LB)
check(s["app"] == "offline", "offline viewer mode")
try:
    post(LB, "/api/tacho/mode/drive")
    refused = False
except urllib.error.HTTPError as e:
    refused = e.code == 409
check(refused, "the live tachograph can't be changed while the game is off")
with sync_playwright() as pw:
    b = pw.chromium.launch()
    page = b.new_page(viewport={"width": 1400, "height": 900})
    page.goto(LB + "/")
    page.wait_for_timeout(1500)
    check("isn't running" in page.inner_text("#banners") and page.locator("#banners [data-act=launch-game]").count() == 1, "banner: game not running + Start the game button")
    page.click("nav#tabs button[data-tab=history]")
    page.wait_for_selector("#tab-history [data-view]")
    check("Birmingham" in page.inner_text("#tab-history"), "History works in the read-only view")
    page.screenshot(path=f"{OUT}/v13_launcher_offline.png")
    # the game starts -> page moves to the game's sheet, launcher exits
    harness = subprocess.Popen([f"{ROOT}/build/linux/harness", f"{ROOT}/build/linux/ets2_tacho_and_more.so"], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                               stderr=open(f"{OUT}/launcher_game.log", "w"), text=True,
                               env=dict(os.environ, RUNSHEET_DATA_DIR=L_DATA, RUNSHEET_GAME_DIR="/tmp/rs-game", RUNSHEET_NO_LAUNCH="1"))
    STARTED.append(harness)
    harness.stdout.readline()
    moved = False
    for _ in range(40):
        page.wait_for_timeout(250)
        if page.url.startswith("http://127.0.0.1:31377"):
            moved = True
            break
    check(moved, f"page switched to the game's sheet when the game started ({page.url})")
    try:
        launcher.wait(timeout=15)
        exited = launcher.returncode == 0
    except subprocess.TimeoutExpired:
        exited = False
    check(exited and "handing over" in open(f"{OUT}/launcher.log").read(), "launcher handed over and closed")
    b.close()
    harness.stdin.write("quit\n"); harness.stdin.flush(); harness.wait(timeout=10)

print("\nFAILED:", check.failed) if check.failed else print("\nALL PASSED")
sys.exit(1 if check.failed else 0)
