// The online login's HTTPS request on Android (mh4n/https_post.h says what is asked of it): GameActivity.onlinePost,
// which has the system's TLS check the server (OnlinePost.java). On the login's own thread, which SDL attaches to Java.
#include <SDL3/SDL_system.h>
#include <jni.h>

#include <cstdio>
#include <cstdlib>
#include <string>

#include "mh4n/https_post.h"
#include "mh4n/registry.h"

namespace {

jbyteArray CallJava(JNIEnv* env, jclass cls, const std::string& url, const std::string& headers, const std::string& body) {
    jmethodID id = env->GetStaticMethodID(cls, "onlinePost", "(Ljava/lang/String;Ljava/lang/String;[B)[B");
    if (id == nullptr) return nullptr;
    jstring u = env->NewStringUTF(url.c_str());  // (ASCII, as the headers: frd's nasc.cpp checks the address)
    jstring h = u ? env->NewStringUTF(headers.c_str()) : nullptr;
    jbyteArray b = h ? env->NewByteArray(static_cast<jsize>(body.size())) : nullptr;
    if (b == nullptr) return nullptr;
    env->SetByteArrayRegion(b, 0, static_cast<jsize>(body.size()), reinterpret_cast<const jbyte*>(body.data()));
    return static_cast<jbyteArray>(env->CallStaticObjectMethod(cls, id, u, h, b));
}

mh4n::HttpsResponse Post(const mh4n::HttpsRequest& request) {
    std::string headers, answer = "0\nJava";
    for (const auto& [name, value] : request.headers) headers += name + ": " + value + "\n";
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (env != nullptr && activity != nullptr) {
        jclass cls = env->GetObjectClass(activity);
        jbyteArray got = CallJava(env, cls, request.url, headers, request.body);
        if (env->ExceptionCheck()) {
            env->ExceptionDescribe();
            env->ExceptionClear();
        } else if (got != nullptr) {
            answer.resize(static_cast<size_t>(env->GetArrayLength(got)));
            env->GetByteArrayRegion(got, 0, static_cast<jsize>(answer.size()), reinterpret_cast<jbyte*>(answer.data()));
        }
        // (the local references go with the thread, which ends after this one request)
    }
    const size_t line = answer.find('\n');
    mh4n::HttpsResponse response;
    response.status = std::atoi(answer.c_str());
    if (response.status != 0) response.body = answer.substr(line + 1);
    else std::fprintf(stderr, "[Error] App: the online login: no answer from the server (%s)\n", answer.c_str() + line + 1);
    return response;
}

MH4N_REGISTER(mh4n::HttpsPost, "platform", Post);

}  // namespace
