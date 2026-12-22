#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Gives fm1-base's installer page the look of web/index.html: tools/skin_installer.py INSTALL_PAGE ROOT [beta]
ROOT leads from the page to the site's front page ("../" or "../../"). Its working parts stay as fm1-base made them: only
the markup around them, the styles and the room behind change"""
import re, sys
from pathlib import Path
page, root, beta = Path(sys.argv[1]), sys.argv[2], sys.argv[3:] == ['beta']
s, front = page.read_text(encoding='utf-8'), (Path(__file__).parent.parent / 'web/index.html').read_text(encoding='utf-8')
def cut(a, b):                                  # takes a piece out of the page: it must be there, once
    global s
    assert s.count(a) == 1, a
    i = s.index(a); j = s.index(b, i); t = s[i:j]; s = s[:i] + s[j:]; return t
# the room (curtain, floor, forest) is the front page's own code
i, j = front.index('// ---- the room'), front.index('let rt=0;addEventListener("resize"'); room = front[i:j]
k = room.index('let dead=true'); room = room[:k] + room[room.index('// the forest'):]
room = '''<script>{const $=i=>document.getElementById(i);
''' + room + '''let rt=0;addEventListener("resize",()=>{clearTimeout(rt);rt=setTimeout(stage,120)});new ResizeObserver(()=>{clearTimeout(rt);rt=setTimeout(stage,60)}).observe($("hero"));stage();
let tk=0;if(!still)setInterval(()=>{if(!seen||document.hidden)return;tk++;curtain(tk*.125);cx.putImageData(img,0,0,0,0,cw,hz)},125)}</script>'''
note = '''<p class="beta"><strong>For testers only.</strong> This beta has never run on a real FM-1. Install it at your own risk, and only if you already know how to recover yours.</p>
''' if beta else ''
lang = cut('  <button type="button" class="lang"', '  <h1>')
cut('  <h1>', '  <p data-t="intro">')
intro = cut('  <p data-t="intro">', '  <p class="small" data-t="direct">')
small = cut('  <p class="small" data-t="direct">', '  <div id="mbootopt"')
work = cut('  <div id="mbootopt"', '  <h2 data-t="stockh">')
stock = cut('  <h2 data-t="stockh">', '  <h2 data-t="reporth">')
report = cut('  <h2 data-t="reporth">', '  <p><a href="../" data-t="manual">')
cut('  <p><a href="../" data-t="manual">', '</main>')
work = work.replace('<p><button type="button" id="go"', '<p class="act"><button type="button" id="go"')
cut('<main>', '</main>'); assert s.count('</main>') == 1
s = s.replace('</main>', f'''<main>
<div id="hero"><canvas id="room" aria-hidden="true"></canvas>
<div class="in top"><nav><a class="pill" href="{root}">Play it in the browser</a></nav>
<h1><img src="{root}titolo.png" alt="Install BIANCOSARTI" width="391" height="44"></h1><img id="fl" src="{root}fiore-grande.png" alt="" width="348" height="636"></div>
<div id="box" class="card">
{lang}<h2><img src="{root}t-installa.png" alt="Install it on your FM-1" class="hd"></h2>
{note}<ol class="steps"><li><b>Connect</b> Run a USB-C data cable from the FM-1, switched on, straight to the computer.</li><li><b>Press Install</b> In Chrome or Edge. Allow MIDI when the browser asks.</li><li><b>Wait for Done</b> It writes itself and restarts. Don't unplug it meanwhile.</li></ol>
{intro}{work}<details><summary>Going back, and recovering an FM-1 that won't start</summary>
{small}</details></div></div>
<div class="dark"><div class="in two"><section>
{stock}</section><section>
{report}</section></div></div>
</main>''')
s = s.replace('<footer>', '<footer><canvas id="wood" aria-hidden="true"></canvas><div class="in">').replace('</footer>', '</div></footer>' + room)
css = '''<link rel="stylesheet" href="https://fonts.googleapis.com/css2?family=Courier+Prime:wght@400;700&display=swap">
<style>
html:root:root{color-scheme:dark;--k:#0e0305;--c:#f5ead4;--r:#c4101f;--bg:#0e0305;--fg:#f5ead4;--dim:#d8c8ae;--accent:#c4101f;--on-accent:#fff;--bad:#a3101c;--focus:#1f6fd1}
*{box-sizing:border-box;min-width:0}
body{background:var(--k);font:400 17px/1.5 "Courier Prime",Courier,monospace;overflow-x:clip}
main{max-width:none;padding:0}.in{width:min(100% - 32px,1000px);margin:auto;position:relative}
#hero{position:relative;padding-bottom:clamp(40px,6vw,80px);overflow:clip}#room{position:absolute;inset:0;width:100%;height:100%;image-rendering:pixelated}
nav{display:flex;justify-content:flex-end;padding-top:20px}.pill{min-height:44px;display:inline-flex;align-items:center;padding:3px 16px 0;background:var(--k);color:var(--c);font-weight:700;font-size:16px;text-decoration:none}.pill:hover{background:var(--c);color:var(--k)}
h1{margin:clamp(20px,3vw,32px) 0 0}h1 img{display:block;width:100%;height:auto;image-rendering:pixelated;filter:drop-shadow(0 .5vw 0 var(--k))}
#fl{position:absolute;right:4%;top:clamp(110px,15vw,190px);width:min(34vw,300px);height:auto;image-rendering:pixelated}
.card{position:relative;width:min(100% - 20px,860px);margin:clamp(110px,19vw,220px) auto 0;padding:clamp(20px,4vw,44px);background:var(--c);color:var(--k);border:4px solid var(--k);border-radius:28px;box-shadow:0 14px 0 #a8947a,0 18px 0 var(--k),0 40px 40px #0009;--dim:#4a3030;--fg:#0e0305}
h2{font-size:22px;line-height:1.25;font-weight:700;margin:0 0 12px}.card h2:first-of-type{margin:0 0 20px;clear:both}.hd{display:block;width:min(100%,639px);height:auto;image-rendering:pixelated;filter:brightness(0)}
.lang{float:right;color:inherit;font:400 15px sans-serif;min-height:44px}
.small{font-size:15px;line-height:1.45}
.beta{border:3px solid var(--r);background:#fff6e4;padding:14px 16px 10px}.beta strong{color:var(--r)}
.steps{list-style:none;counter-reset:n;padding:0;margin:0 0 24px;display:grid;grid-template-columns:repeat(auto-fit,minmax(min(100%,210px),1fr));gap:14px}
.steps li{counter-increment:n;background:var(--k);color:var(--c);border-radius:12px;padding:16px 16px 12px;font-size:15px;line-height:1.4}.steps b{display:block;font-size:18px;margin-bottom:4px}.steps b::before{content:counter(n) ". "}
html[lang=en] [data-t=intro],html[lang=en] [data-t=warn]{display:none}
button:not(.lang){font:700 17px "Courier Prime",Courier,monospace;min-height:48px;border-radius:10px;border:3px solid var(--k);padding:6px 22px 2px;box-shadow:0 5px 0 var(--k)}button:not(.lang):not(:disabled):hover{background:#e0202f}button:not(.lang):not(:disabled):active{transform:translateY(4px);box-shadow:0 1px 0 var(--k)}
button:disabled{opacity:1;background:#cdbda2;color:#5d4d42}button.plain,button.plain:not(:disabled):hover{background:var(--c);color:var(--k)}
.act{margin:22px 0 8px}#go{width:100%;font-size:24px;min-height:68px}
progress{appearance:none;-webkit-appearance:none;height:20px;border:3px solid var(--k);background:#fff6e4}progress::-webkit-progress-bar{background:#fff6e4}progress::-webkit-progress-value{background:repeating-linear-gradient(90deg,var(--r) 0 9px,var(--k) 9px 12px)}
.opt input{width:22px;height:22px;flex:none;margin-top:1px}.backup{border:3px solid var(--k);border-radius:0;padding:12px 16px 8px}
#log{border-radius:0;border-color:var(--k);color:var(--k);font-size:13px}
details{margin-top:20px;border-top:3px solid var(--k);padding-top:14px}summary{cursor:pointer;font-weight:700;min-height:32px}details p:first-of-type{margin-top:10px}
.dark{background:var(--k);padding-block:clamp(40px,6vw,72px)}.two{display:grid;grid-template-columns:repeat(auto-fit,minmax(min(100%,320px),1fr));gap:40px}.dark button:not(.lang){border-color:var(--c);box-shadow:none}
textarea{border-radius:0;font-size:13px}input[type=file]{font-size:15px;margin-top:8px}
footer{max-width:none;padding:0 0 40px}#wood{display:block;width:100%;height:clamp(220px,32vw,400px);image-rendering:pixelated;margin-bottom:24px}footer .in{max-width:1000px}
dialog{background:var(--c);color:var(--k);border:4px solid var(--k);border-radius:20px;--fg:#0e0305;--dim:#4a3030}dialog::backdrop{background:#0e0305cc}
@media(max-width:699px){#fl{position:relative;display:block;right:auto;top:auto;width:52%;margin:14px auto -40% 40%}.card{margin-top:76px;border-radius:20px}}
</style>
</head>'''
assert s.count('</head>') == 1; s = s.replace('</head>', css)
page.write_text(s, encoding='utf-8')
