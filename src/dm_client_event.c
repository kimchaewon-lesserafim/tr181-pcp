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

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "pcp.h"
#include "dm_pcp.h"
#include <amxd/amxd_transaction.h>
#include <netmodel/common_api.h>

#define ME "pcp"
#define DHCPV6_OPTION_AFTR 64
#define waninterface_of(CLIENT) object_da_string(CLIENT->client_object, "WANInterface");

bool client_is_ready(client_t* pcp_cfg) {
    return pcp_cfg == NULL ? false : pcp_cfg->enable && (pcp_cfg->status == PCP_SUCCESS);
}

const char* aftr_name(client_t* pcp_cfg) {
    return pcp_cfg->dhcpv6_option_aftr;
}

static int cancel_getaddrinfo_obj_cb(UNUSED amxd_object_t* templ, amxd_object_t* instance, UNUSED void* priv) {
    server_t* server = (server_t*) instance->priv;
    when_null_trace(server, exit, ERROR, "Server private data is NULL");
    if(pcp_is_waiting_for_getaddrinfo(server)) {
        pcp_cancel_getaddrinfo(server);
    }
exit:
    return 0;
}

static void dhcpv6_option_aftr_query_cb(UNUSED const char* sig_name, const amxc_var_t* result, void* priv) {
    client_t* pcp_cfg = (client_t*) priv;
    const char* aftr_name = GET_CHAR(result, NULL);

    when_null_trace(pcp_cfg, exit, ERROR, "Userdata is empty");

    SAH_TRACEZ_INFO(ME, "DHCPv6 option AFTR_NAME changed from[%s] to[%s]", pcp_cfg->dhcpv6_option_aftr, aftr_name);

    FREE(pcp_cfg->dhcpv6_option_aftr);

    if(string_empty(aftr_name)) {
        all_servers_set_nameoraddress(pcp_cfg->client_object, "");
    } else {
        pcp_cfg->dhcpv6_option_aftr = strdup(aftr_name);
        all_servers_set_nameoraddress(pcp_cfg->client_object, aftr_name);
    }

exit:
    return;
}

static netmodel_query_t* open_query(client_t* pcp_cfg) {
    netmodel_query_t* query = NULL;
    const char* interface = waninterface_of(pcp_cfg);

    when_str_empty_trace(interface, exit, WARNING, "Interface is empty");

    query = netmodel_openQuery_getDHCPOption(interface, "PCP", "req6", DHCPV6_OPTION_AFTR, netmodel_traverse_down, dhcpv6_option_aftr_query_cb, pcp_cfg);

exit:
    return query;
}

static void enable_all(client_t* pcp_cfg) {
    SAH_TRACEZ_INFO(ME, "Enable server entries");

    if(pcp_cfg->dhcpv6_query == NULL) {
        pcp_cfg->dhcpv6_query = open_query(pcp_cfg);
        if(pcp_cfg->dhcpv6_query == NULL) {
            SAH_TRACEZ_ERROR(ME, "Failed to open dhcpv6 option query");
        }
    }

    amxd_object_for_all(pcp_cfg->client_object, "Server.[Enable==true && Status=='Disabled'].", enable_server, NULL);

    set_status(pcp_cfg->client_object, PCP_SUCCESS);
}

static void disable_all(client_t* pcp_cfg) {
    SAH_TRACEZ_INFO(ME, "Disable server entries");

    amxd_object_for_all(pcp_cfg->client_object, "Server.[Enable==true].", disable_server, pcp_cfg);
}

static void is_up_query_cb(UNUSED const char* sig_name,
                           const amxc_var_t* data,
                           void* priv) {
    client_t* pcp_cfg = (client_t*) priv;
    bool isup = GET_BOOL(data, NULL);

    when_null_trace(pcp_cfg, exit, ERROR, "Userdata is empty");

    if(pcp_cfg->status == PCP_SUCCESS) {
        if(!isup) {
            SAH_TRACEZ_INFO(ME, "PCP will be disable due to Interface changes");
            pcp_cfg->status = PCP_DISABLED;
            amxd_object_for_all(pcp_cfg->client_object, "Server.[Origin=='DHCPv6'].", cancel_getaddrinfo_obj_cb, NULL);
            CLOSE_QUERY(pcp_cfg->dhcpv6_query);
        } else {
            SAH_TRACEZ_INFO(ME, "PCP already enabled.");
        }
    } else {
        if(isup) {
            SAH_TRACEZ_INFO(ME, "PCP will be enabled");
            pcp_cfg->status = PCP_SUCCESS;
            if(pcp_cfg->enable) {
                enable_all(pcp_cfg);
            } else {
                SAH_TRACEZ_WARNING(ME, "PCP is configured but not enabled.");
            }
        }
    }

exit:
    return;
}

static bool activate_client(client_t* pcp_cfg) {
    const char* interface = waninterface_of(pcp_cfg);

    when_str_empty_trace(interface, exit, WARNING, "Interface is empty");

    SAH_TRACEZ_INFO(ME, "Create Netmodel isUp query for [%s]", interface);

    pcp_cfg->isup_query = netmodel_openQuery_isUp(interface, "PCP", "ipv6-up", netmodel_traverse_down, is_up_query_cb, (void*) pcp_cfg);
    when_null_trace(pcp_cfg->isup_query, exit, ERROR, "Failed to open isUp query");

exit:
    return true;
}

