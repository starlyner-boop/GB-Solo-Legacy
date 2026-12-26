#include "cloud.h"

#include "http.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <chrono>
#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <thread>

namespace fs = std::filesystem;

namespace solo {
namespace cloud {

namespace {

const char* kFolder = "GBSoloLegacy/"; /* dossier créé dans l'adresse WebDAV */
const char* kIndex = "index.txt";      /* empreintes des fichiers en ligne */

std::mutex g_mu;
std::condition_variable g_cv;
Status g_status;
std::string g_dir;
std::thread g_thread;
std::mutex g_thread_mu; /* g_thread est relancé par l'interface et par la surveillance */

/* état persistant (saves/cloud.ini, jamais synchronisé) */
Config g_cfg;
std::map<std::string, std::string> g_base;

/* suppressions en attente (saves/cloud_delete.ini), protégées par g_mu */
std::set<std::string> g_tomb;
bool g_tomb_all = false;

bool g_playing = false;    /* une partie est en cours : envoi seulement */
bool g_first_done = false; /* première synchro de la session terminée */

/* Limite de requêtes : un jeu réécrit son .sav très souvent ; la surveillance
 * espace les synchros automatiques, et attend plus longtemps quand le serveur
 * répond 429 (trop de requêtes). */
constexpr int kAutoSyncGapSec = 60;   /* entre deux synchros automatiques */
constexpr int kRateLimitWaitSec = 300; /* après un 429 */
std::atomic<bool> g_rate_limited{false};
std::atomic<int> g_downloads{0}; /* fichiers reçus du serveur */

std::string state_path() { return (fs::path(g_dir) / "cloud.ini").string(); }
std::string pending_path() { return (fs::path(g_dir) / "cloud_delete.ini").string(); }

/* --- petits outils ----------------------------------------------------- */

std::string base64(const std::string& in) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string o;
    size_t i = 0;
    for (; i + 2 < in.size(); i += 3) {
        const unsigned v = ((unsigned char)in[i] << 16) | ((unsigned char)in[i + 1] << 8) | (unsigned char)in[i + 2];
        o += t[v >> 18];
        o += t[(v >> 12) & 63];
        o += t[(v >> 6) & 63];
        o += t[v & 63];
    }
    if (i + 1 == in.size()) {
        const unsigned v = (unsigned char)in[i] << 16;
        o += t[v >> 18];
        o += t[(v >> 12) & 63];
        o += "==";
    } else if (i + 2 == in.size()) {
        const unsigned v = ((unsigned char)in[i] << 16) | ((unsigned char)in[i + 1] << 8);
        o += t[v >> 18];
        o += t[(v >> 12) & 63];
        o += t[(v >> 6) & 63];
        o += '=';
    }
    return o;
}

std::string fnv_hex(const std::string& d) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (unsigned char c : d) {
        h ^= c;
        h *= 0x100000001b3ull;
    }
    char b[17];
    snprintf(b, sizeof(b), "%016llx", (unsigned long long)h);
    return b;
}

bool read_file(const fs::path& p, std::string* out) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return false;
    std::ostringstream o;
    o << in.rdbuf();
    *out = o.str();
    return true;
}

bool write_file(const fs::path& p, const std::string& d) {
    const fs::path tmp = p.string() + ".cloudtmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out.write(d.data(), (std::streamsize)d.size());
        if (!out) return false;
    }
    std::error_code ec;
    fs::rename(tmp, p, ec);
    return !ec;
}

bool synced_name(const std::string& n) {
    auto ends = [&](const char* suf) {
        const size_t l = strlen(suf);
        return n.size() > l && n.compare(n.size() - l, l, suf) == 0;
    };
    return n == "exchange.dat" || ends(".sav") || ends(".rtc") || ends(".boxes"); /* .boxes : boîtes de PC en plus */
}

time_t local_mtime(const fs::path& p) {
    std::error_code ec;
    const auto ft = fs::last_write_time(p, ec);
    if (ec) return 0;
    const auto sys = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
        ft - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
    return std::chrono::system_clock::to_time_t(sys);
}

/* « https://cloud.exemple.fr/remote.php/dav/... » -> « cloud.exemple.fr » */
std::string host_of(const std::string& url) {
    size_t a = url.find("://");
    a = a == std::string::npos ? 0 : a + 3;
    const size_t b = url.find_first_of("/:", a);
    return url.substr(a, b == std::string::npos ? std::string::npos : b - a);
}

