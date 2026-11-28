#include "cloud.h"

/* Identifiants OAuth : cloud_client.h (non publié, voir cloud_client.example.h).
 * Sans ce fichier, la sauvegarde en ligne est désactivée. */
#if __has_include("cloud_client.h")
#include "cloud_client.h"
#else
#define GBSOLO_GOOGLE_CLIENT_ID ""
#define GBSOLO_GOOGLE_CLIENT_SECRET ""
#endif
#include "http.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <chrono>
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

/* drive.file : seuls les fichiers créés par l'appli (la connexion par code
 * n'accepte pas drive.appdata). Ils sont rangés dans un dossier visible. */
const char* kScope = "https://www.googleapis.com/auth/drive.file";
const char* kFolderName = "GB Solo Legacy";
std::string g_folder;  /* identifiant du dossier dans le Drive */

std::mutex g_mu;
std::condition_variable g_cv;
Status g_status;
std::string g_dir;
std::thread g_thread;
std::mutex g_thread_mu;  /* g_thread est relancé par l'interface et par la surveillance */
bool g_cancel = false;
std::vector<int> g_choice;  /* -1 = pas encore choisi, 0 = en ligne, 1 = local */

/* état persistant (saves/cloud.ini, jamais synchronisé) */
std::string g_refresh;
std::map<std::string, std::string> g_base;
std::string g_access;
time_t g_access_expiry = 0;

/* suppressions en attente (saves/cloud_delete.ini), protégées par g_mu */
std::set<std::string> g_tomb;
bool g_tomb_all = false;

bool configured() { return GBSOLO_GOOGLE_CLIENT_ID[0] != 0; }

std::string state_path() { return (fs::path(g_dir) / "cloud.ini").string(); }

void load_state() {
    g_refresh.clear();
    g_base.clear();
    std::ifstream in(state_path());
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if (k == "refresh_token") g_refresh = v;
        else if (k.rfind("base.", 0) == 0) g_base[k.substr(5)] = v;
    }
}

std::string pending_path() { return (fs::path(g_dir) / "cloud_delete.ini").string(); }

/* à appeler avec g_mu verrouillé */
void save_pending_locked() {
    if (g_tomb.empty() && !g_tomb_all) {
        std::error_code ec;
        fs::remove(pending_path(), ec);
        return;
    }
    std::ofstream out(pending_path(), std::ios::binary | std::ios::trunc);
    out << "# GB Solo Legacy - saves deleted on this device, to delete from Google Drive\n";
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

void save_state() {
    std::ostringstream o;
    o << "# GB Solo Legacy - sauvegarde en ligne (ne pas partager : contient la connexion Google)\n";
    if (!g_refresh.empty()) o << "refresh_token=" << g_refresh << "\n";
    for (auto& [k, v] : g_base) o << "base." << k << "=" << v << "\n";
    const std::string tmp = state_path() + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out << o.str();
    }
    std::error_code ec;
    fs::rename(tmp, state_path(), ec);
}

void set_state(State s, const std::string& msg = std::string(), bool ok = true) {
    std::lock_guard<std::mutex> lk(g_mu);
    g_status.state = s;
    if (!msg.empty() || s == State::Idle) {
        g_status.message = msg;
        g_status.last_ok = ok;
    }
}

/* --- JSON minimal (réponses de Google) --------------------------------- */

std::string json_value(const std::string& j, const std::string& key, size_t from = 0, size_t to = std::string::npos) {
    const std::string pat = "\"" + key + "\"";
    size_t p = j.find(pat, from);
    if (p == std::string::npos || p >= to) return std::string();
    p = j.find(':', p + pat.size());
    if (p == std::string::npos) return std::string();
    p++;
    while (p < j.size() && isspace((unsigned char)j[p])) p++;
    std::string v;
    if (p < j.size() && j[p] == '"') {
        for (p++; p < j.size() && j[p] != '"'; p++) {
            if (j[p] == '\\' && p + 1 < j.size()) {
                p++;
                v += j[p] == 'n' ? '\n' : j[p];
            } else {
                v += j[p];
            }
        }
    } else {
        while (p < j.size() && (isalnum((unsigned char)j[p]) || j[p] == '-' || j[p] == '.')) v += j[p++];
    }
    return v;
}