void deactivate_client(client_t* pcp_cfg, int flags) {
    pcp_cfg->status = PCP_DISABLED;

    if(!(flags & DEACTIVATE_DONT_CLOSE_NETDEVNAME_QUERY)) {
        CLOSE_QUERY(pcp_cfg->netdevname_query);
    }
    CLOSE_QUERY(pcp_cfg->isup_query);
    CLOSE_QUERY(pcp_cfg->dhcpv6_query);

    all_servers_set_nameoraddress(pcp_cfg->client_object, "");

    FREE(pcp_cfg->netdevname);
    FREE(pcp_cfg->dhcpv6_option_aftr);

    if(!(flags & DEACTIVATE_DONT_UPDATE_STATUS)) {
        set_status(pcp_cfg->client_object, PCP_DISABLED);
    }
}

static void netdevname_query_cb(UNUSED const char* sig_name,
                                const amxc_var_t* data,
                                void* priv) {
    client_t* pcp_cfg = (client_t*) priv;
    const char* netdevname = GET_CHAR(data, NULL);

    when_null_trace(pcp_cfg, exit, ERROR, "Userdata is empty");

    if(string_empty(netdevname)) {
        SAH_TRACEZ_NOTICE(ME, "NetDevName is empty, stop PCP.");
        deactivate_client(pcp_cfg, DEACTIVATE_DONT_CLOSE_NETDEVNAME_QUERY);
        goto exit;
    }

    if((pcp_cfg->netdevname == NULL) || (strcmp(netdevname, pcp_cfg->netdevname) != 0)) {
        FREE(pcp_cfg->netdevname);
        pcp_cfg->netdevname = strdup(netdevname);
        SAH_TRACEZ_NOTICE(ME, "New interface[%s], start PCP.", netdevname);
        activate_client(pcp_cfg);
    } else {
        SAH_TRACEZ_INFO(ME, "Interface[%s] not changed, do nothing.", netdevname);
    }

exit:
    return;
}

static bool get_netdevname(client_t* pcp_cfg) {
    const char* interface = waninterface_of(pcp_cfg);

    if(string_empty(interface)) {
        SAH_TRACEZ_NOTICE(ME, "Interface is empty");
        deactivate_client(pcp_cfg, DEACTIVATE_DEFAULT);
        goto exit;
    }

    FREE(pcp_cfg->netdevname);
    CLOSE_QUERY(pcp_cfg->netdevname_query);

    pcp_cfg->netdevname_query = netmodel_openQuery_getFirstParameter(interface, "PCP", "NetDevName", "netdev-bound", netmodel_traverse_down, netdevname_query_cb, (void*) pcp_cfg);
    when_null_trace(pcp_cfg->netdevname_query, exit, ERROR, "Failed to open NetDevName query");

exit:
    return true;
}

int new_client(UNUSED amxd_object_t* templ, amxd_object_t* obj, UNUSED void* priv) {
    bool enable = amxd_object_get_value(bool, obj, "Enable", NULL);
    client_t* pcp_cfg = NULL;

    pcp_cfg = calloc(1, sizeof(client_t));
    when_null(pcp_cfg, exit);
    pcp_cfg->client_object = obj;
    obj->priv = pcp_cfg;

    if(!enable) {
        SAH_TRACEZ_NOTICE(ME, "Deactivate PCP client");
        deactivate_client(pcp_cfg, DEACTIVATE_DEFAULT);
        pcp_cfg->enable = enable;
    } else {
        pcp_cfg->enable = enable;
        SAH_TRACEZ_NOTICE(ME, "PCP Enabled");
        get_netdevname(pcp_cfg);
    }
exit:
    return 0;
}

void _client_added(UNUSED const char* const sig_name,
                   const amxc_var_t* const data,
                   UNUSED void* const priv) {
    amxd_object_t* templ = amxd_dm_signal_get_object(get_dm(), data);
    amxd_object_t* obj = amxd_object_get_instance(templ, NULL, GET_UINT32(data, "index"));

    new_client(templ, obj, NULL);
}

void _client_changed(UNUSED const char* const sig_name,
                     const amxc_var_t* const data,
                     UNUSED void* const priv) {
    amxd_object_t* obj = amxd_dm_signal_get_object(get_dm(), data);
    bool enable = amxd_object_get_value(bool, obj, "Enable", NULL);
    client_t* pcp_cfg = (client_t*) obj->priv;

    if(!enable) {
        disable_all(pcp_cfg);
        SAH_TRACEZ_NOTICE(ME, "Deactivate PCP client");
        deactivate_client(pcp_cfg, DEACTIVATE_DEFAULT);
        pcp_cfg->enable = enable;
        return;
    }

    pcp_cfg->enable = enable;
    SAH_TRACEZ_NOTICE(ME, "PCP Enabled");

    get_netdevname(pcp_cfg);
}

struct tsce_priv {
    amxd_trans_t* trans;
    bool enable;
};

static int trans_set_client_enable(UNUSED amxd_object_t* templ, amxd_object_t* instance, void* priv) {
    struct tsce_priv* data = (struct tsce_priv*) priv;
    amxd_trans_select_object(data->trans, instance);
    amxd_trans_set_value(bool, data->trans, "Enable", data->enable);
    return 0;
}

void all_clients_set_enable(amxd_object_t* obj, bool enable) {
    amxd_trans_t trans;
    struct tsce_priv trans_data;

    amxd_trans_init(&trans);

    trans_data.trans = &trans;
    trans_data.enable = enable;

    amxd_trans_set_attr(&trans, amxd_tattr_change_ro, true);
    amxd_trans_select_object(&trans, obj);

    amxd_object_for_all(obj, "Client.*.", trans_set_client_enable, &trans_data);
    when_failed_trace(amxd_trans_apply(&trans, get_dm()), exit, ERROR, "Transaction failed");

exit:
    amxd_trans_clean(&trans);
}