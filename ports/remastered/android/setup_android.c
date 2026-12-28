/* setup_android.c: the first launch's setup (ports/setup/core) for SetupActivity.java.
 *
 * It runs in a process of its own, so the games' own loaders convert the
 * cartridges' data here (rm_main --convert, in one run: release/sites.py) and
 * what they leave in the games' variables goes with the process. */
#include <jni.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rb.h"

#define JAVA(ret, name) JNIEXPORT ret JNICALL Java_com_strutb_tgrally_SetupActivity_##name

int rm_main(int argc, char **argv);              /* platform/main.c */

enum { K_BIN, K_CUE, K_ROM, K_ROMJPN, K_N };    /* SetupActivity's rows */

static char s_sites[2][1100];
static volatile int s_cancel;

int rb_host_icon(char *path, size_t n) { (void)path, (void)n; return 0; }

int rb_host_convert(int game, int region, const char *data, const char *work, char *err, size_t errlen)
{
    char rom[1100], arg[1100], name[] = "remastered", opt[] = "--convert";
    char *argv[4] = { name, opt, arg, NULL };
    int r;
    (void)game, (void)region;
    snprintf(rom, sizeof rom, "%s/romdata.bin", data);
    setenv("TGR_ROMDATA", rom, 1);
    snprintf(rom, sizeof rom, "%s/romdata-jpn.bin", data);
    setenv("TGRP_ROMDATA", rom, 1);
    setenv("TGR_SITES", s_sites[0], 1);
    setenv("TGRP_SITES", s_sites[1], 1);
    snprintf(arg, sizeof arg, "%s", work);
    if ((r = rm_main(3, argv)) != 0)
        snprintf(err, errlen, "converting the games' data failed (%d)", r);
    return r == 0;
}

static void take(JNIEnv *env, jstring j, char *out, size_t n)
{
    const char *s = j ? (*env)->GetStringUTFChars(env, j, NULL) : NULL;
    snprintf(out, n, "%s", s ? s : "");
    if (s)
        (*env)->ReleaseStringUTFChars(env, j, s);
}

JAVA(jstring, expected)(JNIEnv *env, jclass cls, jint row)
{
    static const char *const md5[K_N] = { RB_BR_BIN_MD5, RB_BR_CUE_MD5, RB_TGR_ROM_MD5, RB_TGR_JPN_MD5 };
    (void)cls;
    return (*env)->NewStringUTF(env, md5[row]);
}

JAVA(jobjectArray, check)(JNIEnv *env, jclass cls, jint row, jstring path)
{
    rb_check c;
    char p[64];
    jobjectArray a = (*env)->NewObjectArray(env, 3, (*env)->FindClass(env, "java/lang/String"), NULL);
    (void)cls;
    memset(&c, 0, sizeof c);
    take(env, path, p, sizeof p);
    if (row == K_BIN)
        rb_check_bin(p, &c, NULL, NULL, NULL);
    else if (row == K_CUE)
        rb_check_cue(p, &c);
    else {
        rb_check_rom(p, &c, NULL, NULL, NULL);
        rb_check_want(&c, row == K_ROM ? RB_USA : RB_JAPAN);
    }
    (*env)->SetObjectArrayElement(env, a, 0, (*env)->NewStringUTF(env, c.ok ? "1" : "0"));
    (*env)->SetObjectArrayElement(env, a, 1, (*env)->NewStringUTF(env, c.md5));
    (*env)->SetObjectArrayElement(env, a, 2, (*env)->NewStringUTF(env, c.note));
    return a;
}

typedef struct told { JNIEnv *env; jclass cls; jmethodID m; int pct; } told;

static void progress(void *ctx, double f, const char *s)
{
    told *t = (told *)ctx;
    jstring j;
    int pct = (int)(f * 1000);
    if (!s && pct == t->pct)
        return;
    t->pct = pct;
    j = s ? (*t->env)->NewStringUTF(t->env, s) : NULL;
    (*t->env)->CallStaticVoidMethod(t->env, t->cls, t->m, (jdouble)f, j);
    if (j)
        (*t->env)->DeleteLocalRef(t->env, j);
}

JAVA(void, cancel)(JNIEnv *env, jclass cls)
{
    (void)env, (void)cls;
    s_cancel = 1;
}

JAVA(jstring, run)(JNIEnv *env, jclass cls, jobjectArray files, jstring data, jstring stamp, jstring usa, jstring jpn, jboolean unchecked)
{
    char f[K_N][64], dir[1024], st[128], err[1024] = "";
    told t = { env, cls, (*env)->GetStaticMethodID(env, cls, "progress", "(DLjava/lang/String;)V"), -1 };
    int i, ok;
    take(env, data, dir, sizeof dir);
    take(env, stamp, st, sizeof st);
    take(env, usa, s_sites[0], sizeof s_sites[0]);
    take(env, jpn, s_sites[1], sizeof s_sites[1]);
    s_cancel = 0;
    if (!files) {
        ok = rb_update(RB_REMASTERED, dir, st, progress, &t, &s_cancel, err, sizeof err);
    } else {
        rb_job job;
        memset(&job, 0, sizeof job);
        for (i = 0; i < K_N; i++) {
            jstring j = (jstring)(*env)->GetObjectArrayElement(env, files, i);
            take(env, j, f[i], sizeof f[i]);
            (*env)->DeleteLocalRef(env, j);
        }
        job.game = RB_REMASTERED;
        job.bin = f[K_BIN];
        job.cue = f[K_CUE];
        job.rom = f[K_ROM];
        job.rom_jpn = f[K_ROMJPN];
        job.data_dir = dir;
        job.stamp = st;
        job.unchecked = unchecked != 0;
        ok = rb_setup(&job, progress, &t, &s_cancel, err, sizeof err);
    }
    return ok ? NULL : (*env)->NewStringUTF(env, err[0] ? err : "the setup failed");
}
