/* rescue.c : secours et diagnostic du firmware d'essai BLE (repris de fw_maison/fw6/main.c : fw_main / go_uboot).
 *  - HOME (PA1) tenu à l'allumage -> mode mise à jour (UBOOT) ;
 *  - 3 démarrages d'affilée sans être déclaré « sain » (plantage en boucle) -> mode mise à jour ;
 *  - tâche tbbr_spin (créée dans main, priorité 1, ne dort jamais, sans base de temps de l'OS) :
 *    HOME enfoncé pendant l'essai -> mode mise à jour ; 3 min -> mode mise à jour ; 10 s -> « sain ».
 *  - marqueurs d'étape (tbbr_mark) gardés en RAM ; avant chaque passage en mode mise à jour, ils sont recopiés dans le
 *    journal de démarrage de TBBR (0x1C70000, conservé par UBOOT et la réécriture) : INFO « reset » de TBBR les affiche :
 *      stage = dernier marqueur, mark = masque des marqueurs atteints, load = cause*1000 + démarrages,
 *      boots - 1 = dernier évènement Bluetooth + 1 (0 = aucun), upS = secondes d'essai.
 * Zone de mise à jour (UPDATA_BEG = 0x1C7FD80, 128 o, hors ram0 : jamais effacée par le SDK) : [0..3] "usb_update_mode",
 * [24] dernier marqueur du démarrage précédent, [25] évènement BT, [27] masque, [28] dernier marqueur, [30] magic, [31] démarrages. */
typedef unsigned int u32;
#define PORT(x)   ((volatile u32 *)(0x50000u + 0x40u * (x)))
#define PA 0
#define R_IN  1
#define R_DIR 2
#define R_DIE 3
#define R_PU  4
#define R_PD  5
#define P33_SPI_CON (*(volatile u32 *)0x13E08u)
#define P33_SPI_DAT (*(volatile u32 *)0x13E0Cu)
#define UPD ((volatile u32 *)0x1C7FD80u)
#define RB  ((volatile u32 *)0x1C70000u)                           /* journal de démarrage de TBBR (fw6 main.c) */
#define TBBR_MAGIC 0x46573452u                                     /* FW_MAGIC de fw6 */
#define BOOT_MAGIC 0x54425253u                                     /* "SRBT" */
#define U_EXC   8                                                  /* [4..7] reti, rete, retx, rets ; [8] magic (rescue.S) */
#define EXC_MAGIC 0x45584350u
#define U_PREV  24
#define U_BTEV  25
#define U_MASK  27
#define U_LAST  28
#define U_MAGIC 30
#define U_COUNT 31
static void led_bits(u32 v);

__attribute__((section(".text.tbbr_rescue"))) static u32 p33_xfer(u32 b)
{
    P33_SPI_DAT = b;
    P33_SPI_CON |= 0x10;
    while (P33_SPI_CON & 2) { }
    return P33_SPI_DAT;
}
__attribute__((section(".text.tbbr_rescue"))) static void p33_cmd(u32 op, u32 reg, u32 val)
{
    P33_SPI_CON &= ~0x100u; P33_SPI_CON |= 0x1u;
    p33_xfer(op); p33_xfer(reg); p33_xfer(val);
    P33_SPI_CON &= ~0x101u;
}
/* recopie le diagnostic dans le journal de TBBR, puis mode mise à jour */
__attribute__((section(".text.tbbr_rescue"))) static void tbbr_exit(u32 cause, u32 up_s, u32 stage)
{
    u32 i;
    __asm__ volatile ("cli");
    for (i = 0; i < 32; i++) RB[i] = 0;
    RB[0] = TBBR_MAGIC;
    RB[4] = 2;                                                      /* RB_EXIT -> why "?" */
    if (cause == 3 && UPD[U_EXC] == EXC_MAGIC) {                    /* plantage par exception (relais tbbr_exc de rescue.S) */
        RB[2] = UPD[U_EXC - 4];                                     /* stage = reti */
        RB[18] = UPD[U_EXC - 3];                                    /* mark  = rete */
        RB[15] = UPD[U_EXC - 2];                                    /* load  = retx */
        RB[1] = UPD[U_EXC - 1];                                     /* boots - 1 = rets */
        RB[3] = stage * 375u;                                       /* upS = dernier marqueur */
    } else {
        RB[1] = UPD[U_BTEV];                                        /* TBBR ajoute 1 */
        RB[2] = stage;                                              /* RB_STAGE -> stage */
        RB[3] = up_s * 375u;                                        /* RB_HALVES -> upS */
        RB[15] = cause * 1000u + UPD[U_COUNT];                      /* RB_LOADMAX -> load */
        RB[18] = UPD[U_MASK];                                       /* -> mark */
    }
    UPD[U_EXC] = 0;
    UPD[U_MAGIC] = 0; UPD[U_COUNT] = 0;
    UPD[0] = 0x5F627375u; UPD[1] = 0x61647075u; UPD[2] = 0x6D5F6574u; UPD[3] = 0x0065646Fu;   /* "usb_update_mode\0" */
    p33_cmd(0x20, 0xA0, 0x10);
    for (;;) { }
}
static void diag_exit(u32 cause);
__attribute__((section(".text.tbbr_rescue"))) void tbbr_goto_uboot(void) { tbbr_exit(9, 0, UPD[U_LAST]); }

