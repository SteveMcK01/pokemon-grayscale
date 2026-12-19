/*
 * host/pick_mobile.c -- the ROM dialog on phones (install/picker.h's
 * bw_pick_rom for Android and iOS).
 *
 * Android: SDL's own dialog, which is the Storage Access Framework's
 * ACTION_OPEN_DOCUMENT.  It answers on the activity's UI thread with a
 * content:// URI while the game's thread waits here.  SDL opens that URI
 * as a file descriptor (ContentResolver.openFileDescriptor), which the
 * host keeps and names /proc/self/fd/<n>; reopening that path is refused,
 * so host/wasi.c hands the module a copy of the descriptor instead and the
 * installer reads it with no change (docs/installer.md).  The ROM stays
 * where the player keeps it; nothing is copied.
 *
 * iOS: UIDocumentPickerViewController (host/pick_ios.m).
 */

#include <stdio.h>
#include <string.h>
#include <SDL3/SDL.h>

#include "host.h"
#include "picker.h"
#include "pokebw_settings.h"

static void put(char *out, size_t n, const char *s)
{
    if (n > 0) {
        snprintf(out, n, "%s", s != NULL ? s : "");
    }
}

#if defined(__ANDROID__)
#include <jni.h>
#include <unistd.h>

static SDL_Semaphore *g_done;
static char g_uri[2048];
static int g_rc;

static SDL_Mutex *g_savedir_mu;
static int g_savedir_ready;
static char g_savedir_result[1024];

static SDL_Mutex *g_owpack_mu;
static int g_owpack_status_dirty;
static char g_owpack_status_buf[256];
static int g_owpack_done_ready;
static char g_owpack_done_file[64];
static char g_owpack_done_msg[256];

static SDL_Mutex *g_plpack_mu;
static int g_plpack_status_dirty;
static char g_plpack_status_buf[256];
static int g_plpack_done_ready;
static char g_plpack_done_file[64];
static char g_plpack_done_msg[256];

JNIEXPORT void JNICALL
Java_org_projectholon_eidos_EidosActivity_nativeOnSaveFolderPicked(
    JNIEnv *env, jobject thiz, jstring jpath)
{
    const char *utf = NULL;

    (void)thiz;
    if (g_savedir_mu == NULL) {
        g_savedir_mu = SDL_CreateMutex();
    }
    if (g_savedir_mu != NULL) {
        SDL_LockMutex(g_savedir_mu);
    }
    if (jpath != NULL) {
        utf = (*env)->GetStringUTFChars(env, jpath, NULL);
    }
    snprintf(g_savedir_result, sizeof(g_savedir_result), "%s", utf != NULL ? utf : "");
    if (utf != NULL) {
        (*env)->ReleaseStringUTFChars(env, jpath, utf);
    }
    g_savedir_ready = 1;
    if (g_savedir_mu != NULL) {
        SDL_UnlockMutex(g_savedir_mu);
    }
}

void host_pick_save_dir_begin(void)
{
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jobject act = (jobject)SDL_GetAndroidActivity();
    jclass cls;
    jmethodID mid;

    if (g_savedir_mu == NULL) {
        g_savedir_mu = SDL_CreateMutex();
    }
    if (env == NULL || act == NULL) {
        host_save_dir_set_status("Folder picker unavailable.");
        if (act != NULL && env != NULL) {
            (*env)->DeleteLocalRef(env, act);
        }
        return;
    }
    cls = (*env)->GetObjectClass(env, act);
    mid = cls != NULL ? (*env)->GetMethodID(env, cls, "pickSaveFolder", "()V") : NULL;
    if (mid != NULL) {
        (*env)->CallVoidMethod(env, act, mid);
    } else {
        host_save_dir_set_status("Folder picker method not found.");
    }
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        host_save_dir_set_status("Could not open Android folder picker.");
    }
    if (cls != NULL) {
        (*env)->DeleteLocalRef(env, cls);
    }
    (*env)->DeleteLocalRef(env, act);
}

