#!/usr/bin/env python3
"""Build mockups/retro.html (pixel-art variant) from mockups/index.html (glossy Aero variant)."""
import base64, os, re
here = os.path.dirname(os.path.abspath(__file__))
s = open(os.path.join(here, "index.html")).read()
font = os.path.join(here, "..", "miychat", "deps", "dl", "PixelifySans-VF.ttf")
b64 = base64.b64encode(open(font, "rb").read()).decode()

# swap the embedded font
s = re.sub(r'@font-face\{font-family:"Nunito".*?\}\n',
           '@font-face{font-family:"Pixelify";font-weight:400 700;src:url(data:font/ttf;base64,%s) format("truetype")}\n' % b64,
           s, count=1, flags=re.S)
s = s.replace('font-family:"Nunito","Segoe UI",sans-serif', 'font-family:"Pixelify",monospace')
s = s.replace("Nunito", "Pixelify Sans").replace("Round and friendly", "Chunky pixel font")
s = s.replace("(Nunito, Frutiger Aero)", "(pixel / retro variant)").replace("Static pictures only. Font: Pixelify Sans.", "Static pictures only. Font: Pixelify Sans.")

INK = "#10223a"
retro = """
/* ===== retro / pixel overrides ===== */
*{font-variant-ligatures:none!important;font-feature-settings:"liga" 0,"clig" 0,"calt" 0!important;border-radius:0!important;text-shadow:none!important;-webkit-font-smoothing:none;font-smooth:never}
body{font-family:"Pixelify",monospace}
.bezel{background:#15181f;border:4px solid #000;box-shadow:inset 0 0 0 4px #2b303b}
.screen{font-size:20px;line-height:1.15;color:%(ink)s;image-rendering:pixelated;
  background:
    linear-gradient(#000,#000) 0 0/0 0 no-repeat,
    linear-gradient(to bottom,#38a8f0 0 20%%,#58b8f4 20%% 40%%,#7cc8f8 40%% 60%%,#a0d8fc 60%% 80%%,#c4e8fe 80%% 100%%)}
.screen::after{content:"";position:absolute;left:0;right:0;bottom:0;height:70px;z-index:0;pointer-events:none;
  background:
    repeating-linear-gradient(90deg,#2a9a2f 0 16px,#3fb83a 16px 32px) 0 0/100%% 14px no-repeat,
    linear-gradient(#58cf48 0 14px,#2a9a2f 14px 100%%)}
.title,.body,.hints,.kb,.banner{z-index:1}
.title{background:#1b6fc8;border-bottom:4px solid %(ink)s;color:#fff;text-shadow:2px 2px 0 %(ink)s!important;box-shadow:none}
.title::before{display:none}
.title small{opacity:1;color:#bfe6ff}
.hints{background:#2a9a2f;border-top:4px solid %(ink)s;color:#fff;text-shadow:2px 2px 0 %(ink)s!important;font-size:15px}
.hints b{background:#fff;border:3px solid %(ink)s;box-shadow:none;color:%(ink)s;min-width:22px;height:22px;line-height:16px;text-shadow:none!important}
.hints b.sq{padding:0 4px}
.list,.field,.quick div,.emotes div,.bub,.btn,.kb .k span{border:3px solid %(ink)s!important;box-shadow:3px 3px 0 rgba(16,34,58,.45)!important}
.list{background:#f2faff}
.row{border-bottom:3px solid #c3dff2}
.row:last-child{border-bottom:0}
.row.sel{background:#58cf48;color:%(ink)s;text-shadow:none!important;box-shadow:none;outline:3px solid %(ink)s;outline-offset:-3px}
.row.sel .sub{color:%(ink)s}
.dot{width:14px;height:14px;border:3px solid %(ink)s;background:#9aa7b4;box-shadow:none}
.dot.on{background:#58e03a}
.sub{color:#3a5f80}
.badge{background:#e2483d;color:#fff;border:3px solid %(ink)s;box-shadow:none;text-shadow:none!important;padding:0 7px}
.lbl{color:%(ink)s;text-shadow:none!important}
.field{background:#fff}
.field.sel{border-color:%(ink)s!important;box-shadow:inset 0 0 0 3px #58cf48,3px 3px 0 rgba(16,34,58,.45)!important}
.btn{background:#38a8f0;color:#fff;text-shadow:2px 2px 0 %(ink)s!important}
.btn.sel{background:#58cf48;color:%(ink)s;text-shadow:none!important}
.them{background:#fff}
.me{background:#38a8f0;color:#fff;text-shadow:2px 2px 0 %(ink)s!important}
.bub small{opacity:1;color:#3a5f80}.me small{color:#d8f0ff}
.quick div{background:#fff;font-weight:700}
.quick div.sel{background:#58cf48;color:%(ink)s;text-shadow:none!important}
.emotes div{background:#fff;aspect-ratio:1}
.emotes div.sel{background:#58cf48;box-shadow:3px 3px 0 rgba(16,34,58,.45)!important}
.kb{background:#dff1ff;border-top:4px solid %(ink)s}
.kb .k span{background:#fff;box-shadow:2px 2px 0 rgba(16,34,58,.45)!important}
.kb .k span.sel{background:#58cf48;color:%(ink)s;text-shadow:none!important}
.tog{color:#1f8a2c} .tog.off{color:#6b7b8a} .row.sel .tog{color:%(ink)s}
.banner{background:#1b6fc8;border:4px solid %(ink)s;border-top:0;color:#fff;text-shadow:2px 2px 0 %(ink)s!important;box-shadow:none;left:0;right:0;top:0;height:50px}
.banner::before{display:none}
.menu-icons div{background:#f2faff;border:3px solid %(ink)s;box-shadow:3px 3px 0 rgba(16,34,58,.45)}
.center{color:%(ink)s;text-shadow:none!important}
/* progress bar: blocky segments */
.body div[style*="62%%"]{background:repeating-linear-gradient(90deg,#58cf48 0 14px,#2a9a2f 14px 18px)!important}
.body div[style*="overflow:hidden"]{border:3px solid %(ink)s!important;background:#fff!important;box-shadow:none!important}
""" % {"ink": INK}
s = s.replace("</style>", retro + "</style>", 1)
open(os.path.join(here, "retro.html"), "w").write(s)
print("retro.html", len(s))
