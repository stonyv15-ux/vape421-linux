#define _GNU_SOURCE
#include "payload_loader.h"
#include "loader_bootstrap.h"

#include <dlfcn.h>
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

extern const unsigned char vape421_payload_start[];
extern const unsigned char vape421_payload_end[];

static pthread_mutex_t g_start_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_started;
static char g_payload_directory[PATH_MAX];

void vape_log(const wchar_t *format, ...) {
    wchar_t message[2048];
    char path[PATH_MAX];
    Dl_info info;
    FILE *file;
    va_list arguments;
    va_start(arguments, format);
    int length = vswprintf(message, sizeof(message) / sizeof(message[0]), format, arguments);
    va_end(arguments);
    if (length < 0) return;
    fprintf(stderr, "[Vape421] %ls\n", message);
    if (dladdr((const void *)&g_started, &info) == 0 || info.dli_fname == NULL
            || snprintf(path, sizeof(path), "%s", info.dli_fname) >= (int)sizeof(path)) return;
    char *separator = strrchr(path, '/');
    if (separator == NULL) return;
    *separator = '\0';
    if (strlen(path) + sizeof("/vape421-native.log") > sizeof(path)) return;
    strcat(path, "/vape421-native.log");
    file = fopen(path, "a");
    if (file != NULL) {
        fprintf(file, "[%lld] %ls\n", (long long)time(NULL), message);
        fclose(file);
    }
}

void vape_log_pending_exception(JNIEnv *env, const wchar_t *context) {
    vape_log(L"%ls failed", context);
    if (env != NULL && (*env)->ExceptionCheck(env)) {
        (*env)->ExceptionDescribe(env);
        (*env)->ExceptionClear(env);
    }
}

static void remove_payload(void) {
    char path[PATH_MAX];
    if (g_payload_directory[0] == '\0') return;
    snprintf(path, sizeof(path), "%s/payload.jar", g_payload_directory);
    unlink(path);
    rmdir(g_payload_directory);
    g_payload_directory[0] = '\0';
}

static int materialize_payload(char *path, size_t capacity) {
    char directory[] = "/tmp/vape421-XXXXXX";
    size_t length = (size_t)(vape421_payload_end - vape421_payload_start);
    if (length < 4 || vape421_payload_start[0] != 'P' || vape421_payload_start[1] != 'K'
            || mkdtemp(directory) == NULL) return 0;
    /* mkdtemp creates a private 0700 directory; no shared, predictable JAR path. */
    snprintf(g_payload_directory, sizeof(g_payload_directory), "%s", directory);
    atexit(remove_payload);
    if (snprintf(path, capacity, "%s/payload.jar", directory) >= (int)capacity) return 0;
    FILE *file = fopen(path, "wb");
    if (file == NULL) return 0;
    int written = fwrite(vape421_payload_start, 1, length, file) == length;
    int closed = fclose(file) == 0;
    return written && closed;
}

static void *bootstrap_thread(void *parameter) {
    JavaVM *vm = (JavaVM *)parameter;
    JNIEnv *env = NULL;
    jobject loader = NULL;
    char path[PATH_MAX];
    if ((*vm)->AttachCurrentThreadAsDaemon(vm, (void **)&env, NULL) != JNI_OK) {
        vape_log(L"AttachCurrentThreadAsDaemon failed");
        return NULL;
    }
    /* One local frame per polling attempt prevents leaking thread references. */
    for (int attempt = 0; attempt < 600; ++attempt) {
        if ((*env)->PushLocalFrame(env, 64) != JNI_OK) break;
        loader = vape_find_client_class_loader(env);
        loader = (*env)->PopLocalFrame(env, loader);
        if (loader != NULL) break;
        struct timespec delay = {0, 100000000};
        while (nanosleep(&delay, &delay) < 0 && errno == EINTR) {}
    }
    if (loader == NULL) {
        vape_log(L"Minecraft client/render thread was not found within 60 seconds");
        goto cleanup;
    }
    if (!materialize_payload(path, sizeof(path))) {
        vape_log(L"Could not extract the embedded payload: errno=%d", errno);
        goto cleanup;
    }
    jstring jar_path = (*env)->NewStringUTF(env, path); /* private ASCII /tmp path */
    if (jar_path == NULL || !vape_add_jar_to_loader(env, &loader, jar_path)
            || !vape_set_current_context_class_loader(env, loader)) goto cleanup;
    jclass bridge = vape_load_bridge_class(env, loader);
    if (bridge == NULL || vape_register_native_bridge(env, bridge) != JNI_OK) goto cleanup;
    if (vape_call_bridge_start(env, bridge)) {
        vape_loader_report_completed();
        vape_log(L"NativeBridge.start completed; Linux agent is active");
    }
cleanup:
    if ((*env)->ExceptionCheck(env)) vape_log_pending_exception(env, L"Linux bootstrap");
    (*vm)->DetachCurrentThread(vm);
    return NULL;
}

