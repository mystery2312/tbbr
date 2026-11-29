"""make_le_multi_trans.py : produit override/le_multi_trans.c et .h depuis apps/common/ble/multi_demo du SDK AC79 (Apache-2.0).

Plusieurs connexions BLE simultanées (TRANS_MULTI_BLE_EN, 2 esclaves) : l'app TBBR (liaison série 0xAE01 / 0xAE02 du service
0xAE30, suivie par la connexion abonnée à 0xAE02) et le M-VAVE Chocolate ou tout contrôleur BLE-MIDI (service BLE-MIDI
standard, accepté sur toutes les connexions). Nom « TBBR BlackBox », annonce du service BLE-MIDI, connexion réactive.
Changements marqués « TBBR ».

    python make_le_multi_trans.py <dossier SDK>
"""
import sys, os
sdk = sys.argv[1]
here = os.path.dirname(os.path.abspath(__file__))
src = os.path.join(sdk, "apps", "common", "ble", "multi_demo", "le_multi_trans.c")
hsrc = os.path.join(sdk, "apps", "common", "ble", "multi_demo", "le_multi_trans.h")
t = open(src, encoding="utf-8", errors="surrogateescape", newline="").read()
nl = "\r\n" if "\r\n" in t else "\n"

def rep(a, b, count=1):
    global t
    a = a.replace("\n", nl); b = b.replace("\n", nl)
    n = t.count(a)
    if n != count: sys.exit(f"motif trouvé {n} fois (attendu {count}) : {a[:80]!r}")
    t = t.replace(a, b)

# --- écriture : liaison série TBBR sur 0xAE01 (plus d'écho de démonstration) ---
i = t.index("    case ATT_CHARACTERISTIC_ae01_01_VALUE_HANDLE:")
j = t.index("    case ATT_CHARACTERISTIC_ae03_01_VALUE_HANDLE:", i)
t = t[:i] + nl.join([
    "    case TBBR_BLEMIDI_VALUE_HANDLE:   /* TBBR : MIDI reçu en BLE-MIDI (Chocolate, contrôleurs) */",
    "        { extern void tbbr_blemidi_rx(const u8 *b, u16 n); tbbr_blemidi_rx(buffer, buffer_size); }",
    "        break;", "",
    "    case TBBR_BLEMIDI_CCC_HANDLE:",
    "        multi_att_set_ccc_config(connection_handle, handle, buffer[0]);",
    "        ble_enable_new_dev_adv();     /* TBBR : place pour un 2e appareil */",
    "        break;", "",
    "    case ATT_CHARACTERISTIC_ae01_01_VALUE_HANDLE:",
    "        { extern void tbbr_ble_rx(const u8 *b, u16 n); tbbr_ble_rx(buffer, buffer_size); }   /* TBBR */",
    "        break;", "", ""]) + t[j:]
# abonnement de l'app aux notifications de 0xAE02 : cette connexion reçoit les réponses de TBBR
rep("    case ATT_CHARACTERISTIC_ae02_01_CLIENT_CONFIGURATION_HANDLE:\n#if TEST_SEND_DATA_RATE",
    "    case ATT_CHARACTERISTIC_ae02_01_CLIENT_CONFIGURATION_HANDLE:\n        { extern void tbbr_ble_ccc_conn(u16 h, int on); tbbr_ble_ccc_conn(connection_handle, buffer[0] != 0); }   /* TBBR */\n#if TEST_SEND_DATA_RATE")
# lecture BLE-MIDI : paquet vide (norme)
k = t.index("static uint16_t att_read_callback(")
k = t.index("    switch (handle) {", k) + len("    switch (handle) {")
t = t[:k] + nl + "    case TBBR_BLEMIDI_VALUE_HANDLE:   /* TBBR : lecture BLE-MIDI = paquet vide */" + nl + "        att_value_len = 0;" + nl + "        break;" + nl + t[k:]
# connexions / déconnexions / MTU
rep("                server_profile_start(server_con_handle[cur_dev_cid]);\n",
    "                server_profile_start(server_con_handle[cur_dev_cid]);\n                { extern void tbbr_ble_event(u32 ev); tbbr_ble_event(1); }   /* TBBR : journal */\n                sys_timeout_add(NULL, tbbr_new_adv, 1500);    /* TBBR : réannonce pour un 2e appareil */\n", 2)
rep("            server_con_handle[tmp_index] = 0;\n",
    "            server_con_handle[tmp_index] = 0;\n            { extern void tbbr_ble_disc(u16 h); extern void tbbr_ble_event(u32 ev); tbbr_ble_disc(tmp_handle); tbbr_ble_event(2); }   /* TBBR */\n")
rep("                ble_op_multi_att_set_send_mtu(tmp_handle, mtu);",
    "                ble_op_multi_att_set_send_mtu(tmp_handle, mtu);\n                { extern void tbbr_ble_mtu_conn(u16 h, u16 m); tbbr_ble_mtu_conn(tmp_handle, (u16)mtu); }   /* TBBR */")
rep("int ble_enable_new_dev_adv(void)\n{",
    "int ble_enable_new_dev_adv(void);\nstatic void tbbr_new_adv(void *p) { (void)p; ble_enable_new_dev_adv(); }   /* TBBR */\nint ble_enable_new_dev_adv(void)\n{")
