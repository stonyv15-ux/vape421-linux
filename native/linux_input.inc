/* Linux keeps input in the game's LWJGL event thread, through the Java adapter. */
static jclass linux_input_class(JNIEnv *env, jclass bridge) {
    jclass class_type = (*env)->FindClass(env, "java/lang/Class");
    jclass loader_type = (*env)->FindClass(env, "java/lang/ClassLoader");
    jmethodID get_loader = class_type == NULL ? NULL : (*env)->GetMethodID(
            env, class_type, "getClassLoader", "()Ljava/lang/ClassLoader;");
    jmethodID load_class = loader_type == NULL ? NULL : (*env)->GetMethodID(
            env, loader_type, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
    jobject loader = get_loader == NULL ? NULL
            : (*env)->CallObjectMethod(env, bridge, get_loader);
    if ((*env)->ExceptionCheck(env)) return NULL;
    jstring name = (*env)->NewStringUTF(env, "gg.vape.runtime.LinuxInputBridge");
    jclass result = loader == NULL || load_class == NULL || name == NULL ? NULL
            : (jclass)(*env)->CallObjectMethod(env, loader, load_class, name);
    if ((*env)->ExceptionCheck(env)) result = NULL;
    if (name != NULL) (*env)->DeleteLocalRef(env, name);
    if (loader != NULL) (*env)->DeleteLocalRef(env, loader);
    if (class_type != NULL) (*env)->DeleteLocalRef(env, class_type);
    if (loader_type != NULL) (*env)->DeleteLocalRef(env, loader_type);
    return result;
}

static void JNICALL native_smd(JNIEnv *env, jclass bridge, jint mask, jint message) {
    jclass input = linux_input_class(env, bridge);
    jmethodID method = input == NULL ? NULL : (*env)->GetStaticMethodID(
            env, input, "sendMouse", "(II)V");
    if (method != NULL) (*env)->CallStaticVoidMethod(env, input, method, mask, message);
    (*env)->ExceptionCheck(env);
    if (input != NULL) (*env)->DeleteLocalRef(env, input);
}

static jshort JNICALL native_gks(JNIEnv *env, jclass bridge, jint key) {
    jclass input = linux_input_class(env, bridge);
    jmethodID method = input == NULL ? NULL : (*env)->GetStaticMethodID(
            env, input, "keyState", "(I)S");
    jshort result = method == NULL ? 0
            : (*env)->CallStaticShortMethod(env, input, method, key);
    (*env)->ExceptionCheck(env);
    if (input != NULL) (*env)->DeleteLocalRef(env, input);
    return result;
}

static jstring JNICALL native_gkn(JNIEnv *env, jclass bridge, jlong data) {
    jclass input = linux_input_class(env, bridge);
    jmethodID method = input == NULL ? NULL : (*env)->GetStaticMethodID(
            env, input, "keyName", "(J)Ljava/lang/String;");
    jstring result = method == NULL ? NULL
            : (jstring)(*env)->CallStaticObjectMethod(env, input, method, data);
    (*env)->ExceptionCheck(env);
    if (input != NULL) (*env)->DeleteLocalRef(env, input);
    return result;
}

static jint JNICALL native_mvk(JNIEnv *env, jclass bridge, jint key, jint mode) {
    jclass input = linux_input_class(env, bridge);
    jmethodID method = input == NULL ? NULL : (*env)->GetStaticMethodID(
            env, input, "mapKey", "(II)I");
    jint result = method == NULL ? 0
            : (*env)->CallStaticIntMethod(env, input, method, key, mode);
    (*env)->ExceptionCheck(env);
    if (input != NULL) (*env)->DeleteLocalRef(env, input);
    return result;
}

static void JNICALL native_cpy(JNIEnv *env, jclass bridge, jstring text) {
    jclass input = linux_input_class(env, bridge);
    jmethodID method = input == NULL ? NULL : (*env)->GetStaticMethodID(
            env, input, "copy", "(Ljava/lang/String;)V");
    if (method != NULL) (*env)->CallStaticVoidMethod(env, input, method, text);
    (*env)->ExceptionCheck(env);
    if (input != NULL) (*env)->DeleteLocalRef(env, input);
}
