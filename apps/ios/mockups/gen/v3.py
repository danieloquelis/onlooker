# v3: v1's concept (glass, depth, 3D tiles) with one system: one tile family,
# one brand colour, status colours only for status.
import os
HERE = os.path.dirname(os.path.abspath(__file__))
import json
G = HERE + "/"
OUT = HERE + "/../project/"
ns = {"__file__": G + "lineicon.py"}; exec(open(G + "lineicon.py").read().split("kinds = list(P)")[0], ns); P = ns["P"]

T = dict(bg="#0A0A0F", ink="#FFFFFF", ink2="rgba(255,255,255,0.68)", ink3="rgba(255,255,255,0.45)",
         brand="#8B7CFF", live="#5BD69A", rec="#FF453A", warn="#FFB340")
FONT = "Outfit, system-ui, sans-serif"
TONES = {
  "brand": ("linear-gradient(155deg, #B4A9FF 0%, #7E6BFF 48%, #4F3BD6 100%)", "rgba(60,40,170,0.45)"),
  "glass": ("linear-gradient(155deg, rgba(255,255,255,0.30) 0%, rgba(255,255,255,0.10) 100%)", "rgba(0,0,0,0.30)"),
  "warn":  ("linear-gradient(155deg, #FFD27A 0%, #FFA526 50%, #E07800 100%)", "rgba(170,90,0,0.40)"),
}

# ---------- Tile3D: the one icon component ----------
kinds = list(P)
ifs = "\n".join(
  f'<sc-if value="{{{{is_{k}}}}}" hint-placeholder-val="{{{{ {"true" if k == "headset" else "false"} }}}}"><svg width="{{{{glyph}}}}" height="{{{{glyph}}}}" viewBox="0 0 24 24" fill="none" stroke="#FFFFFF" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true" style="position: relative; filter: drop-shadow(0 1px 1.5px rgba(0,0,0,0.35))">{P[k]}</svg></sc-if>'
  for k in kinds)
tone_js = json.dumps({k: {"bg": v[0], "shadow": v[1]} for k, v in TONES.items()})
tile_doc = f'''<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>Tile</title>
<script src="./support.js"></script>
</head>
<body>
<x-dc>
<helmet>
<style>
body{{margin:0}}
.sq{{corner-shape:squircle}}
</style>
</helmet>
<span style="position: relative; display: inline-flex; flex: none; width: {{{{px}}}}; height: {{{{px}}}}; filter: drop-shadow(0 {{{{drop}}}} {{{{shadow}}}})">
<span style="position: absolute; inset: 0; clip-path: path('{{{{clip}}}}'); background: {{{{bg}}}}; box-shadow: inset 0 1.5px 0 rgba(255,255,255,0.5), inset 0 -3px 8px rgba(0,0,0,0.22); -webkit-backdrop-filter: blur(20px); backdrop-filter: blur(20px); display: flex; align-items: center; justify-content: center">
<span style="position: absolute; left: 0; right: 0; top: 0; height: 50%; background: linear-gradient(180deg, rgba(255,255,255,0.26), rgba(255,255,255,0))"></span>
{ifs}
</span>
</span>
</x-dc>
<script type="text/x-dc" data-dc-script data-props='{{"kind":{{"editor":"enum","options":[{",".join(chr(34)+k+chr(34) for k in kinds)}],"default":"headset"}},"tone":{{"editor":"enum","options":["brand","glass","warn"],"default":"brand"}},"size":{{"editor":"int","default":96,"min":20,"max":256}},"$preview":{{"width":112,"height":112}}}}'>
// The app's one icon: a 3D squircle tile with a white line glyph.
// Tone says what it is: brand for what a screen is about, glass for list rows,
// warn for the tracking warning. Glyphs are the same family as LineIcon.
const TONES = {tone_js};
// A superellipse, |x|^5 + |y|^5 = 1: the continuous corner of iOS icons.
// Drawn as a path so it holds in every browser (corner-shape does not).
function squircle(size) {{
  const r = size / 2, n = 5, steps = 96, pts = [];
  for (let i = 0; i < steps; i++) {{
    const a = (i / steps) * Math.PI * 2, c = Math.cos(a), s = Math.sin(a);
    const x = r + r * Math.sign(c) * Math.pow(Math.abs(c), 2 / n);
    const y = r + r * Math.sign(s) * Math.pow(Math.abs(s), 2 / n);
    pts.push(x.toFixed(2) + ' ' + y.toFixed(2));
  }}
  return 'M' + pts.join(' L') + ' Z';
}}
class Component extends DCLogic {{
  renderVals() {{
    const kind = this.props.kind ?? 'headset';
    const size = Number(this.props.size ?? 96);
    const t = TONES[this.props.tone ?? 'brand'] || TONES.brand;
    return {{
      px: size + 'px', glyph: Math.round(size * 0.54), clip: squircle(size),
      bg: t.bg, shadow: t.shadow, drop: Math.round(size * 0.08) + 'px ' + Math.round(size * 0.12) + 'px',
      {", ".join(f"is_{k}: kind === '{k}'" for k in kinds)}
    }};
  }}
}}
</script>
</body>
</html>
'''
open(OUT + "Tile3D.dc.html", "w").write(tile_doc)