# TBBR : la fonction du SDK passe cur_dev_cid sur l'index libre et n'y revient pas ; si le premier réarmement
# échoue (pile occupée), la minuterie ne peut plus réessayer. On retrouve la connexion active, on force l'arrêt
# puis le redémarrage de l'annonce, et on garde cur_dev_cid sur la connexion.
i = t.index("int ble_enable_new_dev_adv(void)" + nl + "{")
j = t.index(nl + "void trans_deal_passkey_input", i)
t = t[:i] + nl.join([
    "int ble_enable_new_dev_adv(void)",
    "{",
    "    s8 connected = MULTI_INVAIL_INDEX, idle;",
    "    int i;",
    "    for (i = 0; i < SUPPORT_MAX_SERVER; i++) {",
    "        if (server_con_handle[i]) { connected = (s8)i; break; }",
    "    }",
    "    if (connected == MULTI_INVAIL_INDEX) {",
    "        log_info(\"dev_doing\\n\");",
    "        return -1;",
    "    }",
    "    idle = mul_get_idle_dev_index(MULTI_ROLE_SERVER);",
    "    if (idle == MULTI_INVAIL_INDEX) {",
    "        log_info(\"no idle dev to do!!!\\n\");",
    "        return -2;",
    "    }",
    "    log_info(\"new_dev_adv\\n\");",
    "    cur_dev_cid = idle;",
    "    set_ble_work_state(idle, BLE_ST_IDLE);",
    "    ble_op_adv_enable(0);   /* TBBR : forcer une vraie réactivation */",
    "    bt_ble_adv_enable(1);",
    "    cur_dev_cid = connected; /* TBBR : garder la connexion active comme contexte */",
    "    return 0;",
    "}"]) + t[j:]
# nom, annonce, paramètres de connexion
rep("    name_p = bt_get_local_name();", "    name_p = \"TBBR BlackBox\";   /* TBBR */")
rep('    memcpy(&gap_device_name[gap_device_name_len], "(BLE)", ext_name_len);', '    ext_name_len = 0;   /* TBBR : pas de suffixe « (BLE) » */')
rep("    offset += make_eir_packet_val(&buf[offset], offset, HCI_EIR_DATATYPE_COMPLETE_16BIT_SERVICE_UUIDS, 0xAF30, 2);",
    "    {   /* TBBR : service BLE-MIDI annoncé (128 bits) : c'est ce que cherchent le Chocolate et les apps BLE-MIDI */\n"
    "        static const u8 blemidi_uuid[16] = {0x00, 0xc7, 0xc4, 0x4e, 0xe3, 0x6c, 0x51, 0xa7, 0x33, 0x4b, 0xe8, 0xed, 0x5a, 0x0e, 0xb8, 0x03};\n"
    "        offset += make_eir_packet_data(&buf[offset], offset, HCI_EIR_DATATYPE_COMPLETE_128BIT_SERVICE_UUIDS, (void *)blemidi_uuid, 16);\n    }")
i = t.index("static const struct conn_update_param_t connection_param_table[] = {")
j = t.index("};", i)
t = t[:i] + "static const struct conn_update_param_t connection_param_table[] = {" + nl + "    {6, 12, 0, 400},   /* TBBR : 7,5-15 ms, latence 0 */" + nl + "    {12, 24, 0, 400},  /* TBBR : repli 15-30 ms, latence 0 */" + nl + t[j:]
# envoi pour ble_link.c (connexion de l'app), avant le dernier #endif
k = t.rindex("#endif")
t = t[:k] + nl.join([
    "/* TBBR : envoi d'un morceau sur 0xAE02 à la connexion de l'app (ble_link.c) ; 1 = envoyé, 0 = plein ou pas d'app */",
    "int tbbr_ble_tx_raw(const u8 *d, u16 n)",
    "{",
    "    extern u16 tbbr_ble_app_handle(void);",
    "    u16 h = tbbr_ble_app_handle();",
    "    u32 rem = 0;",
    "    if (!h) return 0;",
    "    ble_op_multi_att_get_remain(h, &rem);",
    "    if (rem < n) return 0;",
    "    return app_send_user_data(h, ATT_CHARACTERISTIC_ae02_01_VALUE_HANDLE, (u8 *)d, n, ATT_OP_AUTO_READ_CCC) == 0;",
    "}", "", ""]) + t[k:]
hdr = ("/* le_multi_trans.c : produit par fw_maison/fw7/make_le_multi_trans.py depuis apps/common/ble/multi_demo/le_multi_trans.c du SDK" + nl +
       " * AC79 (Apache-2.0). Changements TBBR marqués « TBBR ». */" + nl)
open(os.path.join(here, "override", "le_multi_trans.c"), "w", encoding="utf-8", errors="surrogateescape", newline="").write(hdr + t)

# --- en-tête : table GATT + service BLE-MIDI ---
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
open(os.path.join(here, "override", "le_multi_trans.h"), "w", encoding="utf-8", errors="surrogateescape", newline="").write(
    "/* le_multi_trans.h : produit par make_le_multi_trans.py depuis le SDK AC79 (Apache-2.0) ; ajout TBBR : service BLE-MIDI. */" + hnl + h)
print("écrit : override/le_multi_trans.c et .h")