void host_pick_save_dir_pump(void)
{
    char buf[1024];
    int ready = 0;

    if (g_savedir_mu == NULL) {
        return;
    }
    SDL_LockMutex(g_savedir_mu);
    if (g_savedir_ready) {
        snprintf(buf, sizeof(buf), "%s", g_savedir_result);
        g_savedir_ready = 0;
        ready = 1;
    }
    SDL_UnlockMutex(g_savedir_mu);

    if (!ready) {
        return;
    }
    if (strncmp(buf, "ERR:", 4) == 0) {
        host_save_dir_set_status(buf + 4);
    } else if (buf[0] != '\0') {
        host_settings_set_save_dir(buf);
    }
}

JNIEXPORT void JNICALL
Java_org_projectholon_eidos_EidosActivity_nativeOnOwPackImportStatus(
    JNIEnv *env, jobject thiz, jstring jstatus)
{
    const char *utf = NULL;

    (void)thiz;
    if (g_owpack_mu == NULL) {
        g_owpack_mu = SDL_CreateMutex();
    }
    if (g_owpack_mu != NULL) {
        SDL_LockMutex(g_owpack_mu);
    }
    if (jstatus != NULL) {
        utf = (*env)->GetStringUTFChars(env, jstatus, NULL);
    }
    snprintf(g_owpack_status_buf, sizeof(g_owpack_status_buf), "%s", utf != NULL ? utf : "");
    g_owpack_status_dirty = 1;
    if (utf != NULL) {
        (*env)->ReleaseStringUTFChars(env, jstatus, utf);
    }
    if (g_owpack_mu != NULL) {
        SDL_UnlockMutex(g_owpack_mu);
    }
}

JNIEXPORT void JNICALL
Java_org_projectholon_eidos_EidosActivity_nativeOnOwPackImported(
    JNIEnv *env, jobject thiz, jstring jfilename, jstring jmessage)
{
    const char *f_utf = NULL;
    const char *m_utf = NULL;

    (void)thiz;
    if (g_owpack_mu == NULL) {
        g_owpack_mu = SDL_CreateMutex();
    }
    if (g_owpack_mu != NULL) {
        SDL_LockMutex(g_owpack_mu);
    }
    if (jfilename != NULL) {
        f_utf = (*env)->GetStringUTFChars(env, jfilename, NULL);
    }
    if (jmessage != NULL) {
        m_utf = (*env)->GetStringUTFChars(env, jmessage, NULL);
    }
    snprintf(g_owpack_done_file, sizeof(g_owpack_done_file), "%s", f_utf != NULL ? f_utf : "");
    snprintf(g_owpack_done_msg, sizeof(g_owpack_done_msg), "%s", m_utf != NULL ? m_utf : "");
    g_owpack_done_ready = 1;
    if (f_utf != NULL) {
        (*env)->ReleaseStringUTFChars(env, jfilename, f_utf);
    }
    if (m_utf != NULL) {
        (*env)->ReleaseStringUTFChars(env, jmessage, m_utf);
    }
    if (g_owpack_mu != NULL) {
        SDL_UnlockMutex(g_owpack_mu);
    }
}

void host_ow_pack_import_begin(void)
{
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jobject act = (jobject)SDL_GetAndroidActivity();
    jclass cls;
    jmethodID mid;
    jstring jdest;

    if (host_ow_pack_import_busy()) {
        if (act != NULL && env != NULL) {
            (*env)->DeleteLocalRef(env, act);
        }
        return;
    }
    if (g_owpack_mu == NULL) {
        g_owpack_mu = SDL_CreateMutex();
    }
    if (env == NULL || act == NULL) {
        host_ow_pack_import_set_status("ERR:Android file picker unavailable.");
        if (act != NULL && env != NULL) {
            (*env)->DeleteLocalRef(env, act);
        }
        return;
    }

    host_ow_packs_refresh();
    host_ow_pack_import_set_busy(1);
    host_ow_pack_import_set_status("Select a PokeMMO .mod/.zip, Essentials .zip, or .bwsp pack...");

    cls = (*env)->GetObjectClass(env, act);
    mid = cls != NULL
              ? (*env)->GetMethodID(env, cls, "importOwSpritePack", "(Ljava/lang/String;)V")
              : NULL;
    jdest = (*env)->NewStringUTF(env, host_ow_packs_dir());
    if (mid != NULL && jdest != NULL) {
        (*env)->CallVoidMethod(env, act, mid, jdest);
    } else {
        host_ow_pack_import_set_busy(0);
        host_ow_pack_import_set_status("ERR:Sprite pack importer method not found.");
    }
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        host_ow_pack_import_set_busy(0);
        host_ow_pack_import_set_status("ERR:Could not open Android file picker.");
    }
    if (jdest != NULL) {
        (*env)->DeleteLocalRef(env, jdest);
    }
    if (cls != NULL) {
        (*env)->DeleteLocalRef(env, cls);
    }
    (*env)->DeleteLocalRef(env, act);
}

