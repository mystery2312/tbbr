/* app_main.c (essai BLE TBBR) : d'après apps/demo/demo_ble/app_main.c du SDK AC79 (Apache-2.0), avec minuteries d'essai. */
#include "system/includes.h"
#include "app_config.h"
#include "generic/log.h"
#include "os/os_api.h"
#include "event/key_event.h"
#include "event/bt_event.h"
#include "event/device_event.h"
#include "btstack/avctp_user.h"

/*中断列表 */
const struct irq_info irq_info_table[] = {
    //中断号   //优先级0-7   //注册的cpu(0或1)
#ifdef CONFIG_IPMASK_ENABLE
    //不可屏蔽中断方法：支持写flash，但中断函数和调用函数和const要全部放在内部ram
    { IRQ_SOFT5_IDX,      6,   0    }, //此中断强制注册到cpu0
    { IRQ_SOFT4_IDX,      6,   1    }, //此中断强制注册到cpu1
#if 0 //如下，SPI1使用不可屏蔽中断设置,优先级固定7
    { IRQ_SPI1_IDX,      7,   1    },//中断强制注册到cpu0/1
#endif
#endif
#if CPU_CORE_NUM == 1
    { IRQ_SOFT5_IDX,      7,   0    }, //此中断强制注册到cpu0
    { IRQ_SOFT4_IDX,      7,   1    }, //此中断强制注册到cpu1
    { -2,     			-2,   -2   },//如果加入了该行, 那么只有该行之前的中断注册到对应核, 其他所有中断强制注册到CPU0
#endif

    { -1,     -1,   -1    },
};

/*任务列表 */
/* TBBR : tâches du système épinglées au cœur 0 (préfixe #C0, comme btctrler / btstack). Libres, elles passaient aussi sur le
   cœur 1 devant tbbr_core1 (priorité 5), qui calcule la moitié avant de la NAM : le cœur 0 l'attendait, blocs audio jusqu'à
   385 % de la période et craquements sur les presets avec NAM (mesuré le 2026-12-02 avec fw7 0.4 : 0 retard sans NAM). */
const struct task_info task_info_table[] = {
    {"#C0app_core",         15,     1024,   256   },
    {"#C0sys_event",        29,      512,   0     },
    {"#C0systimer",         14,      256,   0     },
    {"#C0sys_timer",         9,      512,   64    },
#ifdef CONFIG_BT_ENABLE
#if CPU_CORE_NUM > 1
    {"#C0btctrler",         19,      512,   384   },
    {"#C0btstack",          18,      1024,  384   },
#else
    {"btctrler",            19,      512,   384   },
    {"btstack",             18,      768,   384   },
#endif
#endif
    {0, 0},
};

static int main_key_event_handler(struct key_event *key)
{
#if CONFIG_BLE_MESH_ENABLE
    extern void input_key_handler(u8 key_status, u8 key_number);
    input_key_handler(key->action, key->value);
#endif
    return false;
}

static int main_dev_event_handler(struct device_event *event)
{
    switch (event->event) {
    case DEVICE_EVENT_IN:
        break;
    case DEVICE_EVENT_OUT:
        break;
    case DEVICE_EVENT_CHANGE:
        break;
    }
    return false;
}

/*
 * 默认的系统事件处理函数
 * 当所有活动的app的事件处理函数都返回false时此函数会被调用
 */
void app_default_event_handler(struct sys_event *event)
{
    switch (event->type) {
    case SYS_KEY_EVENT:
        main_key_event_handler((struct key_event *)event->payload);
        break;
    case SYS_DEVICE_EVENT:
        main_dev_event_handler((struct device_event *)event->payload);
        break;
    case SYS_BT_EVENT:
        extern int ble_demo_bt_event_handler(struct sys_event * event);
        extern void tbbr_mark_bit(u32 n, u32 val);
        tbbr_mark_bit(21, event->from == BT_EVENT_FROM_CON ? ((struct bt_event *)event->payload)->event : 0x100 + event->from);
        ble_demo_bt_event_handler(event);
        if (event->from == BT_EVENT_FROM_CON && ((struct bt_event *)event->payload)->event == BT_STATUS_INIT_OK) tbbr_mark_bit(22, 0);   /* bt_ble_init fait */
        break;
    default:
        ASSERT(0, "unknow event type: %s\n", __func__);
        break;
    }
}