# ---------- helpers ----------
def page(title, body, script="class Component extends DCLogic {\n  renderVals() { return {}; }\n}", props='{"$preview":{"width":390,"height":844}}', w=390, h=844, css=""):
    return f'''<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>{title}</title>
<script src="./support.js"></script>
</head>
<body>
<x-dc>
<helmet>
<link href="https://fonts.googleapis.com/css2?family=Outfit:wght@400;500;600;700&amp;display=swap" rel="stylesheet">
<style>
body{{margin:0;background:{T["bg"]}}}
a{{color:#FFFFFF;text-decoration:none}}
.sq{{corner-shape:squircle}}
.glass{{background:rgba(40,40,48,0.38);-webkit-backdrop-filter:blur(30px) saturate(160%);backdrop-filter:blur(30px) saturate(160%);border:1px solid rgba(255,255,255,0.14);box-shadow:inset 0 1px 0 rgba(255,255,255,0.18),0 12px 30px rgba(0,0,0,0.28)}}
{css}
</style>
</helmet>
<div style="width: {w}px; height: {h}px; position: relative; overflow: hidden; background: {T["bg"]}; color: #FFFFFF; font-family: {FONT}">
{body}
</div>
</x-dc>
<script type="text/x-dc" data-dc-script data-props='{props}'>
{script}
</script>
</body>
</html>
'''
def tile(kind, size, tone="brand"):
    return f'<dc-import name="Tile3D" kind="{kind}" tone="{tone}" size="{{{{ {size} }}}}" hint-size="{size}px,{size}px"></dc-import>'
def glyph(kind, size=20, ink=None):
    a = f' ink="{ink}"' if ink else ""
    return f'<dc-import name="LineIcon" kind="{kind}" size="{{{{ {size} }}}}"{a} hint-size="{size}px,{size}px"></dc-import>'
def scene(blur=None, dim=None):
    if blur is None:
        return '<div style="position: absolute; inset: 0"><dc-import name="Scene" hint-size="390px,844px"></dc-import></div>'
    return f'<div style="position: absolute; inset: -60px; filter: blur({blur}px) brightness({dim}); transform: scale(1.1)"><dc-import name="Scene" hint-size="390px,844px"></dc-import></div>'
def dots(i):
    return '<div style="display: flex; gap: 6px" aria-label="Step %d of 3">%s</div>' % (i + 1, "".join(
        f'<span style="width: {20 if k == i else 6}px; height: 6px; border-radius: 3px; background: {"#FFFFFF" if k == i else "rgba(255,255,255,0.35)"}"></span>' for k in range(3)))
def primary(href, text, extra=""):
    return f'<a href="{href}" class="sq" style="width: 100%; height: 58px; border-radius: 24px; background: #FFFFFF; color: {T["bg"]}; display: flex; align-items: center; justify-content: center; font-size: 18px; font-weight: 600{extra}">{text}</a>'
def secondary(href, text, extra=""):
    return f'<a href="{href}" class="sq" style="width: 100%; height: 56px; border-radius: 22px; background: rgba(255,255,255,0.12); display: flex; align-items: center; justify-content: center; font-size: 17px; font-weight: 600{extra}">{text}</a>'
def circle(href, kind, label, size=44, isz=18):
    return f'<a href="{href}" aria-label="{label}" class="glass" style="width: {size}px; height: {size}px; border-radius: {size//2}px; display: flex; align-items: center; justify-content: center; flex: none">{glyph(kind, isz)}</a>'
def chip(text, extra=""):
    return f'<span class="glass" style="height: 30px; padding: 0 12px; border-radius: 15px; display: flex; align-items: center; font-size: 13px; font-weight: 600; font-variant-numeric: tabular-nums{extra}">{text}</span>'
