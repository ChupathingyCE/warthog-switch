/*
HOST.H (the update test's)

What host_update.c takes from the host, for tools/test_switch_update.py: the
updater is built with this in place of port/switch/host/host.h and run on the
machine the test runs on (update_driver.c).
*/

#include <stddef.h>
void host_logf(int priority, const char *format, ...) __attribute__((format(printf, 2, 3)));
#define HOST_LOG_INFO 4
#define HOST_LOG_WARN 5
#define HOST_LOG_ERROR 6
void host_exit(int code) __attribute__((noreturn));
#define HOST_HTTPS_MAXIMUM_URL 2048
typedef int (*host_https_body)(void *context, const void *data, size_t size, long long total);
int host_https_get(const char *url, int follow_redirects, host_https_body body, void *context, char *location,
	size_t location_size, char *error, size_t error_size);
int host_https_clock_offset(long long *seconds);
const char *host_executable_root(void);
const char *host_save_root(void);
void host_update_offer(void *pad);
void host_update_finish(void);
