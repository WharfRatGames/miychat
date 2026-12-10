#!/usr/bin/env python3
"""Miychat release tool.
  release.py keygen              make the signing key (~/.miychat-release/ota.key) and write miychat/src/pubkey.h
  release.py build [--no-compile] build app+msgd (docker), assemble the release in release/<version>/
  release.py publish             upload the newest release to the Pi (zip + signed OTA files)
The private key never leaves this PC. Releases are signed over the exact bytes of manifest.json."""
import hashlib, json, os, shutil, subprocess, sys, time, zipfile
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
from cryptography.hazmat.primitives import serialization

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
KEYDIR = os.path.expanduser("~/.miychat-release"); KEY = os.path.join(KEYDIR, "ota.key")
PUBH = os.path.join(ROOT, "miychat", "src", "pubkey.h")
OUT = os.path.join(ROOT, "release")
PI, PIDIR = "arty-pi", "/home/Grunkus/miychat-builds"
NOTES = os.environ.get("NOTES", "")

def load_key():
    return Ed25519PrivateKey.from_private_bytes(bytes.fromhex(open(KEY).read().strip()))
def pub_bytes(k):
    return k.public_key().public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw)

def keygen():
    if os.path.exists(KEY): sys.exit("key already exists (%s); refusing to replace it" % KEY)
    os.makedirs(KEYDIR, mode=0o700, exist_ok=True)
    seed = os.urandom(32)
    fd = os.open(KEY, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600); os.write(fd, seed.hex().encode() + b"\n"); os.close(fd)
    write_pubh(); print("key made:", KEY, "\nBACK IT UP somewhere safe and private. If it is lost, installed apps can never be updated again.")

def write_pubh():
    pub = pub_bytes(load_key())
    open(PUBH, "w").write("/* Release signing public key (see tools/release.py keygen). */\n#ifndef PUBKEY_H\n#define PUBKEY_H\n"
        "static const unsigned char OTA_PUBKEY[32] = {\n    %s\n};\n#endif\n" % ", ".join("0x%02x" % b for b in pub))

def sh(*a, **k): print("+", " ".join(a)); subprocess.run(a, check=True, **k)

def build(compile_=True):
    write_pubh()
    if compile_:
        sh("./build-miyoo.sh", cwd=os.path.join(ROOT, "miychat"))
        sh("./build.sh", cwd=os.path.join(ROOT, "msgd"))
    app = os.path.join(ROOT, "miychat", "dist", "App", "Miychat"); msgd = os.path.join(ROOT, "msgd", "dist", "msgd")
    startup = os.path.join(ROOT, "msgd", "dist-files", "startup", "msgd.sh")
    ver = open(os.path.join(app, "version.txt")).read().strip()
    rel = os.path.join(OUT, ver); shutil.rmtree(rel, ignore_errors=True)
    files = {}                                     # served path -> source
    for dp, dn, fn in sorted(os.walk(app)):
        dn.sort()
        for n in sorted(fn):
            rel_p = os.path.relpath(os.path.join(dp, n), app)
            if rel_p != "version.txt": files["App/Miychat/" + rel_p] = os.path.join(dp, n)
    srv = os.path.join(ROOT, "tools", "server.local")           # which server the app talks to: kept out of the public source
    if not os.path.exists(srv): sys.exit("tools/server.local is missing (host=..., path=/miychat/ws, ota=https://.../ota)")
    files["App/Miychat/server"] = srv
    files[".miychat/msgd"] = msgd; files[".tmp_update/startup/msgd.sh"] = startup
    files["App/Miychat/version.txt"] = os.path.join(app, "version.txt")      # last
    ent = []
    for p, src in files.items():
        data = open(src, "rb").read()
        d = os.path.join(rel, "ota", "files", p); os.makedirs(os.path.dirname(d), exist_ok=True); shutil.copyfile(src, d)
        ent.append({"p": p, "size": len(data), "sha512": hashlib.sha512(data).hexdigest()})
    man = json.dumps({"version": ver, "notes": NOTES, "files": ent}, indent=1).encode()
    open(os.path.join(rel, "ota", "manifest.json"), "wb").write(man)
    open(os.path.join(rel, "ota", "manifest.sig"), "w").write(load_key().sign(man).hex() + "\n")
    readme = open(os.path.join(ROOT, "miychat", "dist-files", "README.txt")).read().replace("@VERSION@", ver)
    zp = os.path.join(rel, "miychat-%s.zip" % ver)
    with zipfile.ZipFile(zp, "w", zipfile.ZIP_DEFLATED) as z:
        for p, src in files.items():
            zi = zipfile.ZipInfo(p, time.localtime()[:6]); zi.external_attr = 0o755 << 16 if (p.endswith(".sh") or p.endswith("/miychat") or p.endswith("msgd")) else 0o644 << 16
            zi.compress_type = zipfile.ZIP_DEFLATED; z.writestr(zi, open(src, "rb").read())
        z.writestr("README.txt", readme)
    print("release", ver, "->", rel, "(%d files, zip %d bytes)" % (len(ent), os.path.getsize(zp)))

def publish():
    vers = sorted(os.listdir(OUT)); ver = vers[-1]; rel = os.path.join(OUT, ver)
    zp = os.path.join(rel, "miychat-%s.zip" % ver)
    # upload the files first, the manifest last, so a client never sees a manifest whose files are missing
    sh("ssh", PI, "mkdir -p %s/ota/files && chmod 755 %s/ota %s/ota/files" % (PIDIR, PIDIR, PIDIR))
    sh("rsync", "-rt", "--chmod=D755,F644", os.path.join(rel, "ota", "files") + "/", "%s:%s/ota/files/" % (PI, PIDIR))
    sh("rsync", "-t", "--chmod=F644", zp, "%s:%s/" % (PI, PIDIR))
    sh("rsync", "-t", "--chmod=F644", os.path.join(rel, "ota", "manifest.json"), "%s:%s/ota/manifest.json.new" % (PI, PIDIR))
    sh("rsync", "-t", "--chmod=F644", os.path.join(rel, "ota", "manifest.sig"), "%s:%s/ota/manifest.sig.new" % (PI, PIDIR))
    sh("ssh", PI, "cd %s/ota && mv -f manifest.sig.new manifest.sig && mv -f manifest.json.new manifest.json" % PIDIR)
    sh("ssh", PI, "cd %s && ls -1 miychat-*.zip | sort | head -n -5 | xargs -r rm -f" % PIDIR)   # the builds page keeps the 5 newest installs
    print("published", ver)

if __name__ == "__main__":
    c = sys.argv[1] if len(sys.argv) > 1 else ""
    if c == "keygen": keygen()
    elif c == "build": build("--no-compile" not in sys.argv)
    elif c == "publish": publish()
    else: print(__doc__)
