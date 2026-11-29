/* board.c (essai BLE sur la pédale) : d'après apps/demo/demo_ble/board/wl82/board.c du SDK AC79 (Apache-2.0).
 * Différences : pas de port série de débogage (PC03 n'est pas libre sur la pédale), pas d'initialisation
 * d'alimentation ni de réveil par broche (la pédale garde les réglages de son chargeur de démarrage, comme TBBR),
 * pas de clavier ADC. */
#include "app_config.h"

#include "system/includes.h"
#include "device/includes.h"
#include "asm/includes.h"

#if defined CONFIG_BT_ENABLE || defined CONFIG_WIFI_ENABLE
#include "wifi/wifi_connect.h"
const struct wifi_calibration_param wifi_calibration_param = {
    .xosc_l     = 0xb,
    .xosc_r     = 0xb,
    .pa_trim_data  = {1, 7, 4, 7, 11, 1, 7},
};
#endif

REGISTER_DEVICES(device_table) = {
    { 0, 0, 0 },
};

void board_early_init()
{
}

/* CONFIG_DEBUG_ENABLE : setup_arch appelle debug_uart_init -> console sur l'écran (lcdcon.c) au lieu du port série */
void debug_uart_init()
{
    extern void lcdcon_init(void);
    lcdcon_init();
}

/* valeurs relevées dans le power_init du firmware d'origine de la pédale (écritures P33 comparées à celles d'une compilation
   de la démo) : VDDIOM 3,2 V, VDDIOW 3,2 V, VDC14 1,60 V (DCDC interne), SYSVDD 1,38 V, reset basse tension 2,6 V */
#define TBBR_POWER { .vddiom_lev = VDDIOM_VOL_32V, .vddiow_lev = VDDIOW_VOL_32V, .vdc14_dcdc = 1, .vdc14_lev = VDC14_VOL_SEL_160V, .sysvdd_lev = SYSVDD_VOL_SEL_138V, .vlvd_enable = 1, .vlvd_value = VLVD_SEL_26V }
#ifdef TBBR_POWER
/* réglages d'alimentation (structure low_power_param du SDK) : TBBR_POWER = valeurs relevées dans le firmware d'origine */
static const struct low_power_param power_param = TBBR_POWER;
#endif

void board_init()
{
#ifdef TBBR_POWER
    {   /* relevé P33 sous M-VAVE en marche (BT actif) : ANA5 / ANA6 / ANA9 restent aux valeurs d'usine laissées par le chargeur
           (0x47 / 0x0B / 0x19) ; seul VLVD change. power_init sert à l'initialisation logicielle (low_power_hdl), puis on remet
           les régulateurs comme avant, comme le firmware d'origine. */
        u8 a5 = p33_rx_1byte(P3_ANA_CON5), a6 = p33_rx_1byte(P3_ANA_CON6), a9 = p33_rx_1byte(P3_ANA_CON9);
        power_init(&power_param);
        p33_tx_1byte(P3_ANA_CON5, a5); p33_tx_1byte(P3_ANA_CON6, a6); p33_tx_1byte(P3_ANA_CON9, a9);
    }
#endif
    /* fw7 : pas de pilote ADC du SDK (scrutation périodique) : TBBR lit l'ADC lui-même (potard, boutons, batterie) */
    void cfg_file_parse(void);
    cfg_file_parse();
}
