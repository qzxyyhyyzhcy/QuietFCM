"""Generate the stable KernelSU release assets, without publishing anything."""
from build import ROOT, STEM, plain
import hashlib, json, zipfile, re

base = "https://github.com/qzxyyhyyzhcy/QuietFCM/releases"
out = ROOT / "dist"
package = out / (STEM + "-KSU.zip")
with zipfile.ZipFile(package) as z:
    prop = z.read("module.prop")
    if z.testzip() or prop != plain("module/module.prop"):
        raise SystemExit("Rebuild the package first")
fields = dict(line.split("=", 1) for line in prop.decode().splitlines())
tag = STEM.removeprefix("QuietFCM-")
code = int(fields["versionCode"])
version = fields["version"]
notes = plain("CHANGELOG.md")
if not (re.fullmatch(r"v\d+\.\d+\.\d+", tag) and code > 0
        and version == f"{tag} ({code})" and version.encode() in notes.splitlines()[0]
        and fields["id"] == "quiet_fcm"
        and fields["updateJson"] == base + "/latest/download/update.json"):
    raise SystemExit("Invalid release metadata")
download = f"{base}/download/{tag}/"
feed = dict(version=version, versionCode=code, zipUrl=download + package.name,
            changelog=download + "CHANGELOG.md")
(out / "update.json").write_bytes((json.dumps(feed, indent=2) + "\n").encode())
(out / "CHANGELOG.md").write_bytes(notes)
assets = (package, out / "update.json", out / "CHANGELOG.md")
checks = "".join(hashlib.sha256(p.read_bytes()).hexdigest() + "  " + p.name + "\n" for p in assets)
(out / "SHA256SUMS").write_bytes(checks.encode())
print(checks)
