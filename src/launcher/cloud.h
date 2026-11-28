/*
 * GB Solo Legacy — sauvegarde en ligne (Google Drive, dossier caché de
 * l'application « appDataFolder »).
 *
 * Fichiers synchronisés : *.sav, *.rtc et exchange.dat du dossier saves/
 * (jamais les ROMs). Pour chaque fichier on garde l'empreinte de la dernière
 * version synchronisée (saves/cloud.ini) :
 *   - seule la copie locale a changé  -> envoi
 *   - seule la copie en ligne a changé -> téléchargement
 *   - les deux ont changé              -> conflit : le joueur choisit
 * Connexion par code (« device flow ») : l'appli affiche un code à saisir sur
 * google.com/device, sur n'importe quel appareil.
 */
#pragma once

#include <string>
#include <vector>

namespace solo {
namespace cloud {

enum class State {
    NotConfigured,  /* identifiants Google absents de cette version */
    SignedOut,
    SigningIn,      /* code affiché, en attente de l'utilisateur */
    Idle,
    Syncing,
    Conflict,       /* en attente des choix du joueur */
};

struct Conflict {
    std::string file;         /* « emerald.sav » */
    std::string local_date;   /* date de modification locale */
    std::string remote_date;  /* date de la version en ligne */
};

struct Status {
    State state = State::NotConfigured;
    std::string user_code, verify_url;  /* pendant la connexion */
    std::string message;                /* dernier résultat / erreur */
    bool last_ok = true;
    std::vector<Conflict> conflicts;
};

void init(const std::string& save_dir);
Status status();
bool busy();  /* synchronisation en cours (ne pas lancer de jeu) */

void start_sign_in();
void cancel_sign_in();
void sign_out();

/* Lance une synchronisation en arrière-plan si connecté (sinon ne fait rien). */
void start_sync();
/* Choix pour le conflit `index` : true = garder la copie de cet appareil. */
void resolve(int index, bool keep_local);
/* Le joueur a supprimé ces fichiers de cet appareil : ils sont aussi
 * supprimés du Drive (tout de suite, ou à la prochaine connexion réseau).
 * `all` : tous les fichiers en ligne. false si non connecté à Google
 * (rien n'est supprimé en ligne). */
bool forget(const std::vector<std::string>& names, bool all);
/* Le joueur est connecté à Google Drive. */
bool signed_in();

/* Partie en cours : la synchro n'envoie que (jamais de téléchargement). */
void set_playing(bool playing);
/* Attend la fin de la synchronisation en cours (à la fermeture). */
void wait();

}  // namespace cloud
}  // namespace solo
