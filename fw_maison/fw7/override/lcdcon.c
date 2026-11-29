/* lcdcon.c (essai BLE, v22b) : console texte sur l'écran ST7789 240x240 de la pédale, à la place du port série de débogage.
 * putbyte() est le point de sortie unique de printf / puts / log du SDK.
 *
 * v22 : TOUT ce qu'appelle putbyte est en RAM (.volatile_ram_code), police comprise (copiée en RAM à l'init).
 *   Raison : le pilote flash du SDK (norflash_wait_ok, spi_wait_ok, en RAM) appelle putbyte pour signaler un délai dépassé
 *   PENDANT que la flash est en mode SPI ; en v21 putbyte était en flash -> l'affichage de l'erreur figeait la puce.
 * v22b : les DEUX cœurs dessinent (la tâche app_core du SDK n'est attachée à aucun cœur et peut tourner sur le cœur 1) ;
 *   verrou propre à l'écran (testset), pris avec les interruptions du cœur coupées, avec abandon au bout d'un délai (jamais
 *   d'attente sans fin) ; aucun verrou du SDK. Exception (lcdcon_exc) : le cœur qui la traite dessine sans condition.
 * Écran : lignes 0..PIN-1 = résumé fixe (lcdcon_pin), lignes PIN..ROWS-1 = journal circulaire, 2 dernières = état.
 * Pilote d'écran repris de fw_maison/fw6/main.c (SPI logiciel sur PB1 CS, PB5 DC, PB6 SCK, PB7 SDA). */
#include "app_config.h"
#include "system/includes.h"
#include "../lcdfont.h"

#define RAMF __attribute__((section(".volatile_ram_code"), noinline))

typedef unsigned int lc_u32;
#define LC_PORT(x)  ((volatile lc_u32 *)(0x50000u + 0x40u * (x)))
#define LC_PB 1
#define LC_OUT 0
#define LC_DIR 2
#define LC_DIE 3
#define LCD_CS  1
#define LCD_DC  5
#define LCD_SCK 6
#define LCD_SDA 7
#define LCD_O (LC_PORT(LC_PB)[LC_OUT])
#define COLS (240 / LCDF_W)                                   /* 34 */
#define ROWS (240 / LCDF_H - 2)                               /* 18 ; 2 dernières lignes : état */
#define PIN  6                                                /* lignes fixes en haut (lcdcon_pin) */
#define LOCK_TRIES 4000000u                                   /* abandon du verrou d'écran (~ quelques dizaines de ms) */

static unsigned char lc_font[95][LCDF_H];                     /* copie RAM de la police */
static volatile int lc_ready, lc_col, lc_row, lc_exc;
static volatile unsigned char lc_lock;                        /* verrou d'écran (testset) */
static volatile char lc_line[COLS + 1];                       /* ligne en cours (repérage des erreurs) ; volatile : pas de memset en flash */
volatile lc_u32 lcdcon_errs, lcdcon_drops;

static inline __attribute__((always_inline)) int lc_cpu(void) { int id; __asm__ volatile("%0 = cnum" : "=r"(id)); return id; }

/* essai de prise du verrou : 1 = pris */
static inline __attribute__((always_inline)) int lc_trylock(void)
{
    int got;
    __asm__ volatile(
        "csync           \n\t"
        "%0 = 0          \n\t"
        "testset b[%1]   \n\t"
        "ifeq goto 1f    \n\t"
        "%0 = 1          \n\t"
        "1:              \n\t"
        "csync           \n\t"
        : "=&r"(got) : "r"(&lc_lock) : "memory");
    return got;
}
RAMF static int lc_lock_get(void)
{
    lc_u32 n = LOCK_TRIES;
    while (n--) {
        if (lc_trylock()) return 1;
        while (lc_lock && n) n--;                             /* attente en lecture seule */
    }
    lcdcon_drops++;
    return 0;
}
static inline __attribute__((always_inline)) void lc_lock_put(void) { __asm__ volatile("csync"); lc_lock = 0; }