std::string normalize_url(std::string u) {
    while (!u.empty() && isspace((unsigned char)u.back())) u.pop_back();
    while (!u.empty() && isspace((unsigned char)u.front())) u.erase(0, 1);
    if (!u.empty() && u.find("://") == std::string::npos) u = "https://" + u;
    if (!u.empty() && u.back() != '/') u += '/';
    return u;
}

/* --- état persistant ----------------------------------------------------- */

void load_state() {
    g_cfg = Config();
    g_base.clear();
    std::ifstream in(state_path());
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if (k == "url") g_cfg.url = v;
        else if (k == "user") g_cfg.user = v;
        else if (k == "password") g_cfg.password = unprotect_secret(v);
        else if (k.rfind("base.", 0) == 0) g_base[k.substr(5)] = v;
    }
}

void save_state() {
    std::ostringstream o;
    o << "# GB Solo Legacy - cloud saves (WebDAV). Do not share: contains your server login.\n";
    if (!g_cfg.url.empty()) {
        o << "url=" << g_cfg.url << "\n";
        o << "user=" << g_cfg.user << "\n";
        o << "password=" << protect_secret(g_cfg.password) << "\n";
    }
    for (auto& [k, v] : g_base) o << "base." << k << "=" << v << "\n";
    const std::string tmp = state_path() + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out << o.str();
    }
    std::error_code ec;
    fs::rename(tmp, state_path(), ec);
}

/* à appeler avec g_mu verrouillé */
void save_pending_locked() {
    if (g_tomb.empty() && !g_tomb_all) {
        std::error_code ec;
        fs::remove(pending_path(), ec);
        return;
    }
    std::ofstream out(pending_path(), std::ios::binary | std::ios::trunc);
    out << "# GB Solo Legacy - saves deleted on this device, to delete from the server\n";
    if (g_tomb_all) out << "*\n";
    for (const std::string& n : g_tomb) out << n << "\n";
}

void load_pending() {
    std::lock_guard<std::mutex> lk(g_mu);
    g_tomb.clear();
    g_tomb_all = false;
    std::ifstream in(pending_path());
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        if (line == "*") g_tomb_all = true;
        else g_tomb.insert(line);
    }
}

bool forgotten(const std::string& n) {
    std::lock_guard<std::mutex> lk(g_mu);
    return g_tomb_all || g_tomb.count(n) > 0;
}

void set_state(State s, const std::string& msg = std::string(), bool ok = true) {
    std::lock_guard<std::mutex> lk(g_mu);
    g_status.state = s;
    if (s == State::Idle) g_first_done = true; /* même après une erreur : la surveillance reprend */
    if (!msg.empty() || s == State::Idle) {
        g_status.message = msg;
        g_status.last_ok = ok;
    }
}

/* --- WebDAV ---------------------------------------------------------------- */

struct Remote {
    std::string hash;
    time_t mtime = 0;
};

std::vector<std::string> auth(const Config& c) {
    return {"Authorization: Basic " + base64(c.user + ":" + c.password)};
}

std::string folder_url(const Config& c) { return normalize_url(c.url) + kFolder; }

std::string file_url(const Config& c, const std::string& name) { return folder_url(c) + url_encode(name); }

std::string http_error(const HttpResponse& r, const char* what) {
    if (r.status == 0) return "no connection (" + r.error + ")";
    if (r.status == 401) return "wrong user name or password";
    if (r.status == 403) return "access refused by the server";
    if (r.status == 404 || r.status == 409) return "WebDAV address not found";
    if (r.status == 507) return "server storage is full";
    if (r.status == 429 || r.status == 503) {
        g_rate_limited = true;
        return "the server is limiting requests, try again in a few minutes";
    }
    return std::string(what) + " error " + std::to_string(r.status);
}

/* Crée le dossier GBSoloLegacy/ s'il n'existe pas. */
std::string ensure_folder(const Config& c) {
    const HttpResponse r = http_request("MKCOL", folder_url(c), auth(c), "");
    if (r.status == 201 || r.status == 405 || r.status == 301 || r.status == 302) return std::string();
    return http_error(r, "folder");
}

/* index.txt : « nom<TAB>empreinte<TAB>date » par ligne */
std::string read_index(const Config& c, std::map<std::string, Remote>* out) {
    const HttpResponse r = http_request("GET", file_url(c, kIndex), auth(c), "");
    if (r.status == 404) return std::string(); /* rien en ligne pour l'instant */
    if (r.status != 200) return http_error(r, "index");
    std::istringstream in(r.body);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const size_t a = line.find('\t'), b = a == std::string::npos ? a : line.find('\t', a + 1);
        if (b == std::string::npos) continue;
        const std::string name = line.substr(0, a);
        if (!synced_name(name)) continue;
        Remote rm;
        rm.hash = line.substr(a + 1, b - a - 1);
        rm.mtime = (time_t)atoll(line.c_str() + b + 1);
        (*out)[name] = rm;
    }
    return std::string();
}

