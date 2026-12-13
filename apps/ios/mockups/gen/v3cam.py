# Camera controls like the system camera: a frosted bar, Photo/Video modes,
# ring shutter. Library holds photos and videos.
import os
HERE = os.path.dirname(os.path.abspath(__file__))
exec(open(HERE + "/v3.py").read())

BAR = "position: absolute; left: 0; right: 0; bottom: 0; height: 216px; background: rgba(18,18,22,0.42); -webkit-backdrop-filter: blur(30px) saturate(150%); backdrop-filter: blur(30px) saturate(150%); border-top: 1px solid rgba(255,255,255,0.10)"
def thumb(href):
    return f'''<a href="{href}" aria-label="Last photo or video" style="position: relative; width: 54px; height: 54px; flex: none">
  <span style="position: absolute; inset: 0; clip-path: path('{SQ54}'); overflow: hidden"><span style="position: absolute; left: 0; top: -40px; width: 390px; height: 844px; transform: scale(0.14); transform-origin: 0 0; display: block"><dc-import name="Scene" hint-size="390px,844px"></dc-import></span></span>
</a>'''
import math
def sqpath(size, n=5, steps=96):
    r = size / 2; pts = []
    for i in range(steps):
        a = i / steps * 2 * math.pi; c = math.cos(a); s = math.sin(a)
        pts.append(f"{r + r * math.copysign(abs(c) ** (2 / n), c):.2f} {r + r * math.copysign(abs(s) ** (2 / n), s):.2f}")
    return "M" + " L".join(pts) + " Z"
SQ54 = sqpath(54)
def ring(inner, label, href=None, click=None):
    tag = f'a href="{href}"' if href else f'button type="button" onClick="{{{{{click}}}}}"'
    end = "a" if href else "button"
    return f'<{tag} aria-label="{label}" style="width: 78px; height: 78px; padding: 0; border-radius: 39px; border: 4px solid #FFFFFF; background: transparent; box-sizing: border-box; display: flex; align-items: center; justify-content: center; flex: none; cursor: pointer">{inner}</{end}>'
def modes(active_photo):
    return f'''<div style="position: absolute; top: 20px; left: 0; right: 0; display: flex; justify-content: center; gap: 26px; font-size: 14px; font-weight: 600; letter-spacing: 1.2px">
  <button type="button" onClick="{{{{toPhoto}}}}" style="border: none; background: transparent; padding: 4px 2px; color: {{{{photoInk}}}}; font: inherit; letter-spacing: inherit; cursor: pointer">PHOTO</button>
  <button type="button" onClick="{{{{toVideo}}}}" style="border: none; background: transparent; padding: 4px 2px; color: {{{{videoInk}}}}; font: inherit; letter-spacing: inherit; cursor: pointer">VIDEO</button>
</div>'''
TOP = f'''<div style="position: absolute; top: 56px; left: 16px; right: 16px; display: flex; justify-content: space-between; align-items: center">
  <a href="V3Pair.dc.html" aria-label="Headset connected. Tap to pair again" class="glass" style="height: 44px; padding: 0 14px 0 6px; border-radius: 22px; display: flex; align-items: center; gap: 8px">
    {tile("headset", 32)}
    <span style="font-size: 15px; font-weight: 600">Headset</span>
    {dot(T["live"])}
    {glyph("down", 14, T["ink3"])}
  </a>
  <div class="glass" style="height: 44px; padding: 0 16px; border-radius: 22px; display: flex; align-items: center; gap: 10px; font-size: 15px; font-weight: 500; font-variant-numeric: tabular-nums">
    <span>30 fps</span><span style="width: 1px; height: 16px; background: rgba(255,255,255,0.25)"></span><span>61 ms</span>
  </div>
</div>'''

files["V3Live"] = page("Camera", f'''{scene()}
<div style="position: absolute; inset: 0; background: #FFFFFF; opacity: {{{{flash}}}}; transition: opacity 160ms ease-out; pointer-events: none"></div>
{TOP}
<div style="{BAR}">
  {modes(True)}
  <div style="position: absolute; top: 62px; left: 32px; right: 32px; display: flex; align-items: center; justify-content: space-between">
    {thumb("V3Takes.dc.html")}
    <sc-if value="{{{{isPhoto}}}}" hint-placeholder-val="{{{{ false }}}}">{ring('<span style="width: 62px; height: 62px; border-radius: 31px; background: #FFFFFF"></span>', "Take photo", click="shoot")}</sc-if>
    <sc-if value="{{{{isVideo}}}}" hint-placeholder-val="{{{{ true }}}}">{ring(f'<span style="width: 62px; height: 62px; border-radius: 31px; background: {T["rec"]}"></span>', "Start recording", href="V3Recording.dc.html")}</sc-if>
    {circle("V3Settings.dc.html", "sliders", "Settings", 54, 22)}
  </div>
</div>''', script='''class Component extends DCLogic {
  constructor(props) { super(props); this.state = { mode: 'video', flash: 0 }; }
  renderVals() {
    const photo = this.state.mode === 'photo';
    return {
      isPhoto: photo, isVideo: !photo,
      photoInk: photo ? '#FFFFFF' : 'rgba(255,255,255,0.55)',
      videoInk: photo ? 'rgba(255,255,255,0.55)' : '#FFFFFF',
      toPhoto: () => this.setState({ mode: 'photo' }),
      toVideo: () => this.setState({ mode: 'video' }),
      flash: this.state.flash,
      shoot: () => { this.setState({ flash: 0.85 }); setTimeout(() => this.setState({ flash: 0 }), 120); },
    };
  }
}''')

