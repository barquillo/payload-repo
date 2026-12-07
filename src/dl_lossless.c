#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <errno.h>
#include <ps5/kernel.h>

#define TARGET_DIR  "/data/lpz"
#define TARGET_FILE "/data/lpz/lossless.pack"
#define TMP_FILE    "/data/lpz/lossless.pack.tmp"
#define SOURCE_URL  "https://raw.githubusercontent.com/barquillo/payload-repo/main/lossless.pack"
#define USER_AGENT  "PS5-LPZ-Downloader/1.0"

typedef struct notify_request {
    char useless1[45];
    char message[3075];
} notify_request_t;

int sceKernelSendNotificationRequest(int, notify_request_t*, size_t, int);

int sceNetInit(void);
int sceNetPoolCreate(const char *name, int size, int flags);
int sceNetPoolDestroy(int memid);

int sceSslInit(size_t poolSize);
int sceSslTerm(int libCtxId);

int sceHttpInit(int libnetMemId, int libsslCtxId, size_t poolSize);
int sceHttpTerm(int libhttpCtxId);
int sceHttpCreateTemplate(int libhttpCtxId, const char *userAgent, int httpVer, int autoProxyConf);
int sceHttpDeleteTemplate(int tmplId);
int sceHttpsDisableOption(int id, unsigned int flags);
int sceHttpCreateConnectionWithURL(int tmplId, const char *url, int enableKeepalive);
int sceHttpDeleteConnection(int connId);
int sceHttpCreateRequestWithURL(int connId, int method, const char *url, unsigned long long contentLength);
int sceHttpDeleteRequest(int reqId);
int sceHttpSendRequest(int reqId, const void *postData, size_t size);
int sceHttpGetStatusCode(int reqId, int *statusCode);
int sceHttpReadData(int reqId, void *data, size_t size);

static void notify(const char *msg) {
    notify_request_t req;
    memset(&req, 0, sizeof(req));
    snprintf(req.message, sizeof(req.message), "%s", msg);
    sceKernelSendNotificationRequest(0, &req, sizeof(req), 0);
}

int main(void) {
    if (mkdir(TARGET_DIR, 0777) != 0 && errno != EEXIST) {
        notify("LPZ: Error creando /data/lpz/");
        return 1;
    }

    FILE *fp = fopen(TMP_FILE, "wb");
    if (!fp) {
        notify("LPZ: Error abriendo archivo temporal");
        return 1;
    }

    sceNetInit();
    int netPool = sceNetPoolCreate("lpz_net", 16 * 1024, 0);
    int sslCtx  = sceSslInit(128 * 1024);
    int httpCtx = sceHttpInit(netPool, sslCtx, 64 * 1024);

    if (netPool < 0 || sslCtx < 0 || httpCtx < 0) {
        fclose(fp);
        unlink(TMP_FILE);
        notify("LPZ: Error inicializando red/SSL");
        return 1;
    }

    int tmpl = sceHttpCreateTemplate(httpCtx, USER_AGENT, 2, 1);
    sceHttpsDisableOption(tmpl, 0x01); /* Desactivar verificacion estricta de CA */

    int conn = sceHttpCreateConnectionWithURL(tmpl, SOURCE_URL, 0);
    int req  = sceHttpCreateRequestWithURL(conn, 0 /* GET */, SOURCE_URL, 0);

    notify("LPZ: Descargando lossless.pack...");

    int ret = sceHttpSendRequest(req, NULL, 0);
    int status = 0;
    if (ret >= 0) {
        sceHttpGetStatusCode(req, &status);
    }

    if (ret < 0 || status != 200) {
        sceHttpDeleteRequest(req);
        sceHttpDeleteConnection(conn);
        sceHttpDeleteTemplate(tmpl);
        sceHttpTerm(httpCtx);
        sceSslTerm(sslCtx);
        sceNetPoolDestroy(netPool);
        fclose(fp);
        unlink(TMP_FILE);

        char err_msg[128];
        snprintf(err_msg, sizeof(err_msg), "LPZ: Error descarga (ret=%d / HTTP=%d)", ret, status);
        notify(err_msg);
        return 1;
    }

    unsigned char buf[16384];
    int bytes_read;
    int write_err = 0;

    while ((bytes_read = sceHttpReadData(req, buf, sizeof(buf))) > 0) {
        if (fwrite(buf, 1, (size_t)bytes_read, fp) != (size_t)bytes_read) {
            write_err = 1;
            break;
        }
    }

    sceHttpDeleteRequest(req);
    sceHttpDeleteConnection(conn);
    sceHttpDeleteTemplate(tmpl);
    sceHttpTerm(httpCtx);
    sceSslTerm(sslCtx);
    sceNetPoolDestroy(netPool);
    fclose(fp);

    if (bytes_read < 0 || write_err) {
        unlink(TMP_FILE);
        notify("LPZ: Error guardando lossless.pack");
        return 1;
    }

    if (rename(TMP_FILE, TARGET_FILE) != 0) {
        unlink(TMP_FILE);
        notify("LPZ: Error moviendo lossless.pack");
        return 1;
    }

    notify("LPZ: lossless.pack instalado en /data/lpz/");
    return 0;
}