def dot(c, px=8, glow=True):
    g = f"; box-shadow: 0 0 8px {c}" if glow else ""
    return f'<span style="width: {px}px; height: {px}px; border-radius: {px/2}px; background: {c}; flex: none{g}"></span>'
ALLOWED = f'<span style="height: 34px; padding: 0 12px; border-radius: 17px; background: rgba(91,214,154,0.16); color: {T["live"]}; display: flex; align-items: center; font-size: 14px; font-weight: 600">Allowed</span>'
def card(kind, title, sub, right="", tone="brand", dashed=False):
    style = "border: 1px dashed rgba(255,255,255,0.22)" if dashed else ""
    cls = "sq" if dashed else "glass sq"
    return f'''<div class="{cls}" style="padding: 14px 14px 14px 12px; border-radius: 28px; display: flex; align-items: center; gap: 14px; {style}">
  {tile(kind, 48, tone)}
  <div style="flex: 1; min-width: 0; display: flex; flex-direction: column; gap: 2px"><div style="font-size: 17px; font-weight: 600">{title}</div><div style="font-size: 14px; line-height: 19px; color: {T["ink2"]}">{sub}</div></div>
  {right}
</div>'''
def section(t):
    return f'<div style="padding-left: 6px; font-size: 13px; font-weight: 600; letter-spacing: 0.6px; color: rgba(255,255,255,0.55)">{t}</div>'
def list_rows(rows):
    out = []
    for i, (kind, label, val, chev) in enumerate(rows):
        b = "" if i == len(rows) - 1 else "; border-bottom: 1px solid rgba(255,255,255,0.08)"
        c = glyph("right", 14, T["ink3"]) if chev else ""
        out.append(f'<div style="height: 60px; padding: 0 16px 0 10px; display: flex; align-items: center; gap: 12px; font-size: 16px; font-weight: 500{b}">{tile(kind, 36, "glass")}<span style="flex: 1">{label}</span><span style="color: {T["ink2"]}">{val}</span>{c}</div>')
    return f'<div class="glass sq" style="border-radius: 26px; overflow: hidden; display: flex; flex-direction: column">{"".join(out)}</div>'

files = {}

files["V3Welcome"] = page("Welcome", f'''{scene(34, 0.42)}
<div style="position: absolute; top: 120px; left: 0; right: 0; height: 300px">
  <div style="position: absolute; left: 50%; top: 66px; margin-left: -80px">{tile("headset", 160)}</div>
  <div style="position: absolute; left: 40px; top: 186px; transform: rotate(-12deg)">{tile("camera", 76, "glass")}</div>
  <div style="position: absolute; right: 46px; top: 22px; transform: rotate(10deg)">{tile("network", 64, "glass")}</div>
  <div style="position: absolute; right: 64px; top: 226px; transform: rotate(-6deg)">{tile("video", 44, "glass")}</div>
</div>
<div style="position: absolute; top: 470px; left: 28px; right: 28px; display: flex; flex-direction: column; gap: 12px; text-align: center">
  <h1 style="margin: 0; font-size: 38px; font-weight: 700; letter-spacing: -1px; line-height: 42px">Film what the headset shows</h1>
  <p style="margin: 0; font-size: 17px; line-height: 24px; color: {T["ink2"]}">Point your phone at someone wearing a headset. What they see shows up in your video.</p>
</div>
<div style="position: absolute; top: 624px; left: 0; right: 0; display: flex; justify-content: center; gap: 8px">{chip("Free")}{chip("Open source")}{chip("No account")}</div>
<div style="position: absolute; left: 20px; right: 20px; bottom: 40px; display: flex; flex-direction: column; align-items: center; gap: 18px">
  {dots(0)}
  {primary("V3Permissions.dc.html", "Start")}
</div>''')

def perm_right(flag):
    return (f'<sc-if value="{{{{{flag}}}}}" hint-placeholder-val="{{{{ false }}}}">{ALLOWED}</sc-if>'
            f'<sc-if value="{{{{{flag}Ask}}}}" hint-placeholder-val="{{{{ true }}}}"><button type="button" onClick="{{{{allow_{flag}}}}}" style="height: 34px; padding: 0 16px; border: none; border-radius: 17px; background: #FFFFFF; color: {T["bg"]}; font: 600 14px {FONT}">Allow</button></sc-if>')
