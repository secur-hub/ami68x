/* only for WaitForChar on a file handle: stdin is waited on, anything else
 * is always ready */
#ifndef AMI68X_WIN_SELECT_H
#define AMI68X_WIN_SELECT_H
#include <sys/time.h>
typedef struct { int fd; } ami_fd_set;
#define fd_set ami_fd_set
#undef FD_ZERO
#undef FD_SET
#define FD_ZERO(s) ((s)->fd = -1)
#define FD_SET(f, s) ((s)->fd = (f))
int win_select(int n, fd_set *r, void *w, void *e, struct timeval *tv);
#define select win_select
#endif
