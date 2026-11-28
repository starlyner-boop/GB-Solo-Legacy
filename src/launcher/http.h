/*
 * GB Solo Legacy — requêtes HTTPS minimales (sauvegarde en ligne).
 * PC : WinHTTP (fourni par Windows). Android : HttpURLConnection via JNI
 * (com.gbsolo.legacy.CloudHttp).
 */
#pragma once

#include <string>
#include <vector>

namespace solo {

struct HttpResponse {
    int status = 0;  /* 0 = pas de réponse (réseau) */
    std::string body;
    std::string error;
};

/* headers : « Nom: valeur ». Bloquant (appeler hors du fil de l'interface). */
HttpResponse http_request(const std::string& method, const std::string& url, const std::vector<std::string>& headers,
                          const std::string& body);

std::string url_encode(const std::string& s);

}  // namespace solo