/*
 * 应用程序主函数
 */
/* ---------------- fw7 : TBBR sur le système de tâches du SDK ----------------
 * Tâches (règle de l'ordonnanceur double cœur du SDK : jamais une tâche #C1 plus prioritaire que des tâches #C0) :
 *   #C0tbbr_audio  28 : initialisation de TBBR, puis un demi-tampon ALINK par réveil (interruption ALINK, IRQ 11) ;
 *   #C0tbbr_ui     10 : écran (rendu / envoi des morceaux) quand il n'y a rien d'autre à faire ;
 *   #C1tbbr_core1   5 : NAM et rendu d'écran du 2e cœur (boucle de core1.c), la plus basse de toutes.
 * Si l'interruption ALINK ne vient pas (bit d'activation inconnu), la tâche audio reprend la boucle de scrutation de fw6
 * (audio + écran dans la même boucle) : le son marche, mais les tâches plus basses du cœur 0 n'ont plus de temps. */
/* #define TBBR_FW7_NOLCD   (diagnostic : écran laissé à la console du SDK) */
extern void tbbr_mark(u32 n);
void tbbr_stage(u32 n) { printf("TBBR etape %u\n", (unsigned)n); tbbr_mark(50 + n); }   /* LED : 51..56 */
extern void tbbr_fw_init(void);
extern int tbbr_audio_block(void);
extern int tbbr_audio_ready(void);
extern int tbbr_ui_step(void);
extern void tbbr_cpu1_main(void);
#define ALNK_CON2 (*(volatile u32 *)(0x12E00u + 0x08u))
static OS_SEM tbbr_audio_sem;

/* ---- horloge 396 MHz (comme fw6/clock.c) : PLL2_CON1 bits 0..11 = N, F = (N + 2) x 4 / 3 MHz (360 au démarrage, N = 268).
 * La flash (XIP) est suspendue pendant le changement : l'autre cœur est garé par le SDK (cpu_enter_sfc_critical, IPI comme
 * pour une écriture flash), interruptions coupées, et la bascule s'exécute en RAM. */
#define PLL2_CON1 (*(volatile u32 *)0x119ACu)
#define CACHE_CON (*(volatile u32 *)0x1EEE008u)
#define SFC_CON   (*(volatile u32 *)0x40200u)
extern void cpu_enter_sfc_critical(void *func, void *priv);
extern void cpu_exit_sfc_critical(void);
SEC_USED(.volatile_ram_code) static int __attribute__((noinline)) tb_pll2_switch(u32 n)
{
    volatile u32 c;
    u32 cache, sfc, t;
    for (t = 0; t < 2000000u; t++) if (CACHE_CON & 0x4000u) break;
    if (t >= 2000000u) return -1;
    cache = CACHE_CON;
    CACHE_CON = cache & ~0x300u;
    for (t = 0; t < 2000000u; t++) if (!(SFC_CON & 0x80000000u)) break;
    if (t >= 2000000u) { CACHE_CON = cache; return -2; }
    sfc = SFC_CON;
    SFC_CON = sfc & ~1u;
    __asm__ volatile ("csync" ::: "memory");
    for (c = 20000; c; c--) { }
    PLL2_CON1 = (PLL2_CON1 & ~0xFFFu) | (n & 0xFFFu);
    __asm__ volatile ("csync" ::: "memory");
    for (c = 400000; c; c--) { }
    for (t = 0; t < 2000000u; t++) if (CACHE_CON & 0x4000u) break;
    for (t = 0; t < 2000000u; t++) if (!(SFC_CON & 0x80000000u)) break;
    SFC_CON = sfc;
    __asm__ volatile ("csync" ::: "memory");
    for (c = 20000; c; c--) { }
    CACHE_CON = (CACHE_CON & ~0x300u) | (cache & 0x300u);
    __asm__ volatile ("csync" ::: "memory");
    return 0;
}
unsigned int clock_mhz(void) { return ((PLL2_CON1 & 0xFFFu) + 2u) * 4u / 3u; }
int clock_set_mhz(unsigned int mhz)
{
    int r;
    if (mhz < 240 || mhz > 480) return -10;
    cpu_enter_sfc_critical(0, 0);
    r = tb_pll2_switch(mhz * 3u / 4u - 2u);
    cpu_exit_sfc_critical();
    return r < 0 ? r : (int)clock_mhz();
}
/* JL_TIMER3 (libre sous le SDK : CON = 0) en compteur 16 bits libre, horloge lsb / prédiviseur 3, sans interruption.
   La charge se mesure en rapport (durée du traitement / intervalle entre deux blocs) : pas besoin de connaître sa fréquence. */
