#!/usr/bin/env python3
"""Drive core3client against a Core3 server. Test accounts only.

By default it logs in to the local test server (WSL) as the QA account. Environment
variables point it at another server and account (the live server's test account):
  QA_LOGIN_HOST   login server address (default 127.0.0.1)
  QA_LOGIN_PORT   login server port (default 44453)
  QA_USERNAME     account name (default qa)
  QA_PWFILE       file holding the account's password (default ~/swg-test/.qa-password,
                  created with a random password when missing). Never in git.
  QA_TAG          a name for this target: its own work folder, events log and options
                  file (~/swg-test/qa-TAG...), so runs against two servers do not mix

qa.py create NAME PROFESSION          create a character on the qa account
qa.py session NAME < steps.txt        log NAME in, run steps, log out

Steps, one per line:
  {"cmd":...}       a control command sent to the client (see ControlChannel.h)
  wait N            wait N seconds, printing events
  until TEXT N      wait up to N seconds for an event line containing TEXT
  find TEXT         remember the id of an object whose name contains TEXT (used as FOUND)
  talk TEXT / choose TEXT   start a conversation with an NPC, pick an option
  sui TEXT          answer the newest SUI list: the row containing TEXT, OK
  suiok / suicancel press OK (no row) or Cancel on the newest SUI page
  # comment
"""
import json, os, re, subprocess, sys, threading, time, queue

HOME = os.path.expanduser("~")
CLIENT = HOME + "/magaoidh-swg/swgemu-Core3/MMOCoreORB/bin/core3client"
SUFFIX = "-" + os.environ["QA_TAG"] if os.environ.get("QA_TAG") else ""
PWFILE = os.path.expanduser(os.environ.get("QA_PWFILE", HOME + "/swg-test/.qa-password"))
LOG = HOME + "/swg-test/qa" + SUFFIX + "-events.log"
WORK = HOME + "/swg-test/qa" + SUFFIX
os.makedirs(WORK + "/log", exist_ok=True)

if not os.path.exists(PWFILE):
    with open(PWFILE, "w") as f:
        f.write(os.urandom(12).hex())
    os.chmod(PWFILE, 0o600)
PASSWORD = open(PWFILE).read().strip()

BASE = [CLIENT, "--username", os.environ.get("QA_USERNAME", "qa"), "--password", PASSWORD,
        "--login-host", os.environ.get("QA_LOGIN_HOST", "127.0.0.1"),
        "--login-port", os.environ.get("QA_LOGIN_PORT", "44453"), "--log-level", "warning"]

QUIET = ("getTemplate", "\"event\":\"objectAppeared\"", "\"event\":\"moved\"", "\"event\":\"objectMoved\"", "heartbeat")

def show(line):
    if any(q in line for q in QUIET):
        return
    print(line[:400], flush=True)
    with open(LOG, "a") as f:
        f.write(line + "\n")

def create(name, profession):
    args = BASE + ["--create-character", "--char-name", name, "--char-profession", profession]
    try:
        p = subprocess.run(args, capture_output=True, text=True, timeout=180, cwd=WORK)
    except subprocess.TimeoutExpired as e:
        # The exception's text holds the command line, password included: print only the output.
        out = ((e.stdout or b"").decode(errors="replace") + (e.stderr or b"").decode(errors="replace"))
        print(out.replace(PASSWORD, "***")[-3000:])
        print("timed out after 180 s")
        sys.exit(1)
    out = (p.stdout + p.stderr).replace(PASSWORD, "***")
    print(out[-3000:])
    print("exit", p.returncode)