std::string write_index(const Config& c, const std::map<std::string, Remote>& idx) {
    std::ostringstream o;
    o << "# GB Solo Legacy - cloud saves index (name, hash, date)\n";
    for (auto& [n, rm] : idx) o << n << "\t" << rm.hash << "\t" << (long long)rm.mtime << "\n";
    std::vector<std::string> h = auth(c);
    h.push_back("Content-Type: text/plain; charset=utf-8");
    const HttpResponse r = http_request("PUT", file_url(c, kIndex), h, o.str());
    if (r.status == 200 || r.status == 201 || r.status == 204) return std::string();
    return http_error(r, "index upload");
}

std::string upload(const Config& c, const std::string& name, const std::string& data) {
    std::vector<std::string> h = auth(c);
    h.push_back("Content-Type: application/octet-stream");
    const HttpResponse r = http_request("PUT", file_url(c, name), h, data);
    if (r.status == 200 || r.status == 201 || r.status == 204) return std::string();
    return http_error(r, "upload");
}

std::string download(const Config& c, const std::string& name, std::string* data) {
    const HttpResponse r = http_request("GET", file_url(c, name), auth(c), "");
    if (r.status != 200) return http_error(r, "download");
    *data = r.body;
    return std::string();
}

std::string remove_remote(const Config& c, const std::string& name) {
    const HttpResponse r = http_request("DELETE", file_url(c, name), auth(c), "");
    if (r.status == 200 || r.status == 204 || r.status == 404) return std::string();
    return http_error(r, "delete");
}

/* --- synchronisation ----------------------------------------------------- */