static int start_worker(JavaVM *vm) {
    pthread_t thread;
    pthread_attr_t attributes;
    if (pthread_attr_init(&attributes) != 0) return JNI_ERR;
    /* musl's small default pthread stack cannot load the Java class hierarchy. */
    int result = pthread_attr_setstacksize(&attributes, 8 * 1024 * 1024);
    if (result == 0) result = pthread_create(&thread, &attributes, bootstrap_thread, vm);
    pthread_attr_destroy(&attributes);
    if (result != 0) return JNI_ERR;
    pthread_detach(thread);
    return JNI_OK;
}

static void JNICALL on_vm_init(jvmtiEnv *jvmti, JNIEnv *env, jthread thread) {
    (void)jvmti; (void)env; (void)thread;
    if (start_worker(g_vm) != JNI_OK) vape_log(L"Could not start Linux bootstrap worker");
}

static jint initialize_agent(JavaVM *vm, int startup) {
    jint result = JNI_OK;
    pthread_mutex_lock(&g_start_lock);
    if (g_started) goto done;
    if (vape_initialize_jvmti(vm) != JNI_OK) { result = JNI_ERR; goto done; }
    jvmtiCapabilities capabilities;
    memset(&capabilities, 0, sizeof(capabilities));
    if ((*g_jvmti)->GetCapabilities(g_jvmti, &capabilities) != JVMTI_ERROR_NONE
            || !capabilities.can_redefine_classes || !capabilities.can_retransform_classes) {
        vape_log(L"JVM does not provide class redefine/retransform capabilities");
        result = JNI_ERR;
        goto done;
    }
    if (startup) {
        /* Preserve ClassFileLoadHook installed by vape_initialize_jvmti. */
        extern void vape_set_vm_init_callback(jvmtiEventVMInit callback);
        vape_set_vm_init_callback(on_vm_init);
        result = (*g_jvmti)->SetEventNotificationMode(g_jvmti,
                JVMTI_ENABLE, JVMTI_EVENT_VM_INIT, NULL) == JVMTI_ERROR_NONE ? JNI_OK : JNI_ERR;
    } else {
        result = start_worker(vm);
    }
    if (result == JNI_OK) g_started = 1;
done:
    pthread_mutex_unlock(&g_start_lock);
    return result;
}

JNIEXPORT jint JNICALL Agent_OnLoad(JavaVM *vm, char *options, void *reserved) {
    (void)reserved;
    if (options != NULL && options[0] != '\0') return JNI_ERR;
    return initialize_agent(vm, 1);
}

JNIEXPORT jint JNICALL Agent_OnAttach(JavaVM *vm, char *options, void *reserved) {
    (void)reserved;
    if (options != NULL && options[0] != '\0') return JNI_ERR;
    return initialize_agent(vm, 0);
}

JNIEXPORT void JNICALL Agent_OnUnload(JavaVM *vm) {
    (void)vm;
    remove_payload();
}
