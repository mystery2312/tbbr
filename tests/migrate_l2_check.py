"""migrate_l2_check.py : vérifie scripts/migrate_l2.py sur une vraie sauvegarde fw6 (répartition 1).

    python tests/migrate_l2_check.py <sauvegarde flash_full_1MiB.bin> <app.bin fw7>

Contrôles : répartition détectée ; table, IR (< 24), NAM, presets (< 48), cabs relus à leur nouvelle place ;
presets >= 48 et IR >= 24 supprimés et listés ; SPL intact ; VM / BTIF vides ; répertoire valide pour le SPL ;
mise à jour fw7 -> fw7 (update_app_l2) qui ne touche que le programme. Les sauvegardes ne sont jamais publiées :
le fichier est donné en argument (rien n'est lu dans le dépôt). Code de sortie 0 = tout est bon."""
import os, struct, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "scripts"))
import migrate_l2 as m
from mkfw import sfc, parse_dir, check_area, APP_BASE

fails = 0
def ok(cond, msg):
    global fails
    print(("  ok   " if cond else "  ÉCHEC ") + msg)
    if not cond: fails += 1

bk = bytearray(open(sys.argv[1], "rb").read())
app = open(sys.argv[2], "rb").read()
rd = lambda img, a, n: sfc(bytes(img[a:a + n]), p0=a - APP_BASE)
def put(img, a, plain): img[a:a + len(plain)] = sfc(plain, p0=a - APP_BASE)

ok(m.layout_of(bytes(bk)) == 1, "sauvegarde reconnue en répartition 1")
# cas ajoutés : un preset en 51 (copie du preset 0) et une IR valide en 31
put(bk, m.l1_preset(50), rd(bk, 0xA2000, 0x1000))
meta = bytearray(rd(bk, m.L1["meta"], 0x2000)); o = 16 + 24 * 30
meta[o:o + 24] = struct.pack("<HBB", 100, 1, 0) + b"IR de test".ljust(20, b"\0"); put(bk, m.L1["meta"], bytes(meta))
img, rep = m.migrate(bytes(bk), app)
print("\n".join("     " + r for r in rep))

ok(img[:APP_BASE] == bytes(bk[:APP_BASE]), "SPL identique")
ok(m.layout_of(img) == 2, "image reconnue en répartition 2")
ents = check_area(sfc(img[APP_BASE:m.L2["vm"]]), m.L2["vm"] - APP_BASE)
pos = {e["name"]: (e["off"], e["size"]) for e in ents}
ok(pos.get("VM") == (m.L2["vm"], m.L2["btif"] - m.L2["vm"]) and pos.get("BTIF") == (m.L2["btif"], 0x1000), "répertoire : VM et BTIF en adresses absolues")
ok(img[m.L2["vm"]:] == b"\xff" * (0x100000 - m.L2["vm"]), "VM et BTIF laissés vides")
n_pre = 0
for i in range(m.PRESETS2):
    a = m.l1_preset(i)
    h = rd(bk, a, 16)
    if h[:4] != b"TBP1": continue
    ln = struct.unpack_from("<I", h, 4)[0]
    if not 0 < ln <= 0xFF0: continue
    n_pre += 1
    ok(rd(img, m.L2["presets"] + i * m.PRESET_SZ2, 16 + ln) == rd(bk, a, 16 + ln), f"preset {i + 1} recopié à l'identique")
ok(any("supprimés" in r and "51" in r for r in rep), "preset 51 supprimé et listé")
newm = rd(img, m.L2["meta"], 0x2000)
ok(newm[16 + 24 * 30 + 2] == 0 and any("IR" in r and "31" in r for r in rep), "IR 31 supprimée et listée")
for s in range(m.IR_N2):
    if meta[16 + 24 * s + 2]:
        ok(rd(img, m.L2["ir"] + s * 0x1000, 0x1000) == rd(bk, m.L1["ir"] + s * 0x1000, 0x1000), f"IR {s + 1} recopiée")
for s in range(m.NAM_N):
    if meta[16 + 24 * 32 + 32 * s + 8]:
        sz = struct.unpack_from("<I", meta, 16 + 24 * 32 + 32 * s)[0]
        ok(rd(img, m.L2["nam"] + s * 0x2000, sz) == rd(bk, m.L1["nam"] + s * 0x2000, sz), f"NAM {s + 1} recopiée")
ok(rd(img, m.L2["cab"] + 0xB000, 4) == rd(bk, m.L1["cab"] + 0xB000, 4), "répertoire des cabs à sa place")
# mise à jour fw7 -> fw7 : seul le programme change
img2 = m.update_app_l2(img, app[:-32] + bytes(32))
diff = [s for s in range(0, 0x100000, 0x1000) if img[s:s + 0x1000] != img2[s:s + 0x1000]]
ok(diff and max(diff) < m.L2["app_end"], f"mise à jour du programme : {len(diff)} secteur(s), tous sous {m.L2['app_end']:#x}")
print(f"\n{n_pre} presets vérifiés ; {'TOUT EST BON' if not fails else str(fails) + ' ÉCHEC(S)'}")
sys.exit(1 if fails else 0)
