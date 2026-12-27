"""Fast source checks. Read-only, offline, no third-party Python dependencies."""
from pathlib import Path
import base64
import hashlib
import json
import re

ROOT = Path(__file__).resolve().parents[1]


def require(condition, message):
    if not condition:
        raise SystemExit(message)


def main():
    for name in ("README.md", "README.zh-CN.md", "NOTICE", "LICENSE", "THIRD_PARTY.md",
                 "LICENSES/pico-MIT.txt", "LICENSES/course-MIT.txt", "web/index.html"):
        require((ROOT / name).is_file(), "Missing " + name)
    manifest = json.loads((ROOT / "Otto-Connect/manifest.json").read_bytes())
    require(manifest["manifest_version"] == 3, "Expected MV3")
    require(set(manifest["permissions"]) == {"scripting", "activeTab", "tabCapture"},
            "Review extension permissions")
    require(not any(k in manifest for k in ("host_permissions", "content_scripts", "externally_connectable")),
            "Review extension scope")
    pub = base64.b64decode(manifest["key"], validate=True)
    identity = "".join(chr(97 + int(x, 16)) for x in hashlib.sha256(pub).hexdigest()[:32])
    sketch = ROOT / "firmware/OttoBody"
    require(("chrome-extension://" + identity) in (sketch / "browser10.h").read_text(encoding="utf-8"),
            "The unpacked extension ID does not match the firmware")
    for source in sketch.glob("*"):
        if source.suffix not in {".h", ".cpp", ".ino"}:
            continue
        for header in re.findall(r'(?m)^#include "([^"]+)"', source.read_text(encoding="utf-8")):
            require((sketch / header).is_file(), "Missing local include " + header)
    docs = list(ROOT.glob("*.md")) + list((ROOT / "docs").glob("*.md"))
    for doc in docs:
        for target in re.findall(r"\]\(([^)]+)\)", doc.read_text(encoding="utf-8")):
            if target.startswith(("http://", "https://", "#")):
                continue
            path = (doc.parent / target.split("#")[0]).resolve()
            require(path.is_relative_to(ROOT) and path.exists(), f"Missing local link in {doc.name}")
    print("PASS permissions, browser identity, firmware headers, notices and local documentation links")


if __name__ == "__main__":
    main()