/* fw7 (diagnostic du démarrage) : journal en RAM à 0x1C70400 (hors .ram0_bss, conservé par le reset du chien de garde et
 * par UBOOT : relu par « bb_tool peek » avant la restauration).
 *   TR[0] = 'TRC7', TR[1] = démarrages ; puis 64 mots par démarrage (4 au plus, le 4e réutilisé) :
 *   [0] n°, [1] avancement (0x01.. entrée, 0x100+k effacement de la tranche k de .ram0_bss, 0x200 fin, 0x300 sortie de
 *   rescue, puis n = dernier tbbr_mark), [2] sp du SPL, [3] r0 du SPL, [4] icfg, [5]/[6] IPMASK c0/c1,
 *   [7] P3_WDT_CON | P3_VLD_KEEP << 8 (avant notre réglage), [8]/[9] ETM_PC0 c0/c1, [10] mot 0x1EEE008 (cache),
 *   [11] ETM_PC0 c1 après l'effacement, [12] somme des mots du code RAM en flash (lecture XIP lointaine),
 *   [16..31] ICFG00..15 c0, [32..39] IPND0..7 c0 (entrée), [40..55] ICFG00..15 c1, [56..63] IPND0..7 c0 (après). */
#define TR ((volatile u32 *)0x1C70400u)
#define TR_MAGIC 0x37435254u
#define DSPR(c, off) (*(volatile u32 *)(0x1EEF000u + 0x200u * (c) + (off)))
__attribute__((section(".text.tbbr_rescue"))) static u32 p33_rd(u32 reg)
{
    u32 v;
    P33_SPI_CON &= ~0x100u; P33_SPI_CON |= 0x1u;
    p33_xfer(0x80u | ((reg >> 8) & 3u)); p33_xfer(reg & 0xFFu); v = p33_xfer(0x5Eu);
    P33_SPI_CON &= ~0x101u;
    return v & 0xFFu;
}
__attribute__((section(".text.tbbr_rescue"))) static volatile u32 *tr_cur(void)
{
    u32 n = TR[1];
    if (TR[0] != TR_MAGIC || n < 1) return TR + 16 + 3 * 64;
    return TR + 16 + ((n > 4 ? 4 : n) - 1) * 64;
}
extern char _ram0_bss_vma[], _ram0_bss_size[], _ram0_data_lma[], _ram0_data_size[];
__attribute__((section(".text.tbbr_rescue"))) static void tr_boot(u32 r0)
{
    volatile u32 *t;
    u32 n, sp, i, k, a, v;
    __asm__ volatile ("%0 = sp" : "=r"(sp));
    if (TR[0] != TR_MAGIC || TR[1] > 1000u) { TR[0] = TR_MAGIC; for (i = 1; i < 16 + 4 * 64; i++) TR[i] = 0; }
    n = ++TR[1];
    t = TR + 16 + ((n > 4 ? 4 : n) - 1) * 64;
    for (i = 0; i < 64; i++) t[i] = 0;
    t[0] = n; t[1] = 0x01; t[2] = sp; t[3] = r0;
    __asm__ volatile ("%0 = icfg" : "=r"(v)); t[4] = v;
    t[5] = DSPR(0, 0x1A8); t[8] = DSPR(0, 0x1C4); t[10] = *(volatile u32 *)0x1EEE008u;
    for (i = 0; i < 16; i++) t[16 + i] = DSPR(0, 0x100 + 4 * i);
    for (i = 0; i < 8; i++) t[32 + i] = DSPR(0, 0x180 + 4 * i);
    t[1] = 0x02;
    t[7] = p33_rd(0x80) | (p33_rd(0x17) << 8);
    t[1] = 0x03;
    /* chien de garde : reset matériel après 1 s (0x0A), comme setup.c mais plus court ; tout figeage avant setup_arch
       redémarre donc la puce (3 démarrages ratés -> diag_exit -> UBOOT, journal relisible) */
    p33_cmd(0x40, 0x17, 0xBF);                                /* P3_VLD_KEEP &= ~BIT(6) : WDT_EXPT_EN = 0 */
    p33_cmd(0x00, 0x80, 0x00); p33_cmd(0x00, 0x80, 0x0A); p33_cmd(0x20, 0x80, 0x40); p33_cmd(0x20, 0x80, 0x10);
    t[1] = 0x04;
    t[6] = DSPR(1, 0x1A8); t[9] = DSPR(1, 0x1C4);
    for (i = 0; i < 16; i++) t[40 + i] = DSPR(1, 0x100 + 4 * i);
    t[1] = 0x05;
    for (v = 0, a = (u32)_ram0_data_lma; a < (u32)_ram0_data_lma + (u32)_ram0_data_size; a += 4) v += *(volatile u32 *)a;
    t[12] = v;
    t[1] = 0x06;
    /* (fw7h : l'effacement anticipé de .ram0_bss par tranches passait sans encombre ; retiré. La vraie cause était la fin
       de l'image jamais écrite : flashapp garde la zone [0x60000, …) sans --tout.) */
    (void)k;
    t[1] = 0x200;
    t[11] = DSPR(1, 0x1C4);
    for (i = 0; i < 8; i++) t[56 + i] = DSPR(0, 0x180 + 4 * i);
    p33_cmd(0x20, 0x80, 0x40);
    t[1] = 0x300;
}
__attribute__((section(".text.tbbr_rescue"))) void tbbr_rescue(u32 r0)
{
    volatile u32 *p = PORT(PA), i;
    p33_cmd(0x00, 0x94, 0);                                   /* P3_PINR_CON = 0 : pas de remise à zéro par broche */
    p[R_DIR] |= 2u; p[R_PD] &= ~2u; p[R_PU] |= 2u; p[R_DIE] |= 2u;   /* PA1 = HOME, entrée avec tirage haut */
    for (i = 0; i < 20000; i++) { }
    p33_cmd(0x20, 0x80, 0x40);                                /* chien de garde */
    if (!(p[R_IN] & 2u)) tbbr_exit(4, 0, 0);                  /* HOME enfoncé à l'allumage */
    if (UPD[U_MAGIC] != BOOT_MAGIC) {
        UPD[U_MAGIC] = BOOT_MAGIC; UPD[U_COUNT] = 0;
        UPD[U_PREV] = 0; UPD[U_BTEV] = 0; UPD[U_MASK] = 0; UPD[U_LAST] = 0; UPD[U_EXC] = 0;
        TR[0] = 0;                                                /* nouvelle série d'essais : journal remis à zéro */
    }
    UPD[U_PREV] = UPD[U_LAST]; UPD[U_LAST] = 1; UPD[U_MASK] |= 2u;
    if (++UPD[U_COUNT] >= 3) { UPD[U_LAST] = UPD[U_PREV]; diag_exit(3); }   /* plantage / figeage en boucle : relevés du démarrage précédent */
    tr_boot(r0);
}

