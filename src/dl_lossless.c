#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <dlfcn.h>
#include <sys/stat.h>
#include <errno.h>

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
int sceKernelLoadStartModule(const char *path, size_t args, const void *argp, int flags, void *opt, int *res);

static void notify(const char *msg) {
    notify_request_t req;
    memset(&req, 0, sizeof(req));
    snprintf(req.message, sizeof(req.message), "%s", msg);
    sceKernelSendNotificationRequest(0, &req, sizeof(req), 0);
}

int main(void) {
    notify("LPZ: Iniciando descarga...");

    if (mkdir(TARGET_DIR, 0777) != 0 && errno != EEXIST) {
        notify("LPZ: Error creando /data/lpz/");
        return 1;
    }

    int sysmod_handle = sceKernelLoadStartModule("/system/common/lib/libSceSysmodule.sprx", 0, NULL, 0, NULL, NULL);
    void *h_sysmod = dlopen("libSceSysmodule.sprx", RTLD_NOW);
    int (*fn_load_internal)(unsigned int) = h_sysmod ? dlsym(h_sysmod, "sceSysmoduleLoadModuleInternal") : NULL;
    if (fn_load_internal) {
        fn_load_internal(0x8000001c); /* SCE_SYSMODULE_INTERNAL_NET */
        fn_load_internal(0x8000000b); /* SCE_SYSMODULE_INTERNAL_SSL */
        fn_load_internal(0x8000000a); /* SCE_SYSMODULE_INTERNAL_HTTP */
    }
    (void)sysmod_handle;

    void *h_net  = dlopen("libSceNet.sprx", RTLD_NOW);
    void *h_ssl  = dlopen("libSceSsl.sprx", RTLD_NOW);
    void *h_http = dlopen("libSceHttp.sprx", RTLD_NOW);

    if (!h_net || !h_ssl || !h_http) {
        notify("LPZ: Error cargando sprx de red/HTTP");
        return 1;
    }

    int  (*fn_net_init)(void) = dlsym(h_net, "sceNetInit");
    int  (*fn_net_pool_create)(const char *, int, int) = dlsym(h_net, "sceNetPoolCreate");
    int  (*fn_net_pool_destroy)(int) = dlsym(h_net, "sceNetPoolDestroy");

    int  (*fn_ssl_init)(size_t) = dlsym(h_ssl, "sceSslInit");
    int  (*fn_ssl_term)(int) = dlsym(h_ssl, "sceSslTerm");

    int  (*fn_http_init)(int, int, size_t) = dlsym(h_http, "sceHttpInit");
    int  (*fn_http_term)(int) = dlsym(h_http, "sceHttpTerm");
    int  (*fn_http_create_tmpl)(int, const char *, int, int) = dlsym(h_http, "sceHttpCreateTemplate");
    int  (*fn_http_del_tmpl)(int) = dlsym(h_http, "sceHttpDeleteTemplate");
    int  (*fn_https_disable_opt)(int, unsigned int) = dlsym(h_http, "sceHttpsDisableOption");
    int  (*fn_http_create_conn)(int, const char *, int) = dlsym(h_http, "sceHttpCreateConnectionWithURL");
    int  (*fn_http_del_conn)(int) = dlsym(h_http, "sceHttpDeleteConnection");
    int  (*fn_http_create_req)(int, int, const char *, unsigned long long) = dlsym(h_http, "sceHttpCreateRequestWithURL");
    int  (*fn_http_del_req)(int) = dlsym(h_http, "sceHttpDeleteRequest");
    int  (*fn_http_send_req)(int, const void *, size_t) = dlsym(h_http, "sceHttpSendRequest");
    int  (*fn_http_get_status)(int, int *) = dlsym(h_http, "sceHttpGetStatusCode");
    int  (*fn_http_read_data)(int, void *, size_t) = dlsym(h_http, "sceHttpReadData");

    if (!fn_net_init || !fn_ssl_init || !fn_http_init || !fn_http_create_tmpl ||
        !fn_http_create_conn || !fn_http_create_req || !fn_http_send_req || !fn_http_read_data) {
        notify("LPZ: Error resolviendo simbolos HTTP");
        return 1;
    }

    FILE *fp = fopen(TMP_FILE, "wb");
    if (!fp) {
        notify("LPZ: Error abriendo archivo temporal");
        return 1;
    }

    fn_net_init();
    int netPool = fn_net_pool_create("lpz_net", 16 * 1024, 0);
    int sslCtx  = fn_ssl_init(128 * 1024);
    int httpCtx = fn_http_init(netPool, sslCtx, 64 * 1024);

    if (netPool < 0 || sslCtx < 0 || httpCtx < 0) {
        fclose(fp);
        unlink(TMP_FILE);
        notify("LPZ: Error inicializando HTTP/SSL");
        return 1;
    }

    int tmpl = fn_http_create_tmpl(httpCtx, USER_AGENT, 2, 1);
    if (fn_https_disable_opt) {
        fn_https_disable_opt(tmpl, 0x01);
    }

    int conn = fn_http_create_conn(tmpl, SOURCE_URL, 0);
    int req  = fn_http_create_req(conn, 0, SOURCE_URL, 0);

    int ret = fn_http_send_req(req, NULL, 0);
    int status = 0;
    if (ret >= 0 && fn_http_get_status) {
        fn_http_get_status(req, &status);
    }

    if (ret < 0 || status != 200) {
        fn_http_del_req(req);
        fn_http_del_conn(conn);
        fn_http_del_tmpl(tmpl);
        fn_http_term(httpCtx);
        fn_ssl_term(sslCtx);
        fn_net_pool_destroy(netPool);
        fclose(fp);
        unlink(TMP_FILE);

        char err_msg[128];
        snprintf(err_msg, sizeof(err_msg), "LPZ: Error descarga (ret=0x%x / HTTP=%d)", ret, status);
        notify(err_msg);
        return 1;
    }

    unsigned char buf[16384];
    int bytes_read;
    int write_err = 0;

    while ((bytes_read = fn_http_read_data(req, buf, sizeof(buf))) > 0) {
        if (fwrite(buf, 1, (size_t)bytes_read, fp) != (size_t)bytes_read) {
            write_err = 1;
            break;
        }
    }

    fn_http_del_req(req);
    fn_http_del_conn(conn);
    fn_http_del_tmpl(tmpl);
    fn_http_term(httpCtx);
    fn_ssl_term(sslCtx);
    fn_net_pool_destroy(netPool);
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
