// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <stdbool.h>
#include "esp_http_server.h"

bool lan_start(void);
esp_err_t lan_accept(httpd_handle_t server, int fd);
bool from_owner(httpd_req_t *req);
bool can_view(httpd_req_t *req);
esp_err_t deny_access(httpd_req_t *req);
esp_err_t lan_ticket(httpd_req_t *req);
esp_err_t lan_claim(httpd_req_t *req);
esp_err_t lan_leave(httpd_req_t *req);
bool lan_owner_grant(const char *sha256);
bool mouse_action(int x, int y, int wheel, int buttons, int click);