extern void lcdcon_status(int line, const char *s, unsigned int fg);
static char *hx(char *p, u32 v, int n);
/* fw7 (diagnostic) : jalon affiché en binaire sur les 7 LED des touches (registre 74HC595 : PC5 horloge, PC6 verrou,
   PC8 donnée inversée ; bit 0 = HOME, 1 = FX ... 6 = CAB), copie de hc595_write de fw6 */
static void led_bits(u32 v)
{
    volatile u32 *pc = PORT(2);
    volatile u32 t;
    int i;
    pc[R_DIR] &= ~((1u << 5) | (1u << 6) | (1u << 8) | (1u << 7)); pc[R_DIE] |= (1u << 5) | (1u << 6) | (1u << 8) | (1u << 7);
    pc[0] &= ~(1u << 7);
    pc[0] &= ~(1u << 6);
    for (i = 7; i >= 0; i--) {
        pc[0] &= ~(1u << 5);
        if (v & (1u << i)) pc[0] &= ~(1u << 8); else pc[0] |= (1u << 8);
        for (t = 0; t < 40; t++) { }
        pc[0] |= (1u << 5);
        for (t = 0; t < 40; t++) { }
    }
    pc[0] |= (1u << 6);
}
void tbbr_mark(u32 n)
{
    char b[8], *q = b;
    u32 c;
    led_bits(n & 0x7F);                                            /* (pas de journal TR ici : 0x1C70400 = tas du SDK après main) */
    __asm__ volatile ("%0 = cnum" : "=r"(c));
    if (n < 32) UPD[U_MASK] |= 1u << n;
    UPD[U_LAST] = n;
    *q++ = 'm'; *q++ = 'k'; q = hx(q, n, 2); *q++ = '@'; *q++ = (char)('0' + (c & 1)); *q = 0;   /* v22b : dernier marqueur + cœur */
    lcdcon_status(1, b, 0x07FF);
}
/* fw7 : démarrage déclaré « sain » (appelé après ~10 s de marche) : remet à zéro le compteur de démarrages de rescue */
void tbbr_healthy(void) { UPD[U_COUNT] = 0; UPD[U_MASK] |= 1u << 25; }
void tbbr_mark_bit(u32 n, u32 val) { UPD[U_MASK] |= 1u << n; if (n == 21) UPD[U_BTEV] = val + 1; }

