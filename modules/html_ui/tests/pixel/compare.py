"""Pixel harness comparator: results/godot/<fixture>.png against results/chrome/<fixture>.png.

    python3 compare.py [--chrome DIR] [--godot DIR] [--diff DIR] [--json] [fixture ...]

A pixel is "off" when any channel differs by more than the fixture's `channel` tolerance. A fixture passes when the share of off
pixels is at most its `off` tolerance (a fraction of all pixels) and the mean absolute difference is at most its `mean`
(of 255), and, when it has a `worst`, no pixel differs by more than that in any channel (for pictures that are a few flat pixels, where a
wrong arrow colour must not hide in a mean); both pictures are blurred by its `blur` (a radius in px, for text) first when it has one.
tolerances/<fixture>.json holds a fixture's numbers, one file each so that two branches never conflict. tolerances.json holds the shared ones: a
name ending in `*` is a prefix for every fixture that begins so; `default` applies to a fixture with no entry. Smooth scaling is where Chrome (Skia)
and Godot (a bilinear sampler) differ by a few levels along edges, so the smooth fixtures carry the looser numbers and the
nearest ones (pixelated, sprites) the strict ones. A difference image (off pixels in red over a faint copy of Chrome's) is
written to --diff for every fixture. A tolerance entry may carry a "region" [x0, y0, x1, y1]: only that part of both pictures is judged (the form
fixtures are a few small controls on a 400x300 page, where a share of the whole picture would hide a wrong control). Exit status 1 when any fixture fails, or has no picture on either side."""

import json
import os
import sys

import numpy as np
from PIL import Image, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))


def load(path):
    img = Image.open(path).convert("RGBA")
    # Flatten onto white, as a browser screenshot is: the fixtures have an opaque background anyway.
    bg = Image.new("RGBA", img.size, (255, 255, 255, 255))
    return np.asarray(Image.alpha_composite(bg, img).convert("RGB"), dtype=np.int16)


def load_tolerances(renderer=None):
    with open(os.path.join(HERE, "tolerances.json")) as f:
        tol = json.load(f)
    folder = os.path.join(HERE, "tolerances")
    for name in sorted(os.listdir(folder)):
        if name.endswith(".json"):
            with open(os.path.join(folder, name)) as f:
                tol[name[:-5]] = json.load(f)
    # --renderer mobile|gl_compatibility (task 619): tolerances_<renderer>.json holds the overrides that renderer is judged by (a fixture
    # name or a `prefix*`, as in tolerances.json), laid over what the shared numbers say; the file says why each one differs.
    if renderer:
        path = os.path.join(HERE, f"tolerances_{renderer}.json")
        if os.path.exists(path):
            with open(path) as f:
                over = json.load(f)
            for key, val in over.items():
                if key == "_known":
                    tol.setdefault("_known", {}).update(val)
                    continue
                if key.startswith("_"):
                    continue
                tol[key] = {**tol.get(key, {}), **val} if key != "default" else {**tol["default"], **val}
    return tol


def blurred(a, radius):
    # Text is drawn by two rasterisers (Skia, FreeType) that agree on where glyphs are and not on how their edges fall: a fixture with a
    # `blur` tolerance compares both pictures softened by it, so only ink in another place counts.
    img = Image.fromarray(a.astype(np.uint8)).filter(ImageFilter.GaussianBlur(radius))
    return np.asarray(img, dtype=np.int16)


