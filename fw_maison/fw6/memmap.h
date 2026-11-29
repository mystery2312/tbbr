/* memmap.h : carte de la RAM du firmware TBBR.
 * fw6 (sans système de tâches) : zones à adresses fixes, comme avant.
 * fw7 (TBBR_RTOS, sur le système de tâches du SDK) : la RAM appartient au SDK ; les mêmes zones sont des tableaux réservés
 * dans memmap.c (tailles TBBR_POOL1_SIZE / TBBR_POOL2_SIZE réglables pour laisser la place au SDK et au Bluetooth). */
#ifndef TBBR_MEMMAP_H
#define TBBR_MEMMAP_H

#ifndef TBBR_RTOS
#define MM_POOL1_LO   0x1C00000u            /* moteur : lignes de retard, réverbes, NAM, IR... (192 Ko) */
#define MM_POOL1_HI   0x1C30000u
#define MM_META       0x1C30000u            /* copie RAM de la table des presets (4 Ko) */
#define MM_CUR_JSON   0x1C31000u            /* JSON du preset en cours */
#define MM_PT_TX      0x1C50000u            /* tampons ALINK (2 x 128 mots chacun) */
#define MM_PT_RX      0x1C52000u
#define MM_POOL2_LO   0x1C54000u            /* moteur, 2e réserve (112 Ko) */
#define MM_POOL2_HI   0x1C70000u
#define MM_RB         0x1C70000u            /* journal de démarrage (conservé au redémarrage à chaud) */
#define MM_ST         0x1C71000u            /* état de main.c (struct st) */
#define MM_MB         0x1C72000u            /* boîte aux lettres du cœur 1 */
#define MM_C1_IN      0x1C72100u            /* échanges NAM cœur 0 <-> cœur 1 */
#define MM_C1_OUT     0x1C72500u
#define MM_RJ         0x1C73000u            /* anneau de rendu de l'écran */
#else
extern unsigned char mm_pool1[], mm_pool2[], mm_meta[], mm_cur_json[], mm_pt_tx[], mm_pt_rx[];
extern unsigned char mm_st[], mm_mb[], mm_c1_in[], mm_c1_out[], mm_rj[];
#define MM_POOL1_LO   ((unsigned int)mm_pool1)
#define MM_POOL1_HI   ((unsigned int)mm_pool1 + TBBR_POOL1_SIZE)
#define MM_META       ((unsigned int)mm_meta)
#define MM_CUR_JSON   ((unsigned int)mm_cur_json)
#define MM_PT_TX      ((unsigned int)mm_pt_tx)
#define MM_PT_RX      ((unsigned int)mm_pt_rx)
#define MM_POOL2_LO   ((unsigned int)mm_pool2)
#define MM_POOL2_HI   ((unsigned int)mm_pool2 + TBBR_POOL2_SIZE)
#define MM_RB         0x1C7FC00u            /* fw7 : tout en haut de la RAM, hors tas (HEAP_END abaissé par build_fw7.ps1) : survit au redémarrage */
#define MM_ST         ((unsigned int)mm_st)
#define MM_MB         ((unsigned int)mm_mb)
#define MM_C1_IN      ((unsigned int)mm_c1_in)
#define MM_C1_OUT     ((unsigned int)mm_c1_out)
#define MM_RJ         ((unsigned int)mm_rj)
#endif

/* sections : tampons hors RAM principale (fw6 : région GFX 0x1C40000) et code exécuté en RAM */
#ifndef TBBR_RTOS
#define MM_GFXBSS __attribute__((section(".gfxbss")))
#define MM_SRAM   __attribute__((section(".sram")))
#else
#define MM_GFXBSS
#define MM_SRAM   __attribute__((section(".volatile_ram_code")))   /* fw7 : code RAM du SDK (copié au démarrage) ; appels longs : -mllvm -pi32v2-large-program=true */
#endif

#endif