void host_ow_pack_import_pump(void)
{
    char status_buf[256];
    char done_file[64];
    char done_msg[256];
    int status_dirty = 0;
    int done_ready = 0;

    if (g_owpack_mu == NULL) {
        return;
    }
    SDL_LockMutex(g_owpack_mu);
    if (g_owpack_status_dirty) {
        snprintf(status_buf, sizeof(status_buf), "%s", g_owpack_status_buf);
        g_owpack_status_dirty = 0;
        status_dirty = 1;
    }
    if (g_owpack_done_ready) {
        snprintf(done_file, sizeof(done_file), "%s", g_owpack_done_file);
        snprintf(done_msg, sizeof(done_msg), "%s", g_owpack_done_msg);
        g_owpack_done_ready = 0;
        done_ready = 1;
    }
    SDL_UnlockMutex(g_owpack_mu);

    if (status_dirty && !done_ready) {
        host_ow_pack_import_set_status(status_buf);
    }
    if (!done_ready) {
        return;
    }
    host_ow_pack_import_set_busy(0);
    if (done_file[0] != '\0') {
        host_ow_packs_refresh();
        host_ow_pack_set(done_file);
        host_ow_pack_import_set_status(done_msg[0] != '\0' ? done_msg : "Sprite pack imported.");
    } else if (done_msg[0] != '\0') {
        host_ow_pack_import_set_status(done_msg);
    } else {
        host_ow_pack_import_set_status("");
    }
}

JNIEXPORT void JNICALL
Java_org_projectholon_eidos_EidosActivity_nativeOnPlayerPackImportStatus(
    JNIEnv *env, jobject thiz, jstring jstatus)
{
    const char *utf = NULL;

    (void)thiz;
    if (g_plpack_mu == NULL) {
        g_plpack_mu = SDL_CreateMutex();
    }
    if (g_plpack_mu != NULL) {
        SDL_LockMutex(g_plpack_mu);
    }
    if (jstatus != NULL) {
        utf = (*env)->GetStringUTFChars(env, jstatus, NULL);
    }
    snprintf(g_plpack_status_buf, sizeof(g_plpack_status_buf), "%s", utf != NULL ? utf : "");
    g_plpack_status_dirty = 1;
    if (utf != NULL) {
        (*env)->ReleaseStringUTFChars(env, jstatus, utf);
    }
    if (g_plpack_mu != NULL) {
        SDL_UnlockMutex(g_plpack_mu);
    }
}

JNIEXPORT void JNICALL
Java_org_projectholon_eidos_EidosActivity_nativeOnPlayerPackImported(
    JNIEnv *env, jobject thiz, jstring jfilename, jstring jmessage)
{
    const char *f_utf = NULL;
    const char *m_utf = NULL;

    (void)thiz;
    if (g_plpack_mu == NULL) {
        g_plpack_mu = SDL_CreateMutex();
    }
    if (g_plpack_mu != NULL) {
        SDL_LockMutex(g_plpack_mu);
    }
    if (jfilename != NULL) {
        f_utf = (*env)->GetStringUTFChars(env, jfilename, NULL);
    }
    if (jmessage != NULL) {
        m_utf = (*env)->GetStringUTFChars(env, jmessage, NULL);
    }
    snprintf(g_plpack_done_file, sizeof(g_plpack_done_file), "%s", f_utf != NULL ? f_utf : "");
    snprintf(g_plpack_done_msg, sizeof(g_plpack_done_msg), "%s", m_utf != NULL ? m_utf : "");
    g_plpack_done_ready = 1;
    if (f_utf != NULL) {
        (*env)->ReleaseStringUTFChars(env, jfilename, f_utf);
    }
    if (m_utf != NULL) {
        (*env)->ReleaseStringUTFChars(env, jmessage, m_utf);
    }
    if (g_plpack_mu != NULL) {
        SDL_UnlockMutex(g_plpack_mu);
    }
}

