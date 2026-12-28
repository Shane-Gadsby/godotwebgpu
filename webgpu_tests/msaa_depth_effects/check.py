# check.py <native.log> <web.log>: each effect must change the web picture as much as the native one, at every MSAA.
# WebGPU has no 2x or 8x, both are 4x there, so those web rows are held to the native 4x one.
import sys


def read(path):
    values = {}
    with open(path) as log:
        for line in log:
            part = line.split()
            if len(part) == 4 and part[0] == "M":
                values[(part[1], int(part[2]))] = float(part[3])
    return values


native, web = read(sys.argv[1]), read(sys.argv[2])
effects = sorted({effect for effect, _ in native})
failed = not effects or set(native) != set(web)
if failed:
    print("FAIL: the two runs did not report the same rows")
print(f"{'effect':<17} {'msaa':<6} {'native':>8} {'web':>8} {'web/nat':>8}")
for effect in effects:
    for msaa, name in enumerate(["off", "2x", "4x", "8x"]):
        same = 0 if msaa == 0 else 2
        n, w = native.get((effect, same)), web.get((effect, msaa))
        if n is None or w is None or n <= 0.0:
            failed = True
            print(f"FAIL: no value for {effect} {name}")
            continue
        # The effect does something natively (contact shadows only touch a few edges), and as much on the web.
        ok = n > 0.005 and 0.8 <= w / n <= 1.25
        failed = failed or not ok
        print(f"{effect:<17} {name:<6} {n:8.3f} {w:8.3f} {w / n:8.3f}  {'' if ok else 'FAIL'}")
print("MSAA_DEPTH_EFFECTS " + ("FAILED" if failed else "OK"))
sys.exit(1 if failed else 0)
