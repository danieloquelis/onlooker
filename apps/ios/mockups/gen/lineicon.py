# Writes LineIcon.dc.html: one family of line icons for v2.
import os
HERE = os.path.dirname(os.path.abspath(__file__))
P = {
 "headset": '<path d="M6 7.5H18C20.6 7.5 22 9.2 22 11.8V12.8C22 15.8 20.3 17.5 17.7 17.5H15.8C14.5 17.5 13.8 15.4 12 15.4C10.2 15.4 9.5 17.5 8.2 17.5H6.3C3.7 17.5 2 15.8 2 12.8V11.8C2 9.2 3.4 7.5 6 7.5Z"></path>',
 "camera": '<rect x="2.5" y="6.5" width="19" height="13" rx="3.5"></rect><path d="M8.5 6.5L9.8 4.5H14.2L15.5 6.5"></path><circle cx="12" cy="13" r="3.5"></circle>',
 "network": '<path d="M2.5 9.5C7.8 4.8 16.2 4.8 21.5 9.5"></path><path d="M5.5 12.8C9.2 9.7 14.8 9.7 18.5 12.8"></path><path d="M8.6 16C10.6 14.5 13.4 14.5 15.4 16"></path><circle cx="12" cy="19" r="0.6"></circle>',
 "shield": '<path d="M12 3L19.5 5.8V11.5C19.5 16.2 16.4 19.6 12 21C7.6 19.6 4.5 16.2 4.5 11.5V5.8Z"></path><path d="M8.8 12L11 14.2L15.4 9.8"></path>',
 "photos": '<rect x="3" y="4" width="18" height="16" rx="3.5"></rect><circle cx="8.5" cy="9.5" r="1.5"></circle><path d="M3.5 17L9 12L13 15.5L16 13L20.5 17"></path>',
 "screen": '<path d="M7 17.5H5.5C4 17.5 3 16.5 3 15V6.5C3 5 4 4 5.5 4H18.5C20 4 21 5 21 6.5V15C21 16.5 20 17.5 18.5 17.5H17"></path><path d="M8 20.5L12 15.5L16 20.5Z"></path>',
 "video": '<rect x="2.5" y="6" width="13" height="12" rx="3"></rect><path d="M15.5 10L21 7V17L15.5 14"></path>',
 "phone": '<rect x="6.5" y="2.5" width="11" height="19" rx="3"></rect><path d="M10.5 5.5H13.5"></path>',
 "qr": '<rect x="3.5" y="3.5" width="6.5" height="6.5" rx="1.8"></rect><rect x="14" y="3.5" width="6.5" height="6.5" rx="1.8"></rect><rect x="3.5" y="14" width="6.5" height="6.5" rx="1.8"></rect><path d="M14 14H16.5V16.5H14Z M18 18H20.5V20.5H18Z M14 20H15.5 M20 14V15.5"></path>',
 "sliders": '<path d="M4 7H14M18 7H20M4 17H8M12 17H20"></path><circle cx="16" cy="7" r="2"></circle><circle cx="10" cy="17" r="2"></circle>',
 "microphone": '<rect x="9" y="2.5" width="6" height="11.5" rx="3"></rect><path d="M5.5 11.5C5.5 15 8.4 17.5 12 17.5C15.6 17.5 18.5 15 18.5 11.5"></path><path d="M12 17.5V21.5 M8.5 21.5H15.5"></path>',
 "sound": '<path d="M3.5 9.5H7L11.5 5.5V18.5L7 14.5H3.5Z"></path><path d="M15 9.5C16.3 10.9 16.3 13.1 15 14.5"></path><path d="M17.8 6.8C20.6 9.7 20.6 14.3 17.8 17.2"></path>',
 "close": '<path d="M6 6L18 18M18 6L6 18"></path>',
 "back": '<path d="M15 5L8 12L15 19"></path>',
 "down": '<path d="M7 10L12 15L17 10"></path>',
 "right": '<path d="M10 6L16 12L10 18"></path>',
 "check": '<path d="M5 12.5L9.5 17L19 7.5"></path>',
 "alert": '<path d="M12 3.5L21.5 20H2.5Z"></path><path d="M12 10V14 M12 17V17.2"></path>',
}
kinds = list(P)
ifs = "\n".join(
    f'<sc-if value="{{{{is_{k}}}}}" hint-placeholder-val="{{{{ {"true" if k == "headset" else "false"} }}}}"><svg width="{{{{size}}}}" height="{{{{size}}}}" viewBox="0 0 24 24" fill="none" stroke="{{{{ink}}}}" stroke-width="{{{{stroke}}}}" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">{P[k]}</svg></sc-if>'
    for k in kinds)
flags = ", ".join(f"is_{k}: kind === '{k}'" for k in kinds)
opts = ",".join(f'"{k}"' for k in kinds)
doc = f'''<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>Line icon</title>
<script src="./support.js"></script>
</head>
<body>
<x-dc>
<helmet>
<style>
body{{margin:0}}
</style>
</helmet>
<span style="width: {{{{px}}}}; height: {{{{px}}}}; display: inline-flex; align-items: center; justify-content: center; flex: none">
{ifs}
</span>
</x-dc>
<script type="text/x-dc" data-dc-script data-props='{{"kind":{{"editor":"enum","options":[{opts}],"default":"headset"}},"size":{{"editor":"int","default":96,"min":12,"max":256}},"ink":{{"editor":"color","default":"#F5F5F7"}},"$preview":{{"width":96,"height":96}}}}'>
// v2's one icon family: 24-unit grid, 1.8 stroke at 24 px, round ends.
class Component extends DCLogic {{
  renderVals() {{
    const kind = this.props.kind ?? 'headset';
    const size = Number(this.props.size ?? 96);
    return {{ size, px: size + 'px', ink: this.props.ink ?? '#F5F5F7', stroke: size <= 24 ? 1.8 : 1.6, {flags} }};
  }}
}}
</script>
</body>
</html>
'''
open(HERE + "/../project/LineIcon.dc.html", "w").write(doc)
print(len(doc))