files["V3Permissions"] = page("Permissions", f'''{scene(40, 0.35)}
<div style="position: absolute; top: 72px; left: 24px; right: 24px; display: flex; flex-direction: column; gap: 8px">
  <h1 style="margin: 0; font-size: 34px; font-weight: 700; letter-spacing: -0.8px">Permissions</h1>
  <p style="margin: 0; font-size: 16px; color: {T["ink2"]}">iOS will ask you to confirm each one.</p>
</div>
<div style="position: absolute; top: 176px; left: 16px; right: 16px; display: flex; flex-direction: column; gap: 12px">
  {card("camera", "Camera", "For filming. Back camera only.", perm_right("camera"))}
  {card("network", "Local network", "To connect to the headset over Wi-Fi.", perm_right("network"))}
  {card("photos", "Photos", "Only if you save a video to Photos.", "", "glass", dashed=True)}
</div>
<div style="position: absolute; top: 500px; left: 16px; right: 16px">
  {card("shield", "Videos stay on your phone", "No account. Nothing is uploaded.", "", "glass")}
</div>
<div style="position: absolute; left: 20px; right: 20px; bottom: 40px; display: flex; flex-direction: column; align-items: center; gap: 18px">
  {dots(1)}
  <a href="V3Pair.dc.html" class="sq" style="width: 100%; height: 58px; border-radius: 24px; background: {{{{continueBg}}}}; color: {{{{continueFg}}}}; display: flex; align-items: center; justify-content: center; font-size: 18px; font-weight: 600">Continue</a>
</div>''', script=f'''class Component extends DCLogic {{
  constructor(props) {{ super(props); this.state = {{ camera: false, network: false }}; }}
  renderVals() {{
    const {{ camera, network }} = this.state;
    const ready = camera && network;
    return {{
      camera, network, cameraAsk: !camera, networkAsk: !network,
      allow_camera: () => this.setState({{ camera: true }}),
      allow_network: () => this.setState({{ network: true }}),
      continueBg: ready ? '#FFFFFF' : 'rgba(255,255,255,0.14)',
      continueFg: ready ? '{T["bg"]}' : 'rgba(255,255,255,0.55)',
    }};
  }}
}}''')

QR = open(OUT + "Pair.dc.html").read().split("data-dc-script")[1].split("\n", 1)[1].rsplit("</script>", 1)[0].strip()
QR = QR.replace("accent: this.props.accent ?? '#5BF29A'", f"accent: '{T['brand']}'")
files["V3Pair"] = page("Pair", f'''{scene(26, 0.5)}
<div style="position: absolute; top: 56px; left: 16px; right: 16px; display: flex; align-items: center; justify-content: space-between">
  {circle("V3Live.dc.html", "close", "Close")}
  {dots(2)}
  <span style="width: 44px"></span>
</div>
<div style="position: absolute; top: 128px; left: 24px; right: 24px; display: flex; flex-direction: column; align-items: center; gap: 14px; text-align: center">
  {tile("headset", 64)}
  <h1 style="margin: 0; font-size: 26px; font-weight: 600; letter-spacing: -0.5px; line-height: 30px">Look at this code with the headset</h1>
</div>
<div class="sq" style="position: absolute; left: 34px; top: 270px; width: 322px; height: 322px; border-radius: 44px; background: #FFFFFF; display: flex; align-items: center; justify-content: center; box-shadow: 0 0 0 8px rgba(255,255,255,0.12), 0 30px 60px rgba(0,0,0,0.45)">
  <svg width="294" height="294" viewBox="0 0 29 29" role="img" aria-label="Pairing code" shape-rendering="crispEdges"><path d="{{{{qrPath}}}}" fill="{T["bg"]}"></path></svg>
</div>
<div style="position: absolute; top: 620px; left: 0; right: 0; display: flex; flex-direction: column; align-items: center; gap: 12px">
  <a href="V3Live.dc.html" class="glass" style="height: 44px; padding: 0 18px 0 14px; border-radius: 22px; display: flex; align-items: center; gap: 12px">
    <span style="position: relative; width: 10px; height: 10px; flex: none">
      <span style="position: absolute; inset: 0; border-radius: 5px; background: {{{{accent}}}}; animation: ping 1.6s ease-out infinite"></span>
      <span style="position: absolute; inset: 0; border-radius: 5px; background: {{{{accent}}}}"></span>
    </span>
    <span style="font-size: 15px; font-weight: 500">Looking for the headset</span>
  </a>
  <span style="font-size: 14px; color: {T["ink2"]}">Phone and headset on the same Wi-Fi</span>
</div>''', script=QR, css="@keyframes ping{0%{transform:scale(1);opacity:.7}100%{transform:scale(2.6);opacity:0}}")

