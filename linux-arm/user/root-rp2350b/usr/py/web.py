# PC のブラウザーから開ける Web サーバー。python /usr/py/web.py で始め、http://192.168.7.1:8080/ を開く
# カラー LED の色を変え、ボタン (GP16) を押した回数を出す。サーバーとボタンの見張りは、asyncio で同時に動く
import asyncio, json

state = {"color": "off", "button": 0, "count": 0}

PAGE = """<!DOCTYPE html><html lang="ja"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Python の Web サーバー</title>
<style>body{font:18px/1.7 "Yu Gothic UI",Meiryo,sans-serif;max-width:600px;margin:0 auto;padding:24px 18px;background:#16261f;color:#fff}input{width:100%;height:72px;border:0;background:none;cursor:pointer}b{font-size:44px}</style>
<h1>Python が出しているページ</h1><p><label>LED の色 <input type="color" id="c" value="#0040ff"></label></p>
<p>ボタンを押した回数</p><b id="n">0</b><p id="s"></p>
<script>const g=i=>document.getElementById(i);
g('c').oninput=e=>fetch('/led?'+[1,3,5].map(i=>parseInt(e.target.value.substr(i,2),16)).join('-'));
setInterval(()=>fetch('/state').then(r=>r.json()).then(s=>{g('n').textContent=s.count;g('s').textContent=s.button?'いま押しています':''},()=>g('s').textContent='つながりません'),300)</script></html>"""


def led(cmd):
    with open("/dev/core1fw") as f:
        name = f.read().strip()
    if name != "led":                       # コア 1 に、カラー LED のプログラムを入れて起こす
        with open("/lib/core1/led.bin", "rb") as src, open("/dev/core1fw", "wb") as dst:
            dst.write(src.read())
    with open("/dev/core1", "w") as f:
        f.write(cmd + "\n")
    state["color"] = cmd


async def watch_button():
    try:
        with open("/sys/class/gpio/export", "w") as f:
            f.write("528")                  # GP16。Linux の番号は 512 + 16
    except OSError:
        pass                                # もう使えるようになっている
    while True:
        with open("/sys/class/gpio/gpio528/value") as f:
            now = f.read(1) == "0"          # 押すと 0 になる
        if now and not state["button"]:
            state["count"] += 1
        state["button"] = int(now)
        await asyncio.sleep_ms(30)


def answer(path):
    path, _, query = path.partition("?")
    if path == "/":
        return "200 OK", "text/html", PAGE
    if path == "/state":
        return "200 OK", "application/json", json.dumps(state)
    if path == "/led":
        try:
            r, g, b = [min(255, int(x)) for x in query.split("-")]
        except ValueError:
            return "400 Bad Request", "text/plain", "/led?255-0-0 のように書きます\n"
        led("fill %d %d %d" % (r, g, b))
        return "200 OK", "text/plain", "ok\n"
    return "404 Not Found", "text/plain", "ありません\n"


async def client(reader, writer):
    try:
        line = (await asyncio.wait_for(reader.readline(), 5)).decode().split()
        while (await asyncio.wait_for(reader.readline(), 5)).strip():
            pass                            # 見出しは使わない。空の行で終わる
        if len(line) == 3 and line[0] == "GET":
            code, kind, body = answer(line[1])
        else:
            code, kind, body = "405 Method Not Allowed", "text/plain", ""
        body = body.encode()
        writer.write(b"HTTP/1.0 %s\r\nContent-Type: %s; charset=utf-8\r\nContent-Length: %d\r\n\r\n" % (code.encode(), kind.encode(), len(body)))
        writer.write(body)
        await writer.drain()
    except (OSError, ValueError, asyncio.TimeoutError):
        pass                                # 相手が途中で切ったか、読めない要求。サーバーは続ける
    finally:
        writer.close()
        await writer.wait_closed()


async def main():
    led("off")
    await asyncio.start_server(client, "192.168.7.1", 8080)
    print("http://192.168.7.1:8080/ を開いてください。終わるときは Ctrl-C")
    await watch_button()


try:
    asyncio.run(main())
except KeyboardInterrupt:
    print("終わりました")
