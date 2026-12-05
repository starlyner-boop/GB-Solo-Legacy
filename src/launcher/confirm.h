/* GB Solo Legacy — fenêtre de confirmation avec un mot à recopier
 * (suppression de sauvegardes).
 *
 * Clavier : on tape le mot, Retour arrière efface, Entrée confirme.
 * Manette : haut/bas change la lettre, droite ajoute une lettre, gauche
 * efface, A confirme, B annule. Écran tactile : clavier du téléphone. */
#pragma once

#include <string>

#include "ui.h"

namespace solo {

class TypedConfirm {
public:
    void open(const std::string& title, const std::string& message, const std::string& word,
              const std::string& ok_label = "Delete");
    bool active() const { return active_; }
    /* À dessiner par-dessus l'écran. 1 = confirmé, -1 = annulé, 0 = en cours. */
    int draw(const NavInput& nav);

private:
    void close();
    bool active_ = false;
    std::string title_, message_, word_, typed_, ok_label_;
    int focus_ = 0; /* 0 = confirmer, 1 = Cancel (souris / tactile) */
};

}  // namespace solo
