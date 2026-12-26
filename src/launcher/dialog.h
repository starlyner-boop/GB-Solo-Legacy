/* GB Solo Legacy — fenêtre de confirmation du lanceur, avec si besoin un mot à
 * recopier (suppressions, synchronisation des Pokédex).
 *
 * Mot à recopier — clavier : on le tape, Entrée confirme. Manette : haut / bas
 * change la lettre, droite ajoute une lettre, gauche efface. Écran tactile :
 * clavier du téléphone. */
#pragma once

#include <string>

#include "look.h"

namespace solo {

class Dialog {
public:
    enum Result { PENDING = 0, CONFIRMED = 1, CANCELLED = -1, OTHER = 2 };
    /* word : mot à recopier ("" = aucun) ; other : 3e bouton, entre Cancel et ok */
    void open(const std::string& title, const std::string& message, const std::string& ok, look::Kind kind,
              const std::string& word = std::string(), const std::string& other = std::string());
    bool active() const { return active_; }
    /* À dessiner par-dessus l'écran. */
    Result draw();

private:
    void close();
    bool active_ = false;
    std::string title_, message_, ok_, word_, typed_, other_;
    look::Kind kind_ = look::GO;
};

/* Champ de saisie d'une ligne : curseur clignotant, exemple si vide. */
void text_field(const look::Rect& r, const std::string& value, const std::string& hint, bool focus, bool background = true);

}  // namespace solo
