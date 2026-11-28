# QEMU HMP monitor helper: send commands, take screendumps
# (HMP splits arguments on spaces, so all paths used here are space-free)
import socket, sys, time, os, shutil
from PIL import Image

HMP_PORT = 4445
TMP = r"C:\na_vm_tmp"

def hmp(cmd, wait=0.4):
    import socket, time
    last = None
    for attempt in range(4):
        try:
            s = socket.create_connection(("127.0.0.1", HMP_PORT), timeout=5)
            s.settimeout(2)
            try:
                s.recv(4096)
            except Exception:
                pass
            s.sendall((cmd + "\n").encode())
            time.sleep(wait)
            try:
                while True:
                    d = s.recv(4096)
                    if not d:
                        break
            except Exception:
                pass
            s.close()
            return ""
        except Exception as e:
            last = e
            time.sleep(0.25 * (attempt + 1))
    raise last


def dump(png):
    os.makedirs(TMP, exist_ok=True)
    ppm = os.path.join(TMP, "screen.ppm")
    if os.path.exists(ppm):
        os.remove(ppm)
    hmp("screendump " + ppm.replace("\\", "/"), 1.2)
    time.sleep(0.8)
    if not os.path.exists(ppm):
        print("ERROR: screendump failed"); return False
    Image.open(ppm).save(png)
    print("saved", png)
    return True

KEYMAP = {
    " ": "spc", "\n": "ret", "-": "minus", ">": "shift-dot", ".": "dot",
    "/": "slash", ",": "comma", ";": "semicolon", "'": "apostrophe",
    ":": "shift-semicolon", "_": "shift-minus", "=": "equal", "?": "shift-slash",
    "!": "shift-1", "@": "shift-2", "#": "shift-3", "&": "shift-7", "*": "shift-8",
}

def type_text(text):
    for ch in text:
        k = KEYMAP.get(ch, ch)
        hmp("sendkey " + k, 0.12)

if __name__ == "__main__":
    outdir = sys.argv[1] if len(sys.argv) > 1 else r"C:\na_vm_tmp"
    action = sys.argv[2] if len(sys.argv) > 2 else "dump"
    if action == "dump":
        dump(os.path.join(outdir, "screen.png"))
    elif action == "type":
        type_text(sys.argv[3])
    elif action == "cmd":
        type_text(sys.argv[3] + "\n")
        time.sleep(0.8)
        dump(os.path.join(outdir, sys.argv[4] if len(sys.argv) > 4 else "screen.png"))
    elif action == "key":
        hmp("sendkey " + sys.argv[3], 0.2)
