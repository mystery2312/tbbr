/* ble_link.c (fw7) : liaison série Bluetooth LE <-> protocole de TBBR.
 *
 * Trames A5 brutes de l'app ([A5][cmd][len lo][len hi][payload][xor], comme BleTransport de transport.js), découpées
 * librement en paquets BLE (en USB, les mêmes trames voyagent dans des SysEx).
 *   - réception : le téléphone écrit sur la caractéristique 0xAE01 (service 0xAE30 du profil « multi » du SDK,
 *     override/le_multi_trans.c) -> file rxq (tâche Bluetooth) -> tbbr_ble_poll() (tâche audio, comme usb_midi_poll)
 *     reconstitue les trames et les remet à proto_frames_raw() ;
 *   - émission : proto.c (send_frame) met chaque message dans txq si le téléphone est abonné aux notifications de
 *     0xAE02 ; une minuterie du système (10 ms) les envoie par morceaux de la taille négociée (MTU - 3).
 * Deux appareils peuvent être connectés en même temps (app TBBR + contrôleur BLE-MIDI) : la liaison série suit la
 * connexion abonnée à 0xAE02, quelle qu'elle soit ; le BLE-MIDI accepte toutes les connexions.
 * Une seule file de chaque côté, un seul producteur et un seul consommateur : pas de verrou. */
#include "system/includes.h"

#define RXQ 4096u
#define TXQ 8192u
static u8 rxq[RXQ], txq[TXQ];
static volatile u32 rx_w, rx_r, tx_w, tx_r;
static volatile u8 ccc_on;
static volatile u16 mtu_pl = 20;

/* Deux connexions possibles (TRANS_MULTI_BLE_EN) : l'app TBBR est celle qui s'abonne aux notifications de 0xAE02.
 * Les autres (Chocolate, BLE-MIDI) ne servent qu'à tbbr_blemidi_rx() et n'ont pas de file d'émission. */
static volatile u16 app_h;                                              /* connexion de l'app, 0 = aucune */
#define MCONN 4u
static struct { u16 h, mtu; } mtus[MCONN];                              /* MTU négocié par connexion */

/* --- côté Bluetooth (override/le_multi_trans.c) --- */
void tbbr_ble_rx(const u8 *b, u16 n)
{
    u16 i;
    for (i = 0; i < n; i++) {
        if (rx_w - rx_r >= RXQ) break;                                   /* file pleine : le reste est perdu */
        rxq[rx_w % RXQ] = b[i];
        rx_w++;
    }
}
static void mtu_put(u16 h, u16 m)
{
    u32 i;
    if (m < 20) m = 20;
    for (i = 0; i < MCONN; i++) {
        if (mtus[i].h == h) { mtus[i].mtu = m; return; }
        if (!mtus[i].h) { mtus[i].h = h; mtus[i].mtu = m; return; }
    }
}
static u16 mtu_get(u16 h)
{
    u32 i;
    for (i = 0; i < MCONN; i++) if (mtus[i].h == h) return mtus[i].mtu;
    return 20;
}
void tbbr_ble_ccc_conn(u16 h, int on)                                   /* abonnement à 0xAE02 */
{
    if (on) {
        if (app_h != h) tx_r = tx_w;                                    /* autre app : ne pas lui envoyer les restes */
        app_h = h;
        mtu_pl = mtu_get(h);
        ccc_on = 1;                                                     /* l'app prend la liaison série */
    } else if (h == app_h) {
        ccc_on = 0;
        app_h = 0;
        tx_r = tx_w;                                                    /* réponses de l'ancienne liaison abandonnées */
    }
}
void tbbr_ble_disc(u16 h)
{
    u32 i;
    for (i = 0; i < MCONN; i++) if (mtus[i].h == h) mtus[i].h = 0;
    if (h == app_h) {
        ccc_on = 0;
        app_h = 0;
        tx_r = tx_w;
    }
}
void tbbr_ble_mtu_conn(u16 h, u16 m)
{
    mtu_put(h, m);
    if (h == app_h) mtu_pl = m < 20 ? 20 : m;
}
u16 tbbr_ble_app_handle(void) { return ccc_on ? app_h : 0; }

/* --- côté TBBR (proto.c, tâche audio) --- */
int tbbr_ble_active(void) { return ccc_on; }
u32 tbbr_ble_tx_free(void) { return ccc_on ? TXQ - (tx_w - tx_r) : 0xFFFFFFFFu; }   /* ~0 = BLE inactif */
int tbbr_ble_send(const u8 *m, u32 n)
{
    u32 i;
    if (!ccc_on || TXQ - (tx_w - tx_r) < n) return 0;
    for (i = 0; i < n; i++) txq[(tx_w + i) % TXQ] = m[i];
    tx_w += n;
    return 1;
}
void proto_frames_raw(const u8 *f, u32 n);
#define FR_MAX 4096u
static u8 fr[FR_MAX];
static u32 fr_len;
static void blemidi_drain(void);
void tbbr_ble_poll(void)
{
    blemidi_drain();
    while (rx_r != rx_w) {
        u8 b = rxq[rx_r % RXQ];
        rx_r++;
        if (!fr_len && b != 0xA5) continue;                              /* attente du début de trame */
        fr[fr_len++] = b;
        if (fr_len >= 4) {
            u32 need = 5u + (fr[2] | (u32)fr[3] << 8);
            if (need > FR_MAX) { fr_len = 0; continue; }                 /* longueur impossible : resynchronisation */
            if (fr_len == need) { proto_frames_raw(fr, need); fr_len = 0; }
        }
    }
}

