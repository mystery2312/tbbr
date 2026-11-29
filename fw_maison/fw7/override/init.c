#include "app_config.h"
#include "asm/includes.h"
#include "system/init.h"
#include "system/task.h"
#include "app_core.h"
#include "irq.h"
#include "version.h"
#include "jiffies.h"
#include "system/timer.h"


#include <unistd.h>
long sysconf(int name)
{
    if (name == _SC_NPROCESSORS_CONF) {
        return CPU_CORE_NUM;
    } else {
        printf("[%s, %d][%d]is not supported yet\n", __FUNCTION__, __LINE__, name);
    }
    return -1;
}

int errno;
__attribute__((used)) int *__errno(void)
{
    return &errno;
}

volatile unsigned long jiffies = 10;

#if 0
volatile unsigned long hi_jiffies = 10;
/*
 * 测试cpu0,cpu1 stack用多少空间
 * 使用list_for_stack_info查看stack使用空间前，先在main函数最先调用init_for_stack_info初始化stack
 */
extern unsigned int stack_info_begin[];
extern unsigned int _stack_cpu0[];
extern unsigned int _stack1_cpu0[];
extern unsigned int _stack_cpu1[];
extern unsigned int _stack1_cpu1[];
extern unsigned int stack_info_end[];

#define STACK_MAG	0x87654321

void init_for_stack_info(void)
{
    unsigned int *buf;
    for (buf = stack_info_begin; buf < stack_info_end; buf++) {
        *buf = STACK_MAG;
    }
}
void list_for_stack_info(void)
{
    unsigned int *buf;
    unsigned int all_size;
    unsigned int use_size;
    printf("\r\n\r\n----------------------------------------------------------------------\r\n\r\n");
    for (buf = stack_info_begin; buf < _stack_cpu0; buf++) {
        if (*buf != STACK_MAG) {
            all_size = (unsigned int)(_stack_cpu0 - stack_info_begin) * 4;
            use_size = (unsigned int)(_stack_cpu0 - buf) * 4;
            printf("stack_cpu0  addr : 0x%08x , all size : %08d, used : %08d \r\n", (u32)stack_info_begin, all_size, use_size);
            break;
        }
    }
    for (buf = _stack_cpu0; buf < _stack1_cpu0; buf++) {
        if (*buf != STACK_MAG) {
            all_size = (unsigned int)(_stack1_cpu0 - _stack_cpu0) * 4;
            use_size = (unsigned int)(_stack1_cpu0 - buf) * 4;
            printf("stack1_cpu0 addr : 0x%08x , all size : %08d, used : %08d \r\n", (u32)_stack_cpu0, all_size, use_size);
            break;
        }
    }
    for (buf = _stack1_cpu0; buf < _stack_cpu1; buf++) {
        if (*buf != STACK_MAG) {
            all_size = (unsigned int)(_stack_cpu1 - _stack1_cpu0) * 4;
            use_size = (unsigned int)(_stack_cpu1 - buf) * 4;
            printf("stack_cpu1  addr : 0x%08x , all size : %08d, used : %08d \r\n", (u32)_stack1_cpu0, all_size, use_size);
            break;
        }
    }
    for (buf = _stack_cpu1; buf < stack_info_end; buf++) {
        if (*buf != STACK_MAG) {
            all_size = (unsigned int)(stack_info_end - _stack_cpu1) * 4;
            use_size = (unsigned int)(stack_info_end - buf) * 4;
            printf("stack1_cpu1 addr : 0x%08x , all size : %08d, used : %08d \r\n", (u32)_stack_cpu1, all_size, use_size);
            break;
        }
    }
    printf("----------------------------------------------------------------------\r\n\r\n");
}
#endif

extern volatile char cpu1_run_flag;
/* essai TBBR : comme le firmware d'origine, le cœur 1 ne fait tourner ni l'OS ni du code en flash. Il démarre, se déclare
   absent pour les écritures flash (cpu1_run_flag = 0 : le SDK n'a pas à le suspendre) et dort en RAM interne. Tout le
   système tourne sur le cœur 0. (Le vrai mode CPU_CORE_NUM == 1 exige une bibliothèque system mono-cœur absente du SDK.) */