std::string json_escape(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '"' || c == '\\') o += '\\';
        o += c;
    }
    return o;
}

std::string form(const std::vector<std::pair<std::string, std::string>>& kv) {
    std::string o;
    for (auto& [k, v] : kv) {
        if (!o.empty()) o += '&';
        o += k + "=" + url_encode(v);
    }
    return o;
}

/* --- jetons --------------------------------------------------------------- */

/* "" si OK, sinon message d'erreur ; "signed_out" si la connexion est révoquée. */
std::string ensure_access() {
    if (!g_access.empty() && time(nullptr) + 60 < g_access_expiry) return std::string();
    if (g_refresh.empty()) return "signed_out";
    const HttpResponse r = http_request("POST", "https://oauth2.googleapis.com/token",
                                        {"Content-Type: application/x-www-form-urlencoded"},
                                        form({{"client_id", GBSOLO_GOOGLE_CLIENT_ID},
                                              {"client_secret", GBSOLO_GOOGLE_CLIENT_SECRET},
                                              {"refresh_token", g_refresh},
                                              {"grant_type", "refresh_token"}}));
    if (r.status == 200) {
        g_access = json_value(r.body, "access_token");
        g_access_expiry = time(nullptr) + atoi(json_value(r.body, "expires_in").c_str());
        return g_access.empty() ? "bad token response" : std::string();
    }
    if (r.status == 400 || r.status == 401) return "signed_out";
    return r.status ? "Google error " + std::to_string(r.status) : "no connection (" + r.error + ")";
}

std::vector<std::string> auth() { return {"Authorization: Bearer " + g_access}; }

/* --- fichiers --------------------------------------------------------- */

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
    return n == "exchange.dat" || ends(".sav") || ends(".rtc");
}

std::string local_date(const fs::path& p) {
    std::error_code ec;
    const auto ft = fs::last_write_time(p, ec);
    if (ec) return "-";
    const auto sys = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
        ft - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
    const time_t t = std::chrono::system_clock::to_time_t(sys);
    char b[32];
    strftime(b, sizeof(b), "%Y-%m-%d %H:%M", localtime(&t));
    return b;
}

struct Remote {
    std::string id, hash, date;
    time_t mtime = 0;  /* date de la version en ligne (UTC) */
};

/* « 2026-11-28T13:41:00.000Z » -> time_t */
time_t parse_utc(const std::string& d) {
    struct tm t = {};
    if (sscanf(d.c_str(), "%d-%d-%dT%d:%d:%d", &t.tm_year, &t.tm_mon, &t.tm_mday, &t.tm_hour, &t.tm_min, &t.tm_sec) != 6)
        return 0;
    t.tm_year -= 1900;
    t.tm_mon -= 1;
#if defined(_WIN32)
    return _mkgmtime(&t);
#else
    return timegm(&t);
#endif
}

time_t local_mtime(const fs::path& p) {
    std::error_code ec;
    const auto ft = fs::last_write_time(p, ec);
    if (ec) return 0;
    const auto sys = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
        ft - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
    return std::chrono::system_clock::to_time_t(sys);
}

bool g_playing = false;      /* une partie est en cours : envoi seulement */
bool g_first_done = false;   /* première synchro de la session terminée */

/* Trouve (ou crée) le dossier « GB Solo Legacy » du Drive. */
std::string ensure_folder() {
    if (!g_folder.empty()) return std::string();
    const std::string q = url_encode(std::string("name='") + kFolderName +
                                     "' and mimeType='application/vnd.google-apps.folder' and trashed=false");
    HttpResponse r = http_request("GET", "https://www.googleapis.com/drive/v3/files?q=" + q + "&fields=files(id)", auth(), "");
    if (r.status != 200) return r.status ? "Drive error " + std::to_string(r.status) : "no connection (" + r.error + ")";
    g_folder = json_value(r.body, "id");
    if (!g_folder.empty()) return std::string();
    std::vector<std::string> h = auth();
    h.push_back("Content-Type: application/json; charset=UTF-8");
    r = http_request("POST", "https://www.googleapis.com/drive/v3/files?fields=id", h,
                     std::string("{\"name\":\"") + kFolderName + "\",\"mimeType\":\"application/vnd.google-apps.folder\"}");
    if (r.status != 200) return r.status ? "Drive error " + std::to_string(r.status) : "no connection (" + r.error + ")";
    g_folder = json_value(r.body, "id");
    return g_folder.empty() ? "cannot create the Drive folder" : std::string();
}

