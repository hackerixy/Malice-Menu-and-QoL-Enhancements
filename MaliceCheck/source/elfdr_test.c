/*
 * Minimal ELFDR launch probe.
 * No sockets, game access, threads, or persistent loop.
 */
#include <ps5/kernel.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    char useless[45];
    char message[3075];
} notify_request_t;

extern int sceKernelSendNotificationRequest(int, notify_request_t *, size_t, int);

static void notify_user(const char *message)
{
    notify_request_t request;
    memset(&request, 0, sizeof(request));
    snprintf(request.message, sizeof(request.message), "%s", message);
    (void)sceKernelSendNotificationRequest(0, &request, sizeof(request), 0);
}

int main(void)
{
    static const char *path = "/data/malice-elf-test.log";
    notify_user("Malice ELFDR TEST: entry point reached.");

    FILE *f = fopen(path, "w");
    if (!f) {
        char message[160];
        snprintf(message, sizeof(message),
                 "Malice ELFDR TEST: fopen failed, errno=%d", errno);
        notify_user(message);
        return 2;
    }

    (void)fprintf(f, "Malice ELFDR test: main() reached successfully.\n");
    (void)fprintf(f, "This is a minimal startup probe; no GTA memory or network access.\n");
    (void)fflush(f);
    (void)fsync(fileno(f));
    (void)fclose(f);

    f = fopen(path, "rb");
    if (!f) {
        notify_user("Malice ELFDR TEST: log write could not be reopened.");
        return 3;
    }
    fclose(f);
    notify_user("Malice ELFDR TEST: SUCCESS. Log: /data/malice-elf-test.log");
    return 0;
}
