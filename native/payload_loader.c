#include "payload_loader.h"

#include <string.h>

jobject vape_find_client_class_loader(JNIEnv *env) {
    jint thread_count = 0;
    jthread *threads = NULL;
    jobject result = NULL;
    jvmtiError error;
    jint index;
    if (g_jvmti == NULL) {
        return NULL;
    }
    error = (*g_jvmti)->GetAllThreads(g_jvmti, &thread_count, &threads);
    if (error != JVMTI_ERROR_NONE || threads == NULL) {
        vape_log(L"GetAllThreads failed: %d", error);
        return NULL;
    }
    for (index = 0; index < thread_count; ++index) {
        jvmtiThreadInfo info;
        memset(&info, 0, sizeof(info));
        if ((*g_jvmti)->GetThreadInfo(g_jvmti, threads[index], &info)
                == JVMTI_ERROR_NONE) {
            if (result == NULL && info.name != NULL
                    && (strcmp(info.name, "Client thread") == 0
                            || strcmp(info.name, "Render thread") == 0)
                    && info.context_class_loader != NULL) {
                result = (*env)->NewLocalRef(env, info.context_class_loader);
            }
            if (info.name != NULL) {
                (*g_jvmti)->Deallocate(g_jvmti, (unsigned char *)info.name);
            }
            if (info.thread_group != NULL) {
                (*env)->DeleteLocalRef(env, info.thread_group);
            }
            if (info.context_class_loader != NULL) {
                (*env)->DeleteLocalRef(env, info.context_class_loader);
            }
        }
        (*env)->DeleteLocalRef(env, threads[index]);
    }
    (*g_jvmti)->Deallocate(g_jvmti, (unsigned char *)threads);
    return result;
}

/*
 * ModLauncher 10.2+ defines game classes in ModuleClassLoader, which cannot
 * see an ordinary child URLClassLoader. Add only the product packages to its
 * package routing table so transformed game classes and the bootstrap use the
 * same gg.vape class identities without replacing Forge's global fallback.
 *
 * Returns 1 when installed, 0 when the loader is not modular, and -1
 * when a compatible loader was detected but setup failed.
 */
