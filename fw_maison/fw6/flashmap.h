/* flashmap.h : répartition de la flash de 1 Mio (une seule source pour fw6 et fw7).
 *
 * Répartition 1 (fw6, sans système de tâches) :
 *   [0x00000, 0x04000) SPL | [0x04000, 0x60000) programme (368 Ko)
 *   0x60000 NAM 16 x 8 Ko | 0x80000 IR 32 x 4 Ko | 0xA0000 table (8 Ko)
 *   0xA2000 presets 0..31, 0xC3000 presets 32..79 : 1 secteur de 4 Ko chacun | 0xC2000 BTIF | 0xF3000 cabs (+ rép. 0xFE000)
 *
 * Répartition 2 (fw7, SDK JieLi + Bluetooth ; choix de l'utilisateur le 2026-11-28 : 24 IR, puis 48 presets quand fw7
 * complet (pile BLE) a fait 595 Ko sans le journal du SDK) :
 *   [0x00000, 0x04000) SPL | [0x04000, 0x9E000) programme (616 Ko)
 *   0x9E000 NAM 16 x 8 Ko | 0xBE000 IR 24 x 4 Ko | 0xD6000 presets 48 x 2 Ko (2 par secteur) | 0xEE000 table (8 Ko)
 *   0xF0000 cabs 11 x 4 Ko + répertoire 0xFB000 | 0xFC000 VM du SDK (12 Ko, appairages BT) | 0xFF000 BTIF
 *   La VM et le BTIF sont en dernier : le SDK lit en clair (sans déchiffrement SFC) tout ce qui suit le début de la VM,
 *   alors que les données de TBBR sont chiffrées comme le programme.
 * La table (struct meta) garde 32 entrées d'IR dans les deux répartitions (même format binaire ; seules les IR_SLOTS
 * premières servent), pour que la migration la recopie telle quelle. */
#ifndef FLASHMAP_H
#define FLASHMAP_H

#ifdef TBBR_RTOS
#define FLASH_LAYOUT   2u
#define FM_APP_END     0x9E000u
#define NAM_BASE       0x9E000u
#define IR_BASE        0xBE000u
#define IR_SLOTS       24
#define PRESETS_N      48
#define PRESET_BASE    0xD6000u
#define PRESET_SZ      0x800u                                   /* 2 presets par secteur de 4 Ko */
#define META_ADDR      0xEE000u
#define CAB_BASE       0xF0000u
#define CAB_DIR        0xFB000u
#define STORE_LO       0x9E000u                                 /* zone que le firmware peut effacer / écrire */
#define STORE_HI       0xFC000u
#define preset_addr(i) (PRESET_BASE + (u32)(i) * PRESET_SZ)
#else
#define FLASH_LAYOUT   1u
#define FM_APP_END     0x60000u
#define NAM_BASE       0x60000u
#define IR_BASE        0x80000u
#define IR_SLOTS       CAT_IR_SLOTS
#define PRESETS_N      CAT_PRESETS
#define PRESET_SZ      0x1000u
#define META_ADDR      0xA0000u
#define CAB_BASE       0xF3000u
#define CAB_DIR        0xFE000u
#define STORE_LO       0x60000u                                 /* [0x60000, 0xC2000) et [0xC3000, 0x100000) */
#define STORE_HI       0x100000u
#define STORE_HOLE     0xC2000u                                 /* secteur BTIF laissé au Bluetooth */
#define preset_addr(i) ((i) < 32 ? 0xA2000u + (u32)(i) * 0x1000u : 0xC3000u + (u32)((i) - 32) * 0x1000u)
#endif
#define NAM_SZ         0x2000u
#define IR_SZ          0x1000u
#define PRESET_MAX     (PRESET_SZ - 16u)                         /* JSON compact d'un preset (après l'en-tête de 16 o) */

#endif