void host_player_pack_import_begin(void)
{
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jobject act = (jobject)SDL_GetAndroidActivity();
    jclass cls;
    jmethodID mid;
    jstring jdest;

    if (host_player_pack_import_busy()) {
        if (act != NULL && env != NULL) {
            (*env)->DeleteLocalRef(env, act);
        }
        return;
    }
    if (g_plpack_mu == NULL) {
        g_plpack_mu = SDL_CreateMutex();
    }
    if (env == NULL || act == NULL) {
        host_player_pack_import_set_status("ERR:Android file picker unavailable.");
        if (act != NULL && env != NULL) {
            (*env)->DeleteLocalRef(env, act);
        }
        return;
    }

    host_player_packs_refresh();
    host_player_pack_import_set_busy(1);
    host_player_pack_import_set_status("Select a 1024x704 template .png, .bwpp, or .zip player pack...");

    cls = (*env)->GetObjectClass(env, act);
    mid = cls != NULL
              ? (*env)->GetMethodID(env, cls, "importPlayerSpritePack", "(Ljava/lang/String;)V")
              : NULL;
    jdest = (*env)->NewStringUTF(env, host_player_packs_dir());
    if (mid != NULL && jdest != NULL) {
        (*env)->CallVoidMethod(env, act, mid, jdest);
    } else {
        host_player_pack_import_set_busy(0);
        host_player_pack_import_set_status("ERR:Player sprite importer method not found.");
    }
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        host_player_pack_import_set_busy(0);
        host_player_pack_import_set_status("ERR:Could not open Android file picker.");
    }
    if (jdest != NULL) {
        (*env)->DeleteLocalRef(env, jdest);
    }
    if (cls != NULL) {
        (*env)->DeleteLocalRef(env, cls);
    }
    (*env)->DeleteLocalRef(env, act);
}

void host_player_pack_export_templates(void)
{
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jobject act = (jobject)SDL_GetAndroidActivity();
    jclass cls;
    jmethodID mid;
    jstring jdest;

    if (host_player_pack_import_busy()) {
        if (act != NULL && env != NULL) {
            (*env)->DeleteLocalRef(env, act);
        }
        return;
    }
    if (g_plpack_mu == NULL) {
        g_plpack_mu = SDL_CreateMutex();
    }
    if (env == NULL || act == NULL) {
        host_player_pack_import_set_status("ERR:Android exporter unavailable.");
        if (act != NULL && env != NULL) {
            (*env)->DeleteLocalRef(env, act);
        }
        return;
    }

    host_player_packs_refresh();
    host_player_pack_import_set_busy(1);
    host_player_pack_import_set_status("Exporting blank & Custom Boy v2 templates...");

    cls = (*env)->GetObjectClass(env, act);
    mid = cls != NULL
              ? (*env)->GetMethodID(env, cls, "exportPlayerTemplates", "(Ljava/lang/String;)V")
              : NULL;
    jdest = (*env)->NewStringUTF(env, host_player_packs_dir());
    if (mid != NULL && jdest != NULL) {
        (*env)->CallVoidMethod(env, act, mid, jdest);
    } else {
        host_player_pack_import_set_busy(0);
        host_player_pack_import_set_status("ERR:Template exporter method not found.");
    }
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        host_player_pack_import_set_busy(0);
        host_player_pack_import_set_status("ERR:Could not export templates.");
    }
    if (jdest != NULL) {
        (*env)->DeleteLocalRef(env, jdest);
    }
    if (cls != NULL) {
        (*env)->DeleteLocalRef(env, cls);
    }
    (*env)->DeleteLocalRef(env, act);
}