static int install_modular_payload_loader(
        JNIEnv *env, jobject *loader, jclass url_loader_class,
        jclass url_class, jobject url) {
    jclass runtime_loader_class;
    jclass loader_class;
    jclass payload_loader_class;
    jclass target_event_class;
    jclass payload_event_class;
    jfieldID package_routes_field;
    jmethodID url_loader_init;
    jmethodID load_class;
    jmethodID payload_loader_init;
    jmethodID build_package_routes;
    jmethodID modular_loader_marker;
    jobjectArray urls;
    jobject bootstrap_loader;
    jobject payload_loader;
    jobject previous_package_routes;
    jobject package_routes;
    jstring payload_loader_name;
    jstring target_event_name;

    runtime_loader_class = (*env)->GetObjectClass(env, *loader);
    if (runtime_loader_class == NULL) {
        vape_log_pending_exception(env, L"resolve runtime ClassLoader type");
        return -1;
    }
    package_routes_field = (*env)->GetFieldID(env, runtime_loader_class,
            "packageToParentLoader", "Ljava/util/Map;");
    if (package_routes_field == NULL) {
        if ((*env)->ExceptionCheck(env)) {
            (*env)->ExceptionClear(env);
        }
        modular_loader_marker = (*env)->GetMethodID(env, runtime_loader_class,
                "setFallbackClassLoader", "(Ljava/lang/ClassLoader;)V");
        if (modular_loader_marker != NULL) {
            vape_log(L"ModLauncher package routing field is unavailable");
            return -1;
        }
        if ((*env)->ExceptionCheck(env)) {
            (*env)->ExceptionClear(env);
        }
        return 0;
    }

    loader_class = (*env)->FindClass(env, "java/lang/ClassLoader");
    url_loader_init = (*env)->GetMethodID(env, url_loader_class, "<init>",
            "([Ljava/net/URL;Ljava/lang/ClassLoader;)V");
    load_class = loader_class == NULL ? NULL : (*env)->GetMethodID(
            env, loader_class, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
    urls = (*env)->NewObjectArray(env, 1, url_class, NULL);
    if (loader_class == NULL || url_loader_init == NULL
            || load_class == NULL || urls == NULL) {
        vape_log_pending_exception(env,
                L"resolve modular payload ClassLoader methods");
        return -1;
    }
    (*env)->SetObjectArrayElement(env, urls, 0, url);

    /* Load the custom ClassLoader type before installing package routes. */
    bootstrap_loader = (*env)->NewObject(env, url_loader_class,
            url_loader_init, urls, *loader);
    payload_loader_name = (*env)->NewStringUTF(env,
            "gg.vape.runtime.ForgePayloadClassLoader");
    payload_loader_class = bootstrap_loader == NULL
            || payload_loader_name == NULL ? NULL
            : (jclass)(*env)->CallObjectMethod(env, bootstrap_loader,
                    load_class, payload_loader_name);
    if (payload_loader_class == NULL || (*env)->ExceptionCheck(env)) {
        vape_log_pending_exception(env,
                L"load ForgePayloadClassLoader bootstrap class");
        return -1;
    }

    payload_loader_init = (*env)->GetMethodID(env, payload_loader_class,
            "<init>", "([Ljava/net/URL;Ljava/lang/ClassLoader;)V");
    build_package_routes = (*env)->GetMethodID(env, payload_loader_class,
            "buildPackageRoutingMap", "(Ljava/util/Map;)Ljava/util/Map;");
    payload_loader = payload_loader_init == NULL ? NULL
            : (*env)->NewObject(env, payload_loader_class,
                    payload_loader_init, urls, *loader);
    if (build_package_routes == NULL || payload_loader == NULL
            || (*env)->ExceptionCheck(env)) {
        vape_log_pending_exception(env, L"create modular payload ClassLoader");
        return -1;
    }

    previous_package_routes = (*env)->GetObjectField(
            env, *loader, package_routes_field);
    package_routes = (jobject)(*env)->CallObjectMethod(env, payload_loader,
            build_package_routes, previous_package_routes);
    if (package_routes == NULL || (*env)->ExceptionCheck(env)) {
        vape_log_pending_exception(env, L"build ModLauncher payload package routes");
        return -1;
    }
    (*env)->SetObjectField(env, *loader, package_routes_field, package_routes);
    if ((*env)->ExceptionCheck(env)) {
        vape_log_pending_exception(env, L"install ModLauncher payload package routes");
        return -1;
    }

    /* Fail before any JVMTI redefine if the exact crashing reference is hidden. */
    target_event_name = (*env)->NewStringUTF(env,
            "gg.vape.event.impl.EventRenderWorldPassExecutorDrain");
    target_event_class = target_event_name == NULL ? NULL
            : (jclass)(*env)->CallObjectMethod(env, *loader,
                    load_class, target_event_name);
    if (target_event_class == NULL || (*env)->ExceptionCheck(env)) {
        vape_log_pending_exception(env,
                L"resolve payload event from ModuleClassLoader");
        (*env)->SetObjectField(env, *loader, package_routes_field,
                previous_package_routes);
        if ((*env)->ExceptionCheck(env)) {
            vape_log_pending_exception(env,
                    L"restore ModLauncher package routes after visibility failure");
        }
        return -1;
    }
    payload_event_class = target_event_name == NULL ? NULL
            : (jclass)(*env)->CallObjectMethod(env, payload_loader,
                    load_class, target_event_name);
    if (payload_event_class == NULL || (*env)->ExceptionCheck(env)
            || !(*env)->IsSameObject(env, target_event_class,
                    payload_event_class)) {
        vape_log_pending_exception(env,
                L"verify modular payload visibility");
        (*env)->SetObjectField(env, *loader, package_routes_field,
                previous_package_routes);
        if ((*env)->ExceptionCheck(env)) {
            vape_log_pending_exception(env,
                    L"restore ModLauncher package routes after identity failure");
        }
        return -1;
    }

    (*env)->DeleteLocalRef(env, *loader);
    *loader = payload_loader;
    vape_log(L"installed payload package routes on ModLauncher ModuleClassLoader");
    return 1;
}

/*
 * Java 9+ no longer implements the application ClassLoader as a
 * URLClassLoader. A child loader can start the payload, but transformed game
 * classes in the parent cannot resolve callbacks from that child. Append the
 * payload to the system loader search path when it is the game's loader so
 * both sides use the same class identity.
 *
 * Returns 1 when installed, 0 when the client loader is not the system loader,
 * and -1 when the system loader was detected but setup failed.
 */
static int install_system_payload_search(
        JNIEnv *env, jobject loader, jstring jar_path) {
    jclass loader_class;
    jmethodID get_system_loader;
    jmethodID load_class;
    jobject system_loader;
    jstring event_name;
    jstring path;
    jclass event_class;
    const char *segment;
    jvmtiError error;

    if (g_jvmti == NULL) {
        vape_log(L"JVMTI is unavailable for system ClassLoader search");
        return -1;
    }
    loader_class = (*env)->FindClass(env, "java/lang/ClassLoader");
    get_system_loader = loader_class == NULL ? NULL
            : (*env)->GetStaticMethodID(env, loader_class,
                    "getSystemClassLoader", "()Ljava/lang/ClassLoader;");
    load_class = loader_class == NULL ? NULL : (*env)->GetMethodID(
            env, loader_class, "loadClass",
            "(Ljava/lang/String;)Ljava/lang/Class;");
    if (get_system_loader == NULL || load_class == NULL) {
        vape_log_pending_exception(env,
                L"resolve system ClassLoader methods");
        return -1;
    }
    system_loader = (*env)->CallStaticObjectMethod(
            env, loader_class, get_system_loader);
    if (system_loader == NULL || (*env)->ExceptionCheck(env)) {
        vape_log_pending_exception(env, L"ClassLoader.getSystemClassLoader");
        return -1;
    }
    if (!(*env)->IsSameObject(env, loader, system_loader)) {
        return 0;
    }

    path = (jstring)(*env)->NewLocalRef(env, jar_path);
    segment = path == NULL ? NULL
            : (*env)->GetStringUTFChars(env, path, NULL);
    if (segment == NULL || (*env)->ExceptionCheck(env)) {
        vape_log_pending_exception(env,
                L"convert product JAR path to modified UTF-8");
        return -1;
    }
    error = (*g_jvmti)->AddToSystemClassLoaderSearch(g_jvmti, segment);
    (*env)->ReleaseStringUTFChars(env, path, segment);
    if (error != JVMTI_ERROR_NONE) {
        vape_log(L"AddToSystemClassLoaderSearch failed: %d", error);
        return -1;
    }

    event_name = (*env)->NewStringUTF(env,
            "gg.vape.event.impl.EventRenderWorldPassExecutorDrain");
    event_class = event_name == NULL ? NULL
            : (jclass)(*env)->CallObjectMethod(
                    env, loader, load_class, event_name);
    if (event_class == NULL || (*env)->ExceptionCheck(env)) {
        vape_log_pending_exception(env,
                L"resolve payload event from system ClassLoader");
        return -1;
    }
    vape_log(L"appended product JAR to system ClassLoader search");
    return 1;
}

/*
 * Fabric defines game classes in its Knot target ClassLoader.  Installing the
 * payload in a child loader lets the bootstrap start, but transformed game
 * classes cannot resolve callbacks from that child.  Use Fabric's own runtime
 * classpath API so the payload and game classes share the Knot class identity.
 *
 * Returns 1 when installed, 0 when Fabric Loader is absent, and -1 when a
 * Fabric runtime was detected but rejected the payload.
 */
static int install_fabric_payload_search(
        JNIEnv *env, jobject *loader, jobject file) {
    jclass loader_class;
    jclass file_class;
    jclass string_class;
    jclass launcher_base_class;
    jclass launcher_class;
    jclass class_class;
    jmethodID load_class;
    jmethodID to_path;
    jmethodID get_launcher;
    jmethodID get_target_loader;
    jmethodID add_to_class_path;
    jmethodID get_class_loader;
    jstring launcher_base_name;
    jstring payload_event_name;
    jobject launcher;
    jobject target_loader;
    jobject path;
    jobjectArray allowed_prefixes;
    jclass payload_event_class;
    jobject payload_event_loader;
    jobject retained_target_loader;

    loader_class = (*env)->FindClass(env, "java/lang/ClassLoader");
    load_class = loader_class == NULL ? NULL : (*env)->GetMethodID(
            env, loader_class, "loadClass",
            "(Ljava/lang/String;)Ljava/lang/Class;");
    launcher_base_name = (*env)->NewStringUTF(env,
            "net.fabricmc.loader.impl.launch.FabricLauncherBase");
    if (load_class == NULL || launcher_base_name == NULL) {
        vape_log_pending_exception(env,
                L"resolve Fabric ClassLoader methods");
        return -1;
    }
    launcher_base_class = (jclass)(*env)->CallObjectMethod(
            env, *loader, load_class, launcher_base_name);
    if (launcher_base_class == NULL || (*env)->ExceptionCheck(env)) {
        if ((*env)->ExceptionCheck(env)) {
            (*env)->ExceptionClear(env);
        }
        return 0;
    }

    get_launcher = (*env)->GetStaticMethodID(env, launcher_base_class,
            "getLauncher",
            "()Lnet/fabricmc/loader/impl/launch/FabricLauncher;");
    launcher = get_launcher == NULL ? NULL
            : (*env)->CallStaticObjectMethod(
                    env, launcher_base_class, get_launcher);
    if (launcher == NULL || (*env)->ExceptionCheck(env)) {
        vape_log_pending_exception(env, L"FabricLauncherBase.getLauncher");
        return -1;
    }

    launcher_class = (*env)->GetObjectClass(env, launcher);
    get_target_loader = launcher_class == NULL ? NULL : (*env)->GetMethodID(
            env, launcher_class, "getTargetClassLoader",
            "()Ljava/lang/ClassLoader;");
    add_to_class_path = launcher_class == NULL ? NULL : (*env)->GetMethodID(
            env, launcher_class, "addToClassPath",
            "(Ljava/nio/file/Path;[Ljava/lang/String;)V");
    if (get_target_loader == NULL || add_to_class_path == NULL) {
        vape_log_pending_exception(env, L"resolve FabricLauncher methods");
        return -1;
    }
    target_loader = (*env)->CallObjectMethod(
            env, launcher, get_target_loader);
    if (target_loader == NULL || (*env)->ExceptionCheck(env)) {
        vape_log_pending_exception(env, L"FabricLauncher.getTargetClassLoader");
        return -1;
    }

    file_class = (*env)->GetObjectClass(env, file);
    to_path = file_class == NULL ? NULL : (*env)->GetMethodID(
            env, file_class, "toPath", "()Ljava/nio/file/Path;");
    string_class = (*env)->FindClass(env, "java/lang/String");
    path = to_path == NULL ? NULL
            : (*env)->CallObjectMethod(env, file, to_path);
    if ((*env)->ExceptionCheck(env)) {
        vape_log_pending_exception(env, L"File.toPath");
        return -1;
    }
    allowed_prefixes = string_class == NULL ? NULL
            : (*env)->NewObjectArray(env, 0, string_class, NULL);
    if (path == NULL || allowed_prefixes == NULL
            || (*env)->ExceptionCheck(env)) {
        vape_log_pending_exception(env, L"create Fabric payload path");
        return -1;
    }
    (*env)->CallVoidMethod(env, launcher, add_to_class_path,
            path, allowed_prefixes);
    if ((*env)->ExceptionCheck(env)) {
        vape_log_pending_exception(env, L"FabricLauncher.addToClassPath");
        return -1;
    }

    payload_event_name = (*env)->NewStringUTF(env,
            "gg.vape.event.impl.EventRenderWorldPassExecutorDrain");
    payload_event_class = payload_event_name == NULL ? NULL
            : (jclass)(*env)->CallObjectMethod(
                    env, target_loader, load_class, payload_event_name);
    if ((*env)->ExceptionCheck(env)) {
        vape_log_pending_exception(env, L"load Fabric payload event");
        return -1;
    }
    class_class = (*env)->FindClass(env, "java/lang/Class");
    get_class_loader = class_class == NULL ? NULL : (*env)->GetMethodID(
            env, class_class, "getClassLoader", "()Ljava/lang/ClassLoader;");
    payload_event_loader = payload_event_class == NULL
            || get_class_loader == NULL ? NULL
            : (*env)->CallObjectMethod(
                    env, payload_event_class, get_class_loader);
    if (payload_event_loader == NULL || (*env)->ExceptionCheck(env)
            || !(*env)->IsSameObject(
                    env, payload_event_loader, target_loader)) {
        if ((*env)->ExceptionCheck(env)) {
            vape_log_pending_exception(env,
                    L"resolve payload event from Fabric target ClassLoader");
        } else {
            vape_log(L"Fabric payload event used the wrong ClassLoader");
        }
        return -1;
    }

    retained_target_loader = (*env)->NewLocalRef(env, target_loader);
    if (retained_target_loader == NULL) {
        vape_log_pending_exception(env,
                L"retain Fabric target ClassLoader");
        return -1;
    }
    (*env)->DeleteLocalRef(env, *loader);
    *loader = retained_target_loader;
    vape_log(L"appended product JAR to Fabric Knot ClassLoader");
    return 1;
}

int vape_add_jar_to_loader(
        JNIEnv *env, jobject *loader, jstring jar_path) {
    jclass url_loader_class;
    jclass url_class;
    jclass file_class;
    jclass uri_class;
    jmethodID add_url;
    jmethodID url_loader_init;
    jmethodID file_init;
    jmethodID to_uri;
    jmethodID to_url;
    jstring path;
    jobject file;
    jobject uri;
    jobject url;
    jobjectArray urls;
    jobject child_loader;
    jclass runtime_loader_class;
    jfieldID delegated_loader_field;
    jobject delegated_loader;
    int modular_result;
    int fabric_result;
    int system_result;

    url_loader_class = (*env)->FindClass(env, "java/net/URLClassLoader");
    url_class = (*env)->FindClass(env, "java/net/URL");
    if (url_loader_class == NULL || url_class == NULL) {
        vape_log_pending_exception(env, L"resolve URLClassLoader classes");
        return 0;
    }
    file_class = (*env)->FindClass(env, "java/io/File");
    uri_class = (*env)->FindClass(env, "java/net/URI");
    file_init = file_class == NULL ? NULL : (*env)->GetMethodID(
            env, file_class, "<init>", "(Ljava/lang/String;)V");
    to_uri = file_class == NULL ? NULL : (*env)->GetMethodID(
            env, file_class, "toURI", "()Ljava/net/URI;");
    to_url = uri_class == NULL ? NULL : (*env)->GetMethodID(
            env, uri_class, "toURL", "()Ljava/net/URL;");
    if (file_init == NULL || to_uri == NULL || to_url == NULL) {
        vape_log_pending_exception(env, L"resolve product JAR URL methods");
        return 0;
    }
    path = (jstring)(*env)->NewLocalRef(env, jar_path);
    file = path == NULL ? NULL : (*env)->NewObject(env, file_class, file_init, path);
    uri = file == NULL ? NULL : (*env)->CallObjectMethod(env, file, to_uri);
    if ((*env)->ExceptionCheck(env)) {
        vape_log_pending_exception(env, L"File.toURI");
        return 0;
    }
    url = uri == NULL ? NULL : (*env)->CallObjectMethod(env, uri, to_url);
    if (url == NULL || (*env)->ExceptionCheck(env)) {
        vape_log_pending_exception(env, L"create product JAR URL");
        return 0;
    }

    fabric_result = install_fabric_payload_search(env, loader, file);
    if (fabric_result != 0) {
        return fabric_result > 0;
    }

    if ((*env)->IsInstanceOf(env, *loader, url_loader_class)) {
        add_url = (*env)->GetMethodID(env, url_loader_class,
                "addURL", "(Ljava/net/URL;)V");
        if (add_url == NULL) {
            vape_log_pending_exception(env, L"resolve URLClassLoader.addURL");
            return 0;
        }
        (*env)->CallVoidMethod(env, *loader, add_url, url);
        if ((*env)->ExceptionCheck(env)) {
            vape_log_pending_exception(env, L"URLClassLoader.addURL");
            return 0;
        }
        return 1;
    }

    runtime_loader_class = (*env)->GetObjectClass(env, *loader);
    delegated_loader_field = runtime_loader_class == NULL ? NULL
            : (*env)->GetFieldID(env, runtime_loader_class,
                    "delegatedClassLoader",
                    "Lcpw/mods/modlauncher/TransformingClassLoader$DelegatedClassLoader;");
    if (delegated_loader_field != NULL) {
        delegated_loader = (*env)->GetObjectField(
                env, *loader, delegated_loader_field);
        if (delegated_loader != NULL
                && (*env)->IsInstanceOf(env, delegated_loader,
                        url_loader_class)) {
            add_url = (*env)->GetMethodID(env, url_loader_class,
                    "addURL", "(Ljava/net/URL;)V");
            if (add_url == NULL) {
                vape_log_pending_exception(env,
                        L"resolve delegated URLClassLoader.addURL");
                return 0;
            }
            (*env)->CallVoidMethod(env, delegated_loader, add_url, url);
            if ((*env)->ExceptionCheck(env)) {
                vape_log_pending_exception(env,
                        L"delegated URLClassLoader.addURL");
                return 0;
            }
            vape_log(L"appended product JAR to ModLauncher delegated ClassLoader");
            return 1;
        }
    } else if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
    }

    modular_result = install_modular_payload_loader(
            env, loader, url_loader_class, url_class, url);
    if (modular_result != 0) {
        return modular_result > 0;
    }

    system_result = install_system_payload_search(env, *loader, jar_path);
    if (system_result != 0) {
        return system_result > 0;
    }

    url_loader_init = (*env)->GetMethodID(env, url_loader_class, "<init>",
            "([Ljava/net/URL;Ljava/lang/ClassLoader;)V");
    urls = (*env)->NewObjectArray(env, 1, url_class, NULL);
    if (url_loader_init == NULL || urls == NULL) {
        vape_log_pending_exception(env, L"resolve child URLClassLoader constructor");
        return 0;
    }
    (*env)->SetObjectArrayElement(env, urls, 0, url);
    child_loader = (*env)->NewObject(env, url_loader_class, url_loader_init,
            urls, *loader);
    if (child_loader == NULL || (*env)->ExceptionCheck(env)) {
        vape_log_pending_exception(env, L"create child product URLClassLoader");
        return 0;
    }
    (*env)->DeleteLocalRef(env, *loader);
    *loader = child_loader;
    vape_log(L"created child URLClassLoader for non-URL Minecraft ClassLoader");
    return 1;
}