/* --- BLE-MIDI (norme MIDI over Bluetooth LE) : M-VAVE Chocolate et autres contrôleurs ---
 * Paquet : [en-tête 1 0 t5..t0] puis messages, chacun précédé (ou non : statut courant) d'un octet d'horodatage
 * [1 t6..t0] ; un octet de statut a le bit 7 à 1, les données non. SysEx ignorés. Les messages décodés passent par une file
 * vers la tâche audio (tbbr_ble_poll) : Program Change -> preset, comme en USB.
 * Journal (diagnostic) tbbr_blelog : [0] = nombre ; entrées (type << 24) | données : 01 connexion, 02 déconnexion,
 * 10 paquet BLE-MIDI reçu (taille), 20 message MIDI décodé (statut, d1, d2). */
volatile u32 tbbr_blelog[4 + 256];
void tbbr_ble_event(u32 ev) { u32 i = tbbr_blelog[0]; tbbr_blelog[4 + (i & 255u)] = ev << 24; tbbr_blelog[0] = i + 1; }
static void blelog(u32 tag, u32 v) { u32 i = tbbr_blelog[0]; tbbr_blelog[4 + (i & 255u)] = (tag << 24) | (v & 0xFFFFFFu); tbbr_blelog[0] = i + 1; }
#define MQ 64u
static volatile u32 mq[MQ], mq_w, mq_r;                                 /* messages MIDI : statut | d1 << 8 | d2 << 16 */
static void midi_msg(u32 st, u32 d1, u32 d2)
{
    blelog(0x20, (st << 16) | (d1 << 8) | d2);
    if (mq_w - mq_r < MQ) { mq[mq_w % MQ] = st | (d1 << 8) | (d2 << 16); mq_w++; }
}
static u32 midi_len(u32 st)                                             /* octets de données d'un message de canal */
{
    u32 h = st & 0xF0;
    return (h == 0xC0 || h == 0xD0) ? 1 : (h >= 0x80 && h <= 0xE0) ? 2 : 0;
}
void tbbr_blemidi_rx(const u8 *b, u16 n)
{
    u32 i = 1, st = 0, d[2], k;
    blelog(0x10, n);
    if (n < 2 || !(b[0] & 0x80)) return;                                /* pas d'en-tête BLE-MIDI */
    while (i < n) {
        if (b[i] & 0x80) {                                              /* horodatage, éventuellement suivi d'un statut */
            i++;
            if (i >= n) break;
            if (b[i] & 0x80) {
                st = b[i++];
                if (st == 0xF0) { while (i < n && b[i] != 0xF7) i++; i++; st = 0; continue; }   /* SysEx ignoré */
                if (st >= 0xF8) { st = 0; continue; }                   /* temps réel : ignoré */
            }
        }
        if (!st || !midi_len(st)) { i++; continue; }
        for (k = 0; k < midi_len(st) && i < n && !(b[i] & 0x80); k++) d[k] = b[i++];
        if (k == midi_len(st)) midi_msg(st, d[0], k > 1 ? d[1] : 0);
    }
}
static void blemidi_drain(void)                                         /* tâche audio */
{
    void proto_midi_program(int ch, int prog);
    while (mq_r != mq_w) {
        u32 m = mq[mq_r % MQ];
        mq_r++;
        if ((m & 0xF0) == 0xC0) proto_midi_program((int)(m & 0x0F), (int)((m >> 8) & 0x7F));
    }
}

/* --- envoi (minuterie du système, contexte du SDK) --- */
int tbbr_ble_tx_raw(const u8 *d, u16 n);                                 /* override/le_multi_trans.c : 1 = envoyé */
static void ble_drain(void *p)
{
    static u8 chunk[256];
    (void)p;
    while (ccc_on && tx_r != tx_w) {
        u32 n = tx_w - tx_r, k, m = mtu_pl > sizeof(chunk) ? sizeof(chunk) : mtu_pl;
        if (n > m) n = m;
        for (k = 0; k < n; k++) chunk[k] = txq[(tx_r + k) % TXQ];
        if (!tbbr_ble_tx_raw(chunk, (u16)n)) break;                      /* tampon d'envoi plein : prochain tour */
        tx_r += n;
    }
}
void tbbr_ble_link_init(void) { sys_timer_add(NULL, ble_drain, 10); }