void host_player_pack_import_pump(void)
{
    char status_buf[256];
    char done_file[64];
    char done_msg[256];
    int status_dirty = 0;
    int done_ready = 0;

    if (g_plpack_mu == NULL) {
        return;
    }
    SDL_LockMutex(g_plpack_mu);
    if (g_plpack_status_dirty) {
        snprintf(status_buf, sizeof(status_buf), "%s", g_plpack_status_buf);
        g_plpack_status_dirty = 0;
        status_dirty = 1;
    }
    if (g_plpack_done_ready) {
        snprintf(done_file, sizeof(done_file), "%s", g_plpack_done_file);
        snprintf(done_msg, sizeof(done_msg), "%s", g_plpack_done_msg);
        g_plpack_done_ready = 0;
        done_ready = 1;
    }
    SDL_UnlockMutex(g_plpack_mu);

    if (status_dirty && !done_ready) {
        host_player_pack_import_set_status(status_buf);
    }
    if (!done_ready) {
        return;
    }
    host_player_pack_import_set_busy(0);
    if (done_file[0] != '\0') {
        host_player_packs_refresh();
        host_player_pack_set(done_file);
        host_player_pack_import_set_status(done_msg[0] != '\0' ? done_msg : "Player sprite pack imported.");
    } else if (done_msg[0] != '\0') {
        host_player_pack_import_set_status(done_msg);
    } else {
        host_player_pack_import_set_status("");
    }
}

static void SDLCALL picked(void *user, const char *const *files, int filter)
{
    (void)user;
    (void)filter;
    if (files == NULL) {
        g_rc = BW_PICK_UNAVAILABLE;
        put(g_uri, sizeof g_uri, SDL_GetError());
    } else if (files[0] == NULL) {
        g_rc = BW_PICK_CANCELLED;
    } else {
        g_rc = BW_PICK_OK;
        put(g_uri, sizeof g_uri, files[0]);
    }
    SDL_SignalSemaphore(g_done);
}

int host_pick_rom(const char *title, char *out, size_t n)
{
    static int held = -1;       /* the last chosen ROM's descriptor */
    SDL_IOStream *io;
    FILE *fp;
    int fd;

    (void)title;
    put(out, n, "");
    if (g_done == NULL && (g_done = SDL_CreateSemaphore(0)) == NULL) {
        put(out, n, SDL_GetError());
        return BW_PICK_UNAVAILABLE;
    }
    /* No filter: Android knows no MIME type for .nds, and a filter of
     * types it does not know would hide every file. */
    SDL_ShowOpenFileDialog(picked, NULL, NULL, NULL, 0, NULL, false);
    /* The file list covers the game, so Android pauses it and takes the
     * window's surface away.  SDL keeps and gives back the OpenGL context
     * only on the thread that pumps its events, which is this one, so it
     * pumps them while waiting (the events stay queued for the game). */
    while (!SDL_WaitSemaphoreTimeout(g_done, 10)) {
        SDL_PumpEvents();
    }
    fprintf(stderr, "eidos: ROM dialog: %s\n",
            g_rc == BW_PICK_OK ? g_uri : g_rc == BW_PICK_CANCELLED ? "cancelled" : g_uri);
    if (g_rc != BW_PICK_OK) {
        put(out, n, g_rc == BW_PICK_UNAVAILABLE ? g_uri : "");
        return g_rc;
    }
    io = SDL_IOFromFile(g_uri, "rb");
    fp = io != NULL ? (FILE *)SDL_GetPointerProperty(SDL_GetIOProperties(io),
                                                     SDL_PROP_IOSTREAM_STDIO_FILE_POINTER, NULL)
                    : NULL;
    fd = fp != NULL ? dup(fileno(fp)) : -1;
    if (io != NULL) {
        SDL_CloseIO(io);
    }
    if (fd < 0) {
        fprintf(stderr, "eidos: ROM dialog: cannot open it (%s)\n", SDL_GetError());
        put(out, n, "That file could not be opened.");
        return BW_PICK_UNAVAILABLE;
    }
    if (held >= 0) {
        close(held);
    }
    held = fd;
    snprintf(out, n, "/proc/self/fd/%d", fd);
    return BW_PICK_OK;
}

#else /* iOS */

int host_pick_rom_ios(const char *title, char *out, size_t n);

int host_pick_rom(const char *title, char *out, size_t n)
{
    put(out, n, "");
    return host_pick_rom_ios(title, out, n);
}

void host_pick_save_dir_begin(void)
{
}

void host_pick_save_dir_pump(void)
{
}

void host_ow_pack_import_begin(void)
{
}

void host_ow_pack_import_pump(void)
{
}

void host_player_pack_import_begin(void)
{
}

void host_player_pack_export_templates(void)
{
}

void host_player_pack_import_pump(void)
{
}

#endif