/* #define TBBR_CPU1_PARKED : essai abandonné (le noyau double cœur exige le cœur 1 dans l'ordonnanceur) */
#ifdef TBBR_CPU1_PARKED
SEC_USED(.volatile_ram_code) __attribute__((noinline))
static void tbbr_cpu1_park(void)
{
    cpu1_run_flag = 0;                                  /* absent pour les opérations flash (cpu_enter_sfc_critical) */
    __asm__ volatile("csync");
    __builtin_pi32v2_cli();
    while (1) {
        __asm__ volatile("idle");
    }
}
void cpu1_main(void)                                    /* en flash, comme d'origine : aucune écriture flash à ce stade */
{
    cpu1_run_flag = 1;                                  /* os_start (cœur 0) attend ce drapeau pour continuer */
    __asm__ volatile("csync");
    while (*(volatile u32 *)0x10008u & 8u) { }          /* os_start remet ce bit (démarrage du cœur 1) après avoir vu le drapeau */
    tbbr_cpu1_park();
}
#else
#if CPU_CORE_NUM == 1
SEC_USED(.volatile_ram_code)
#endif
#define TB_UPD ((volatile u32 *)0x1C7FD80u)                   /* zone de mise à jour (rescue.c) : [11..18] diagnostic v22 */
#define U_C1ST 11                                              /* jalons du cœur 1 (bits) */
#define U_B0   12                                              /* battements de tbbr_mon0 (cœur 0) */
#define U_B1   13                                              /* battements de tbbr_mon1 (cœur 1) */
#define U_PRB  14                                              /* passages de la sonde sous interruption (TIMER1) */
#define U_IPI  15                                              /* réponses du cœur 1 au test d'interruption */
#define U_IPM0 19                                              /* v22c : IPMASK du cœur 0 à l'entrée de main */
#define U_IPM1 20                                              /* v22c : IPMASK du cœur 1 à l'entrée de cpu1_main */
#define U_ICF0 21                                              /* v22c : ICFG du cœur 0 à l'entrée de main */
#define U_ICF1 22                                              /* v22c : ICFG du cœur 1 à l'entrée de cpu1_main */
void cpu1_main(void)
{
    cpu1_run_flag = 1;//标记CPU1启动
    TB_UPD[U_C1ST] |= 1u;                                      /* v22 : cœur 1 démarré */
    {   /* v22c : masque de priorité laissé au démarrage du cœur 1, puis remis à 0 (valeur attendue par le SDK sans
           CONFIG_IPMASK_ENABLE : l'interruption de changement de tâche est de priorité 0) */
        u32 icfg;
        __asm__ volatile("%0 = icfg" : "=r"(icfg));
        TB_UPD[U_IPM1] = q32DSP(1)->IPMASK;
        TB_UPD[U_ICF1] = icfg;
        q32DSP(1)->IPMASK = 0;
    }

    __local_irq_disable();

    interrupt_init();
    TB_UPD[U_C1ST] |= 2u;

    debug_init();
    TB_UPD[U_C1ST] |= 4u;

#if CPU_CORE_NUM > 1
    TB_UPD[U_C1ST] |= 8u;                                      /* entrée dans os_start (cœur 1) */
    os_start();
#else
    puts("\r\n\n cpu1_run... \r\n\n");
#endif

    __local_irq_enable();

#if defined CONFIG_UCOS_ENABLE ||  (CPU_CORE_NUM == 1)
    //在这句话之后 不可用操作系统接口,printf/puts等打印接口,并且需要替换单核专用的system库,
    while (1) {
        __asm__ volatile("idle");
    }
#endif
}
#endif /* TBBR_CPU1_PARKED */

