/* include/riza-surfacebridge.h
 * RIZA OS - Phase 4: Wayland-esque dma-buf bridge
 */
#ifndef _RIZA_SURFACEBRIDGE_H
#define _RIZA_SURFACEBRIDGE_H

#include <stdint.h>

#define SURFACE_BRIDGE_SOCK "/run/riza/surfacebridge.sock"

enum surface_cmd {
    CMD_SURFACE_CREATE = 1,
    CMD_SURFACE_COMMIT = 2,
    CMD_SURFACE_DESTROY = 3
};

struct surface_msg {
    uint32_t cmd;
    uint32_t surface_id;
    uint32_t width;
    uint32_t height;
    uint32_t format;
    uint32_t stride;
};

/* Client side (app_process64 / loader) */
int riza_surface_send_fd(int sock, const struct surface_msg *msg, int fd);

/* Server side (compositor) */
int riza_surface_recv_fd(int sock, struct surface_msg *msg, int *fd);

#endif
