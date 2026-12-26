/*
 * GB Solo Legacy — sauvegarde en ligne sur un serveur WebDAV du joueur
 * (Nextcloud, ownCloud, NAS Synology/QNAP, Koofr, Yandex Disk...).
 *
 * Fichiers synchronisés : *.sav, *.rtc et exchange.dat du dossier saves/
 * (jamais les ROMs), dans le dossier GBSoloLegacy/ de l'adresse donnée.
 * Le serveur garde un fichier index.txt (nom, empreinte, date) ; chaque
 * appareil garde l'empreinte de la dernière version synchronisée
 * (saves/cloud.ini) :
 *   - seule la copie locale a changé  -> envoi
 *   - seule la copie en ligne a changé -> téléchargement
 *   - les deux ont changé              -> la plus récente gagne
 */
#pragma once

#include <string>
#include <vector>

namespace solo {
namespace cloud {

enum class State {
    NotConfigured,  /* aucun serveur WebDAV */
    Connecting,     /* test de la connexion en cours */
    Idle,
    Syncing,
    Conflict,       /* (réservé) en attente des choix du joueur */
};

struct Conflict {
    std::string file;
    std::string local_date;
    std::string remote_date;
};

struct Config {
    std::string url;       /* adresse WebDAV (dossier) */
    std::string user;
    std::string password;  /* mot de passe d'application de préférence */
};

struct Status {
    State state = State::NotConfigured;
    std::string server;   /* hôte affiché (« cloud.exemple.fr ») */
    std::string message;  /* dernier résultat / erreur */
    bool last_ok = true;
    std::vector<Conflict> conflicts;
};

void init(const std::string& save_dir);
Status status();
int downloads(); /* fichiers reçus du serveur depuis le démarrage : relire les sauvegardes */
bool busy();  /* première synchronisation en cours (ne pas lancer de jeu) */

/* Configuration actuelle (mot de passe compris, pour préremplir le formulaire). */
Config config();
/* Teste la connexion en arrière-plan ; si elle marche, enregistre et synchronise. */
void connect(const Config& c);
/* Oublie le serveur (les fichiers en ligne restent). */
void disconnect();

/* Lance une synchronisation en arrière-plan si connecté (sinon ne fait rien). */
void start_sync();
void resolve(int index, bool keep_local);
/* Le joueur a supprimé ces fichiers de cet appareil : ils sont aussi
 * supprimés du serveur (tout de suite, ou à la prochaine connexion).
 * `all` : tous les fichiers en ligne. false si aucun serveur configuré. */
bool forget(const std::vector<std::string>& names, bool all);
/* Un serveur WebDAV est configuré. */
bool signed_in();
/* Partie en cours : la synchro n'envoie que (jamais de téléchargement). */
void set_playing(bool playing);
/* Attend la fin de la synchronisation en cours (à la fermeture). */
void wait();

}  // namespace cloud
}  // namespace solo
