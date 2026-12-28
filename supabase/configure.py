"""Generate local device credentials and the SQL for this particular board."""
import argparse
import getpass
import hashlib
import json
import re
import secrets
from pathlib import Path

root = Path(__file__).resolve().parents[1]
config_file = root / "supabase" / "device.local.json"
parser = argparse.ArgumentParser()
parser.add_argument("--init", action="store_true", help="prepare SQL before entering network settings")
parser.add_argument("--wifi", metavar="SSID", help="update only the Wi-Fi network and prompt for its password")
args = parser.parse_args()
if config_file.exists():
    settings = json.loads(config_file.read_text(encoding="utf-8"))
else:
    settings = dict(token=secrets.token_hex(32), url="", key="", ssid="", password="")
if args.wifi and (not settings["url"] or not settings["key"]):
    parser.error("Configure the Supabase project first")
if not args.init and not args.wifi:
    while True:
        address = input("Project URL (https://...supabase.co): ").strip().rstrip("/")
        project = re.fullmatch(r"https://([a-z0-9-]+)\.supabase\.co(?:/rest/v1)?", address)
        if not project:
            project = re.fullmatch(r"https://supabase\.com/dashboard/project/([a-z0-9-]+)(?:/[^?#]*)?", address)
        if project:
            url = f"https://{project[1]}.supabase.co"
            break
        print("Проверь адрес проекта. На главной странице проекта нажми Copy рядом с https://…supabase.co.")
    while True:
        key = getpass.getpass("Publishable key (sb_publishable_...): ").strip()
        if re.fullmatch(r"sb_publishable_[A-Za-z0-9_-]+", key):
            break
        print("Проверь ключ. В Settings > API Keys скопируй значение Publishable key целиком.")
    settings.update(url=url, key=key)
if not args.init:
    ssid = args.wifi or input("Wi-Fi SSID: ")
    password = getpass.getpass("Wi-Fi password: ")
    if not 1 <= len(ssid.encode()) <= 32 or len(password.encode()) > 63:
        parser.error("Invalid Wi-Fi SSID or password length")
    settings.update(ssid=ssid, password=password)
config_file.write_text(json.dumps(settings, ensure_ascii=False), encoding="utf-8")
template = (root / "supabase/setup.sql.in").read_text(encoding="utf-8")
digest = hashlib.sha256(settings["token"].encode()).hexdigest()
(root / "supabase/setup.sql").write_text(template.replace("__TOKEN_HASH__", digest), encoding="utf-8")
header = "#pragma once\n" + "".join(
    f"static constexpr char bag_{k}[] = {json.dumps(v, ensure_ascii=False)};\n"
    for k, v in settings.items()
)
(root / "main/device_config.local.h").write_text(header, encoding="utf-8")
print("Ready: supabase/setup.sql and main/device_config.local.h")
