#ifndef VAPE421_PAYLOAD_LOADER_H
#define VAPE421_PAYLOAD_LOADER_H

#include "vape421_native.h"

jobject vape_find_client_class_loader(JNIEnv *env);
int vape_add_jar_to_loader(JNIEnv *env, jobject *loader, jstring jar_path);
jclass vape_load_bridge_class(JNIEnv *env, jobject loader);
int vape_set_current_context_class_loader(JNIEnv *env, jobject loader);
int vape_call_bridge_start(JNIEnv *env, jclass bridge_class);

#endif
