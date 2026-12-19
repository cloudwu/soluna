#include <android/log.h>
#include <android/native_activity.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <lauxlib.h>
#include "sokol/sokol_app.h"
#include "soluna_android.h"

static void *
log_output(void *arg) {
	FILE *input = arg;
	char line[4096];
	while (fgets(line, sizeof(line), input)) {
		__android_log_write(ANDROID_LOG_INFO, "Soluna", line);
	}
	fclose(input);
	return NULL;
}

static void
redirect_logs(void) {
	int fds[2];
	if (pipe(fds) != 0) {
		return;
	}
	FILE *input = fdopen(fds[0], "r");
	pthread_t thread;
	if (input && pthread_create(&thread, NULL, log_output, input) == 0) {
		pthread_detach(thread);
		dup2(fds[1], STDOUT_FILENO);
		dup2(fds[1], STDERR_FILENO);
		setvbuf(stdout, NULL, _IOLBF, 0);
		setvbuf(stderr, NULL, _IOLBF, 0);
	} else if (input) {
		fclose(input);
	} else {
		close(fds[0]);
	}
	close(fds[1]);
}

const char *
soluna_android_datadir(void) {
	const ANativeActivity *activity = sapp_android_get_native_activity();
	return activity->internalDataPath;
}

static void
app_path(lua_State *L, JNIEnv *env, jobject info, jclass cls, const char *field, const char *suffix) {
	jfieldID id = (*env)->GetFieldID(env, cls, field, "Ljava/lang/String;");
	jstring value = id ? (*env)->GetObjectField(env, info, id) : NULL;
	const char *path = value ? (*env)->GetStringUTFChars(env, value, NULL) : NULL;
	if (path == NULL) {
		(*env)->ExceptionClear(env);
		luaL_error(L, "Cannot read ApplicationInfo.%s", field);
	}
	lua_pushfstring(L, "%s%s", path, suffix);
	(*env)->ReleaseStringUTFChars(env, value, path);
}

// sokol_main runs on the NativeActivity thread.
void
soluna_android_args(lua_State *L) {
	redirect_logs();
	const ANativeActivity *activity = sapp_android_get_native_activity();
	if (chdir(activity->internalDataPath) != 0) {
		luaL_error(L, "Cannot enter the app data directory");
	}
	JNIEnv *env = activity->env;
	jclass cls = (*env)->GetObjectClass(env, activity->clazz);
	jmethodID method = cls ? (*env)->GetMethodID(env, cls, "getApplicationInfo",
		"()Landroid/content/pm/ApplicationInfo;") : NULL;
	jobject info = method ? (*env)->CallObjectMethod(env, activity->clazz, method) : NULL;
	jclass info_class = info ? (*env)->GetObjectClass(env, info) : NULL;
	if (info_class == NULL) {
		(*env)->ExceptionClear(env);
		luaL_error(L, "Cannot read ApplicationInfo");
	}
	app_path(L, env, info, info_class, "sourceDir", "");
	lua_setfield(L, -2, "zipfile");
	app_path(L, env, info, info_class, "nativeLibraryDir", "/lib?.so");
	lua_setfield(L, -2, "cpath");
}

struct activity_call {
	JNIEnv *env;
	const ANativeActivity *activity;
	jmethodID method;
	bool attached;
};

static bool
end_call(struct activity_call *call) {
	JNIEnv *env = call->env;
	bool success = !(*env)->ExceptionCheck(env);
	if (!success) {
		(*env)->ExceptionDescribe(env);
		(*env)->ExceptionClear(env);
	}
	(*env)->PopLocalFrame(env, NULL);
	if (call->attached) {
		JavaVM *vm = call->activity->vm;
		(*vm)->DetachCurrentThread(vm);
	}
	return success;
}

static bool
begin_call(struct activity_call *call, const char *method, const char *signature) {
	call->activity = sapp_android_get_native_activity();
	if (!call->activity) {
		return false;
	}
	JavaVM *vm = call->activity->vm;
	jint status = (*vm)->GetEnv(vm, (void **)&call->env, JNI_VERSION_1_6);
	call->attached = status == JNI_EDETACHED;
	if (call->attached) {
		status = (*vm)->AttachCurrentThread(vm, &call->env, NULL);
	}
	if (status != JNI_OK) {
		return false;
	}
	JNIEnv *env = call->env;
	if ((*env)->PushLocalFrame(env, 4) != JNI_OK) {
		(*env)->ExceptionClear(env);
		if (call->attached) {
			(*vm)->DetachCurrentThread(vm);
		}
		return false;
	}
	jclass klass = (*env)->GetObjectClass(env, call->activity->clazz);
	call->method = klass ? (*env)->GetMethodID(env, klass, method, signature) : NULL;
	if (!call->method) {
		end_call(call);
		return false;
	}
	return true;
}

static jbyteArray
new_bytes(JNIEnv *env, const void *src, size_t size) {
	if (size > INT_MAX) {
		return NULL;
	}
	jbyteArray bytes = (*env)->NewByteArray(env, (jsize)size);
	if (bytes && size) {
		(*env)->SetByteArrayRegion(env, bytes, 0, (jsize)size, src);
	}
	return bytes;
}

static bool
call_text(const char *method, const char *text, size_t size) {
	struct activity_call call;
	if (!begin_call(&call, method, "([B)V")) {
		return false;
	}
	JNIEnv *env = call.env;
	jbyteArray bytes = new_bytes(env, text, size);
	if (bytes) {
		(*env)->CallVoidMethod(env, call.activity->clazz, call.method, bytes);
	}
	return end_call(&call) && bytes != NULL;
}

bool
soluna_android_open_url(const char *url) {
	return call_text("openUrl", url, strlen(url));
}

void
soluna_android_set_title(const char *title) {
	call_text("setTaskTitle", title, strlen(title));
}

void
soluna_android_set_icon(const sapp_image_desc *image) {
	struct activity_call call;
	if (begin_call(&call, "setTaskIcon", "([BII)V")) {
		JNIEnv *env = call.env;
		jbyteArray bytes = new_bytes(env, image->pixels.ptr, image->pixels.size);
		if (bytes) {
			(*env)->CallVoidMethod(env, call.activity->clazz, call.method, bytes, image->width, image->height);
		}
		end_call(&call);
	}
}