static void lc_pin_out(int bit, int v)
{
    volatile lc_u32 *p = LC_PORT(LC_PB);
    if (v) p[LC_OUT] |= 1u << bit; else p[LC_OUT] &= ~(1u << bit);
    p[LC_DIR] &= ~(1u << bit);
    p[LC_DIE] |= 1u << bit;
}
static void lc_delay(lc_u32 n) { volatile lc_u32 i; for (i = 0; i < n; i++) { } }
RAMF static void lc_byte(lc_u32 v)
{
    volatile lc_u32 *o = &LCD_O;
    int i;
    for (i = 7; i >= 0; i--) {
        *o &= ~(1u << LCD_SCK);
        if (v & (1u << i)) *o |= 1u << LCD_SDA; else *o &= ~(1u << LCD_SDA);
        *o |= 1u << LCD_SCK;
    }
    *o |= 1u << LCD_SDA;
}
RAMF static void lc_cmd(lc_u32 c, const unsigned char *d, int n)
{
    int i;
    LCD_O &= ~(1u << LCD_CS);
    LCD_O &= ~(1u << LCD_DC); lc_byte(c);
    LCD_O |= 1u << LCD_DC;
    for (i = 0; i < n; i++) lc_byte(d[i]);
    LCD_O |= 1u << LCD_CS;
}
static void lc_cmd1(lc_u32 c, lc_u32 v) { unsigned char b = (unsigned char)v; lc_cmd(c, &b, 1); }
RAMF static void lc_window(int x0, int y0, int x1, int y1)
{
    volatile unsigned char ca[4], ra[4];
    ca[0] = 0; ca[1] = (unsigned char)x0; ca[2] = 0; ca[3] = (unsigned char)x1;
    ra[0] = 0; ra[1] = (unsigned char)y0; ra[2] = 0; ra[3] = (unsigned char)y1;
    LCD_O |= 1u << LCD_CS;                                    /* resynchronise après un dessin interrompu */
    lc_cmd(0x2A, (const unsigned char *)ca, 4); lc_cmd(0x2B, (const unsigned char *)ra, 4);
    LCD_O &= ~(1u << LCD_CS);
    LCD_O &= ~(1u << LCD_DC); lc_byte(0x2C);
    LCD_O |= 1u << LCD_DC;
}
RAMF static void lc_px(lc_u32 rgb565, int n) { while (n--) { lc_byte(rgb565 >> 8); lc_byte(rgb565 & 0xFF); } }
RAMF static void lc_fill(int x0, int y0, int x1, int y1, lc_u32 col)
{
    lc_window(x0, y0, x1, y1);
    lc_px(col, (x1 - x0 + 1) * (y1 - y0 + 1));
    LCD_O |= 1u << LCD_CS;
}
RAMF static void lc_glyph(int col, int row, int ch, lc_u32 fg)
{
    const unsigned char *g = lc_font[(ch < 32 || ch > 126) ? ('?' - 32) : (ch - 32)];
    int x, y;
    lc_window(col * LCDF_W, row * LCDF_H, col * LCDF_W + LCDF_W - 1, row * LCDF_H + LCDF_H - 1);
    for (y = 0; y < LCDF_H; y++) for (x = 0; x < LCDF_W; x++) lc_px((g[y] >> x) & 1 ? fg : 0x0000, 1);
    LCD_O |= 1u << LCD_CS;
}

void lcdcon_init(void)
{
    static const unsigned char porch[5] = { 0x0C, 0x0C, 0x0C, 0x00, 0x33 };
    static const unsigned char gam[14] = { 0xD0, 0x0D, 0x14, 0x0B, 0x0B, 0x07, 0x3A, 0x44, 0x50, 0x08, 0x13, 0x13, 0x2D, 0x32 };
    static const unsigned char pwr[2] = { 0xA6, 0xA1 };
    unsigned char b[14];
    int i, j;
    for (i = 0; i < 95; i++) for (j = 0; j < LCDF_H; j++) ((volatile unsigned char *)lc_font[i])[j] = lcdfont[i][j];
    lc_lock = 0;
    lc_pin_out(LCD_CS, 1); lc_pin_out(LCD_DC, 1); lc_pin_out(LCD_SCK, 1); lc_pin_out(LCD_SDA, 1);
    lc_cmd(0x01, 0, 0); lc_delay(3000000);
    lc_cmd(0x11, 0, 0); lc_delay(3000000);
    for (i = 0; i < 5; i++) b[i] = porch[i];
    lc_cmd(0xB2, b, 5);
    lc_cmd1(0xB7, 0x56); lc_cmd1(0xBB, 0x18); lc_cmd1(0xC0, 0x2C); lc_cmd1(0xC2, 0x01);
    lc_cmd1(0xC3, 0x1F); lc_cmd1(0xC4, 0x20); lc_cmd1(0xC6, 0x0F);
    b[0] = pwr[0]; b[1] = pwr[1];
    lc_cmd(0xD0, b, 2);
    for (i = 0; i < 14; i++) b[i] = gam[i];
    lc_cmd(0xE0, b, 14); lc_cmd(0xE1, b, 14);
    lc_cmd1(0x36, 0x00); lc_cmd1(0x3A, 0x55); lc_cmd1(0x51, 0xFF);
    lc_cmd(0x21, 0, 0);
    lc_fill(0, 0, 239, 239, 0x0000);
    lc_fill(0, PIN * LCDF_H - 2, 239, PIN * LCDF_H - 1, 0x4208);  /* séparation résumé / journal */
    lc_cmd(0x29, 0, 0);
    lc_col = 0; lc_row = PIN; lc_ready = 1;
}