/* Surveillance en deux parties (2 cœurs ; dans ce SDK local_irq_disable prend un verrou global entre cœurs) :
 *  - tbbr_mon0 : cœur 0, priorité 28, réveillée par le tick (os_time_dly) : relève toutes les 10 ms le contexte sauvé de la
 *    tâche btctrler (TCB[0] -> pile : {psr, rets, reti} puis r0-r15, cf. vSoftwareInterruptISR) dans UPD[4..6], compte le
 *    temps, gère HOME (cause 1), 3 min (cause 2), « sain » à 10 s ;
 *  - tbbr_mon1 : cœur 1, priorité 30, boucle pure SANS appel système ni verrou : HOME (cause 5) même si tout le reste est figé.
 * Rapport (causes 1, 2, 5) dans l'INFO « reset » de TBBR : stage/mark/load = mots 2/1/0 du contexte de btctrler,
 * boots - 1 = dernier marqueur, upS = cause*1000 + secondes (mon0), why = "?". */
#define U_FRAME 4                                                  /* [4..6] contexte btctrler, [7] = 1 si trouvé */
#define U_BEAT  9                                                  /* battements de mon0 */
#define U_SECS  10
extern void os_time_dly(int ticks);
extern void lcdcon_status(int line, const char *s, unsigned int fg);
#define ETM_PC(cpu, k) (*(volatile u32 *)(0x1EEF000u + 0x200u * (cpu) + 0x1C4u + 4u * (k)))   /* q32DSP(cpu)->ETM_PCk (csfr.h) */
static char *hx(char *p, u32 v, int n) { while (n--) { u32 d = (v >> (4 * n)) & 15u; *p++ = (char)(d < 10 ? '0' + d : 'a' + d - 10); } return p; }
extern void *xTaskGetHandle(const char *name);
static void diag_exit(u32 cause)
{
    u32 i;
    __asm__ volatile ("cli");
    for (i = 0; i < 32; i++) RB[i] = 0;
    RB[0] = TBBR_MAGIC; RB[4] = 2;
    RB[2] = UPD[U_FRAME + 2]; RB[18] = UPD[U_FRAME + 1]; RB[15] = UPD[U_FRAME];
    RB[1] = UPD[U_LAST];
    RB[3] = (cause * 1000u + UPD[U_SECS]) * 375u;
    UPD[U_MAGIC] = 0; UPD[U_COUNT] = 0;
    UPD[0] = 0x5F627375u; UPD[1] = 0x61647075u; UPD[2] = 0x6D5F6574u; UPD[3] = 0x0065646Fu;
    p33_cmd(0x20, 0xA0, 0x10);
    for (;;) { }
}
/* v22 : sonde sous interruption = simple compteur (UPD[14]) ; les tâches de surveillance ne dessinent plus et ne bouclent
   plus sans fin : battements comptés dans UPD[12] (cœur 0) et UPD[13] (cœur 1), affichés par le cœur 0. */
#define U_C1ST 11
#define U_B0   12
#define U_B1   13
#define U_PRB  14
extern unsigned short usr_timer_add(void *priv, void (*func)(void *priv), u32 msec, unsigned char priority);
/* v22c : ligne en direct (ligne d'état 1, à partir de la colonne 7), dessinée par la sonde (interruption TIMER1 du cœur 0,
   toutes les 200 ms) : j = jiffies (tick matériel), x = compteur de ticks du système de tâches (figé alors que j avance =
   ordonnanceur suspendu), m = IPMASK des cœurs 0 et 1, e = dernière adresse du cœur 1 */