void cpu_assert_debug()
{
#ifdef CONFIG_DEBUG_ENABLE
    log_flush();
    local_irq_disable();
#endif
    /* fw7 (diagnostic) : pas de redémarrage, le message d'assertion reste à l'écran ; chien de garde effacé ;
       HOME à l'allumage pour sortir */
    {
        extern void lcdcon_exc(void), tbbr_wdt_clear(void);
        volatile u32 n;
        lcdcon_exc();
        puts("ASSERT : arret (HOME a l'allumage pour sortir)\n");
        for (;;) { tbbr_wdt_clear(); for (n = 0; n < 2000000u; n++) { } }
    }
}

#ifdef RTOS_STACK_CHECK_ENABLE
static void rtos_stack_check_func(void *p)
{
#if 0
    char *pWriteBuffer = malloc(2048);
    if (!pWriteBuffer) {
        return;
    }
    extern void vTaskList(char *pcWriteBuffer);
    vTaskList(pWriteBuffer);
    printf(" \n\ntask_name          task_state priority stack task_num\n%s\n", pWriteBuffer);
    free(pWriteBuffer);
#else
    extern void get_task_state(void *parm);
    get_task_state(NULL); //1分钟以内调用一次才准确
#endif

    dump_cpu_irq_usage();
    /* dump_os_sw_cnt(); */
    malloc_stats();
#if configCPU_USAGE_CALCULATE
    extern unsigned char ucGetCpuUsage(unsigned char cpuid);
    printf("cpu0 use: %d%%, cpu1 use: %d%%\n", ucGetCpuUsage(0), ucGetCpuUsage(1));
#endif
    /*cpu_effic_calc();*/
}
#endif

#ifdef MEM_LEAK_CHECK_ENABLE
#include "mem_leak_test.h"
static void malloc_debug_dump(void *p)
{
    malloc_stats();
    malloc_debug_show();
    malloc_dump();
}
#endif

extern void setup_arch(void);
extern int sys_timer_init(void);
extern void app_main(void);
extern void sdfile_ext_mount_init(void);
void __attribute__((weak)) board_init() {}
void __attribute__((weak)) board_early_init() {}

/* essai TBBR : copie de apps/common/system/init.c du SDK AC79 (Apache-2.0) avec marqueurs d'étape et tâche de surveillance */
#include "os/os_api.h"
extern void tbbr_mark(u32 n);
extern void tbbr_mon0(void *p);
extern void tbbr_mon1(void *p);

