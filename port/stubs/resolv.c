/* A browser has no DNS resolver; GLib only wants to link with one. */
#include <resolv.h>
int res_query (const char *n, int c, int t, unsigned char *a, int l) { return -1; }
int res_init (void) { return 0; }

/* For g_get_num_processors(), which then asks sysconf() */
int pthread_getaffinity_np (void *thread, unsigned long size, void *set) { return 1; }
int __sched_cpucount (unsigned long size, const void *set) { return 1; }
