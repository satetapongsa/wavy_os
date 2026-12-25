// Wi-Fi for wavy-session: runs wpa_supplicant while there is a wireless card and passes a few fixed requests on to it.
#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>
void wifi_watch(void);                 // call now and then: starts and stops the programs as cards come and go
void wifi_ended(pid_t p);              // a child process has ended
size_t wifi_ask(const char *what, const char *a, const char *b, char *out, size_t max); // answer length