def main(argv):
    chrome_dir = os.path.join(HERE, "results", "chrome")
    godot_dir = os.path.join(HERE, "results", "godot")
    diff_dir = os.path.join(HERE, "results", "diff")
    as_json = False
    renderer = None
    names = []
    i = 0
    while i < len(argv):
        a = argv[i]
        if a == "--chrome":
            i += 1
            chrome_dir = argv[i]
        elif a == "--godot":
            i += 1
            godot_dir = argv[i]
        elif a == "--renderer":
            i += 1
            renderer = argv[i]
        elif a == "--diff":
            i += 1
            diff_dir = argv[i]
        elif a == "--json":
            as_json = True
        else:
            names.append(a.removesuffix(".html").removesuffix(".png"))
        i += 1
    tol = load_tolerances(renderer)
    known = tol.pop("_known", {})
    if not names:
        names = sorted(n[:-5] for n in os.listdir(os.path.join(HERE, "fixtures")) if n.endswith(".html"))
    os.makedirs(diff_dir, exist_ok=True)
    results = []
    failed = 0
    for n in names:
        t = dict(tol["default"])
        for key in tol:
            if key.endswith("*") and n.startswith(key[:-1]):  # "sb_*": every fixture with that prefix
                t.update(tol[key])
        t.update(tol.get(n, {}))
        cp = os.path.join(chrome_dir, n + ".png")
        gp = os.path.join(godot_dir, n + ".png")
        if not (os.path.exists(cp) and os.path.exists(gp)):
            results.append({
                "fixture": n,
                "pass": False,
                "error": "missing picture (%s)" % ("chrome" if not os.path.exists(cp) else "godot"),
            })
            failed += 1
            continue
        c, g = load(cp), load(gp)
        if t.get("blur"):
            c, g = blurred(c, t["blur"]), blurred(g, t["blur"])
        if c.shape != g.shape:
            results.append({"fixture": n, "pass": False, "error": f"size {c.shape[:2]} vs {g.shape[:2]}"})
            failed += 1
            continue
        region = t.get(
            "region"
        )  # [x0, y0, x1, y1]: judge this part of the picture only (a fixture that is a few small controls on a large page)
        if region:
            x0, y0, x1, y1 = region
            c, g = c[y0:y1, x0:x1], g[y0:y1, x0:x1]
        d = np.abs(c - g).max(axis=2)
        off = d > t["channel"]
        off_share = float(off.mean())
        mean = float(np.abs(c - g).mean())
        # "worst": the largest difference any channel of any pixel may have (for pictures that are a few flat pixels: a bar's arrow, drawn in
        # one colour or another, must not hide in a mean).
        ok = off_share <= t["off"] and mean <= t["mean"] and int(d.max()) <= t.get("worst", 255)
        # "_known": {fixture: why}: a difference that is a defect found and not yet fixed (a board task says where). It is listed, not failed;
        # and when the fixture passes again the entry is a failure of its own: it has to come out.
        reason = known.get(n)
        status = None
        if reason is not None:
            if ok:
                ok = False
                status = "STALE"
            else:
                ok = True
                status = "KNOWN"
        failed += 0 if ok else 1
        results.append({
            "fixture": n,
            "pass": ok,
            "status": status,
            "reason": reason,
            "off": round(off_share, 5),
            "mean": round(mean, 4),
            "max": int(d.max()),
            "tolerance": t,
        })
        vis = (c * 0.35 + 255 * 0.65).astype(np.uint8)
        vis[off] = (255, 0, 0)
        Image.fromarray(vis).save(os.path.join(diff_dir, n + ".png"))
    if as_json:
        print(json.dumps(results, indent=1))
    else:
        for r in results:
            if "error" in r:
                print("FAIL {}  {}".format(r["fixture"], r["error"]))
            else:
                verdict = r.get("status") or ("PASS" if r["pass"] else "FAIL")
                tol_r = r["tolerance"]
                print(
                    f"{verdict} {r['fixture']}  off {r['off'] * 100:.3f}% (max {tol_r['off'] * 100:.3f}%)"
                    f"  mean {r['mean']:.3f} (max {tol_r['mean']:.3f})  worst channel diff {r['max']}"
                )
        for r in results:
            if r.get("status") == "KNOWN":
                print(f"  known: {r['fixture']}: {r['reason']}")
            elif r.get("status") == "STALE":
                print(f'  {r["fixture"]} passes now: take it out of "_known" ({r["reason"]})')
        print(f"{len(results) - failed}/{len(results)} fixtures within tolerance")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
