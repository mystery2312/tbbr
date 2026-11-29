// Entrée du firmware d'essai BLE, placée à 0x2000120 (là où le chargeur de démarrage saute) AVANT le démarrage du SDK :
// HOME tenu à l'allumage = mode mise à jour (même secours que TBBR), sinon on rend la main au _start du SDK
// avec tous les registres intacts.
	.section .text.tbbr_rescue,"ax",@progbits
	.globl	tbbr_entry
tbbr_entry:
	[--sp] = {r15-r0}
	call tbbr_rescue
	{r15-r0} = [sp++]
	goto _start

// Relais d'exception (installé par setup.c après debug_init) : note reti, rete, retx, rets dans la zone de mise à jour
// (UPDATA_BEG + 16 .. + 32, magic en + 32), puis gestionnaire du SDK (exception_analyze -> redémarrage).
	.globl	tbbr_exc
tbbr_exc:
	[--sp] = {r15-r0}
	r1 = 0x1C7FD90
	r0 = reti
	[r1+0] = r0
	r0 = rete
	[r1+4] = r0
	r0 = retx
	[r1+8] = r0
	r0 = rets
	[r1+12] = r0
	r0 = 0x45584350
	[r1+16] = r0
	{r15-r0} = [sp++]
	goto exception_irq_handler