#define TMR3_CON (*(volatile u32 *)0x10700u)
#define TMR3_CNT (*(volatile u32 *)0x10704u)
#define TMR3_PRD (*(volatile u32 *)0x10708u)
static void tb_timer_start(void) { TMR3_CON = 0; TMR3_CNT = 0; TMR3_PRD = 0xFFFFu; TMR3_CON = (3u << 4) | (1u << 14) | 1u; }
static inline u32 tb_now(void) { return TMR3_CNT & 0xFFFFu; }
volatile u32 tbbr_alnk_irqs, tbbr_audio_mode;                     /* mode 1 = interruption, 2 = scrutation (repli) */
static volatile u32 tbbr_init_done;
/* diagnostic des craquements : instant de l'interruption (TIMER3) ; tbbr_audiodiag (lisible par la commande 0x15) :
   [0] retard max interruption -> début du traitement, [1] durée max du traitement, [2] période d'un bloc,
   [3] blocs allongés (retard + traitement complet > période : le bloc suivant démarre en retard), en pas du TIMER3 ;
   [5] VRAIS débordements (retard + son du bloc > période : la moitié a déjà été reprise par le DMA -> craquement),
   [6] durée max du son seul (process_half), [7] durée max du reste (boutons, batterie, USB, Bluetooth, protocole) ;
   [0] [1] [6] [7] remis à zéro toutes les ~10 s. */
