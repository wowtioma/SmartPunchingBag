import json, secrets, sys, re
from getpass import getpass
from pathlib import Path
from urllib.request import Request, urlopen
from urllib.error import HTTPError

import os
ref = os.environ.get("SUPABASE_PROJECT_REF", "")
bot = os.environ.get("TELEGRAM_BOT_USERNAME", "").lstrip("@")
if not re.fullmatch(r"[a-z0-9-]+",ref) or not re.fullmatch(r"[a-zA-Z0-9_]+",bot):
    sys.exit("Set SUPABASE_PROJECT_REF and TELEGRAM_BOT_USERNAME")
base = f"https://api.supabase.com/v1/projects/{ref}/"
root = Path(__file__).parent
def read(name):
    return (root/name).read_text(encoding="utf-8-sig")

def call(path, body=None, mime="application/json"):
    tg = path.startswith("https://api.telegram.org/")
    headers = {"Content-Type": mime, "User-Agent":"SmartPunchBag/1"}
    if not tg:
        headers["Authorization"] = "Bearer "+pat
    if body is not None and not isinstance(body,bytes):
        body = json.dumps(body).encode()
    print(path.split("/")[-1] if tg else path, flush=True)
    with urlopen(Request(path if tg else base+path,body,headers),timeout=90) as r:
        return json.loads(r.read() or b"null")

def sql(query):
    return call("database/query",{"query":query})

def deploy():
    token=getpass("BotFather token: ").strip()
    if not re.fullmatch(r"[0-9]+:[A-Za-z0-9_-]+",token):
        sys.exit("Invalid Telegram token")
    api="https://api.telegram.org/bot"+token+"/"
    if call(api+"getMe")["result"]["username"].lower()!=bot.lower():
        sys.exit("Wrong bot")
    url=f"https://{ref}.supabase.co/functions/v1/bag-bot"
    if call(api+"getWebhookInfo")["result"]["url"] not in ("",url):
        sys.exit("Another webhook is already active")
    sql(read("bot.sql"))
    hook=secrets.token_hex(32)
    push=secrets.token_hex(32)
    call("secrets",[dict(name=k,value=v) for k,v in
        dict(BAG_TOKEN=token,BAG_WEBHOOK=hook,BAG_PUSH=push).items()])
    b=secrets.token_hex(16)
    meta=json.dumps(dict(name="bag-bot",entrypoint_path="index.js",verify_jwt=False))
    form=(f'--{b}\r\nContent-Disposition: form-data; name="metadata"\r\nContent-Type: application/json\r\n\r\n{meta}\r\n'
          f'--{b}\r\nContent-Disposition: form-data; name="file"; filename="index.js"\r\nContent-Type: application/javascript\r\n\r\n'
          +read("index.js")+f'\r\n--{b}--\r\n')
    call("functions/deploy?slug=bag-bot",form.encode(),"multipart/form-data; boundary="+b)
    sql(read("notify.sql.in").replace("__REF__",ref).replace("__HOOK__",push))
    call(api+"setWebhook",dict(url=url,secret_token=hook,allowed_updates=["message"]))
    if call(api+"getWebhookInfo")["result"]["url"]!=url:
        sys.exit("Webhook check failed")
    print("Webhook registered. Test /start in Telegram.")

if __name__=="__main__":
    pat=getpass("Supabase personal access token (sbp_): ").strip()
    if not pat.startswith("sbp_"):
        sys.exit("Expected personal access token")
    try:
        if "--invite" not in sys.argv:
            deploy()
        while True:
            uid=input("Card UID or Enter to exit: ").upper().replace(" ","")
            if not uid:
                break
            if re.fullmatch("[0-9A-F]{8}(?:[0-9A-F]{6}){0,2}",uid):
                code=sql(f"select bag_private.invite('{uid}') as code")[0]["code"]
                print("https://t.me/"+bot+"?start="+code if code else "Unknown or already linked")
    except HTTPError as e:
        sys.exit(f"HTTP {e.code} at the last step. Do not share tokens.")
    except Exception as e:
        sys.exit(type(e).__name__+" at the last step")
