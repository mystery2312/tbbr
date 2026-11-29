/* memmap.c (fw7) : zones RAM de TBBR réservées dans la RAM du SDK (voir fw6/memmap.h).
 * Tailles des réserves du moteur fixées par le script de construction (TBBR_POOL1_SIZE, TBBR_POOL2_SIZE). */
#define A16 __attribute__((aligned(16)))
unsigned char mm_pool1[TBBR_POOL1_SIZE] A16;
unsigned char mm_pool2[TBBR_POOL2_SIZE] A16;
unsigned char mm_meta[0x1000] A16;          /* copie RAM de la table des presets */
unsigned char mm_cur_json[0x1000] A16;      /* JSON du preset en cours (EXP_MAX = 0x1000 - 16) */
unsigned char mm_pt_tx[2 * 128 * 4] A16;    /* tampons ALINK : 2 moitiés de 128 mots */
unsigned char mm_pt_rx[2 * 128 * 4] A16;
unsigned char mm_st[0x1000] A16;            /* struct st de main.c */
unsigned char mm_mb[0x100] A16;             /* boîte aux lettres du cœur 1 */
unsigned char mm_c1_in[2 * 128 * 4] A16;    /* échanges NAM */
unsigned char mm_c1_out[2 * 128 * 4] A16;
unsigned char mm_rj[0x1000] A16;            /* anneau de rendu de l'écran (32 x (60 px + empreinte)) */
volatile unsigned int tbbr_jiffies;                 /* compteur de blocs audio de fw6 (jiffies de fw6, distinct de celui du SDK) */
