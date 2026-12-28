// SPDX-License-Identifier: MIT
#define _GNU_SOURCE
#include <strings.h>
#include <archive.h>
#include <archive_entry.h>
#include <jni.h>
#include <stdio.h>
#include <string.h>

static void fail(JNIEnv *env, const char *reason) {
    if (!(*env)->ExceptionCheck(env))
        (*env)->ThrowNew(env, (*env)->FindClass(env, "java/io/IOException"), reason);
}

JNIEXPORT void JNICALL Java_org_rems_rsdkv5_ImportJob_unpack(JNIEnv *env, jobject job, jstring input) {
    struct archive *a = archive_read_new();
    archive_read_support_filter_gzip(a);
    archive_read_support_filter_bzip2(a);
    archive_read_support_filter_xz(a);
    archive_read_support_format_zip(a);
    archive_read_support_format_tar(a);
    archive_read_support_format_7zip(a);
    archive_read_support_format_rar(a);
    archive_read_support_format_rar5(a);
    jclass cls = (*env)->GetObjectClass(env, job);
    jmethodID begin = (*env)->GetMethodID(env, cls, "begin", "([BJ)V");
    jmethodID chunk = (*env)->GetMethodID(env, cls, "chunk", "([BI)V");
    jbyteArray bytes = (*env)->NewByteArray(env, 32768);
    const char *path = (*env)->GetStringUTFChars(env, input, NULL);
    int rc = archive_read_open_filename(a, path, 32768);
    (*env)->ReleaseStringUTFChars(env, input, path);
    struct archive_entry *entry;
    int count = 0;
    // a warning is about a detail of the entry (a name in another character set, a time), its data is fine
    while (rc == ARCHIVE_OK && ((rc = archive_read_next_header(a, &entry)) == ARCHIVE_OK || rc == ARCHIVE_WARN)) {
        rc = ARCHIVE_OK;
        if (++count > 40000) { fail(env, "Too many files."); break; }
        if (archive_entry_is_encrypted(entry)) { fail(env, "Password-protected archive."); break; }
        if (archive_entry_symlink(entry) || archive_entry_hardlink(entry)) { fail(env, "Links are not allowed."); break; }
        char spare[32];
        const char *name = archive_entry_pathname(entry); // UTF-8, see charset.h
        if (!name) { snprintf(spare, sizeof(spare), "file-%d", count); name = spare; }
        if (!*name || strlen(name) > 512) { fail(env, "Invalid file name."); break; }
        if (archive_entry_filetype(entry) == AE_IFDIR) {
            if (*name == '/' || *name == '\\' || strstr(name, "../") || strstr(name, "..\\")) fail(env,"Unsafe folder path.");
            if ((*env)->ExceptionCheck(env)) break;
            continue;
        }
        if (archive_entry_filetype(entry) != AE_IFREG) { fail(env, "Unsupported file type."); break; }
        jbyteArray n = (*env)->NewByteArray(env, strlen(name));
        (*env)->SetByteArrayRegion(env,n,0,strlen(name),(const jbyte *)name);
        (*env)->CallVoidMethod(env,job,begin,n,(jlong)archive_entry_size(entry));
        (*env)->DeleteLocalRef(env,n);
        if ((*env)->ExceptionCheck(env)) break;
        jbyte buf[32768];
        for (;;) {
            int len = archive_read_data(a,buf,sizeof(buf));
            if (len < 0) { rc = ARCHIVE_FATAL; break; }
            if (len) (*env)->SetByteArrayRegion(env,bytes,0,len,buf);
            (*env)->CallVoidMethod(env,job,chunk,bytes,len);
            if ((*env)->ExceptionCheck(env) || !len) break;
        }
        if ((*env)->ExceptionCheck(env)) break;
    }
    if (rc != ARCHIVE_EOF && !(*env)->ExceptionCheck(env)) {
        const char *msg = archive_error_string(a);
        if (!msg) msg = "";
        if (strcasestr(msg,"encrypt") || strcasestr(msg,"passphrase")) fail(env,"Password-protected archive.");
        else if (strcasestr(msg,"volume") || strcasestr(msg,"split") || strcasestr(msg,"part ")) fail(env,"Multi-part archive. Use a single archive.");
        else fail(env,"Damaged or incomplete archive.");
    }
    archive_read_free(a);
}
