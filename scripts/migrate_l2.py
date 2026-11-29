"""migrate_l2.py : image flash « répartition 2 » (fw7) à partir d'une sauvegarde en répartition 1 (fw6) et d'un app.bin.

    migrate_l2.py <sauvegarde fw6 flash_full_1MiB.bin> <app.bin fw7> <sortie.bin>

Répartition 2 (fw_maison/fw6/flashmap.h) :
    [0x00000, 0x04000) SPL (recopié tel quel) | [0x04000, 0x9E000) programme (répertoire JLFS + app.bin + cfg_tool.bin)
    0x9E000 NAM 16 x 8 Ko | 0xBE000 IR 24 x 4 Ko | 0xD6000 presets 48 x 2 Ko | 0xEE000 table (8 Ko)
    0xF0000 cabs d'usine (11 x 4 Ko + répertoire « TBC1 » à 0xFB000) | 0xFC000 VM du SDK (12 Ko) | 0xFF000 BTIF
Les données de TBBR sont déchiffrées à leur ancienne position puis rechiffrées à la nouvelle (le chiffrement SFC dépend
de l'adresse). Les secteurs vides (FF bruts) restent vides ; la VM et le BTIF sont laissés effacés (le SDK les initialise).
Presets des emplacements >= 48 : supprimés (listés dans le rapport ; la sauvegarde d'avant les garde). IR des emplacements >= 24 :
supprimées aussi (listées). Refus (aucune image écrite) seulement si un preset dépasse 2 Ko.
Répertoire JLFS : app_area_head / app.bin / cfg_tool.bin relatifs, VM / PRCT / BTIF / USR en adresses flash absolues.
"""
import sys, os, struct, hashlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mkfw
from mkfw import sfc, crc16, parse_dir, pack_entry, check_area, APP_BASE, FLASH_SIZE

L1 = dict(nam=0x60000, ir=0x80000, meta=0xA0000, cab=0xF3000)
L2 = dict(nam=0x9E000, ir=0xBE000, presets=0xD6000, meta=0xEE000, cab=0xF0000, vm=0xFC000, btif=0xFF000, app_end=0x9E000)
NAM_N, NAM_SZ, IR_N2, IR_SZ, PRESETS, PRESETS2, PRESET_SZ2, CAB_SZ = 16, 0x2000, 24, 0x1000, 80, 48, 0x800, 0xC000
TBP1, TBM1 = b"TBP1", 0x314D4254

def l1_preset(i): return 0xA2000 + i * 0x1000 if i < 32 else 0xC3000 + (i - 32) * 0x1000