files["V3NoCamera"] = page("No camera access", f'''<div style="position: absolute; left: 50%; top: 200px; width: 300px; height: 300px; margin-left: -150px; border-radius: 150px; background: rgba(139,124,255,0.20); filter: blur(60px)"></div>
<div style="position: absolute; top: 214px; left: 32px; right: 32px; display: flex; flex-direction: column; align-items: center; gap: 14px; text-align: center">
  <div style="position: relative; width: 120px; height: 120px">
    {tile("camera", 120)}
    <span style="position: absolute; right: -8px; top: -8px; width: 34px; height: 34px; border-radius: 17px; background: {T["rec"]}; border: 3px solid {T["bg"]}; display: flex; align-items: center; justify-content: center">{glyph("close", 14)}</span>
  </div>
  <h1 style="margin: 8px 0 0; font-size: 30px; font-weight: 700; letter-spacing: -0.6px">No camera access</h1>
  <p style="margin: 0; font-size: 17px; line-height: 24px; color: {T["ink2"]}">Onlooker can't film without it. Turn it on in Settings.</p>
</div>
<div class="glass sq" style="position: absolute; left: 16px; right: 16px; top: 540px; padding: 14px 16px; border-radius: 24px; display: flex; flex-direction: column; gap: 10px">
  <div style="display: flex; align-items: center; gap: 10px; font-size: 15px"><span style="width: 24px; height: 24px; border-radius: 12px; background: rgba(255,255,255,0.14); display: flex; align-items: center; justify-content: center; font-size: 13px; font-weight: 700">1</span>Open Settings</div>
  <div style="display: flex; align-items: center; gap: 10px; font-size: 15px"><span style="width: 24px; height: 24px; border-radius: 12px; background: rgba(255,255,255,0.14); display: flex; align-items: center; justify-content: center; font-size: 13px; font-weight: 700">2</span>Turn on Camera</div>
</div>
<div style="position: absolute; left: 20px; right: 20px; bottom: 40px; display: flex; flex-direction: column; gap: 10px">
  {primary("V3Live.dc.html", "Open Settings")}
  <a href="V3Permissions.dc.html" style="height: 50px; display: flex; align-items: center; justify-content: center; font-size: 16px; font-weight: 600; color: rgba(255,255,255,0.75)">Not now</a>
</div>''')

REC_BTN = f'''<a href="V3Recording.dc.html" aria-label="Start recording" class="glass" style="width: 84px; height: 84px; border-radius: 42px; display: flex; align-items: center; justify-content: center">
  <span style="width: 64px; height: 64px; border-radius: 32px; background: radial-gradient(circle at 36% 30%, #FF8A80 0%, {T["rec"]} 50%, #C21A10 100%); box-shadow: inset 0 -3px 6px rgba(0,0,0,0.22), 0 4px 12px rgba(255,69,58,0.35)"></span>
</a>'''
files["V3Live"] = page("Camera", f'''{scene()}
<div style="position: absolute; top: 56px; left: 16px; right: 16px; display: flex; justify-content: space-between; align-items: center">
  <a href="V3Pair.dc.html" aria-label="Headset connected. Tap to pair again" class="glass" style="height: 44px; padding: 0 14px 0 6px; border-radius: 22px; display: flex; align-items: center; gap: 8px">
    {tile("headset", 32)}
    <span style="font-size: 15px; font-weight: 600">Headset</span>
    {dot(T["live"])}
    {glyph("down", 14, T["ink3"])}
  </a>
  <div class="glass" style="height: 44px; padding: 0 16px; border-radius: 22px; display: flex; align-items: center; gap: 10px; font-size: 15px; font-weight: 500; font-variant-numeric: tabular-nums">
    <span>30 fps</span><span style="width: 1px; height: 16px; background: rgba(255,255,255,0.25)"></span><span>61 ms</span>
  </div>
</div>
<div style="position: absolute; top: 710px; left: 32px; right: 32px; display: flex; align-items: center; justify-content: space-between">
  <a href="V3Takes.dc.html" aria-label="Last video" class="sq" style="width: 56px; height: 56px; border-radius: 18px; overflow: hidden; position: relative; border: 2px solid rgba(255,255,255,0.85); box-sizing: border-box; box-shadow: 0 10px 24px rgba(0,0,0,0.35)">
    <div style="position: absolute; left: 0; top: -40px; width: 390px; height: 844px; transform: scale(0.14); transform-origin: 0 0"><dc-import name="Scene" hint-size="390px,844px"></dc-import></div>
  </a>
  {REC_BTN}
  {circle("V3Settings.dc.html", "sliders", "Settings", 56, 22)}
</div>''')

