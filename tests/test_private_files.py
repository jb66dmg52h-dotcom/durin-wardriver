"""Check disposable path names against repository rules without reading any SD files."""
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[1]
private = {
    "wifi_ssid.txt", "wifi_password.txt", "wdg_api_key.txt", "ADV_CFG.TXT",
    "wifi_password.txt.tmp", "wdg_api_key.txt.tmp", "ADV_CFG.TXT.TMP",
    "CL00000001.CSV", "MESH_001.MCL", "MESH_001.WDG", "N1_example.ACK",
    "CL00000001.CSV.WDG", "MESH_001.MCL.WDG", "DURIN.WAL", "partitions.csv",
}
private |= {f"{name}.{suffix}" for name in ("wifi_ssid.txt", "wifi_password.txt",
                                             "wdg_api_key.txt", "ADV_CFG.TXT")
            for suffix in ("tmp", "new", "bak")}
private |= {f"DURIN{slot}{side}.TRP" for slot in range(4) for side in "AB"}
private |= {f"local/{name.lower()}" for name in private}
private |= {name.upper() for name in private}
private.add("firmware/adv-wardriver/private.CSV")
public = {"firmware/adv-wardriver/partitions.csv", "firmware/node-c5/partitions.csv",
          "firmware/adv-wardriver/src/config.h", "tools/python-lock.txt"}
for ignorecase in ("true", "false"):
    result = subprocess.run(
        ["git", "-c", f"core.ignorecase={ignorecase}", "-c", "core.excludesFile=",
         "check-ignore", "--no-index", "-z", "--stdin"],
        cwd=root, text=True, check=True, capture_output=True,
        input="\0".join(sorted(public | private)) + "\0",
    )
    ignored = set(result.stdout.rstrip("\0").split("\0"))
    if ignored != private:
        raise SystemExit(f"Unexpected ignore rules with ignorecase={ignorecase}: {ignored ^ private}")
print("SD privacy and build manifest paths: PASS")
