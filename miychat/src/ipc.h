/* Connection to msgd's local socket (JSON lines). */
#ifndef IPC_H
#define IPC_H
#include "json.h"
void ipc_init(const char *path);
J *ipc_next(void);                         /* next parsed frame from msgd, or NULL (reconnects by itself) */
int ipc_connected(void);
int ipc_send(const char *json_line);       /* 0 ok, -1 not connected */
#endif
