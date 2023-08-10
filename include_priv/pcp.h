/****************************************************************************
**
** SPDX-License-Identifier: BSD-2-Clause-Patent
**
** SPDX-FileCopyrightText: Copyright (c) 2022 SoftAtHome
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

#if !defined(__PCP_H__)
#define __PCP_H__

#ifdef __cplusplus
extern "C"
{
#endif

#include <stdint.h>
#include <ares.h>

#include <amxc/amxc.h>
#include <amxc/amxc_macros.h>
#include <amxp/amxp.h>
#include <amxd/amxd_dm.h>
#include <amxd/amxd_object.h>
#include <amxo/amxo.h>
#include <debug/sahtrace.h>
#include <debug/sahtrace_macros.h>
#include <netmodel/common_api.h>

#define string_empty(X) ((X == NULL) || (*X == '\0'))

#define FREE(X) do { \
        free(X); \
        X = NULL; \
} while(0);

#define CLOSE_QUERY(X) do { \
        if(X != NULL) { \
            netmodel_closeQuery(X); \
            X = NULL; \
        } \
} while(0);

#define DEACTIVATE_DEFAULT 0
#define DEACTIVATE_DONT_CLOSE_NETDEVNAME_QUERY 1
#define DEACTIVATE_DONT_UPDATE_STATUS 2

#define GET_OBJECT_PP(X) amxd_object_findf(X, ".^.^");
#define get_client_by_server GET_OBJECT_PP
#define get_server_by_mapping GET_OBJECT_PP
#define get_mapping_by_filter GET_OBJECT_PP

enum pcp_status {
    PCP_DISABLED=0,
    PCP_SUCCESS,
    PCP_ERROR
};

typedef struct {
    enum pcp_status status;
    bool enable;
    char* netdevname;                   // netdev name
    char* dhcpv6_option_aftr;           // dhcpv6 option aftr
    netmodel_query_t* netdevname_query; // retrieve netdev name
    netmodel_query_t* isup_query;       // retrieve interface is up
    netmodel_query_t* dhcpv6_query;     // retrieve dhcpv6 option aftr
    amxd_object_t* client_object;
} client_t;

typedef struct {
    struct {
        struct ares_addrinfo_hints hints;
        struct ares_options options;
        ares_channel channel;
        amxc_var_t* fds;
        amxp_timer_t* getaddrinfo;
        amxp_timer_t* retransmission;
        amxc_var_t* addrinfo;
        amxc_var_t intervals;
        amxc_var_t* interval;
        int optmask;
    } async_dns;
    amxd_object_t* object;
    char* domain_name;
    bool added;
} server_t;

typedef struct {
    bool firewall_opened;
} inmap_t;

static inline const char* name(amxd_object_t* obj) {
    return amxd_object_get_name(obj, AMXD_OBJECT_NAMED);
}

static inline const char* object_da_string(amxd_object_t* object, const char* name) {
    return GET_CHAR(amxd_object_get_param_value(object, name), NULL);
}

amxd_dm_t* get_dm(void);
amxo_parser_t* get_parser(void);
const char* vendor_prefix(void);
const char* pcpstatus_to_str(enum pcp_status pcpstatus);
int disable_server(amxd_object_t* templ, amxd_object_t* instance, void* priv);
void add_inboundmapping(amxd_object_t* obj);
void remove_inboundmapping(amxd_object_t* obj, bool enable);
void deactivate_client(client_t* pcp_cfg, int flags);
int update_data_model_with_addrinfo(server_t* server);
int enable_server(amxd_object_t* templ, amxd_object_t* server_obj, void* priv);
void set_status(amxd_object_t* obj, enum pcp_status status);

void pcp_getaddrinfo(server_t* server, const char* nameoraddress);
void pcp_cancel_getaddrinfo(server_t* server);
bool pcp_is_waiting_for_getaddrinfo(server_t* server);

bool open_firewall(
    const char* id,
    const char* internal_ip,
    uint32_t internal_port,
    int protocol,
    const char* interface
    );
bool close_firewall(const char* id);

void all_clients_set_enable(amxd_object_t* obj, bool enable);
int new_client(amxd_object_t* templ, amxd_object_t* obj, void* priv);
const char* aftr_name(client_t* pcp_cfg);
bool client_is_ready(client_t* pcp_cfg);

int new_server(amxd_object_t* templ, amxd_object_t* obj, void* priv);
void all_servers_set_nameoraddress(amxd_object_t* obj, const char* nameoraddress);

#ifdef __cplusplus
}
#endif

#endif // __PCP_H__