volatile u32 tbbr_audiodiag[8];
static volatile u32 tbbr_irq_t, tbbr_proc_t;
static u32 tb_now(void);
void tbbr_proc_done(void) { tbbr_proc_t = tb_now(); }            /* main.c : fin de process_half (son du bloc écrit) */
static u32 tb_now(void);
___interrupt static void tbbr_alnk_isr(void)
{
    tbbr_irq_t = tb_now();
    ALNK_CON2 |= 2;                                                /* acquitte le demi-tampon (comme process_half) */
    if (ALNK_CON2 & (1u << 4)) ALNK_CON2 |= 1;
    tbbr_alnk_irqs++;
    os_sem_post(&tbbr_audio_sem);
}
static void tbbr_audio_task(void *p)
{
    u32 t0;
    (void)p;
#ifndef TBBR_FW7_NOLCD
    { extern volatile int lcdcon_quiet; lcdcon_quiet = 1; }
#endif     /* l'écran passe à TBBR */
    tbbr_fw_init();
    printf("horloge : %d MHz\n", clock_set_mhz(396));              /* comme fw6 : après l'init audio / USB */
    tbbr_mark(40);
    os_sem_create(&tbbr_audio_sem, 0);
    request_irq(IRQ_ALNK_IDX, 6, tbbr_alnk_isr, 0);
    t0 = jiffies;
    while (!tbbr_alnk_irqs && (u32)(jiffies - t0) < 5u) { }       /* ~50 ms : l'interruption arrive-t-elle ? */
    tbbr_init_done = 1;
    if (tbbr_alnk_irqs) {
        tbbr_audio_mode = 1;
        tbbr_mark(41);
        /* charge : durée de chaque traitement audio du cœur 0 rapportée à l'intervalle entre deux débuts de bloc (TIMER3) ;
           moyenne et pire bloc sur 375 blocs (~1 s), en % */
        u32 busy = 0, span = 0, worst = 0, n = 0, prev = 0, have = 0;
        tb_timer_start();
        for (;;) {
            u32 a, d;
            u32 lat;
            os_sem_pend(&tbbr_audio_sem, 0);
            a = tb_now();
            lat = (a - tbbr_irq_t) & 0xFFFFu;
            if (lat > 0x8000u) lat = 0;                                 /* interruption arrivée après le début : pas un retard */
            tbbr_proc_t = a;
            if (!tbbr_audio_block()) continue;                          /* 2e IRQ de la même moitié */
            d = (tb_now() - a) & 0xFFFFu;
            {   /* son seul (jusqu'à tbbr_proc_done) et reste */
                u32 pr = (tbbr_proc_t - a) & 0xFFFFu, ex = d > pr ? d - pr : 0;
                if (pr > tbbr_audiodiag[6]) tbbr_audiodiag[6] = pr;
                if (ex > tbbr_audiodiag[7]) tbbr_audiodiag[7] = ex;
                if (tbbr_audiodiag[2] && lat + pr > tbbr_audiodiag[2]) tbbr_audiodiag[5]++;
            }
            if (have) {
                u32 p = (a - prev) & 0xFFFFu;
                if (lat > tbbr_audiodiag[0]) tbbr_audiodiag[0] = lat;
                if (d > tbbr_audiodiag[1]) tbbr_audiodiag[1] = d;
                if (p > tbbr_audiodiag[2] / 2u && p < tbbr_audiodiag[2] * 2u + 1u) tbbr_audiodiag[2] = (tbbr_audiodiag[2] * 7u + p) / 8u;
                else if (!tbbr_audiodiag[2]) tbbr_audiodiag[2] = p;
                if (tbbr_audiodiag[2] && lat + d > tbbr_audiodiag[2]) {
                    tbbr_audiodiag[3]++;
                    { extern void tbbr_late(void); tbbr_late(); }      /* « retards » de bbc stats */
                }
                if (++tbbr_audiodiag[4] >= 3750u) { tbbr_audiodiag[4] = 0; tbbr_audiodiag[0] = 0; tbbr_audiodiag[1] = 0; tbbr_audiodiag[6] = 0; tbbr_audiodiag[7] = 0; }
                if (p) { u32 pc = d * 100u / p; if (pc > worst) worst = pc; }
                busy += d; span += p;
                if (++n >= 375u) {
                    extern void tbbr_load_report(u32 avg, u32 worst);
                    tbbr_load_report(span ? (u32)((u64)busy * 100u / span) : 0, worst);
                    busy = 0; span = 0; worst = 0; n = 0;
                }
            }
            prev = a; have = 1;
        }
    }
    /* repli : boucle de fw6 (audio prioritaire, écran dans le temps libre) */
    tbbr_audio_mode = 2;
    tbbr_mark(42);
    for (;;) {
        if (tbbr_audio_ready()) tbbr_audio_block();
        else (void)tbbr_ui_step();
    }
}
static void tbbr_ui_task(void *p)
{
    (void)p;
    while (!tbbr_init_done) os_time_dly(1);
#ifdef TBBR_FW7_NOLCD
    for (;;) {                                                     /* état chaque seconde */
        extern volatile unsigned int tbbr_jiffies;
        printf("a%u irq%u blk%u\n", (unsigned)tbbr_audio_mode, (unsigned)tbbr_alnk_irqs, (unsigned)tbbr_jiffies);
        os_time_dly(100);
    }
#endif
    {   /* ~10 s de marche : démarrage « sain » pour rescue.c (sinon 3 démarrages d'affilée = retour en mode mise à jour) */
        extern void tbbr_healthy(void);
        u32 t0 = jiffies, ok = 0;
        if (tbbr_audio_mode != 1) { os_time_dly(1000); tbbr_healthy(); for (;;) os_time_dly(100); }   /* repli : l'écran est servi par la tâche audio */
        for (;;) {
            if (!ok && (u32)(jiffies - t0) >= 1000u) { tbbr_healthy(); ok = 1; }
            if (!tbbr_ui_step()) os_time_dly(1);
        }
    }
}
static void tbbr_core1_task(void *p)
{
    (void)p;
    while (!tbbr_init_done) os_time_dly(1);                     /* comme fw6 : le cœur 1 démarre après le logo et l'init */
    tbbr_cpu1_main();                                              /* ne revient pas */
}
void app_main()
{
    tbbr_mark(19);
    puts("------------- TBBR fw7 (RTOS) -------------\n");
    os_task_create(tbbr_audio_task, NULL, 28, 2048, 0, "#C0tbbr_audio");
    os_task_create(tbbr_ui_task, NULL, 10, 1024, 0, "#C0tbbr_ui");
    os_task_create(tbbr_core1_task, NULL, 5, 1024, 0, "#C1tbbr_core1");
    { extern void tbbr_ble_link_init(void); tbbr_ble_link_init(); }   /* liaison Bluetooth <-> protocole (ble_link.c) */
    { extern void bt_ble_module_init(void); bt_ble_module_init(); }   /* pile Bluetooth du SDK (comme demo_ble, oubliée au portage) */
}