std::string list_remote(std::map<std::string, Remote>* out) {
    std::string err = ensure_folder();
    if (!err.empty()) return err;
    const std::string q = url_encode("'" + g_folder + "' in parents and trashed=false");
    const HttpResponse r = http_request(
        "GET",
        "https://www.googleapis.com/drive/v3/files?q=" + q +
            "&pageSize=1000&fields=files(id%2Cname%2CmodifiedTime%2CappProperties)",
        auth(), "");
    if (r.status != 200) return r.status ? "Drive error " + std::to_string(r.status) : "no connection (" + r.error + ")";
    /* chaque objet commence par "id" (ordre des champs demandés) */
    size_t p = r.body.find("\"files\"");
    while (p != std::string::npos) {
        const size_t a = r.body.find("\"id\"", p);
        if (a == std::string::npos) break;
        const size_t b = r.body.find("\"id\"", a + 4);
        Remote rm;
        rm.id = json_value(r.body, "id", a, b);
        const std::string name = json_value(r.body, "name", a, b);
        rm.hash = json_value(r.body, "h", a, b);
        std::string d = json_value(r.body, "modifiedTime", a, b); /* 2026-11-28T13:41:00.000Z */
        rm.mtime = parse_utc(d);
        if (d.size() >= 16) {
            d[10] = ' ';
            d = d.substr(0, 16) + " UTC";
        }
        rm.date = d;
        if (!name.empty() && synced_name(name)) (*out)[name] = rm;
        p = b;
    }
    return std::string();
}

std::string upload(const std::string& name, const std::string& data, const std::string& hash, const std::string& id) {
    const std::string boundary = "gbsolo_boundary_7f3a91";
    std::string meta = "{\"appProperties\":{\"h\":\"" + hash + "\"}";
    if (id.empty()) meta += ",\"name\":\"" + json_escape(name) + "\",\"parents\":[\"" + g_folder + "\"]";
    meta += "}";
    std::string body = "--" + boundary + "\r\nContent-Type: application/json; charset=UTF-8\r\n\r\n" + meta + "\r\n--" +
                       boundary + "\r\nContent-Type: application/octet-stream\r\n\r\n" + data + "\r\n--" + boundary + "--";
    std::vector<std::string> h = auth();
    h.push_back("Content-Type: multipart/related; boundary=" + boundary);
    const HttpResponse r =
        id.empty() ? http_request("POST", "https://www.googleapis.com/upload/drive/v3/files?uploadType=multipart", h, body)
                   : http_request("PATCH", "https://www.googleapis.com/upload/drive/v3/files/" + id + "?uploadType=multipart",
                                  h, body);
    if (r.status == 200) return std::string();
    return r.status ? "upload error " + std::to_string(r.status) : "no connection (" + r.error + ")";
}

std::string remove_remote(const std::string& id) {
    const HttpResponse r = http_request("DELETE", "https://www.googleapis.com/drive/v3/files/" + id, auth(), "");
    if (r.status == 204 || r.status == 200 || r.status == 404) return std::string();
    return r.status ? "delete error " + std::to_string(r.status) : "no connection (" + r.error + ")";
}

std::string download(const std::string& id, std::string* data) {
    const HttpResponse r = http_request("GET", "https://www.googleapis.com/drive/v3/files/" + id + "?alt=media", auth(), "");
    if (r.status != 200) return r.status ? "download error " + std::to_string(r.status) : "no connection (" + r.error + ")";
    *data = r.body;
    return std::string();
}

