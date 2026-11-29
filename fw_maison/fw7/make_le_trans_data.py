"""make_le_trans_data.py : produit override/le_trans_data.c à partir de apps/common/ble/le_trans_data.c du SDK AC79
(Apache-2.0) : liaison série TBBR (ble_link.c) sur 0xAE01 (écriture) / 0xAE02 (notifications), nom « TBBR BlackBox ».

    python make_le_trans_data.py <dossier SDK>
"""
import sys, os
sdk = sys.argv[1]
src = os.path.join(sdk, "apps", "common", "ble", "le_trans_data.c")
dst = os.path.join(os.path.dirname(os.path.abspath(__file__)), "override", "le_trans_data.c")
t = open(src, encoding="utf-8", errors="surrogateescape", newline="").read()
nl = "\r\n" if "\r\n" in t else "\n"

def rep(a, b, count=1):
    global t
    n = t.count(a)
    if n != count: sys.exit(f"motif trouvé {n} fois (attendu {count}) : {a[:80]!r}")
    t = t.replace(a, b)

# réception sur 0xAE01 : vers TBBR (plus d'écho de démonstration)
i = t.index("    case ATT_CHARACTERISTIC_ae01_01_VALUE_HANDLE:")
j = t.index("    case ATT_CHARACTERISTIC_ae03_01_VALUE_HANDLE:", i)
t = t[:i] + ("    case ATT_CHARACTERISTIC_ae01_01_VALUE_HANDLE:" + nl +
             "        { extern void tbbr_ble_rx(const u8 *b, u16 n); tbbr_ble_rx(buffer, buffer_size); }   /* TBBR */" + nl +
             "        break;" + nl + nl) + t[j:]
# abonnement aux notifications de 0xAE02
rep("    case ATT_CHARACTERISTIC_ae02_01_CLIENT_CONFIGURATION_HANDLE:" + nl + "#if TEST_SEND_DATA_RATE",
    "    case ATT_CHARACTERISTIC_ae02_01_CLIENT_CONFIGURATION_HANDLE:" + nl +
    "        { extern void tbbr_ble_ccc(int on); tbbr_ble_ccc(buffer[0] != 0); }   /* TBBR */" + nl + "#if TEST_SEND_DATA_RATE")
# déconnexion
rep("        con_handle = 0;" + nl, "        con_handle = 0;" + nl + "        { extern void tbbr_ble_ccc(int on); tbbr_ble_ccc(0); }   /* TBBR */" + nl)
# MTU négocié
rep("        ble_op_att_set_send_mtu(mtu);",
    "        ble_op_att_set_send_mtu(mtu);" + nl + "        { extern void tbbr_ble_mtu(u16 p); tbbr_ble_mtu((u16)mtu); }   /* TBBR */")
# nom
rep("    const char *name_p = bt_get_local_name();", "    const char *name_p = \"TBBR BlackBox\";   /* TBBR */")
rep('memcpy(&gap_device_name[gap_device_name_len], "(BLE)", ext_name_len);', '/* TBBR : pas de suffixe « (BLE) » */ ext_name_len = 0;')
# connexion réactive : créneaux de 7,5 à 15 ms, AUCUNE latence esclave (la démo demandait 20-30 ms avec latence 10 :
# un réglage écrit par l'app pouvait attendre ~300 ms), délai de rupture 4 s
i = t.index("static const struct conn_update_param_t connection_param_table[] = {")
j = t.index("};", i)
t = t[:i] + "static const struct conn_update_param_t connection_param_table[] = {" + nl + "    {6, 12, 0, 400},   /* TBBR : 7,5-15 ms, latence 0 */" + nl + "    {12, 24, 0, 400},  /* TBBR : repli 15-30 ms, latence 0 */" + nl + t[j:]
# --- BLE-MIDI standard (service 03B80E5A-EDE8-4B33-A751-6CE34EC4C700, caractéristique 7772E5DB-3868-4112-A1A9-F2669D106BF3),
#     comme la BlackBox d'origine : le M-VAVE Chocolate (central BLE) s'y connecte et envoie son MIDI ---
rep("    switch (handle) {" + nl + "    case ATT_CHARACTERISTIC_2a00_01_VALUE_HANDLE:" + nl + "        att_value_len = gap_device_name_len;",
    "    switch (handle) {" + nl + "    case TBBR_BLEMIDI_VALUE_HANDLE:   /* TBBR : lecture BLE-MIDI = paquet vide (norme) */" + nl + "        att_value_len = 0;" + nl + "        break;" + nl + nl +
    "    case ATT_CHARACTERISTIC_2a00_01_VALUE_HANDLE:" + nl + "        att_value_len = gap_device_name_len;")
rep("    case ATT_CHARACTERISTIC_ae01_01_VALUE_HANDLE:" + nl + "        { extern void tbbr_ble_rx(const u8 *b, u16 n); tbbr_ble_rx(buffer, buffer_size); }   /* TBBR */",
    "    case TBBR_BLEMIDI_VALUE_HANDLE:   /* TBBR : MIDI reçu en BLE-MIDI (Chocolate, contrôleurs) */" + nl +
    "        { extern void tbbr_blemidi_rx(const u8 *b, u16 n); tbbr_blemidi_rx(buffer, buffer_size); }" + nl + "        break;" + nl + nl +
    "    case TBBR_BLEMIDI_CCC_HANDLE:" + nl + "        att_set_ccc_config(handle, buffer[0]);" + nl + "        break;" + nl + nl +
    "    case ATT_CHARACTERISTIC_ae01_01_VALUE_HANDLE:" + nl + "        { extern void tbbr_ble_rx(const u8 *b, u16 n); tbbr_ble_rx(buffer, buffer_size); }   /* TBBR */")