/* ---- essai TBBR v22b : diagnostic des deux cœurs (lignes fixes en haut de l'écran, dessinables depuis les 2 cœurs) ---- */
extern void lcdcon_pin(int row, const char *s, unsigned int fg);
extern void *volatile tb_curtcb[2] __asm__("CurrentTCB");
extern u32 tb_xTaskGetTickCount(void) __asm__("xTaskGetTickCount");
extern int tb_eTaskGetState(void *h) __asm__("eTaskGetState");
extern void *tb_xTaskGetHandle(const char *name) __asm__("xTaskGetHandle");
static inline u32 tb_cpu(void) { u32 c; __asm__ volatile("%0 = cnum" : "=r"(c)); return c; }
static void tbbr_diag(int tag, int row)
{
    char b[96];
    u32 me = tb_cpu(), o = me ^ 1u;
    sprintf(b, "D%d@%u j%u a%u b%u p%u c%x", tag, (unsigned)me, (unsigned)jiffies, (unsigned)TB_UPD[U_B0], (unsigned)TB_UPD[U_B1],
            (unsigned)TB_UPD[U_PRB], (unsigned)TB_UPD[U_C1ST]);
    printf("%s\n", b);
    if (row >= 0) lcdcon_pin(row, b, 0x07E0);
    /* v22e : configuration matérielle des IRQ 120..127 (ICFG15 : 4 bits par IRQ, bit 0 = activée, bits 1..3 = priorité ;
       127 = changement de tâche du cœur 0, 126 = du cœur 1) et IRQ en attente 112..127 (IPND7), cœur 0 / cœur 1 */
    sprintf(b, "c15 %08x/%08x pd %04x/%04x", (unsigned)q32DSP(0)->ICFG15, (unsigned)q32DSP(1)->ICFG15,
            (unsigned)(q32DSP(0)->IPND7 & 0xFFFF), (unsigned)(q32DSP(1)->IPND7 & 0xFFFF));
    printf("%s\n", b);
    if (row >= 0) lcdcon_pin(row + 1, b, 0xFFE0);    {   /* v22c : état des tâches de surveillance (0 en cours, 1 prête, 2 bloquée, 3 suspendue, 4 supprimée) et compteur de
           ticks du système de tâches x (figé alors que j avance = ordonnanceur suspendu) */
        void *h0 = tb_xTaskGetHandle("#C0tbbr_mon0"), *h1 = tb_xTaskGetHandle("#C1tbbr_mon1");
        sprintf(b, "k%d/%d f%d s%d%d x%u", irq_lock_cnt[0], irq_lock_cnt[1], (int)cpu1_run_flag,
                h0 ? tb_eTaskGetState(h0) : 9, h1 ? tb_eTaskGetState(h1) : 9, (unsigned)tb_xTaskGetTickCount());
    }
    printf("%s\n", b);
    if (row >= 0) lcdcon_pin(row + 2, b, 0xFFE0);
}
/* test de l'interruption logicielle « autre cœur » qu'utilise le pilote flash du SDK pour garer l'autre cœur avant chaque
   écriture (124 = vers le cœur 1, bit 4 ; 125 = vers le cœur 0, bit 5) : si l'autre cœur ne répond pas, toute écriture
   flash fige la puce. Le test vise l'autre cœur que celui qui l'exécute. */
static volatile u32 tb_ipi_hits, tb_ipi_cpu;
SEC_USED(.volatile_ram_code) ___interrupt static void tbbr_ipi_isr(void)
{
    u32 c;
    __asm__ volatile("%0 = cnum" : "=r"(c));
    q32DSP(0)->ILAT_CLR = c ? BIT(4) : BIT(5);                 /* comme another_cpu_irq */
    tb_ipi_cpu = c;
    tb_ipi_hits++;
}
/* un essai d'IPI vers l'autre cœur avec la priorité prio : nombre de réponses (0 = aucune) */
static u32 tbbr_ipi_try(u32 prio, u32 *iters)
{
    u32 me = tb_cpu(), o = me ^ 1u, idx = o ? 124u : 125u, bit = o ? BIT(4) : BIT(5), t0, n = 0;
    request_irq(idx, prio, tbbr_ipi_isr, o);
    tb_ipi_hits = 0; tb_ipi_cpu = 9;
    __asm__ volatile("csync");
    q32DSP(0)->ILAT_SET = bit;
    t0 = jiffies;
    while (!tb_ipi_hits && (u32)(jiffies - t0) < 30u && ++n < 30000000u) { }
    if (!tb_ipi_hits) q32DSP(0)->ILAT_CLR = bit;
    *iters = n;
    return tb_ipi_hits;
}
extern void tb_swi_isr(void) __asm__("vSoftwareInterruptISR");
static void tbbr_ipi_test(void)
{
    volatile u32 *vec = (volatile u32 *)0x1C7FE00u;            /* table des vecteurs (request_irq) */
    u32 me = tb_cpu(), o = me ^ 1u, idx = o ? 124u : 125u;
    u32 old = vec[idx], n7, n1, n0, h7, h1, h0, fix = 0;
    char b[96];
    h7 = tbbr_ipi_try(7, &n7);
    h1 = tbbr_ipi_try(1, &n1);
    h0 = tbbr_ipi_try(0, &n0);
    request_irq(idx, 7, old ? (void (*)(void))old : tbbr_ipi_isr, o);   /* priorité 7 comme le SDK */
    TB_UPD[U_IPI] = h7 | (h1 << 8) | (h0 << 16);
    if (h1 && !h0) {
        /* v22e : l'autre cœur ne prend pas la priorité 0 : on réinscrit SON interruption de changement de tâche (127 pour le
           cœur 0, 126 pour le cœur 1) en priorité 1 */
        request_irq(0x7F - o, 1, tb_swi_isr, o);
        fix = 1;
    }
    sprintf(b, "IPI%u>%u p7%c p1%c p0%c%s", (unsigned)me, (unsigned)o, h7 ? '+' : '-', h1 ? '+' : '-', h0 ? '+' : '-',
            fix ? " FIX" : "");
    printf("%s n%u/%u/%u\n", b, (unsigned)n7, (unsigned)n1, (unsigned)n0);
    lcdcon_pin(4, b, h0 ? 0x07E0 : 0xF800);
    if (!h7) {
        /* l'autre cœur ne répond pas du tout : on continue sans le garer pendant les écritures flash, pour voir la suite */
        cpu1_run_flag = 0;
        puts("IPI: cpu1_run_flag=0 (contournement)\n");
    }
}static void tbbr_wait_ms(u32 ms)
{
    u32 t0 = jiffies, n = 0;
    while ((u32)(jiffies - t0) < ms / 10u && ++n < 200000000u) { }
}