/* --- synchronisation -------------------------------------------------- */

void sync_thread() {
    set_state(State::Syncing);
    std::string err = ensure_access();
    if (err == "signed_out") {
        g_refresh.clear();
        save_state();
        set_state(State::SignedOut, "Google sign-in expired: connect again.", false);
        return;
    }
    if (!err.empty()) {
        set_state(State::Idle, "Cloud sync failed: " + err, false);
        return;
    }
    std::map<std::string, Remote> remote;
    if (!(err = list_remote(&remote)).empty()) {
        set_state(State::Idle, "Cloud sync failed: " + err, false);
        return;
    }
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
            if (!(err = remove_remote(it->second.id)).empty()) {
                set_state(State::Idle, "Cloud sync failed: " + err, false);
                return;
            }
            g_base.erase(it->first);
            n_del++;
            it = remote.erase(it);
        }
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
            up.push_back(n);          /* pas encore en ligne */
        } else if (!it.local) {
            down.push_back(n);        /* pas encore sur cet appareil */
        } else if (rh == base) {
            up.push_back(n);          /* seule la copie locale a changé */
        } else if (it.lhash == base) {
            down.push_back(n);        /* seule la copie en ligne a changé */
        } else {
            conflicts.push_back(n);   /* les deux ont changé */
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
    for (const std::string& n : up) {
        if (forgotten(n)) continue;
        Item& it = items[n];
        if ((err = upload(n, it.data, it.lhash, remote.count(n) ? remote[n].id : std::string())).empty()) {
            g_base[n] = it.lhash;
            n_up++;
        } else {
            break;
        }
    }
    if (err.empty()) {
        for (const std::string& n : down) {
            if (forgotten(n)) continue; /* supprimé pendant la synchro */
            std::string data;
            if (!(err = download(remote[n].id, &data)).empty()) break;
            if (!write_file(fs::path(g_dir) / n, data)) {
                err = "cannot write " + n;
                break;
            }
            g_base[n] = fnv_hex(data);
            n_down++;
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
        set_state(State::Idle, "Deleted saves removed from Google Drive");
    } else if (n_up || n_down) {
        set_state(State::Idle, "Cloud saves synced (" + std::to_string(n_up) + " sent, " + std::to_string(n_down) + " received)");
    } else {
        set_state(State::Idle, "Cloud saves up to date");
    }
}

void sign_in_thread() {
    const HttpResponse r = http_request("POST", "https://oauth2.googleapis.com/device/code",
                                        {"Content-Type: application/x-www-form-urlencoded"},
                                        form({{"client_id", GBSOLO_GOOGLE_CLIENT_ID}, {"scope", kScope}}));
    if (r.status != 200) {
        set_state(State::SignedOut, r.status ? "Google error " + std::to_string(r.status) : "No connection (" + r.error + ")", false);
        return;
    }
    const std::string device = json_value(r.body, "device_code");
    int interval = atoi(json_value(r.body, "interval").c_str());
    if (interval < 5) interval = 5;
    const time_t expires = time(nullptr) + atoi(json_value(r.body, "expires_in").c_str());
    {
        std::lock_guard<std::mutex> lk(g_mu);
        g_status.user_code = json_value(r.body, "user_code");
        g_status.verify_url = json_value(r.body, "verification_url");
        if (g_status.verify_url.empty()) g_status.verify_url = "https://www.google.com/device";
        g_status.state = State::SigningIn;
    }
    while (time(nullptr) < expires) {
        {
            std::unique_lock<std::mutex> lk(g_mu);
            if (g_cv.wait_for(lk, std::chrono::seconds(interval), [] { return g_cancel; })) {
                g_status.state = State::SignedOut;
                return;
            }
        }
        const HttpResponse t = http_request("POST", "https://oauth2.googleapis.com/token",
                                            {"Content-Type: application/x-www-form-urlencoded"},
                                            form({{"client_id", GBSOLO_GOOGLE_CLIENT_ID},
                                                  {"client_secret", GBSOLO_GOOGLE_CLIENT_SECRET},
                                                  {"device_code", device},
                                                  {"grant_type", "urn:ietf:params:oauth:grant-type:device_code"}}));
        if (t.status == 200) {
            g_refresh = json_value(t.body, "refresh_token");
            g_access = json_value(t.body, "access_token");
            g_access_expiry = time(nullptr) + atoi(json_value(t.body, "expires_in").c_str());
            g_base.clear(); /* nouveau compte : tout est comparé à nouveau */
            g_folder.clear();
            {
                std::lock_guard<std::mutex> lk(g_mu);
                g_tomb.clear(); /* suppressions d'un autre compte */
                g_tomb_all = false;
                save_pending_locked();
            }
            save_state();
            sync_thread();
            return;
        }
        const std::string e = json_value(t.body, "error");
        if (e == "slow_down") interval += 5;
        else if (e != "authorization_pending" && !e.empty()) {
            set_state(State::SignedOut, e == "access_denied" ? "Google sign-in refused." : "Google sign-in failed: " + e, false);
            return;
        }
    }
    set_state(State::SignedOut, "The sign-in code expired.", false);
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
    std::string last = files_signature();
    for (;;) {
        {
            std::unique_lock<std::mutex> lk(g_mu);
            if (g_cv.wait_for(lk, std::chrono::seconds(3), [] { return g_watch_stop; })) return;
            if (g_status.state != State::Idle || !g_first_done) continue;
        }
        const std::string now = files_signature();
        if (now == last) continue;
        last = now;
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
        g_status.state = !configured() ? State::NotConfigured : g_refresh.empty() ? State::SignedOut : State::Idle;
    }
    if (configured() && !g_watch.joinable()) g_watch = std::thread(watch_thread);
}

Status status() {
    std::lock_guard<std::mutex> lk(g_mu);
    return g_status;
}

bool busy() {
    std::lock_guard<std::mutex> lk(g_mu);
    return !g_first_done && (g_status.state == State::Syncing || g_status.state == State::Conflict);
}

void set_playing(bool playing) {
    std::lock_guard<std::mutex> lk(g_mu);
    g_playing = playing;
}

void start_sign_in() {
    if (!configured()) return;
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (g_status.state == State::Syncing || g_status.state == State::SigningIn || g_status.state == State::Conflict) return;
        g_status.state = State::SigningIn;
        g_status.user_code.clear();
        g_cancel = false;
    }
    std::lock_guard<std::mutex> tl(g_thread_mu);
    if (g_thread.joinable()) g_thread.join();
    g_thread = std::thread(sign_in_thread);
}