files["V3Recording"] = page("Recording", f'''{scene()}
<div style="position: absolute; top: 56px; left: 0; right: 0; display: flex; flex-direction: column; align-items: center; gap: 10px">
  <div style="height: 34px; padding: 0 12px; border-radius: 8px; background: {T["rec"]}; display: flex; align-items: center; font-size: 20px; font-weight: 500; font-variant-numeric: tabular-nums; letter-spacing: 0.5px">00:42</div>
</div>
<div style="{BAR}">
  <div style="position: absolute; top: 24px; left: 0; right: 0; display: flex; justify-content: center; gap: 8px; font-size: 13px; font-weight: 500; color: rgba(255,255,255,0.6); font-variant-numeric: tabular-nums"><span>Saving layers</span><span>·</span><span>0 dropped</span></div>
  <div style="position: absolute; top: 62px; left: 32px; right: 32px; display: flex; align-items: center; justify-content: space-between">
    <span style="width: 54px; height: 54px; flex: none"></span>
    {ring(f'<span style="width: 30px; height: 30px; border-radius: 7px; background: {T["rec"]}"></span>', "Stop recording", href="V3Live.dc.html")}
    <span style="width: 54px; height: 54px; flex: none"></span>
  </div>
</div>''')
files["V3Recording"] = files["V3Recording"]

# Pair, as built (2026-12-13), with the library and settings reachable from
# it: the same two buttons, in the same places as on the camera bar. The
# code is at the very centre of the screen and its size is set in
# millimetres, so nothing else moves it.
def pair_screen(again):
    done = '<button type="button" class="glass" onClick="{{done}}" style="position: absolute; top: 56px; right: 16px; height: 44px; padding: 0 18px; border-radius: 22px; color: #FFFFFF; font: 600 16px ' + FONT + '; cursor: pointer">Done</button>' if again else ""
    status = "Lining up · hold still" if again else "Looking for the headset"
    colour = T["live"] if again else T["brand"]
    return page("Pair again" if again else "Pair", f"""{scene(12, 0.7)}
{done}
<div style="position: absolute; top: 108px; left: 24px; right: 24px; display: flex; flex-direction: column; align-items: center; gap: 8px; text-align: center">
  <h1 style="margin: 0; font-size: 26px; font-weight: 600; letter-spacing: -0.5px; line-height: 30px">Look at this code with the headset</h1>
  <p style="margin: 0; font-size: 15px; line-height: 20px; color: {T["ink2"]}">Hold the phone still, screen facing the headset.</p>
</div>
<div class="sq" style="position: absolute; left: 24px; top: 240px; width: 342px; height: 342px; border-radius: 44px; background: #FFFFFF; display: flex; align-items: center; justify-content: center; box-shadow: 0 30px 60px rgba(0,0,0,0.45)">
  <svg width="290" height="290" viewBox="0 0 29 29" role="img" aria-label="Pairing code" shape-rendering="crispEdges"><path d="{{{{qrPath}}}}" fill="#000000"></path></svg>
</div>
<div style="position: absolute; top: 624px; left: 0; right: 0; display: flex; justify-content: center">
  <div class="glass" style="height: 44px; padding: 0 18px 0 14px; border-radius: 22px; display: flex; align-items: center; gap: 12px">
    <span style="position: relative; width: 10px; height: 10px; flex: none">
      <span style="position: absolute; inset: 0; border-radius: 5px; background: {colour}; animation: ping 1.6s ease-out infinite"></span>
      <span style="position: absolute; inset: 0; border-radius: 5px; background: {colour}"></span>
    </span>
    <span style="font-size: 15px; font-weight: 500">{status}</span>
  </div>
</div>
<div style="position: absolute; top: 690px; left: 32px; right: 32px; height: 78px; display: flex; align-items: center; justify-content: space-between">
  {thumb("V3Takes.dc.html")}
  <span style="flex: 1; padding: 0 12px; text-align: center; font-size: 14px; line-height: 19px; color: {T["ink2"]}">Phone and headset on the same Wi-Fi</span>
  {circle("V3Settings.dc.html", "sliders", "Settings", 54, 22)}
</div>""", script=QR.replace("return {", "return {\n      done: () => {},", 1), css="@keyframes ping{0%{transform:scale(1);opacity:.7}100%{transform:scale(2.6);opacity:0}}")
files["V3Pair"] = pair_screen(False)
files["V3PairAgain"] = pair_screen(True)