static void app_task_handler(void *p)
{
    tbbr_mark(9);
    sys_timer_init();
    sys_timer_task_init();
    tbbr_mark(10);

#ifdef RTOS_STACK_CHECK_ENABLE
    sys_timer_add(NULL, rtos_stack_check_func, 60 * 1000);
#endif

#ifdef MEM_LEAK_CHECK_ENABLE
    malloc_debug_start();
    sys_timer_add(NULL, malloc_debug_dump, 60 * 1000);
#endif

    board_early_init();
    tbbr_mark(11);
    __do_initcall(early_initcall);
    tbbr_mark(12);
#ifdef CONFIG_SDFILE_EXT_ENABLE
    sdfile_ext_mount_init();
#endif
    __do_initcall(platform_initcall);
    tbbr_mark(13);
    board_init();
    tbbr_mark(14);

#ifdef RF_FCC_TEST_ENABLE
    u8 rf_fcc_test_init(void);
    if (rf_fcc_test_init()) {
#ifndef RF_FCC_IN_NORNAL_WORK
        while (1) {
            os_time_dly(10);
        }
#endif
    }
#endif

    __do_initcall(initcall);
    tbbr_mark(15);
    __do_initcall(module_initcall);
    tbbr_mark(16);
    app_core_init();
    tbbr_mark(17);
    __do_initcall(late_initcall);
    tbbr_mark(18);
    app_main();
    tbbr_mark(20);

#ifdef CONFIG_FINSH_ENABLE
    extern int finsh_system_init(void);
    finsh_system_init();
#endif

    int res;
    int msg[32];

    while (1) {
        res = os_task_pend("taskq", msg, ARRAY_SIZE(msg));
        if (res != OS_TASKQ) {
            continue;
        }
        app_core_msg_handler(msg);
    }
}

#if 0
/*__attribute__((always_inline))*/
//SEC_USED(.volatile_ram_code)
void early_putchar(char a)
{
    if (a == '\n') {
        JL_UART2->CON0 |= BIT(13);
        JL_UART2->BUF = '\r';
        __asm_csync();

        while ((JL_UART2->CON0 & BIT(15)) == 0);
    }
    JL_UART2->CON0 |= BIT(13);
    JL_UART2->BUF = a;
    __asm_csync();

    while ((JL_UART2->CON0 & BIT(15)) == 0);
}

void early_puts(char *s)
{
    do {
        early_putchar(*s);
    } while (*(++s));
}

#endif