rep("    offset += make_eir_packet_val(&buf[offset], offset, HCI_EIR_DATATYPE_COMPLETE_16BIT_SERVICE_UUIDS, 0xAF30, 2);",
    "    {   /* TBBR : service BLE-MIDI annoncé (128 bits) : c'est ce que cherchent le Chocolate et les apps BLE-MIDI */" + nl +
    "        static const u8 blemidi_uuid[16] = {0x00, 0xc7, 0xc4, 0x4e, 0xe3, 0x6c, 0x51, 0xa7, 0x33, 0x4b, 0xe8, 0xed, 0x5a, 0x0e, 0xb8, 0x03};" + nl +
    "        offset += make_eir_packet_data(&buf[offset], offset, HCI_EIR_DATATYPE_COMPLETE_128BIT_SERVICE_UUIDS, (void *)blemidi_uuid, 16);" + nl + "    }")
t = t.replace("        server_profile_start(con_handle);" + nl, "        server_profile_start(con_handle);" + nl + "        { extern void tbbr_ble_event(u32 ev); tbbr_ble_event(1); }   /* TBBR : journal */" + nl)
rep("        { extern void tbbr_ble_ccc(int on); tbbr_ble_ccc(0); }   /* TBBR */" + nl,
    "        { extern void tbbr_ble_ccc(int on); tbbr_ble_ccc(0); }   /* TBBR */" + nl + "        { extern void tbbr_ble_event(u32 ev); tbbr_ble_event(2); }" + nl)
# en-tête : table GATT + service BLE-MIDI (même format que la table du SDK : taille, drapeaux, poignée, UUID, valeur)
hsrc = os.path.join(sdk, "apps", "common", "ble", "include", "le_trans_data.h")
h = open(hsrc, encoding="utf-8", errors="surrogateescape", newline="").read()
hnl = "\r\n" if "\r\n" in h else "\n"
svc = "0x00, 0xc7, 0xc4, 0x4e, 0xe3, 0x6c, 0x51, 0xa7, 0x33, 0x4b, 0xe8, 0xed, 0x5a, 0x0e, 0xb8, 0x03"
chr_ = "0xf3, 0x6b, 0x10, 0x9d, 0x66, 0xf2, 0xa9, 0xa1, 0x12, 0x41, 0x68, 0x38, 0xdb, 0xe5, 0x72, 0x77"
add = hnl.join([
    "    // TBBR : 0x0090 PRIMARY_SERVICE BLE-MIDI 03B80E5A-EDE8-4B33-A751-6CE34EC4C700",
    "    0x18, 0x00, 0x02, 0x00, 0x90, 0x00, 0x00, 0x28, " + svc + ",",
    "    // TBBR : 0x0091 CHARACTERISTIC 7772E5DB-3868-4112-A1A9-F2669D106BF3 READ | WRITE_WITHOUT_RESPONSE | NOTIFY",
    "    0x1b, 0x00, 0x02, 0x00, 0x91, 0x00, 0x03, 0x28, 0x16, 0x92, 0x00, " + chr_ + ",",
    "    // TBBR : 0x0092 VALUE (DYNAMIC)",
    "    0x16, 0x00, 0x16, 0x01, 0x92, 0x00, " + chr_ + ",",
    "    // TBBR : 0x0093 CLIENT_CHARACTERISTIC_CONFIGURATION",
    "    0x0a, 0x00, 0x0a, 0x01, 0x93, 0x00, 0x02, 0x29, 0x00, 0x00,", ""])
k = h.index("    // END" + hnl + "    0x00, 0x00," + hnl + "};")
h = h[:k] + add + h[k:]
h = h.replace("// characteristics <--> handles", "// characteristics <--> handles" + hnl + "#define TBBR_BLEMIDI_VALUE_HANDLE 0x0092" + hnl + "#define TBBR_BLEMIDI_CCC_HANDLE 0x0093", 1)
hdst = os.path.join(os.path.dirname(dst), "le_trans_data.h")
open(hdst, "w", encoding="utf-8", errors="surrogateescape", newline="").write(
    "/* le_trans_data.h : produit par make_le_trans_data.py depuis le SDK AC79 (Apache-2.0) ; ajout TBBR : service BLE-MIDI. */" + hnl + h)
print("écrit :", hdst)
# envoi pour ble_link.c, avant le dernier #endif du fichier
k = t.rindex("#endif")
t = t[:k] + ("/* TBBR : envoi d'un morceau sur 0xAE02 (ble_link.c) ; 1 = envoyé, 0 = tampon plein ou pas de liaison */" + nl +
             "int tbbr_ble_tx_raw(const u8 *d, u16 n)" + nl + "{" + nl +
             "    if (!con_handle || app_send_user_data_check(n) == 0) return 0;" + nl +
             "    return app_send_user_data(ATT_CHARACTERISTIC_ae02_01_VALUE_HANDLE, d, n, ATT_OP_AUTO_READ_CCC) == 0;" + nl +
             "}" + nl + nl) + t[k:]
hdr = ("/* le_trans_data.c : produit par fw_maison/fw7/make_le_trans_data.py depuis apps/common/ble/le_trans_data.c du SDK AC79" + nl +
       " * (Apache-2.0). Changements TBBR marqués « TBBR » : liaison série (ble_link.c), nom « TBBR BlackBox ». */" + nl)
open(dst, "w", encoding="utf-8", errors="surrogateescape", newline="").write(hdr + t)
print("écrit :", dst)