jclass vape_load_bridge_class(JNIEnv *env, jobject loader) {
    jclass loader_class = (*env)->FindClass(env, "java/lang/ClassLoader");
    jmethodID load_class = loader_class == NULL ? NULL : (*env)->GetMethodID(
            env, loader_class, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
    jstring name = (*env)->NewStringUTF(env, "gg.vape.runtime.NativeBridge");
    jclass result;
    if (load_class == NULL || name == NULL) {
        return NULL;
    }
    result = (jclass)(*env)->CallObjectMethod(env, loader, load_class, name);
    if (result == NULL || (*env)->ExceptionCheck(env)) {
        vape_log_pending_exception(env, L"load gg.vape.runtime.NativeBridge");
        return NULL;
    }
    return result;
}

int vape_set_current_context_class_loader(JNIEnv *env, jobject loader) {
    jclass thread_class = (*env)->FindClass(env, "java/lang/Thread");
    jmethodID current_thread;
    jmethodID set_context_loader;
    jobject thread;
    if (thread_class == NULL) {
        vape_log_pending_exception(env, L"resolve java.lang.Thread");
        return 0;
    }
    current_thread = (*env)->GetStaticMethodID(env, thread_class,
            "currentThread", "()Ljava/lang/Thread;");
    set_context_loader = (*env)->GetMethodID(env, thread_class,
            "setContextClassLoader", "(Ljava/lang/ClassLoader;)V");
    if (current_thread == NULL || set_context_loader == NULL) {
        vape_log_pending_exception(env, L"resolve Thread context ClassLoader methods");
        return 0;
    }
    thread = (*env)->CallStaticObjectMethod(env, thread_class, current_thread);
    if (thread == NULL || (*env)->ExceptionCheck(env)) {
        vape_log_pending_exception(env, L"Thread.currentThread");
        return 0;
    }
    (*env)->CallVoidMethod(env, thread, set_context_loader, loader);
    if ((*env)->ExceptionCheck(env)) {
        vape_log_pending_exception(env, L"Thread.setContextClassLoader");
        return 0;
    }
    return 1;
}

int vape_call_bridge_start(JNIEnv *env, jclass bridge_class) {
    jmethodID start = (*env)->GetStaticMethodID(env, bridge_class, "start", "()V");
    if (start == NULL) {
        vape_log_pending_exception(env, L"resolve NativeBridge.start");
        return 0;
    }
    (*env)->CallStaticVoidMethod(env, bridge_class, start);
    if ((*env)->ExceptionCheck(env)) {
        vape_log_pending_exception(env, L"NativeBridge.start");
        return 0;
    }
    return 1;
}