def migrate(bk, app, test_app_end=None, cabs=None):
    """test_app_end : ESSAI seulement - programme jusqu'à cette adresse (par-dessus la zone NAM), captures NAM marquées absentes."""
    if test_app_end: L2["app_end"] = test_app_end
    if len(bk) != FLASH_SIZE: raise ValueError("sauvegarde : 1 Mio attendu")
    rd = lambda a, n: sfc(bk[a:a + n], p0=a - APP_BASE)
    img = bytearray(b"\xff" * FLASH_SIZE)
    img[:APP_BASE] = bk[:APP_BASE]                                   # SPL (jamais réécrit par bb_tool)
    def wr(a, data): img[a:a + len(data)] = sfc(data, p0=a - APP_BASE)
    def copy_sectors(src, dst, n):                                    # secteur par secteur, les secteurs vides restent vides
        for o in range(0, n, 0x1000):
            if bk[src + o:src + o + 0x1000] != b"\xff" * 0x1000: wr(dst + o, rd(src + o, 0x1000))
    report = []
    # --- table (struct meta : 16 o + 32 x 24 o (IR) + 16 x 32 o (NAM)) ---
    meta = bytearray(rd(L1["meta"], 0x2000))
    magic = struct.unpack_from("<I", meta)[0]
    if magic == TBM1:
        ir_dropped = []
        for s in range(IR_N2, 32):                                    # choix utilisateur (2026-11-28) : IR en trop supprimées
            o = 16 + 24 * s
            if meta[o + 2]:
                ir_dropped.append(f"{s + 1} « {bytes(meta[o + 4:o + 24]).split(b'\0')[0].decode('utf-8', 'replace')} »")
                meta[o:o + 24] = bytes(24)
        if ir_dropped:
            report.append(f"IR : {len(ir_dropped)} supprimées (au-delà de {IR_N2}) : " + ", ".join(ir_dropped)
                          + " — les presets qui les utilisaient gardent un baffle simulé")
        if test_app_end:                                              # ESSAI : zone NAM occupée par le programme
            for s in range(NAM_N): meta[16 + 24 * 32 + 32 * s + 8] = 0
        report.append("table : recopiée" + (" (NAM marquées absentes : essai)" if test_app_end else ""))
        wr(L2["meta"], bytes(meta))
    else:
        report.append("table : absente (pédale vierge)")
    # --- NAM, IR ---
    if not test_app_end: copy_sectors(L1["nam"], L2["nam"], NAM_N * NAM_SZ)
    copy_sectors(L1["ir"], L2["ir"], IR_N2 * IR_SZ)
    # --- presets : en-tête 16 o (TBP1, longueur, crc, étiquette) + JSON ---
    n_ok = 0; dropped = []
    for i in range(PRESETS):
        a = l1_preset(i)
        if bk[a:a + 16] == b"\xff" * 16: continue
        h = rd(a, 16)
        if h[:4] != TBP1: continue
        ln = struct.unpack_from("<I", h, 4)[0]
        if not 0 < ln <= 0x1000 - 16: continue
        if i >= PRESETS2:                                              # choix utilisateur (2026-11-28) : presets en trop supprimés
            js = rd(a, 16 + min(ln, 200))[16:]; k = js.find(b'"name":"')
            dropped.append(f"{i + 1} « {js[k + 8:js.find(b'"', k + 8)].decode('utf-8', 'replace')} »" if k >= 0 else str(i + 1))
            continue
        if ln > PRESET_SZ2 - 16: raise ValueError(f"preset {i} : {ln} o, plus que {PRESET_SZ2 - 16}")
        wr(L2["presets"] + i * PRESET_SZ2, rd(a, 16 + ln))
        n_ok += 1
    report.append(f"presets : {n_ok} recopiés" + (f" ; {len(dropped)} supprimés (au-delà de {PRESETS2}) : " + ", ".join(dropped) if dropped else ""))
    # --- cabs d'usine ---
    if cabs is not None:                                              # cabs d'usine fournis (installateur) : posés tels quels
        if len(cabs) != CAB_SZ or cabs[0xB000:0xB004] != b"TBC1": raise ValueError("cabs.bin invalide")
        wr(L2["cab"], cabs)
        report.append("cabs d'usine : posés (installateur)")
    else:
        copy_sectors(L1["cab"], L2["cab"], CAB_SZ)
        report.append("cabs d'usine : " + ("recopiés" if rd(L1["cab"] + 0xB000, 4) == b"TBC1" else "absents"))
    # --- programme + répertoire JLFS ---
    old = sfc(bk[APP_BASE:])
    ents = parse_dir(old)
    names = [e["name"] for e in ents]
    if names[:3] != ["app_area_head", "app.bin", "cfg_tool.bin"]: raise ValueError(f"répertoire inattendu : {names}")
    cfg = old[ents[2]["off"]:ents[2]["off"] + ents[2]["size"]]
    app = app + b"\0" * (-len(app) % 32)
    area = bytearray(b"\xff" * (L2["app_end"] - APP_BASE))
    app_off = 0x120
    cfg_off = app_off + len(app)
    end = cfg_off + len(cfg)
    if end > len(area): raise ValueError(f"programme trop grand : fin {APP_BASE + end:#x} > {L2['app_end']:#x}")
    area[app_off:cfg_off] = app
    area[cfg_off:end] = cfg
    rel = lambda a: a - APP_BASE
    # VM / PRCT / BTIF / USR : adresses flash ABSOLUES (vérifié 2026-11-28 : avec off = 0xF6000, le SDK a formaté sa VM
    # à 0xF6000 et effacé 4 secteurs de cabs). Seules les entrées app_area_head / app.bin / cfg_tool.bin sont relatives.
    newpos = {"VM": (L2["vm"], L2["btif"] - L2["vm"]), "PRCT": (0, L2["app_end"]),
              "BTIF": (L2["btif"], 0x1000), "USR": (L2["nam"], L2["vm"] - L2["nam"])}
    ents[1].update(off=app_off, size=len(app), dcrc=crc16(app))
    ents[2].update(off=cfg_off, size=len(cfg), dcrc=crc16(cfg))
    for e in ents[3:]:
        if e["name"] in newpos: e["off"], e["size"] = newpos[e["name"]]
    for i in range(1, len(ents)): area[32 * i:32 * i + 32] = pack_entry(ents[i])
    ents[0].update(size=end)
    ents[0]["dcrc"] = crc16(area[0x20:end])
    area[0:32] = pack_entry(ents[0])
    check_area(bytes(area), rel(L2["vm"]))
    img[APP_BASE:L2["app_end"]] = sfc(bytes(area))
    report.append(f"programme : {len(app)} o, fin {APP_BASE + end:#x} (limite {L2['app_end']:#x})")
    return bytes(img), report

def layout_of(img):
    """1 = répartition fw6 (VM d'origine), 2 = répartition fw7 (VM à 0xFC000), selon le répertoire JLFS de l'image."""
    try:
        ents = parse_dir(sfc(img[APP_BASE:APP_BASE + 0x400]))
    except Exception:
        return 0
    vm = next((e for e in ents if e["name"] == "VM"), None)
    return 2 if vm and vm["off"] == L2["vm"] else 1


def update_app_l2(cur, app):
    """Pédale déjà en répartition 2 : nouvelle image = image actuelle avec seulement le programme remplacé."""
    if layout_of(cur) != 2: raise ValueError("la pédale n'est pas en répartition 2")
    old = sfc(cur[APP_BASE:])
    ents = parse_dir(old)
    cfg = old[ents[2]["off"]:ents[2]["off"] + ents[2]["size"]]
    app = app + b"\0" * (-len(app) % 32)
    area = bytearray(b"\xff" * (L2["app_end"] - APP_BASE))
    app_off = 0x120; cfg_off = app_off + len(app); end = cfg_off + len(cfg)
    if end > len(area): raise ValueError(f"programme trop grand : fin {APP_BASE + end:#x} > {L2['app_end']:#x}")
    area[app_off:cfg_off] = app; area[cfg_off:end] = cfg
    ents[1].update(off=app_off, size=len(app), dcrc=crc16(app))
    ents[2].update(off=cfg_off, size=len(cfg), dcrc=crc16(cfg))
    for i in range(1, len(ents)): area[32 * i:32 * i + 32] = pack_entry(ents[i])
    ents[0].update(size=end); ents[0]["dcrc"] = crc16(area[0x20:end]); area[0:32] = pack_entry(ents[0])
    check_area(bytes(area), L2["vm"] - APP_BASE)
    img = bytearray(cur)
    img[APP_BASE:L2["app_end"]] = sfc(bytes(area))
    return bytes(img)


if __name__ == "__main__":
    bk = open(sys.argv[1], "rb").read()
    img, rep = migrate(bk, open(sys.argv[2], "rb").read(), int(sys.argv[4], 0) if len(sys.argv) > 4 else None)
    open(sys.argv[3], "wb").write(img)
    for r in rep: print(r)
    print("répertoire :")
    for e in parse_dir(sfc(img[APP_BASE:])):
        print(f"   {e['name']:14s} off={e['off']:#09x} size={e['size']:#08x} attr={e['attr']:#04x}")
    print(f"image écrite : {sys.argv[3]} (sha256 {hashlib.sha256(img).hexdigest()[:16]})")
