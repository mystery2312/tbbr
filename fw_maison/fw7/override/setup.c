#include "app_config.h"
#include "asm/includes.h"
#include "system/includes.h"
#include "asm/system_reset_reason.h"

/* essai TBBR : copie de cpu/wl82/setup.c du SDK AC79 (Apache-2.0) avec marqueurs d'étape (rescue.c : tbbr_mark) */
extern void tbbr_mark(u32 n);

void setup_arch()
{
    /*wdt_close();*/
    wdt_init(0xc);
    /* essai TBBR : chien de garde en RESET matériel (comme TBBR) au lieu du mode exception du SDK : un figeage complet des
       deux cœurs redémarre la puce (RAM conservée -> diagnostic et retour automatique en mode mise à jour par rescue.c) */
    p33_and_1byte(P3_VLD_KEEP, (u8)~BIT(6));                  /* WDT_EXPT_EN = 0 */
    p33_and_1byte(P3_WDT_CON, (u8)~BIT(5));                   /* WDTMD = 0 : reset */
    p33_or_1byte(P3_WDT_CON, BIT(6));                         /* effacement */
    tbbr_mark(3);

    clk_early_init();
    tbbr_mark(4);

    interrupt_init();
    tbbr_mark(5);

#ifdef CONFIG_DISABLE_P3_FSPG_CON
    p33_tx_1byte(P3_FSPG_CON, 0);
#endif

#ifdef CONFIG_DEBUG_ENABLE
    extern void debug_uart_init();
    debug_uart_init();
#ifdef __LOG_ENABLE
    log_early_init(10 * 1024);
#endif
#endif

    system_reset_reason_get();

    puts("\n~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~");
    printf("\n   WL82(AC791N) CHIP_ID: 0x%x  setup_arch %s %s", JL_INTEST->CHIP_ID, __DATE__, __TIME__);
    extern u32 SDRAM_SIZE, RAM0_SIZE, CACHE_RAM_SIZE, text_size, data_size, bss_size, ram0_bss_size, ram0_data_size, cache_ram_bss_size, cache_ram_data_size, HEAP_END, HEAP_BEGIN;

    printf("\nsys_clk = %d,sdram_clk = %d,hsb_clk = %d,lsb_clk = %d, sfc_clk = %d", clk_get("sys"), clk_get("sdram"), clk_get("hsb"), clk_get("timer"), clk_get("hsb") / (JL_SFC->BAUD + 1));

    printf("\nCODE+CONST SIZE = %d", (u32)&text_size);
    printf("\nSDRAM_SIZE = %d, DATA_SIZE = %d,BSS_SIZE = %d,REMAIN_SIZE = %d", (u32)&SDRAM_SIZE, (u32)&data_size, (u32)&bss_size, (u32)&SDRAM_SIZE - (u32)&data_size - (u32)&bss_size);
    printf("\nRAM_SIZE = %d,DATA_SIZE = %d,BSS_SIZE = %d,REMAIN_SIZE = %d", (u32)&RAM0_SIZE, (u32)&ram0_data_size, (u32)&ram0_bss_size, (u32)&RAM0_SIZE - (u32)&ram0_data_size - (u32)&ram0_bss_size);
    printf("\nCACHE_RAM_SIZE = %d,DATA_SIZE = %d, BSS_SIZE = %d,REMAIN_SIZE = %d", (u32)&CACHE_RAM_SIZE, (u32)&cache_ram_data_size, (u32)&cache_ram_bss_size, (u32)&CACHE_RAM_SIZE - (u32)&cache_ram_data_size - (u32)&cache_ram_bss_size);
    printf("\nHEAP_SIZE = %d", (u32)&HEAP_END - (u32)&HEAP_BEGIN);
    puts("\n~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~\n");

    extern void code_movable_init(void);
    code_movable_init();

    debug_init();
#if 0   /* essai TBBR : relais d'exception (rescue.S) — désactivé : avec lui la pédale se figeait au lieu de redémarrer */
    {
        extern void tbbr_exc(void);
        request_irq(1, 7, tbbr_exc, 255);
    }
#endif

    __crc16_mutex_init();

    p33_io_latch_init();
    tbbr_mark(6);
}