int main()
{
    //init_for_stack_info();

    /* early_puts("WL8X SDK RUN !!!\r\n"); */

    __local_irq_disable();
    tbbr_mark(2);
    {   /* v22 : diagnostic remis à zéro (la trace ETM est activée par debug_init sur chaque cœur, comme d'origine) */
        u32 i, icfg;
        for (i = 11; i <= 22; i++) TB_UPD[i] = 0;
        /* v22c : masque de priorité laissé par le chargeur de démarrage sur le cœur 0, puis remis à 0 (le SDK sans
           CONFIG_IPMASK_ENABLE ne l'écrit jamais ; l'interruption de changement de tâche est de priorité 0) */
        __asm__ volatile("%0 = icfg" : "=r"(icfg));
        TB_UPD[U_IPM0] = q32DSP(0)->IPMASK;
        TB_UPD[U_ICF0] = icfg;
        q32DSP(0)->IPMASK = 0;
    }

    setup_arch();

#if CPU_CORE_NUM == 1
    EnableOtherCpu();
    //cpu1_run_flag = 0; //如果运行在SFC模式下,不希望写FLASH的时候会挂起CPU1,则打开这句话,但是需要保证cpu1_main调用到的所有函数全部放到内部ram或者sdram,防止写flash过程中引起死机
#endif

    os_init();
    tbbr_mark(7);

#if 0   /* v22f : PAS de tâche attachée au cœur 1 au-dessus des autres. L'ordonnanceur double cœur du SDK (xTaskSwitchContext)
           choisit la tâche du cœur 0 puis celle du cœur 1 en descendant les priorités sans jamais remonter : une tâche #C1 de
           priorité 30 proposée d'abord au cœur 0 puis rejetée faisait aussi sauter mon0 (#C0, 28) et btctrler (#C0, 19) ->
           le cœur 0 restait dans idle pour toujours (essais v13 à v22e). */
    os_task_create(tbbr_mon1, NULL, 30, 256, 0, "#C1tbbr_mon1");
#endif

    task_create(app_task_handler, NULL, "app_core");
    tbbr_mark(8);

#if CPU_CORE_NUM == 1 //本来改 prvIdleTask
    __local_irq_enable();
#endif

    os_start();

#if CPU_CORE_NUM > 1
    __local_irq_enable();
#endif

#if defined CONFIG_UCOS_ENABLE
    while (1) {
        __asm__ volatile("idle");
    }
#endif

    return 0;
}

int eSystemConfirmStopStatus(void)
{
    /* 系统进入在未来时间里，无任务超时唤醒，可根据用户选择系统停止，或者系统定时唤醒(100ms) */
    //1:Endless Sleep
    //0:100 ms wakeup
    return 0;
}

#define CONFIG_BT_ENABLE_SPINLOCK	1

#if CONFIG_BT_ENABLE_SPINLOCK && CPU_CORE_NUM > 1

static volatile u32 bt_lock_cnt[CPU_CORE_NUM] SEC_USED(.volatile_ram) = {0};
static spinlock_t bt_lock SEC_USED(.volatile_ram) = {0};

__attribute__((always_inline))
void local_irq_disable(void)
{
    __local_irq_disable();
    if (bt_lock_cnt[current_cpu_id()]++ == 0) {
        arch_spin_lock(&bt_lock);
    }
}

__attribute__((always_inline))
void local_irq_enable(void)
{
    if (--bt_lock_cnt[current_cpu_id()] == 0) {
        arch_spin_unlock(&bt_lock);
    }
    __local_irq_enable();
}

#else

__attribute__((always_inline))
void local_irq_disable(void)
{
    sys_local_irq_disable();
}

__attribute__((always_inline))
void local_irq_enable(void)
{
    sys_local_irq_enable();
}

#endif

#ifdef CONFIG_IPMASK_ENABLE

//外部用到宏控制的函数, 库里面不能够内联
SEC_USED(.volatile_ram_code)
__attribute__((noinline))
void __local_irq_disable(void)
{
    __builtin_pi32v2_cli();
    q32DSP(current_cpu_id())->IPMASK = 7;//把中断优先级大于等于7的中断设定为不可屏蔽中断
    irq_lock_cnt[current_cpu_id()]++;
    __asm_csync();
    __builtin_pi32v2_sti();
}