void cancel_sign_in() {
    {
        std::lock_guard<std::mutex> lk(g_mu);
        g_cancel = true;
    }
    g_cv.notify_all();
    join();
    std::lock_guard<std::mutex> lk(g_mu);
    if (g_status.state == State::SigningIn) g_status.state = State::SignedOut;
}

void sign_out() {
    if (busy()) return;
    join();
    g_refresh.clear();
    g_access.clear();
    g_base.clear();
    g_folder.clear();
    save_state();
    {
        std::lock_guard<std::mutex> lk(g_mu);
        g_tomb.clear();
        g_tomb_all = false;
        save_pending_locked();
    }
    set_state(State::SignedOut, "Disconnected from Google Drive.");
}

bool signed_in() {
    std::lock_guard<std::mutex> lk(g_mu);
    return g_status.state != State::NotConfigured && g_status.state != State::SignedOut &&
           g_status.state != State::SigningIn;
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

void start_sync() {
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (g_status.state != State::Idle) return;
        g_status.state = State::Syncing;
        g_cancel = false;
    }
    std::lock_guard<std::mutex> tl(g_thread_mu);
    if (g_thread.joinable()) g_thread.join();
    g_thread = std::thread(sync_thread);
}

void resolve(int index, bool keep_local) {
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (index >= 0 && index < (int)g_choice.size()) g_choice[index] = keep_local ? 1 : 0;
    }
    g_cv.notify_all();
}

void wait() {
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (g_status.state == State::SigningIn || g_status.state == State::Conflict) g_cancel = true;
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