void sync_thread() {
    set_state(State::Syncing);
    const Config c = g_cfg;
    std::map<std::string, Remote> remote;
    std::string err = read_index(c, &remote);
    if (!err.empty()) {
        set_state(State::Idle, "Cloud sync failed: " + err, false);
        return;
    }
    bool index_dirty = false;

    /* fichiers supprimés par le joueur : d'abord en ligne */
    std::set<std::string> tombs;
    bool tomb_all;
    {
        std::lock_guard<std::mutex> lk(g_mu);
        tombs = g_tomb;
        tomb_all = g_tomb_all;
    }
    int n_del = 0;
    if (tomb_all || !tombs.empty()) {
        for (auto it = remote.begin(); it != remote.end();) {
            if (!tomb_all && !tombs.count(it->first)) {
                ++it;
                continue;
            }
            if (!(err = remove_remote(c, it->first)).empty()) {
                set_state(State::Idle, "Cloud sync failed: " + err, false);
                return;
            }
            g_base.erase(it->first);
            n_del++;
            index_dirty = true;
            it = remote.erase(it);
        }
        if (index_dirty && !(err = write_index(c, remote)).empty()) {
            set_state(State::Idle, "Cloud sync failed: " + err, false);
            return;
        }
        index_dirty = false;
        for (const std::string& n : tombs) g_base.erase(n);
        std::lock_guard<std::mutex> lk(g_mu);
        for (const std::string& n : tombs) g_tomb.erase(n);
        if (tomb_all) g_tomb_all = false;
        save_pending_locked();
    }

    /* état de chaque fichier */
    struct Item {
        std::string name, lhash, data;
        bool local = false;
    };
    std::map<std::string, Item> items;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(g_dir, ec)) {
        const std::string n = e.path().filename().string();
        if (!e.is_regular_file() || !synced_name(n)) continue;
        Item it;
        it.name = n;
        it.local = read_file(e.path(), &it.data);
        if (it.local) it.lhash = fnv_hex(it.data);
        items[n] = it;
    }
    for (auto& [n, r] : remote)
        if (!items.count(n)) items[n].name = n;

    std::vector<std::string> up, down, conflicts;
    for (auto& [n, it] : items) {
        const std::string rh = remote.count(n) ? remote[n].hash : std::string();
        const std::string base = g_base.count(n) ? g_base[n] : std::string();
        if (it.lhash == rh) {
            if (!rh.empty()) g_base[n] = rh;
        } else if (rh.empty()) {
            up.push_back(n);        /* pas encore en ligne */
        } else if (!it.local) {
            down.push_back(n);      /* pas encore sur cet appareil */
        } else if (rh == base) {
            up.push_back(n);        /* seule la copie locale a changé */
        } else if (it.lhash == base) {
            down.push_back(n);      /* seule la copie en ligne a changé */
        } else {
            conflicts.push_back(n); /* les deux ont changé */
        }
    }
    bool playing;
    {
        std::lock_guard<std::mutex> lk(g_mu);
        playing = g_playing;
    }
    /* les deux copies ont changé : la plus récente gagne (en partie, la locale) */
    for (const std::string& n : conflicts) {
        const time_t lt = local_mtime(fs::path(g_dir) / n);
        (playing || lt >= remote[n].mtime ? up : down).push_back(n);
    }
    /* pendant une partie, on ne remplace jamais un fichier en cours d'utilisation */
    if (playing) down.clear();

    int n_up = 0, n_down = 0;
    if (!up.empty() && !(err = ensure_folder(c)).empty()) {
        set_state(State::Idle, "Cloud sync failed: " + err, false);
        return;
    }
    for (const std::string& n : up) {
        if (forgotten(n)) continue;
        Item& it = items[n];
        if (!(err = upload(c, n, it.data)).empty()) break;
        g_base[n] = it.lhash;
        remote[n].hash = it.lhash;
        remote[n].mtime = local_mtime(fs::path(g_dir) / n);
        index_dirty = true;
        n_up++;
    }
    /* l'index reflète ce qui a été envoyé, même après une erreur */
    if (index_dirty) {
        const std::string e2 = write_index(c, remote);
        if (err.empty()) err = e2;
    }
    if (err.empty()) {
        for (const std::string& n : down) {
            if (forgotten(n)) continue; /* supprimé pendant la synchro */
            std::string data;
            if (!(err = download(c, n, &data)).empty()) break;
            const std::string h = fnv_hex(data);
            if (h != remote[n].hash) continue; /* envoi en cours depuis un autre appareil : plus tard */
            if (!write_file(fs::path(g_dir) / n, data)) {
                err = "cannot write " + n;
                break;
            }
            g_base[n] = h;
            n_down++;
            g_downloads++;
        }
    }
    save_state();
    {
        std::lock_guard<std::mutex> lk(g_mu);
        g_first_done = true;
    }
    if (!err.empty()) {
        set_state(State::Idle, "Cloud sync failed: " + err, false);
    } else if (n_del && !n_up && !n_down) {
        set_state(State::Idle, "Deleted saves removed from the server");
    } else if (n_up || n_down) {
        set_state(State::Idle, "Cloud saves synced (" + std::to_string(n_up) + " sent, " + std::to_string(n_down) + " received)");
    } else {
        set_state(State::Idle, "Cloud saves up to date");
    }
}

/* Teste l'adresse, le compte et l'écriture, puis enregistre. */
void connect_thread(Config c) {
    c.url = normalize_url(c.url);
    std::string err;
    if (c.url.rfind("https://", 0) != 0 && c.url.rfind("http://", 0) != 0) err = "the address must start with https://";
    if (err.empty()) {
        /* l'adresse donnée doit exister (le dossier GBSoloLegacy y est créé) */
        err = ensure_folder(c);
    }
    std::map<std::string, Remote> idx;
    if (err.empty()) err = read_index(c, &idx);
    if (!err.empty()) {
        std::lock_guard<std::mutex> lk(g_mu);
        g_status.state = g_cfg.url.empty() ? State::NotConfigured : State::Idle;
        g_status.message = "Connection failed: " + err;
        g_status.last_ok = false;
        return;
    }
    const bool same = c.url == g_cfg.url && c.user == g_cfg.user;
    g_cfg = c;
    if (!same) {
        g_base.clear(); /* autre serveur : tout est comparé à nouveau */
        std::lock_guard<std::mutex> lk(g_mu);
        g_tomb.clear();
        g_tomb_all = false;
        save_pending_locked();
    }
    save_state();
    {
        std::lock_guard<std::mutex> lk(g_mu);
        g_status.server = host_of(c.url);
    }
    sync_thread();
}

void join() {
    std::lock_guard<std::mutex> lk(g_thread_mu);
    if (g_thread.joinable()) g_thread.join();
}

std::thread g_watch;
bool g_watch_stop = false;