# Library: photos and videos.
LIB_SCRIPT = '''class Component extends DCLogic {
  constructor(props) { super(props); this.state = { filter: 'all' }; }
  renderVals() {
    const all = [
      { name: 'Video', when: 'Today, 21:14', length: '0:42', video: true, layers: true },
      { name: 'Photo', when: 'Today, 21:12', length: '', video: false, layers: true },
      { name: 'Video', when: 'Today, 21:09', length: '1:16', video: true, layers: false },
      { name: 'Photo', when: 'Today, 21:01', length: '', video: false, layers: false },
      { name: 'Video', when: 'Today, 20:58', length: '0:23', video: true, layers: false },
      { name: 'Photo', when: 'Today, 20:51', length: '', video: false, layers: true },
    ];
    const f = this.state.filter;
    const items = all.filter(i => f === 'all' || (f === 'videos') === i.video);
    const pill = k => f === k ? 'rgba(255,255,255,0.92)' : 'transparent';
    const ink = k => f === k ? '#0A0A0F' : 'rgba(255,255,255,0.8)';
    return {
      items,
      allBg: pill('all'), allFg: ink('all'), photosBg: pill('photos'), photosFg: ink('photos'), videosBg: pill('videos'), videosFg: ink('videos'),
      showAll: () => this.setState({ filter: 'all' }), showPhotos: () => this.setState({ filter: 'photos' }), showVideos: () => this.setState({ filter: 'videos' }),
    };
  }
}'''
def fbtn(label, k, fn):
    return f'<button type="button" onClick="{{{{{fn}}}}}" style="height: 32px; padding: 0 16px; border: none; border-radius: 16px; background: {{{{{k}Bg}}}}; color: {{{{{k}Fg}}}}; font: 600 14px {FONT}; cursor: pointer">{label}</button>'
files["V3Takes"] = page("Library", f'''{scene(40, 0.35)}
<div style="position: absolute; top: 56px; left: 16px; right: 16px; display: flex; align-items: center; gap: 12px">
  {circle("V3Live.dc.html", "back", "Back to the camera")}
  <h1 style="margin: 0; flex: 1; font-size: 30px; font-weight: 700; letter-spacing: -0.6px">Library</h1>
  <button type="button" class="glass" style="height: 44px; padding: 0 18px; border-radius: 22px; color: #FFFFFF; font: 600 15px {FONT}">Select</button>
</div>
<div style="position: absolute; top: 118px; left: 16px">
  <div class="glass" style="height: 40px; padding: 4px; border-radius: 20px; box-sizing: border-box; display: flex; gap: 4px">{fbtn("All", "all", "showAll")}{fbtn("Photos", "photos", "showPhotos")}{fbtn("Videos", "videos", "showVideos")}</div>
</div>
<div style="position: absolute; top: 176px; left: 16px; right: 16px; display: grid; grid-template-columns: repeat(3, minmax(0, 1fr)); gap: 4px">
  <sc-for list="{{{{items}}}}" as="item" hint-placeholder-count="6">
    <a href="V3Live.dc.html" style="position: relative; display: block; aspect-ratio: 3 / 4; border-radius: 6px; overflow: hidden; background: #1C1C1E">
      <span style="position: absolute; left: 0; top: -30px; width: 390px; height: 844px; transform: scale(0.29); transform-origin: 0 0; display: block"><dc-import name="Scene" hint-size="390px,844px"></dc-import></span>
      <sc-if value="{{{{item.video}}}}" hint-placeholder-val="{{{{ true }}}}">
        <span style="position: absolute; right: 6px; bottom: 5px; font-size: 12px; font-weight: 600; font-variant-numeric: tabular-nums; text-shadow: 0 1px 3px rgba(0,0,0,0.6)">{{{{item.length}}}}</span>
      </sc-if>
      <sc-if value="{{{{item.layers}}}}" hint-placeholder-val="{{{{ false }}}}">
        <span class="glass" style="position: absolute; left: 6px; top: 6px; height: 20px; padding: 0 7px; border-radius: 10px; display: flex; align-items: center; font-size: 11px; font-weight: 600">Layers</span>
      </sc-if>
    </a>
  </sc-for>
</div>''', script=LIB_SCRIPT)

for n in ["V3Live", "V3Recording", "V3Takes", "V3Pair", "V3PairAgain"]:
    open(OUT + n + ".dc.html", "w").write(files[n])
c = json.load(open(OUT + "canvas.json"))
c["boards"]["V3Takes.dc.html"]["title"] = "Library"
c["boards"]["V3Pair.dc.html"]["title"] = "3 · Pair"
c["boards"]["V3PairAgain.dc.html"] = {"x": 1410, "y": 0, "w": 390, "h": 844, "title": "Pair again", "is_interactive": True}
c["boards"]["V3NoCamera.dc.html"]["x"] = 1880
c["notes"]["v3title"]["maxW"] = 2270
if "V3PairAgain.dc.html" not in c["order"]: c["order"].insert(c["order"].index("V3Pair.dc.html") + 1, "V3PairAgain.dc.html")
json.dump(c, open(OUT + "canvas.json", "w"), indent=1)
print("ok")