extern volatile unsigned long jiffies;
extern unsigned int xTaskGetTickCountFromISR(void);
extern void lcdcon_status_at(int line, int col, const char *s, unsigned int fg);
#define IPMASK_OF(cpu) (*(volatile u32 *)(0x1EEF000u + 0x200u * (cpu) + 0x1A8u))
static void tbbr_isr_probe(void *priv)
{
    char b[32], *q = b;
    (void)priv;
    UPD[U_PRB]++;
    *q++ = 'j'; q = hx(q, (u32)jiffies, 4); *q++ = ' ';
    *q++ = 'x'; q = hx(q, xTaskGetTickCountFromISR(), 4); *q++ = ' ';
    *q++ = 'm'; q = hx(q, IPMASK_OF(0), 1); q = hx(q, IPMASK_OF(1), 1); *q++ = ' ';
    /* v22d : registre ICFG des 2 cœurs vu par le bloc de débogage (q32DSP(n)->ICFG, mot 0x1B) */
    *q++ = 'i'; q = hx(q, *(volatile u32 *)(0x1EEF000u + 0x6Cu), 4); *q++ = '/';
    q = hx(q, *(volatile u32 *)(0x1EEF000u + 0x200u + 0x6Cu), 4);
    *q = 0;
    lcdcon_status_at(1, 7, b, 0xFFE0);
}
void tbbr_probe_start(void) { usr_timer_add(0, tbbr_isr_probe, 200, 1); }

extern void lcdcon_status_at(int line, int col, const char *s, unsigned int fg);
#define ETM_PC0(cpu) (*(volatile u32 *)(0x1EEF000u + 0x200u * (cpu) + 0x1C4u))      /* q32DSP(cpu)->ETM_PC0 */
/* battement d'un cœur sur la ligne d'état 0 : cœur 0 à gauche ("a"), cœur 1 à droite ("b"), avec la dernière adresse
   de branchement de L'AUTRE cœur (si l'autre cœur est figé, on voit où) */
static void tbbr_beat_draw(u32 me, u32 beats)
{
    char b[20], *q = b;
    *q++ = me ? 'b' : 'a'; q = hx(q, beats, 4); *q++ = ' ';
    q = hx(q, ETM_PC0(me ^ 1u) & 0xFFFFFFFu, 7); *q++ = ' '; *q = 0;
    lcdcon_status_at(0, me ? 17 : 0, b, me ? 0x07FF : 0x07E0);
}
void tbbr_mon0(void *arg)
{
    volatile u32 *p = PORT(PA);
    u32 low = 0, t = 0, healthy = 0;
    void *h = 0;
    (void)arg;
    UPD[U_FRAME] = UPD[U_FRAME + 1] = UPD[U_FRAME + 2] = UPD[U_FRAME + 3] = 0; UPD[U_SECS] = 0;
    tbbr_mark_bit(23, 0);
    for (;;) {
        os_time_dly(1);
        t++; UPD[U_BEAT]++; UPD[U_B0]++; UPD[U_SECS] = t / 100u; UPD[U_MASK] |= 1u << 24;
        if (!h) { h = xTaskGetHandle("#C0btctrler"); if (!h) h = xTaskGetHandle("btctrler"); }
        if (h) { volatile u32 *f = *(volatile u32 **)h; UPD[U_FRAME] = f[0]; UPD[U_FRAME + 1] = f[1]; UPD[U_FRAME + 2] = f[2]; UPD[U_FRAME + 3] = 1; }
        if ((t % 50u) == 0) tbbr_beat_draw(0, UPD[U_B0]);
        if (!healthy && t >= 1000u) { healthy = 1; UPD[U_COUNT] = 0; UPD[U_MASK] |= 1u << 25; }
        if (t >= 18000u) diag_exit(2);
        p[R_DIR] |= 2u; p[R_PD] &= ~2u; p[R_PU] |= 2u; p[R_DIE] |= 2u;
        if (!(p[R_IN] & 2u)) { if (++low > 30u) diag_exit(1); } else low = 0;
    }
}
void tbbr_mon1(void *arg)
{
    u32 t = 0;
    (void)arg;
    UPD[U_MASK] |= 1u << 0;                                       /* bit 0 : mon1 a démarré */
    UPD[U_C1ST] |= 0x10u;
    for (;;) {
        os_time_dly(1);
        t++; UPD[U_B1]++;
        if ((t % 50u) == 25u) tbbr_beat_draw(1, UPD[U_B1]);
    }
}