/****************************************************************************
**
** Copyright (c) 2022 SoftAtHome
**
** Redistribution and use in source and binary forms, with or
** without modification, are permitted provided that the following
** conditions are met:
**
** 1. Redistributions of source code must retain the above copyright
** notice, this list of conditions and the following disclaimer.
**
** 2. Redistributions in binary form must reproduce the above
** copyright notice, this list of conditions and the following
** disclaimer in the documentation and/or other materials provided
** with the distribution.
**
** Subject to the terms and conditions of this license, each
** copyright holder and contributor hereby grants to those receiving
** rights under this license a perpetual, worldwide, non-exclusive,
** no-charge, royalty-free, irrevocable (except for failure to
** satisfy the conditions of this license) patent license to make,
** have made, use, offer to sell, sell, import, and otherwise
** transfer this software, where such license applies only to those
** patent claims, already acquired or hereafter acquired, licensable
** by such copyright holder or contributor that are necessarily
** infringed by:
**
** (a) their Contribution(s) (the licensed copyrights of copyright
** holders and non-copyrightable additions of contributors, in
** source or binary form) alone; or
**
** (b) combination of their Contribution(s) with the work of
** authorship to which such Contribution(s) was added by such
** copyright holder or contributor, if, at the time the Contribution
** is added, such addition causes such combination to be necessarily
** infringed. The patent license shall not apply to any other
** combinations which include the Contribution.
**
** Except as expressly stated above, no rights or licenses from any
** copyright holder or contributor is granted under this license,
** whether expressly, by implication, estoppel or otherwise.
**
** DISCLAIMER
**
** THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND
** CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES,
** INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
** MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
** DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDERS OR
** CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
** SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
** LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF
** USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED
** AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
** LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN
** ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
** POSSIBILITY OF SUCH DAMAGE.
**
****************************************************************************/

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ares.h>
#include <arpa/inet.h>

#include "pcp.h"

#define ME "pcp"

static void pcp_ares_start_timer(server_t* server) {
    struct timeval tv = {0, 0};

    ares_timeout(server->ares_channel, NULL, &tv);

    SAH_TRACEZ_INFO(ME, "Start timer[%ld s %ld us]", tv.tv_sec, (long int) tv.tv_usec);

    amxp_timer_start(server->timer_dns, (tv.tv_sec * (unsigned int) 1000) + (tv.tv_usec / 1000));
}

static void pcp_ares_timeout_cb(UNUSED amxp_timer_t* timer, void* priv) {
    server_t* server = (server_t*) priv;

    SAH_TRACEZ_INFO(ME, "Timer expired");

    ares_process_fd(server->ares_channel, ARES_SOCKET_BAD, ARES_SOCKET_BAD);

    pcp_ares_start_timer(server);
}

static void pcp_ares_addrinfo_cb(void* arg, int status, UNUSED int timeouts, struct ares_addrinfo* result) {
    server_t* server = (server_t*) arg;
    int rv = -1;

    amxp_timer_stop(server->timer_dns);

    when_false_trace(status == ARES_SUCCESS, exit, WARNING, "Server[%s] DNS lookup failed", name(server->object));

    SAH_TRACEZ_INFO(ME, "Server[%s] DNS lookup ok", name(server->object));

    if(&server->addrinfo != NULL) {
        amxc_var_delete(&server->addrinfo);
    }
    amxc_var_new(&server->addrinfo);
    amxc_var_set_type(server->addrinfo, AMXC_VAR_ID_LIST);

    for(struct ares_addrinfo_node* ai = result->nodes; ai != NULL; ai = ai->ai_next) {
        amxc_var_t* var = NULL;
        char buffer[INET6_ADDRSTRLEN] = {'\0'};
        const char* pbuffer = NULL;
        int family = ai->ai_family == AF_INET ? 4 : 6;

        if(family == 4) {
            struct sockaddr_in* sa = (struct sockaddr_in*) ai->ai_addr;
            pbuffer = inet_ntop(AF_INET, &sa->sin_addr, buffer, sizeof(buffer));
        } else {
            struct sockaddr_in6* sa = (struct sockaddr_in6*) ai->ai_addr;
            pbuffer = inet_ntop(AF_INET6, &sa->sin6_addr, buffer, sizeof(buffer));
        }
        if(pbuffer == NULL) {
            SAH_TRACEZ_WARNING(ME, "Failed to convert ipv%d address to string", family);
            continue;
        }

        var = amxc_var_add(amxc_htable_t, server->addrinfo, NULL);
        amxc_var_add_key(cstring_t, var, "address", buffer);
        amxc_var_add_key(int32_t, var, "ttl", ai->ai_ttl);
        amxc_var_add_key(int32_t, var, "family", family);
    }

    rv = update_data_model_with_addrinfo(server);
    when_false(rv > 0, exit);

    enable_server(NULL, server->object, NULL);

exit:
    ares_freeaddrinfo(result);
    return;
}

static void pcp_ares_eventloop_cb(UNUSED int fd, void* data) {
    server_t* server = (server_t*) data;

    ares_process_fd(server->ares_channel, server->ares_fd, ARES_SOCKET_BAD);

    pcp_ares_start_timer(server);
}

static void pcp_ares_sock_cb(void* data, ares_socket_t socket_fd, UNUSED int readable, UNUSED int writable) {
    server_t* server = (server_t*) data;

    server->ares_fd = socket_fd;
    amxo_connection_add(get_parser(), server->ares_fd, pcp_ares_eventloop_cb, NULL, AMXO_CUSTOM, server);

    pcp_ares_start_timer(server);
}

void pcp_getaddrinfo(server_t* server, const char* nameoraddress) {
    struct ares_addrinfo_hints hints;
    int optmask = 0;
    int rv = ARES_ENOMEM;

    pcp_cancel_getaddrinfo(server);

    when_str_empty(nameoraddress, exit);

    memset(&hints, 0, sizeof(struct ares_addrinfo_hints));

    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_DGRAM;
    hints.ai_flags = ARES_AI_NOSORT;

    if(server->timer_dns == NULL) {
        amxp_timer_new(&server->timer_dns, pcp_ares_timeout_cb, server);
    }
    server->ares_fd = -1;

    server->ares_options.sock_state_cb = pcp_ares_sock_cb;
    server->ares_options.sock_state_cb_data = server;
    optmask = ARES_OPT_SOCK_STATE_CB;

    rv = ares_init_options(&server->ares_channel,
                           &server->ares_options,
                           optmask);
    when_false_trace(rv == ARES_SUCCESS, exit, ERROR, "ares_init_options failed");

    ares_getaddrinfo(server->ares_channel, nameoraddress, NULL, &hints, pcp_ares_addrinfo_cb, server);

exit:
    return;
}

void pcp_cancel_getaddrinfo(server_t* server) {
    when_null(server, exit);

    if(server->ares_fd != -1) {
        amxo_connection_remove(get_parser(), server->ares_fd);
        server->ares_fd = -1;
    }
    ares_destroy(server->ares_channel);
    server->ares_channel = NULL;
    if(&server->addrinfo != NULL) {
        amxc_var_delete(&server->addrinfo);
    }
    amxp_timer_delete(&server->timer_dns);

exit:
    return;
}

bool pcp_is_waiting_for_getaddrinfo(server_t* server) {
    return (server == NULL) ? false : server->ares_fd > 0;
}
