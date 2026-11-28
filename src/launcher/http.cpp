/* GB Solo Legacy — client HTTPS : partie commune et version Android (JNI). */
#include "http.h"

#include <SDL.h>
#include <ctype.h>
#include <stdio.h>

#if defined(__ANDROID__)
#include <jni.h>
#endif

namespace solo {

std::string url_encode(const std::string& s) {
    std::string o;
    char buf[4];
    for (unsigned char c : s) {
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            o += (char)c;
        } else {
            snprintf(buf, sizeof(buf), "%%%02X", c);
            o += buf;
        }
    }
    return o;
}

#if defined(__ANDROID__)
/* com.gbsolo.legacy.CloudHttp.request(String, String, String[], byte[]) -> byte[]
 * (statut dans le champ statique lastStatus, erreur dans lastError) */
HttpResponse http_request(const std::string& method, const std::string& url, const std::vector<std::string>& headers,
                          const std::string& body) {
    HttpResponse r;
    JNIEnv* env = (JNIEnv*)SDL_AndroidGetJNIEnv();
    if (!env) {
        r.error = "no JNI";
        return r;
    }
    /* depuis un fil de travail, FindClass ne voit pas les classes de l'appli :
     * on passe par le chargeur de classes de l'activité */
    jobject activity = (jobject)SDL_AndroidGetActivity();
    jclass act_cls = env->GetObjectClass(activity);
    jmethodID get_loader = env->GetMethodID(act_cls, "getClassLoader", "()Ljava/lang/ClassLoader;");
    jobject loader = env->CallObjectMethod(activity, get_loader);
    jclass loader_cls = env->FindClass("java/lang/ClassLoader");
    jmethodID load = env->GetMethodID(loader_cls, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
    jstring name = env->NewStringUTF("com.gbsolo.legacy.CloudHttp");
    jclass cls = (jclass)env->CallObjectMethod(loader, load, name);
    env->DeleteLocalRef(name);
    if (env->ExceptionCheck() || !cls) {
        env->ExceptionClear();
        r.error = "CloudHttp class not found";
        return r;
    }
    jmethodID req = env->GetStaticMethodID(cls, "request", "(Ljava/lang/String;Ljava/lang/String;[Ljava/lang/String;[B)[B");
    jfieldID st = env->GetStaticFieldID(cls, "lastStatus", "I");
    jfieldID er = env->GetStaticFieldID(cls, "lastError", "Ljava/lang/String;");
    jstring jm = env->NewStringUTF(method.c_str());
    jstring ju = env->NewStringUTF(url.c_str());
    jclass str_cls = env->FindClass("java/lang/String");
    jobjectArray jh = env->NewObjectArray((jsize)headers.size(), str_cls, nullptr);
    for (size_t i = 0; i < headers.size(); i++) {
        jstring h = env->NewStringUTF(headers[i].c_str());
        env->SetObjectArrayElement(jh, (jsize)i, h);
        env->DeleteLocalRef(h);
    }
    jbyteArray jb = env->NewByteArray((jsize)body.size());
    if (!body.empty()) env->SetByteArrayRegion(jb, 0, (jsize)body.size(), (const jbyte*)body.data());
    jbyteArray out = (jbyteArray)env->CallStaticObjectMethod(cls, req, jm, ju, jh, jb);
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        r.error = "Java exception";
    } else {
        r.status = env->GetStaticIntField(cls, st);
        if (out) {
            const jsize n = env->GetArrayLength(out);
            r.body.resize((size_t)n);
            if (n) env->GetByteArrayRegion(out, 0, n, (jbyte*)&r.body[0]);
        }
        jstring e = (jstring)env->GetStaticObjectField(cls, er);
        if (e) {
            const char* c = env->GetStringUTFChars(e, nullptr);
            r.error = c ? c : "";
            env->ReleaseStringUTFChars(e, c);
            env->DeleteLocalRef(e);
        }
    }
    env->DeleteLocalRef(jm);
    env->DeleteLocalRef(ju);
    env->DeleteLocalRef(jh);
    env->DeleteLocalRef(jb);
    env->DeleteLocalRef(str_cls);
    if (out) env->DeleteLocalRef(out);
    env->DeleteLocalRef(cls);
    env->DeleteLocalRef(loader_cls);
    env->DeleteLocalRef(loader);
    env->DeleteLocalRef(act_cls);
    env->DeleteLocalRef(activity);
    return r;
}
#elif !defined(_WIN32)
HttpResponse http_request(const std::string&, const std::string&, const std::vector<std::string>&, const std::string&) {
    HttpResponse r;
    r.error = "HTTPS not supported on this platform";
    return r;
}
#endif

}  // namespace solo
