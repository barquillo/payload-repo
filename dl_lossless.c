#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <errno.h>
#include <curl/curl.h>

#define TARGET_DIR  "/data/lpz"
#define TARGET_FILE "/data/lpz/lossless.pack"
#define TMP_FILE    "/data/lpz/lossless.pack.tmp"
#define SOURCE_URL  "https://raw.githubusercontent.com/barquillo/payload-repo/main/lossless.pack"

typedef struct notify_request {
    char useless1[45];
    char message[3075];
} notify_request_t;

int sceKernelSendNotificationRequest(int, notify_request_t*, size_t, int);

static void notify(const char *msg) {
    notify_request_t req;
    memset(&req, 0, sizeof(req));
    snprintf(req.message, sizeof(req.message), "%s", msg);
    sceKernelSendNotificationRequest(0, &req, sizeof(req), 0);
}

static size_t write_cb(void *ptr, size_t size, size_t nmemb, void *stream) {
    return fwrite(ptr, size, nmemb, (FILE *)stream);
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

    curl_global_init(CURL_GLOBAL_DEFAULT);
    CURL *curl = curl_easy_init();
    if (!curl) {
        fclose(fp);
        unlink(TMP_FILE);
        notify("LPZ: Error inicializando cURL");
        return 1;
    }

    curl_easy_setopt(curl, CURLOPT_URL, SOURCE_URL);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_cb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, fp);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "PS5-LPZ-Downloader/1.0");
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);

    notify("LPZ: Descargando lossless.pack...");
    CURLcode res = curl_easy_perform(curl);

    long http_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);

    curl_easy_cleanup(curl);
    curl_global_cleanup();
    fclose(fp);

    if (res != CURLE_OK || http_code != 200) {
        unlink(TMP_FILE);
        char err_msg[128];
        snprintf(err_msg, sizeof(err_msg), "LPZ: Error descarga (cURL %d / HTTP %ld)", res, http_code);
        notify(err_msg);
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