def session(name, steps):
    args = BASE + ["--json-events", "--control-stdin"]
    env = dict(os.environ)
    p = subprocess.Popen(args + [], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                         stderr=subprocess.STDOUT, text=True, bufsize=1, env=env,
                         cwd=WORK)
    # characterFirstname through the options file is cleaner, but the flag works too.
    events = queue.Queue()
    def reader():
        for line in p.stdout:
            line = line.rstrip("\n").replace(PASSWORD, "***")
            events.put(line)
        events.put(None)
    threading.Thread(target=reader, daemon=True).start()

    seen = []
    found = {}
    def pump(seconds, needle=None):
        end = time.time() + seconds
        while time.time() < end:
            try:
                line = events.get(timeout=max(0.05, end - time.time()))
            except queue.Empty:
                break
            if line is None:
                print("client exited", p.poll(), flush=True)
                return False
            seen.append(line)
            show(line)
            if needle and needle in line:
                return True
        return needle is None

    if not pump(60, "\"zonedIn\"") and not pump(30, "zoned"):
        print("did not see zone-in; continuing anyway", flush=True)
    for raw in steps:
        step = raw.strip()
        if not step or step.startswith("#"):
            continue
        print(">>", step, flush=True)
        if step.startswith("wait "):
            pump(float(step.split()[1]))
        elif step.startswith("find "):
            text = step[5:].strip().lower()
            hit = None
            for line in reversed(seen):
                if ("objectAppeared" in line or "objectAdded" in line) and text in line.lower():
                    try:
                        hit = json.loads(line).get("id")
                    except Exception:
                        pass
                    if hit:
                        break
            found["found"] = str(hit) if hit else ""
            print("found", text, "->", hit, flush=True)
        elif step.startswith("talk "):
            text = step[5:].strip().lower()
            ids = []
            for line in seen:
                if ("objectAppeared" in line or "objectAdded" in line) and text in line.lower():
                    try:
                        oid = json.loads(line).get("id")
                    except Exception:
                        oid = None
                    if oid and oid not in ids:
                        ids.append(oid)
            started = None
            for oid in ids:
                mark = len(seen)
                p.stdin.write(json.dumps({"cmd": "command", "name": "npcconversationstart", "target": str(oid), "id": "talk"}) + chr(10))
                p.stdin.flush()
                pump(2.5)
                if any("conversationStarted" in l for l in seen[mark:]):
                    started = oid
                    break
            print("talk", text, "candidates", ids, "->", started, flush=True)
        elif step.startswith("choose "):
            text = step[7:].strip().lower()
            index = None
            for line in reversed(seen):
                if "conversationOptions" in line:
                    opts = json.loads(line).get("options", [])
                    for i, o in enumerate(opts):
                        if text in o.lower():
                            index = i
                            break
                    break
            print("choose", text, "->", index, flush=True)
            if index is not None:
                p.stdin.write(json.dumps({"cmd": "command", "name": "npcconversationselect", "args": str(index), "id": "ch"}) + chr(10))
                p.stdin.flush()
                pump(2.5)
        elif step.startswith("sui ") or step in ("suiok", "suicancel"):
            page = None
            for line in reversed(seen):
                if '"suiPage"' in line:
                    page = json.loads(line)
                    break
            if page is None:
                print("!! no SUI page", flush=True)
                continue
            if step == "suicancel":
                reply = {"cmd": "suiReply", "pageId": page["pageId"], "event": 1, "args": []}
            elif step == "suiok":
                reply = {"cmd": "suiReply", "pageId": page["pageId"], "event": 0, "args": ["-1"]}
            else:
                text = step[4:].strip().lower()
                index = None
                for t in page.get("texts", []):
                    m = re.match(r"List\.dataList\.(\d+)$", t.get("path", ""))
                    if m and text in t.get("text", "").lower():
                        index = int(m.group(1))
                        break
                print("sui", text, "->", index, flush=True)
                if index is None:
                    continue
                reply = {"cmd": "suiReply", "pageId": page["pageId"], "event": 0, "args": [str(index)]}
            p.stdin.write(json.dumps(reply) + chr(10))
            p.stdin.flush()
            pump(2.5)
        elif step.startswith("until "):
            _, text, secs = step.split(" ", 2)
            if not pump(float(secs), text):
                print("!! timed out waiting for", text, flush=True)
        else:
            p.stdin.write(step.replace("FOUND", found.get("found", "")) + "\n")
            p.stdin.flush()
            pump(1.5)
    try:
        p.stdin.write('{"cmd":"logout"}\n'); p.stdin.flush()
    except BrokenPipeError:
        pass
    pump(40)
    p.terminate()

if __name__ == "__main__":
    if sys.argv[1] == "create":
        create(sys.argv[2], sys.argv[3])
    elif sys.argv[1] == "session":
        name = sys.argv[2]
        steps = sys.stdin.read().splitlines()
        # The character is picked by first name through the options file.
        opts = HOME + "/swg-test/qa" + SUFFIX + "-opts.json"
        json.dump({"characterFirstname": name, "logoutMode": "safe", "world": {"events": True, "moveEventMs": 5000, "nearbyMoveEventMs": 60000}, "actions": [{"action": "zoneInCharacter"}, {"action": "stayConnected", "reconnect": False}]}, open(opts, "w"))
        BASE += ["--options-json", opts]
        session(name, steps)