/* empreinte rapide (nom, taille, date) des fichiers synchronisés */
std::string files_signature() {
    std::string sig;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(g_dir, ec)) {
        const std::string n = e.path().filename().string();
        if (!e.is_regular_file(ec) || !synced_name(n)) continue;
        sig += n + ":" + std::to_string(e.file_size(ec)) + ":" + std::to_string((long long)local_mtime(e.path())) + ";";
    }
    return sig;
}

void watch_thread() {
    using clock = std::chrono::steady_clock;
    std::string last = files_signature();
    clock::time_point next_auto = clock::now();
    for (;;) {
        {
            std::unique_lock<std::mutex> lk(g_mu);
            if (g_cv.wait_for(lk, std::chrono::seconds(3), [] { return g_watch_stop; })) return;
            if (g_status.state != State::Idle || !g_first_done) continue;
        }
        if (g_rate_limited.exchange(false)) next_auto = clock::now() + std::chrono::seconds(kRateLimitWaitSec);
        if (clock::now() < next_auto) continue; /* le changement reste en attente */
        const std::string now = files_signature();
        if (now == last) continue;
        last = now;
        next_auto = clock::now() + std::chrono::seconds(kAutoSyncGapSec);
        start_sync(); /* envoie ce qui a changé (sauvegarde en jeu, échange...) */
    }
}

}  // namespace

void init(const std::string& save_dir) {
    g_dir = save_dir;
    load_state();
    load_pending();
    {
        std::lock_guard<std::mutex> lk(g_mu);
        g_status.state = g_cfg.url.empty() ? State::NotConfigured : State::Idle;
        g_status.server = host_of(g_cfg.url);
    }
    if (!g_watch.joinable()) g_watch = std::thread(watch_thread);
}

Status status() {
    std::lock_guard<std::mutex> lk(g_mu);
    return g_status;
}

int downloads() { return g_downloads; }

bool busy() {
    std::lock_guard<std::mutex> lk(g_mu);
    return !g_first_done && g_status.state == State::Syncing;
}

Config config() { return g_cfg; }

void connect(const Config& c) {
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (g_status.state == State::Syncing || g_status.state == State::Connecting) return;
        g_status.state = State::Connecting;
        g_status.message = "Connecting to " + host_of(normalize_url(c.url)) + "...";
        g_status.last_ok = true;
    }
    std::lock_guard<std::mutex> tl(g_thread_mu);
    if (g_thread.joinable()) g_thread.join();
    g_thread = std::thread(connect_thread, c);
}

void disconnect() {
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (g_status.state == State::Syncing || g_status.state == State::Connecting) return;
    }
    join();
    g_cfg = Config();
    g_base.clear();
    save_state();
    {
        std::lock_guard<std::mutex> lk(g_mu);
        g_tomb.clear();
        g_tomb_all = false;
        save_pending_locked();
        g_status.server.clear();
    }
    set_state(State::NotConfigured, "Disconnected from the WebDAV server.");
}

bool signed_in() {
    std::lock_guard<std::mutex> lk(g_mu);
    return g_status.state != State::NotConfigured && g_status.state != State::Connecting;
}

bool forget(const std::vector<std::string>& names, bool all) {
    if (!signed_in()) return false;
    {
        std::lock_guard<std::mutex> lk(g_mu);
        for (const std::string& n : names)
            if (synced_name(n)) g_tomb.insert(n);
        if (all) g_tomb_all = true;
        save_pending_locked();
    }
    start_sync(); /* sinon, la surveillance s'en charge à la fin de la synchro en cours */
    return true;
}

void set_playing(bool playing) {
    std::lock_guard<std::mutex> lk(g_mu);
    g_playing = playing;
}

void start_sync() {
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (g_status.state != State::Idle) return;
        g_status.state = State::Syncing;
    }
    std::lock_guard<std::mutex> tl(g_thread_mu);
    if (g_thread.joinable()) g_thread.join();
    g_thread = std::thread(sync_thread);
}

void resolve(int index, bool keep_local) {
    (void)index;
    (void)keep_local;
}

void wait() {
    {
        std::lock_guard<std::mutex> lk(g_mu);
        g_watch_stop = true;
    }
    g_cv.notify_all();
    if (g_watch.joinable()) g_watch.join();
    join();
    /* dernier envoi (ex. : sauvegarde juste avant de quitter) */
    bool idle;
    {
        std::lock_guard<std::mutex> lk(g_mu);
        idle = g_status.state == State::Idle && g_first_done;
    }
    if (idle) {
        start_sync();
        join();
    }
}

}  // namespace cloud
}  // namespace solo
