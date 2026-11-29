/* glue.c (fw7) : fonctions de fw6 propres au fonctionnement sans système de tâches, remplacées pour le SDK.
 * (clock_set_mhz / clock_mhz : dans override/app_main.c, car la bascule d'horloge doit tourner en RAM, ce que seul le
 * code compilé avec le SDK (LTO, appels longs) peut appeler sans problème de portée.) */