files["V3Recording"] = page("Recording", f'''{scene()}
<div style="position: absolute; inset: 0; box-shadow: inset 0 0 0 2px rgba(255,69,58,0.7); pointer-events: none"></div>
<div style="position: absolute; top: 56px; left: 0; right: 0; display: flex; flex-direction: column; align-items: center; gap: 10px">
  <div class="glass" style="height: 48px; padding: 0 20px; border-radius: 24px; display: flex; align-items: center; gap: 10px">
    <span style="width: 10px; height: 10px; border-radius: 5px; background: {T["rec"]}; animation: blink 1.2s steps(1) infinite"></span>
    <span style="font-size: 22px; font-weight: 600; font-variant-numeric: tabular-nums; letter-spacing: 0.5px">00:42</span>
  </div>
  <div style="display: flex; gap: 8px">{chip("Saving layers", "; font-weight: 500")}{chip("0 dropped", "; font-weight: 500")}</div>
</div>
<div style="position: absolute; top: 710px; left: 0; right: 0; display: flex; justify-content: center">
  <a href="V3Live.dc.html" aria-label="Stop recording" class="glass" style="width: 84px; height: 84px; border-radius: 42px; display: flex; align-items: center; justify-content: center">
    <span class="sq" style="width: 32px; height: 32px; border-radius: 10px; background: linear-gradient(160deg, #FF8A80, #D9261B); box-shadow: 0 4px 12px rgba(255,69,58,0.35)"></span>
  </a>
</div>''', css="@keyframes blink{50%{opacity:.25}}")

files["V3Repair"] = page("The phone lost its place", f'''{scene()}
<div style="position: absolute; inset: 0; background: rgba(10,10,15,0.35)"></div>
<div class="glass sq" style="position: absolute; left: 12px; right: 12px; bottom: 12px; padding: 28px 22px 22px; border-radius: 44px; display: flex; flex-direction: column; align-items: center; gap: 10px; text-align: center">
  {tile("alert", 76, "warn")}
  <h1 style="margin: 8px 0 0; font-size: 26px; font-weight: 600; letter-spacing: -0.5px">The phone lost its place</h1>
  <p style="margin: 0; font-size: 16px; line-height: 22px; color: {T["ink2"]}">The headset's content may be out of line. Pair again to fix it.</p>
  <div style="width: 100%; margin-top: 14px; display: flex; flex-direction: column; gap: 10px">
    {primary("V3Pair.dc.html", "Pair again", "; height: 56px; border-radius: 22px; font-size: 17px")}
    {secondary("V3Live.dc.html", "Keep filming")}
  </div>
</div>''')

def seg(a, b):
    btn = lambda t, k: f'<button type="button" onClick="{{{{pick_{k}}}}}" class="sq" style="height: 52px; border: none; border-radius: 20px; background: {{{{{k}Bg}}}}; color: {{{{{k}Fg}}}}; font: 600 15px {FONT}">{t}</button>'
    return f'<div class="glass sq" style="padding: 6px; border-radius: 26px; display: grid; grid-template-columns: repeat(2, minmax(0, 1fr)); gap: 6px">{btn(a, "video")}{btn(b, "layers")}</div>'
