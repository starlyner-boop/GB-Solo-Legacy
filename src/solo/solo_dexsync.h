/*
 * GB Solo Legacy — synchronisation des Pokédex entre toutes les sauvegardes.
 *
 * Un Pokémon capturé dans un jeu devient capturé (et vu) dans toutes les
 * autres sauvegardes ; un Pokémon vu devient vu partout. Chaque jeu ne
 * reçoit que les numéros qu'il connaît (151, 251 ou 386). Seules les
 * sauvegardes existantes et valides sont modifiées ; les sommes de contrôle
 * sont recalculées. Opération irréversible (le lanceur demande une
 * confirmation écrite).
 */
#pragma once

#include <string>

namespace solo {

struct DexSyncResult {
    int saves = 0;    /* sauvegardes valides trouvées */
    int changed = 0;  /* sauvegardes modifiées */
    int caught = 0;   /* espèces capturées au total (toutes sauvegardes) */
    int seen = 0;     /* espèces vues au total */
    std::string error; /* vide si tout s'est bien passé */
};

/* apply = false : calcule seulement ce qui changerait. */
DexSyncResult dex_sync(bool apply);

}  // namespace solo