//外部用到宏控制的函数, 库里面不能够内联
SEC_USED(.volatile_ram_code)
__attribute__((noinline))
void __local_irq_enable(void)
{
    if (--irq_lock_cnt[current_cpu_id()] == 0) {
        __builtin_pi32v2_cli();
        q32DSP(current_cpu_id())->IPMASK = 0;
        __asm_csync();
        __builtin_pi32v2_sti();
    }
}

//外部用到宏控制的函数, 库里面不能够内联
SEC_USED(.volatile_ram_code)
__attribute__((noinline))
int cpu_irq_disabled(void)
{
    int flag, flag2;
    __asm__ volatile("%0 = icfg" : "=r"(flag));
    int first = ((flag & 0x300) != 0x300) || (q32DSP(current_cpu_id())->IPMASK == 7);//不可屏蔽中断
    //只读一遍有可能出现实际上没关中断但又条件成立的情况，需要再读一次确保正确，读取前使用ssync也没效果，原因未知
    __asm__ volatile("%0 = icfg" : "=r"(flag2));
    int second = ((flag2 & 0x300) != 0x300) || (q32DSP(current_cpu_id())->IPMASK == 7);//不可屏蔽中断
    return (first && second);
}

#else

//外部用到宏控制的函数, 库里面不能够内联
SEC_USED(.volatile_ram_code)
__attribute__((noinline))
void __local_irq_disable(void)
{
    __builtin_pi32v2_cli();
    irq_lock_cnt[current_cpu_id()]++;
    __asm_csync();
}

//外部用到宏控制的函数, 库里面不能够内联
SEC_USED(.volatile_ram_code)
__attribute__((noinline))
void __local_irq_enable(void)
{
    if (--irq_lock_cnt[current_cpu_id()] == 0) {
        __asm_csync();
        __builtin_pi32v2_sti();
    }
}

//外部用到宏控制的函数, 库里面不能够内联
SEC_USED(.volatile_ram_code)
__attribute__((noinline))
int cpu_irq_disabled(void)
{
    int flag, flag2;
    __asm__ volatile("%0 = icfg" : "=r"(flag));
    int first = ((flag & 0x300) != 0x300);
    //只读一遍有可能出现实际上没关中断但又条件成立的情况，需要再读一次确保正确，读取前使用ssync也没效果，原因未知
    __asm__ volatile("%0 = icfg" : "=r"(flag2));
    int second = ((flag2 & 0x300) != 0x300);
    return (first && second);
}

#endif

__attribute__((always_inline))
int __local_irq_lock_cnt(void)
{
    __asm_csync();
    return irq_lock_cnt[current_cpu_id()];
}

__attribute__((always_inline))
int cpu_in_irq(void)
{
    int flag;
    __asm__ volatile("%0 = icfg" : "=r"(flag));
    return flag & 0xff;
}

__attribute__((always_inline))
void sys_local_irq_disable(void)
{
    __local_irq_disable();
    if (cpu_lock_cnt[current_cpu_id()]++ == 0) {
        asm volatile("lockset;");
    }
    __asm_csync();
}

__attribute__((always_inline))
void sys_local_irq_enable(void)
{
    __asm_csync();
    if (--cpu_lock_cnt[current_cpu_id()] == 0) {
        asm volatile("lockclr;");
    }
    __local_irq_enable();
}

// just fix build&link
#if !defined CONFIG_NET_ENABLE && !defined CONFIG_BT_ENABLE
__attribute__((weak)) void wf_set_phcom_cnt(u32 phcom_cnt)
{
}
#endif

/* SDK V1.2.13 : enveloppes appelées par ses bibliothèques */
__attribute__((used))
void __rt_local_irq_disable(void)
{
    local_irq_disable();
}
__attribute__((used))
void __rt_local_irq_enable(void)
{
    local_irq_enable();
}