files["V3Settings"] = page("Settings", f'''{scene(40, 0.35)}
<div style="position: absolute; top: 56px; left: 16px; right: 16px; display: flex; align-items: center; gap: 12px">
  {circle("V3Live.dc.html", "back", "Back to the camera")}
  <h1 style="margin: 0; font-size: 30px; font-weight: 700; letter-spacing: -0.6px">Settings</h1>
</div>
<div style="position: absolute; top: 120px; left: 16px; right: 16px; display: flex; flex-direction: column; gap: 20px">
  <div class="glass sq" style="padding: 14px 14px 14px 12px; border-radius: 28px; display: flex; align-items: center; gap: 14px">
    {tile("headset", 48)}
    <div style="flex: 1; display: flex; flex-direction: column; gap: 2px">
      <div style="font-size: 17px; font-weight: 600">Headset</div>
      <div style="display: flex; align-items: center; gap: 6px; font-size: 14px; color: {T["ink2"]}">{dot(T["live"], 7, False)}Paired 2 min ago</div>
    </div>
    <a href="V3Pair.dc.html" style="height: 38px; padding: 0 16px; border-radius: 19px; background: #FFFFFF; color: {T["bg"]}; display: flex; align-items: center; font-size: 15px; font-weight: 600">Pair again</a>
  </div>
  <div style="display: flex; flex-direction: column; gap: 8px">{section("RECORD")}{seg("Video", "Video + layers")}</div>
  <div style="display: flex; flex-direction: column; gap: 8px">{section("OUTPUT")}{list_rows([("video", "Quality", "1080p · 30", True), ("screen", "AirPlay or HDMI", "Off", True)])}</div>
  <div style="display: flex; flex-direction: column; gap: 8px">{section("PRIVACY")}{list_rows([("camera", "Camera", "Allowed", False), ("network", "Local network", "Allowed", False), ("shield", "Data collected", "None", False)])}</div>
</div>
<div style="position: absolute; left: 0; right: 0; bottom: 36px; text-align: center; font-size: 13px; color: rgba(255,255,255,0.5)">Onlooker 0.1 · open source</div>''',
script=f'''class Component extends DCLogic {{
  constructor(props) {{ super(props); this.state = {{ layers: true }}; }}
  renderVals() {{
    const layers = this.state.layers;
    const on = 'rgba(255,255,255,0.92)', off = 'transparent';
    return {{
      pick_video: () => this.setState({{ layers: false }}),
      pick_layers: () => this.setState({{ layers: true }}),
      videoBg: layers ? off : on, videoFg: layers ? 'rgba(255,255,255,0.8)' : '{T["bg"]}',
      layersBg: layers ? on : off, layersFg: layers ? '{T["bg"]}' : 'rgba(255,255,255,0.8)',
    }};
  }}
}}''')

takes = open(OUT + "Takes.dc.html").read().replace("Live.dc.html", "V3Live.dc.html").replace(">Takes<", ">Videos<").replace("<title>Takes", "<title>Videos")
takes = takes.replace('<svg width="18" height="18" viewBox="0 0 24 24" fill="none" stroke="#FFFFFF" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M15 5l-7 7 7 7"></path></svg>', glyph("back", 18))
files["V3Takes"] = None
open(OUT + "V3Takes.dc.html", "w").write(takes)