/* ligne d'erreur ? ("err", "ERR", "xce", "ASSERT"/"assert") — sans chaîne en flash */
RAMF static int lc_is_err(void)
{
    int i;
    for (i = 0; i + 2 < COLS && lc_line[i]; i++) {
        char a = lc_line[i], b = lc_line[i + 1], c = lc_line[i + 2];
        if ((a == 'e' || a == 'E') && (b == 'r' || b == 'R') && (c == 'r' || c == 'R')) return 1;
        if (a == 'x' && b == 'c' && c == 'e') return 1;
        if ((a == 'S' || a == 's') && (b == 'S' || b == 's') && (c == 'E' || c == 'e') && i > 0 && (lc_line[i - 1] == 'A' || lc_line[i - 1] == 'a')) return 1;
    }
    return 0;
}
RAMF static void lc_newline(void)
{
    int i;
    if (lc_is_err()) {                                        /* recopie en rouge sur la dernière ligne fixe */
        lcdcon_errs++;
        for (i = 0; i < COLS; i++) lc_glyph(i, PIN - 1, (i < lc_col && lc_line[i]) ? lc_line[i] : ' ', 0xF800);
    }
    for (i = 0; i <= COLS; i++) lc_line[i] = 0;
    lc_col = 0;
    if (++lc_row >= ROWS) lc_row = PIN;
    lc_fill(0, lc_row * LCDF_H, 239, lc_row * LCDF_H + LCDF_H - 1, 0x0000);                 /* ligne courante effacée */
    if (lc_row + 1 < ROWS) lc_fill(0, (lc_row + 1) * LCDF_H, 239, (lc_row + 1) * LCDF_H + 1, 0x001F);   /* repère bleu sous la ligne */
}
RAMF static void lc_putc(int c, lc_u32 fg)
{
    if (c == '\n') { lc_newline(); return; }
    if (c == '\r') return;
    if (lc_col >= COLS) lc_newline();
    lc_line[lc_col] = (char)c;
    lc_glyph(lc_col++, lc_row, (unsigned char)c, fg);
}

/* sortie de printf du SDK : appelée de toutes les tâches, des interruptions, des 2 cœurs, et du pilote flash en mode SPI.
   Texte du cœur 1 en cyan, du cœur 0 en blanc. */
/* fw7 : une fois l'écran passé à TBBR (lcdcon_quiet = 1), le journal va dans un tampon RAM (lisible par la commande de
   lecture mémoire du protocole) ; seules les exceptions dessinent encore. */
volatile int lcdcon_quiet;
volatile lc_u32 lcdcon_ring_pos;
volatile unsigned char lcdcon_ring[4096];
RAMF void putbyte(char c)
{
    if (lcdcon_quiet && !lc_exc) { lcdcon_ring[lcdcon_ring_pos & 4095u] = (unsigned char)c; lcdcon_ring_pos++; return; }
    if (!lc_ready) return;
    if (lc_exc) { lc_putc((unsigned char)c, 0xFFE0); return; }            /* exception : dessin direct */
    __local_irq_disable();
    if (lc_lock_get()) {
        lc_putc((unsigned char)c, lc_cpu() ? 0x07FF : 0xFFFF);
        lc_lock_put();
    }
    __local_irq_enable();
}

/* exception : le cœur qui la traite dessine sans condition (l'autre cœur est mis en pause par le SDK) */
RAMF void lcdcon_exc(void)
{
    lc_exc = 1;
    if (lc_col) lc_putc('\n', 0xFFE0);
}

void lcdcon_flush(void) { }

/* texte à une position fixe (ligne, colonne), depuis n'importe quel cœur ; pad = compléter la ligne par des espaces */
RAMF void lcdcon_text(int row, int col, const char *s, unsigned int fg, int pad)
{
    if (!lc_ready || lcdcon_quiet || row < 0 || row >= ROWS + 2) return;
    __local_irq_disable();
    if (lc_lock_get()) {
        for (; col < COLS && (*s || pad); col++) lc_glyph(col, row, *s ? *s++ : ' ', fg);
        lc_lock_put();
    }
    __local_irq_enable();
}
/* ligne fixe du résumé (0..PIN-2 ; PIN-1 = dernière erreur) */
void lcdcon_pin(int row, const char *s, unsigned int fg) { if (row >= 0 && row < PIN - 1) lcdcon_text(row, 0, s, fg, 1); }
/* lignes d'état (0 ou 1, sous le journal), à partir de la colonne col */
void lcdcon_status_at(int line, int col, const char *s, unsigned int fg) { lcdcon_text(ROWS + (line & 1), col, s, fg, 0); }
void lcdcon_status(int line, const char *s, unsigned int fg) { lcdcon_text(ROWS + (line & 1), 0, s, fg, 0); }