# System board
tiles = "".join(f'<div style="display: flex; flex-direction: column; align-items: center; gap: 8px">{tile(k, 56, "glass")}<span style="font-size: 12px; color: {T["ink3"]}">{k}</span></div>' for k in ["camera", "network", "shield", "photos", "screen", "video", "sliders", "qr"])
sw = [("Brand", T["brand"]), ("Connected", T["live"]), ("Recording", T["rec"]), ("Warning", T["warn"]), ("Background", T["bg"]), ("Glass", "rgba(40,40,48,0.6)"), ("Text", "#FFFFFF"), ("Text 2", T["ink2"])]
swatches = "".join(f'<div style="display: flex; flex-direction: column; gap: 8px"><div class="sq" style="height: 56px; border-radius: 18px; background: {c}; border: 1px solid rgba(255,255,255,0.1)"></div><div style="font-size: 13px; font-weight: 500">{n}</div></div>' for n, c in sw)
files["V3System"] = page("System", f'''<div style="position: absolute; inset: 0; filter: blur(50px) brightness(0.35); transform: scale(1.2)"><dc-import name="Scene" hint-size="390px,844px"></dc-import></div>
<div style="position: absolute; inset: 40px; display: grid; grid-template-columns: 1fr 1fr; gap: 48px">
  <div style="display: flex; flex-direction: column; gap: 30px">
    <div style="display: flex; align-items: center; gap: 18px">{tile("headset", 88)}<div><div style="font-size: 30px; font-weight: 700; letter-spacing: -0.6px">Onlooker</div><div style="font-size: 14px; color: {T["ink2"]}">The violet headset tile is the app icon and mark.</div></div></div>
    <div style="display: flex; flex-direction: column; gap: 12px"><div style="font-size: 14px; color: {T["ink2"]}">One icon: a 3D squircle tile with a white line glyph. The tone says what it is.</div>
      <div style="display: flex; gap: 22px; align-items: flex-end">
        <div style="display: flex; flex-direction: column; align-items: center; gap: 8px">{tile("camera", 72)}<span style="font-size: 12px; color: {T["ink3"]}">Brand · what the screen is about</span></div>
        <div style="display: flex; flex-direction: column; align-items: center; gap: 8px">{tile("camera", 72, "glass")}<span style="font-size: 12px; color: {T["ink3"]}">Glass · list rows, extras</span></div>
        <div style="display: flex; flex-direction: column; align-items: center; gap: 8px">{tile("alert", 72, "warn")}<span style="font-size: 12px; color: {T["ink3"]}">Warn · tracking only</span></div>
      </div></div>
    <div style="display: grid; grid-template-columns: repeat(8, 1fr); gap: 12px 6px">{tiles}</div>
    <div style="display: flex; flex-direction: column; gap: 12px"><div style="font-size: 14px; color: {T["ink2"]}">Colour. One brand colour. Green, red and amber only for status.</div><div style="display: grid; grid-template-columns: repeat(4, 1fr); gap: 12px">{swatches}</div></div>
  </div>
  <div style="display: flex; flex-direction: column; gap: 30px">
    <div style="display: flex; flex-direction: column; gap: 10px"><div style="font-size: 14px; color: {T["ink2"]}">Type. Outfit: 700 titles, 600 labels, 400 body.</div>
      <div style="font-size: 38px; font-weight: 700; letter-spacing: -1px">Film what the headset shows</div>
      <div style="font-size: 26px; font-weight: 600; letter-spacing: -0.5px">The phone lost its place</div>
      <div style="font-size: 17px; color: {T["ink2"]}">Point your phone at someone wearing a headset.</div></div>
    <div style="display: flex; flex-direction: column; gap: 12px"><div style="font-size: 14px; color: {T["ink2"]}">Buttons. White for the main action, glass for the rest.</div>
      <div style="display: flex; gap: 12px">{primary("#", "Pair again", "; flex: 1; width: auto")}{secondary("#", "Keep filming", "; flex: 1; width: auto; height: 58px; border-radius: 24px")}</div>
      <div style="display: flex; gap: 14px; align-items: center">{REC_BTN.replace("V3Recording.dc.html", "#")}{circle("#", "sliders", "Settings", 56, 22)}
        <span class="glass" style="height: 44px; padding: 0 14px 0 6px; border-radius: 22px; display: flex; align-items: center; gap: 8px">{tile("headset", 32)}<span style="font-size: 15px; font-weight: 600">Headset</span>{dot(T["live"])}</span></div></div>
    <div style="display: flex; flex-direction: column; gap: 12px"><div style="font-size: 14px; color: {T["ink2"]}">Cards and lists. Glass, squircle corners.</div>
      {card("camera", "Camera", "For filming. Back camera only.", ALLOWED)}
      {list_rows([("screen", "AirPlay or HDMI", "Off", True), ("shield", "Data collected", "None", False)])}</div>
  </div>
</div>''', props='{"$preview":{"width":1000,"height":900}}', w=1000, h=900)

for n, d in files.items():
    if d: open(OUT + n + ".dc.html", "w").write(d)

c = json.load(open(OUT + "canvas.json"))
X = 0
first = [("V3Welcome", "1 · Welcome"), ("V3Permissions", "2 · Permissions"), ("V3Pair", "3 · Pair (also re-pair)"), ("V3NoCamera", "Camera refused")]
film = [("V3Live", "Home · camera"), ("V3Recording", "Recording"), ("V3Repair", "Tracking lost"), ("V3Takes", "Videos"), ("V3Settings", "Settings")]
for i, (n, t) in enumerate(first):
    c["boards"][n + ".dc.html"] = {"x": X + 470 * i, "y": 0, "w": 390, "h": 844, "title": t, "is_interactive": True}
for i, (n, t) in enumerate(film):
    c["boards"][n + ".dc.html"] = {"x": X + 470 * i, "y": 1264, "w": 390, "h": 844, "title": t, "is_interactive": True}
c["boards"]["V3System.dc.html"] = {"x": X, "y": 2528, "w": 1000, "h": 900, "title": "Design system"}
c["boards"]["Tile3D.dc.html"] = {"x": X + 1080, "y": 2528, "w": 112, "h": 112, "title": "Icon tile"}
new = [n + ".dc.html" for n, _ in first + film] + ["V3System.dc.html", "Tile3D.dc.html"]
c["order"] = new + [o for o in c["order"] if o not in new]
c["notes"]["v3title"] = {"x": X, "y": -300, "text": "v3 · First launch", "kind": "title1", "maxW": 1800}
c["notes"]["v3filming"] = {"x": X, "y": 964, "text": "v3 · Filming", "kind": "title1", "maxW": 2270}
c["notes"]["v3system"] = {"x": X, "y": 2228, "text": "v3 · System", "kind": "title1", "maxW": 1200}
json.dump(c, open(OUT + "canvas.json", "w"), indent=1)
print("ok")
